/*
 * planning_engine.h — Response structure and output budget planning.
 *
 * Converts reasoning results into a concrete response plan: output mode,
 * character budget, source citation flags, and a linear step list.
 */
#ifndef ARIVULAR_PLANNING_ENGINE_H
#define ARIVULAR_PLANNING_ENGINE_H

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

#include "reasoning_engine.h"
#include "context_coordinator.h"
#include "language_detector.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ── Response output mode ────────────────────────────────────────────────── */
typedef enum {
    ARI_RESPONSE_PLAN      = 0,  /* (ari:plan ...) — operational plan        */
    ARI_RESPONSE_QA        = 1,  /* (ari:response type=qa) — question/answer */
    ARI_RESPONSE_SUMMARY   = 2,  /* (ari:response type=summary) — key points */
    ARI_RESPONSE_GREETING  = 3,  /* (ari:response type=greeting)             */
    ARI_RESPONSE_ERROR     = 4,  /* (ari:response type=error)                */
    ARI_RESPONSE_CLARIFY   = 5,  /* (ari:response type=clarify)              */
    ARI_RESPONSE_MODE_COUNT
} ari_response_mode_t;

/* ── Plan step ───────────────────────────────────────────────────────────── */
#define ARI_PLAN_MAX_STEPS 6

typedef struct {
    int  id;
    char action[48];           /* verb-noun step identifier (e.g. "retrieve-context") */
    char tool  [64];           /* subsystem that executes this step                   */
    char reason[128];          /* human-readable rationale (embedded in S-expression) */
    int  requires_context;     /* 1 if this step needs ctx.assembled                  */
    int  internal;             /* 1 = pipeline meta-step, never serialised to output  */
} ari_plan_step_t;

/* ── Full plan ───────────────────────────────────────────────────────────── */
typedef struct {
    ari_response_mode_t mode;
    ari_plan_step_t     steps[ARI_PLAN_MAX_STEPS];
    int                 step_count;
    int                 max_output_chars;
    int                 include_sources;    /* cite sources in response      */
    int                 include_confidence; /* append confidence note        */
    char                lang_code[ARI_LANG_CODE_MAX];
    float               total_confidence;
} ari_plan_t;

/* ── Planner handle (opaque) ─────────────────────────────────────────────── */
typedef struct ari_planner ari_planner_t;

ARI_API ari_planner_t *ari_planner_create (void);
ARI_API void           ari_planner_destroy(ari_planner_t *p);
ARI_API int            ari_planner_init   (ari_planner_t *p, int default_max_output_chars);

/* Build a response plan from reasoning results.  Returns 0 on success. */
ARI_API int ari_planner_plan(ari_planner_t                *p,
                              const ari_reasoning_result_t *reasoning,
                              const ari_ctx_result_t       *ctx,
                              const char                   *lang_code,
                              ari_plan_t                   *out);

ARI_API const char *ari_response_mode_name(ari_response_mode_t mode);

#ifdef __cplusplus
}
#endif

#endif /* ARIVULAR_PLANNING_ENGINE_H */
