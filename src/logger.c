/*
 * logger.c — Arivular unified logging implementation.
 */
#include "include/logger.h"

#include <stdio.h>
#include <stdarg.h>
#include <string.h>

/* ── Ring lock (protects s_ring, s_ring_write, s_ring_count) ────────────── */
#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
static SRWLOCK s_ring_lock = SRWLOCK_INIT;
#  define RING_LOCK_W()   AcquireSRWLockExclusive(&s_ring_lock)
#  define RING_UNLOCK_W() ReleaseSRWLockExclusive(&s_ring_lock)
#  define RING_LOCK_R()   AcquireSRWLockShared(&s_ring_lock)
#  define RING_UNLOCK_R() ReleaseSRWLockShared(&s_ring_lock)
#else
#  include <pthread.h>
static pthread_mutex_t s_ring_mtx = PTHREAD_MUTEX_INITIALIZER;
#  define RING_LOCK_W()   pthread_mutex_lock(&s_ring_mtx)
#  define RING_UNLOCK_W() pthread_mutex_unlock(&s_ring_mtx)
#  define RING_LOCK_R()   pthread_mutex_lock(&s_ring_mtx)
#  define RING_UNLOCK_R() pthread_mutex_unlock(&s_ring_mtx)
#endif

/* ── Module state ────────────────────────────────────────────────────────── */
static ari_log_level_t s_level    = ARI_LOG_INFO;
static ari_log_fn_t    s_callback = NULL;
static void           *s_userdata = NULL;

static ari_log_entry_t s_ring[ARI_LOG_RING_SIZE];
static int             s_ring_write = 0;   /* next write slot (mod size)  */
static int             s_ring_count = 0;   /* entries stored (capped)     */

static const char *const s_level_str[] = { "ERROR", "WARN", "INFO", "DEBUG", "TRACE" };

/* ── Configuration ───────────────────────────────────────────────────────── */
void ari_log_set_level(ari_log_level_t level) {
    s_level = level;
}

void ari_log_set_callback(ari_log_fn_t fn, void *ud) {
    s_callback = fn;
    s_userdata = ud;
}

/* ── Core log function ───────────────────────────────────────────────────── */
void ari_log(ari_log_level_t level, const char *module, const char *fmt, ...) {
    if (level > s_level) return;

    char buf[240];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    /* Store in ring buffer (always, regardless of callback). */
    RING_LOCK_W();
    ari_log_entry_t *e = &s_ring[s_ring_write];
    e->level = level;
    strncpy(e->module,  module ? module : "", sizeof(e->module)  - 1);
    strncpy(e->message, buf,                  sizeof(e->message) - 1);
    e->module [sizeof(e->module)  - 1] = '\0';
    e->message[sizeof(e->message) - 1] = '\0';
    s_ring_write = (s_ring_write + 1) % ARI_LOG_RING_SIZE;
    if (s_ring_count < ARI_LOG_RING_SIZE) s_ring_count++;
    RING_UNLOCK_W();

    /* Dispatch. */
    if (s_callback) {
        s_callback(level, module, buf, s_userdata);
    } else {
        FILE *dest = (level == ARI_LOG_ERROR) ? stderr : stdout;
        const char *lvl = (level <= ARI_LOG_TRACE) ? s_level_str[level] : "?";
        fprintf(dest, "[ARI][%5s][%s] %s\n",
                lvl, module ? module : "", buf);
    }
}

/* ── Ring buffer ─────────────────────────────────────────────────────────── */
int ari_log_ring_read(ari_log_entry_t *buf, int max_entries) {
    if (!buf || max_entries <= 0) return 0;
    RING_LOCK_R();
    int count = (s_ring_count < max_entries) ? s_ring_count : max_entries;
    int start = (s_ring_write - s_ring_count + ARI_LOG_RING_SIZE) % ARI_LOG_RING_SIZE;
    for (int i = 0; i < count; i++) {
        buf[i] = s_ring[(start + i) % ARI_LOG_RING_SIZE];
    }
    RING_UNLOCK_R();
    return count;
}

void ari_log_ring_clear(void) {
    RING_LOCK_W();
    s_ring_write = 0;
    s_ring_count = 0;
    RING_UNLOCK_W();
}

const char *ari_log_level_str(ari_log_level_t level) {
    if (level < 0 || level > ARI_LOG_TRACE) return "?";
    return s_level_str[level];
}
