/*
 * logger.h — Arivular unified logging subsystem.
 *
 * Module-level logger: no per-instance objects.  Set a global log level and
 * an optional callback; the default prints to stderr (ERROR) / stdout (rest).
 * A 64-entry ring buffer retains recent log entries for diagnostic dumps.
 *
 * Thread safety: ari_log_set_level / ari_log_set_callback must be called from
 * one thread before concurrent use.  ari_log() itself is not lock-protected —
 * suitable for single-threaded pipelines.
 */
#ifndef ARIVULAR_LOGGER_H
#define ARIVULAR_LOGGER_H

#include <stdarg.h>

/* ARI_API for public symbols — defined here so logger.h is self-contained
   when included without arivular.h first. */
#ifndef ARI_API
#  ifdef _WIN32
#    ifdef ARIVULAR_BUILD_DLL
#      define ARI_API __declspec(dllexport)
#    else
#      define ARI_API __declspec(dllimport)
#    endif
#  else
#    define ARI_API __attribute__((visibility("default")))
#  endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ── Log levels ──────────────────────────────────────────────────────────── */
typedef enum {
    ARI_LOG_ERROR = 0,
    ARI_LOG_WARN  = 1,
    ARI_LOG_INFO  = 2,
    ARI_LOG_DEBUG = 3,
    ARI_LOG_TRACE = 4
} ari_log_level_t;

/* ── Callback signature ──────────────────────────────────────────────────── */
typedef void (*ari_log_fn_t)(ari_log_level_t level,
                              const char     *module,
                              const char     *msg,
                              void           *userdata);

/* ── Configuration ───────────────────────────────────────────────────────── */
void ari_log_set_level   (ari_log_level_t  level);
void ari_log_set_callback(ari_log_fn_t fn, void *userdata);

/* ── Emit a log entry ────────────────────────────────────────────────────── */
void ari_log(ari_log_level_t level, const char *module, const char *fmt, ...);

/* Convenience macros */
#define ARI_LOG_E(mod, ...) ari_log(ARI_LOG_ERROR, (mod), __VA_ARGS__)
#define ARI_LOG_W(mod, ...) ari_log(ARI_LOG_WARN,  (mod), __VA_ARGS__)
#define ARI_LOG_I(mod, ...) ari_log(ARI_LOG_INFO,  (mod), __VA_ARGS__)
#define ARI_LOG_D(mod, ...) ari_log(ARI_LOG_DEBUG, (mod), __VA_ARGS__)
#define ARI_LOG_T(mod, ...) ari_log(ARI_LOG_TRACE, (mod), __VA_ARGS__)

/* ── Ring buffer (diagnostics) ───────────────────────────────────────────── */
#define ARI_LOG_RING_SIZE 64

typedef struct {
    ari_log_level_t level;
    char            module [16];
    char            message[240];
} ari_log_entry_t;

/* Copy up to max_entries recent entries into buf; returns actual count. */
ARI_API int          ari_log_ring_read (ari_log_entry_t *buf, int max_entries);
ARI_API void         ari_log_ring_clear(void);

/* Map level to short string ("ERROR", "WARN", etc.) */
ARI_API const char  *ari_log_level_str (ari_log_level_t level);

#ifdef __cplusplus
}
#endif

#endif /* ARIVULAR_LOGGER_H */
