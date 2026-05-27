/*
 * scheduler.h — Cognitive pipeline step timing and trace.
 *
 * Records per-step start/end timestamps and propagates errors through the
 * pipeline.  ari_scheduler_t carries no mutable state between requests —
 * it is a lightweight timing utility that writes into caller-provided traces.
 */
#ifndef ARIVULAR_SCHEDULER_H
#define ARIVULAR_SCHEDULER_H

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

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ── Pipeline step identifiers (ordered as executed) ────────────────────── */
typedef enum {
    ARI_STEP_LANG_DETECT   = 0,
    ARI_STEP_TRANSFORM     = 1,
    ARI_STEP_VOCAB_PROCESS = 2,
    ARI_STEP_CTX_RETRIEVE  = 3,
    ARI_STEP_REASON        = 4,
    ARI_STEP_PLAN          = 5,
    ARI_STEP_GENERATE      = 6,
    ARI_STEP_COUNT
} ari_pipeline_step_t;

/* ── Per-step timing record ──────────────────────────────────────────────── */
typedef struct {
    ari_pipeline_step_t step;
    int                 result;       /* 0=ok, else ARI_ERR_* */
    uint64_t            start_us;
    uint64_t            end_us;
    uint64_t            duration_us;
    int                 skipped;
    char                note[64];
} ari_step_trace_t;

/* ── Full pipeline trace (one per request) ───────────────────────────────── */
typedef struct {
    ari_step_trace_t steps[ARI_STEP_COUNT];
    uint64_t         pipeline_start_us;
    uint64_t         total_us;
    int              completed_steps;
    int              failed_step;     /* -1 if all ok */
    int              error_code;
} ari_pipeline_trace_t;

/* ── Scheduler handle ────────────────────────────────────────────────────── */
typedef struct ari_scheduler ari_scheduler_t;

ARI_API ari_scheduler_t *ari_scheduler_create (void);
ARI_API void             ari_scheduler_destroy(ari_scheduler_t *s);

ARI_API void ari_sched_begin     (ari_scheduler_t *s, ari_pipeline_trace_t *trace);
ARI_API void ari_sched_step_begin(ari_scheduler_t *s, ari_pipeline_trace_t *trace, ari_pipeline_step_t step);
ARI_API void ari_sched_step_end  (ari_scheduler_t *s, ari_pipeline_trace_t *trace,
                                   ari_pipeline_step_t step, int result, const char *note);
ARI_API void ari_sched_step_skip (ari_scheduler_t *s, ari_pipeline_trace_t *trace, ari_pipeline_step_t step);
ARI_API void ari_sched_end       (ari_scheduler_t *s, ari_pipeline_trace_t *trace);

ARI_API uint64_t    ari_sched_now_us(void);
ARI_API const char *ari_step_name   (ari_pipeline_step_t step);

#ifdef __cplusplus
}
#endif

#endif /* ARIVULAR_SCHEDULER_H */
