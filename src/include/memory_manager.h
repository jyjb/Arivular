/*
 * memory_manager.h — Arena and pool allocators for Arivular.
 *
 * Arena:
 *   Linear bump allocator.  All allocations from one arena are freed atomically
 *   via ari_arena_reset() (reuse without free) or ari_arena_destroy() (release).
 *   Used for per-request (session) state — reset between requests, not destroyed.
 *
 * Pool:
 *   Fixed-size object free-list.  O(1) acquire and release.
 *   Used for frequently recycled objects of uniform size.
 *
 * Both allocators keep global stats for diagnostics.
 */
#ifndef ARIVULAR_MEMORY_MANAGER_H
#define ARIVULAR_MEMORY_MANAGER_H

#ifndef ARI_API
#  ifdef _WIN32
#    ifdef ARIVULAR_BUILD_DLL
#      define ARI_API __declspec(dllexport)
#    else
#      define ARI_API __declspec(dllimport)
#    endif
#  else
#    define ARI_API  __attribute__((visibility("default")))
#  endif
#endif

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ── Arena ───────────────────────────────────────────────────────────────── */

typedef struct ari_arena ari_arena_t;   /* opaque */

ARI_API ari_arena_t *ari_arena_create   (size_t initial_capacity);
ARI_API void        *ari_arena_alloc    (ari_arena_t *a, size_t size);
ARI_API void        *ari_arena_alloc_zero(ari_arena_t *a, size_t size);
ARI_API char        *ari_arena_strdup   (ari_arena_t *a, const char *str);
ARI_API void         ari_arena_reset    (ari_arena_t *a);
ARI_API void         ari_arena_destroy  (ari_arena_t *a);
ARI_API size_t       ari_arena_used     (const ari_arena_t *a);
ARI_API size_t       ari_arena_capacity (const ari_arena_t *a);

/* ── Pool ────────────────────────────────────────────────────────────────── */

typedef struct ari_pool ari_pool_t;     /* opaque */

ARI_API ari_pool_t  *ari_pool_create   (size_t object_size, int capacity);
ARI_API void        *ari_pool_acquire  (ari_pool_t *p);
ARI_API void         ari_pool_release  (ari_pool_t *p, void *obj);
ARI_API void         ari_pool_destroy  (ari_pool_t *p);
ARI_API int          ari_pool_available(const ari_pool_t *p);

/* ── Global stats ────────────────────────────────────────────────────────── */

typedef struct {
    size_t arenas_created;
    size_t arenas_destroyed;
    size_t total_bytes_allocated;  /* running total across all arenas */
    size_t peak_bytes_in_use;      /* high-water mark (single arena) */
} ari_mem_stats_t;

ARI_API void ari_mem_get_stats  (ari_mem_stats_t *out);
ARI_API void ari_mem_reset_stats(void);

#ifdef __cplusplus
}
#endif

#endif /* ARIVULAR_MEMORY_MANAGER_H */
