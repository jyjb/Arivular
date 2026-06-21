/*
 * scheduler.c — Pipeline timing with platform-abstracted monotonic clock.
 */
/* POSIX.1b realtime (clock_gettime / CLOCK_MONOTONIC) is hidden under strict
 * -std=c17 unless a feature-test macro is requested.  Use 199309L (not
 * _GNU_SOURCE) so this also works on musl/Alpine.  Guarded so it is inert on
 * Windows, which uses the QueryPerformanceCounter branch below. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 199309L
#endif

#include "include/scheduler.h"
#include "include/logger.h"

#include <stdlib.h>
#include <string.h>

/* ── Platform clock ──────────────────────────────────────────────────────── */
#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>

static LARGE_INTEGER s_qpc_freq;
static INIT_ONCE     s_qpc_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK init_qpc_freq(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)param; (void)ctx;
    QueryPerformanceFrequency(&s_qpc_freq);
    return TRUE;
}

uint64_t ari_sched_now_us(void) {
    InitOnceExecuteOnce(&s_qpc_once, init_qpc_freq, NULL, NULL);
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (uint64_t)(now.QuadPart * 1000000LL / s_qpc_freq.QuadPart);
}
#else
#  include <time.h>

uint64_t ari_sched_now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000);
}
#endif

/* ── Step name table ─────────────────────────────────────────────────────── */
static const char *const s_step_names[ARI_STEP_COUNT] = {
    "LangDetect",
    "Transform",
    "VocabProcess",
    "CtxRetrieve",
    "Reason",
    "Plan",
    "Generate"
};

const char *ari_step_name(ari_pipeline_step_t step) {
    if (step < 0 || step >= ARI_STEP_COUNT) return "Unknown";
    return s_step_names[step];
}

/* ── Scheduler (stateless wrapper around timing calls) ───────────────────── */
struct ari_scheduler { int reserved; };

ari_scheduler_t *ari_scheduler_create(void) {
    return (ari_scheduler_t *)calloc(1, sizeof(ari_scheduler_t));
}

void ari_scheduler_destroy(ari_scheduler_t *s) { free(s); }

void ari_sched_begin(ari_scheduler_t *s, ari_pipeline_trace_t *trace) {
    (void)s;
    if (!trace) return;
    memset(trace, 0, sizeof(*trace));
    trace->failed_step        = -1;
    trace->pipeline_start_us  = ari_sched_now_us();
    for (int i = 0; i < ARI_STEP_COUNT; i++)
        trace->steps[i].step = (ari_pipeline_step_t)i;
}

void ari_sched_step_begin(ari_scheduler_t *s,
                           ari_pipeline_trace_t *trace,
                           ari_pipeline_step_t step) {
    (void)s;
    if (!trace || step >= ARI_STEP_COUNT) return;
    trace->steps[step].start_us = ari_sched_now_us();
    trace->steps[step].skipped  = 0;
    ARI_LOG_T("sched", "step begin: %s", ari_step_name(step));
}

void ari_sched_step_end(ari_scheduler_t *s,
                         ari_pipeline_trace_t *trace,
                         ari_pipeline_step_t step,
                         int result,
                         const char *note) {
    (void)s;
    if (!trace || step >= ARI_STEP_COUNT) return;
    ari_step_trace_t *st = &trace->steps[step];
    st->end_us      = ari_sched_now_us();
    st->duration_us = st->end_us - st->start_us;
    st->result      = result;
    if (note) strncpy(st->note, note, sizeof(st->note) - 1);

    trace->completed_steps++;
    if (result != 0 && trace->failed_step < 0) {
        trace->failed_step = (int)step;
        trace->error_code  = result;
    }
    ARI_LOG_T("sched", "step end: %s result=%d duration=%lluus",
              ari_step_name(step), result,
              (unsigned long long)st->duration_us);
}

void ari_sched_step_skip(ari_scheduler_t *s,
                          ari_pipeline_trace_t *trace,
                          ari_pipeline_step_t step) {
    (void)s;
    if (!trace || step >= ARI_STEP_COUNT) return;
    trace->steps[step].skipped  = 1;
    trace->steps[step].result   = 0;
    trace->steps[step].duration_us = 0;
    ARI_LOG_T("sched", "step skip: %s", ari_step_name(step));
}

void ari_sched_end(ari_scheduler_t *s, ari_pipeline_trace_t *trace) {
    (void)s;
    if (!trace) return;
    trace->total_us = ari_sched_now_us() - trace->pipeline_start_us;
    ARI_LOG_D("sched", "pipeline total %lluus steps=%d failed=%d",
              (unsigned long long)trace->total_us,
              trace->completed_steps,
              trace->failed_step);
}
