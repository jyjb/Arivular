/*
 * memory_manager.c — Arena and pool allocators.
 */
#include "include/memory_manager.h"
#include "include/logger.h"

#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdatomic.h>

#define ALIGN_OF   8u
#define ALIGN_UP(n) (((size_t)(n) + ALIGN_OF - 1u) & ~(ALIGN_OF - 1u))

/* ── Arena ───────────────────────────────────────────────────────────────── */
struct ari_arena {
    uint8_t *buf;
    size_t   used;
    size_t   capacity;
    size_t   peak;
};

/* ── Pool ────────────────────────────────────────────────────────────────── */
struct ari_pool {
    uint8_t *buf;
    int     *free_list;
    size_t   obj_size;
    int      capacity;
    int      free_count;
};

/* ── Global stats (atomic counters — safe for multi-thread diagnostic use) ── */
static atomic_size_t s_arenas_created;
static atomic_size_t s_arenas_destroyed;
static atomic_size_t s_bytes_allocated;
static atomic_size_t s_peak_bytes;

/* ── Arena implementation ────────────────────────────────────────────────── */
ari_arena_t *ari_arena_create(size_t cap) {
    if (cap == 0) cap = 4096;
    ari_arena_t *a = (ari_arena_t *)calloc(1, sizeof(ari_arena_t));
    if (!a) return NULL;
    a->buf = (uint8_t *)malloc(cap);
    if (!a->buf) { free(a); return NULL; }
    a->capacity = cap;
    atomic_fetch_add_explicit(&s_arenas_created, 1, memory_order_relaxed);
    return a;
}

void *ari_arena_alloc(ari_arena_t *a, size_t size) {
    if (!a || size == 0) return NULL;
    size_t aligned = ALIGN_UP(size);
    if (a->used + aligned > a->capacity) {
        ARI_LOG_E("mem", "arena overflow: need %zu, avail %zu",
                  aligned, a->capacity - a->used);
        return NULL;
    }
    void *ptr = a->buf + a->used;
    a->used += aligned;
    if (a->used > a->peak) a->peak = a->used;
    atomic_fetch_add_explicit(&s_bytes_allocated, aligned, memory_order_relaxed);
    /* Update global peak with CAS loop to avoid lost-update race. */
    size_t used_now = a->used;
    size_t cur_peak = atomic_load_explicit(&s_peak_bytes, memory_order_relaxed);
    while (used_now > cur_peak &&
           !atomic_compare_exchange_weak_explicit(&s_peak_bytes, &cur_peak, used_now,
                                                  memory_order_relaxed,
                                                  memory_order_relaxed)) {}
    return ptr;
}

void *ari_arena_alloc_zero(ari_arena_t *a, size_t size) {
    void *p = ari_arena_alloc(a, size);
    if (p) memset(p, 0, size);
    return p;
}

char *ari_arena_strdup(ari_arena_t *a, const char *str) {
    if (!str) return NULL;
    size_t len = strlen(str) + 1;
    char *dst = (char *)ari_arena_alloc(a, len);
    if (dst) memcpy(dst, str, len);
    return dst;
}

void ari_arena_reset(ari_arena_t *a) {
    if (a) a->used = 0;
}

void ari_arena_destroy(ari_arena_t *a) {
    if (!a) return;
    free(a->buf);
    free(a);
    atomic_fetch_add_explicit(&s_arenas_destroyed, 1, memory_order_relaxed);
}

size_t ari_arena_used    (const ari_arena_t *a) { return a ? a->used     : 0; }
size_t ari_arena_capacity(const ari_arena_t *a) { return a ? a->capacity : 0; }

/* ── Pool implementation ─────────────────────────────────────────────────── */
ari_pool_t *ari_pool_create(size_t obj_size, int cap) {
    if (cap <= 0 || obj_size == 0) return NULL;
    ari_pool_t *p = (ari_pool_t *)calloc(1, sizeof(ari_pool_t));
    if (!p) return NULL;
    p->obj_size  = ALIGN_UP(obj_size);
    p->capacity  = cap;
    p->buf       = (uint8_t *)malloc(p->obj_size * (size_t)cap);
    p->free_list = (int *)malloc(sizeof(int) * (size_t)cap);
    if (!p->buf || !p->free_list) {
        free(p->buf); free(p->free_list); free(p);
        return NULL;
    }
    for (int i = 0; i < cap; i++) p->free_list[i] = i;
    p->free_count = cap;
    return p;
}

void *ari_pool_acquire(ari_pool_t *p) {
    if (!p || p->free_count == 0) return NULL;
    return p->buf + (size_t)p->free_list[--p->free_count] * p->obj_size;
}

void ari_pool_release(ari_pool_t *p, void *obj) {
    if (!p || !obj) return;
    int idx = (int)(((uint8_t *)obj - p->buf) / p->obj_size);
    if (p->free_count < p->capacity)
        p->free_list[p->free_count++] = idx;
}

void ari_pool_destroy(ari_pool_t *p) {
    if (!p) return;
    free(p->buf);
    free(p->free_list);
    free(p);
}

int ari_pool_available(const ari_pool_t *p) {
    return p ? p->free_count : 0;
}

/* ── Stats ───────────────────────────────────────────────────────────────── */
void ari_mem_get_stats(ari_mem_stats_t *out) {
    if (!out) return;
    out->arenas_created        = atomic_load_explicit(&s_arenas_created,   memory_order_relaxed);
    out->arenas_destroyed      = atomic_load_explicit(&s_arenas_destroyed, memory_order_relaxed);
    out->total_bytes_allocated = atomic_load_explicit(&s_bytes_allocated,  memory_order_relaxed);
    out->peak_bytes_in_use     = atomic_load_explicit(&s_peak_bytes,       memory_order_relaxed);
}

void ari_mem_reset_stats(void) {
    atomic_store_explicit(&s_arenas_created,   0, memory_order_relaxed);
    atomic_store_explicit(&s_arenas_destroyed, 0, memory_order_relaxed);
    atomic_store_explicit(&s_bytes_allocated,  0, memory_order_relaxed);
    atomic_store_explicit(&s_peak_bytes,       0, memory_order_relaxed);
}
