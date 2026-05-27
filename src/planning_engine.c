/*
 * planning_engine.c — Response structure and budget planning.
 *
 * Maps (intent, strategy, context) to a concrete ari_plan_t that guides
 * the response generator.
 */
#include "include/planning_engine.h"
#include "include/logger.h"

#include <stdlib.h>
#include <string.h>

/* ── Mode names ──────────────────────────────────────────────────────────── */
static const char *const s_mode_names[ARI_RESPONSE_MODE_COUNT] = {
    "plan", "qa", "summary", "greeting", "error", "clarify"
};

const char *ari_response_mode_name(ari_response_mode_t m) {
    if (m < 0 || m >= ARI_RESPONSE_MODE_COUNT) return "unknown";
    return s_mode_names[m];
}

/* ── Planner struct ──────────────────────────────────────────────────────── */
struct ari_planner {
    int initialized;
    int default_max_output_chars;
};

ari_planner_t *ari_planner_create(void) {
    return (ari_planner_t *)calloc(1, sizeof(ari_planner_t));
}

void ari_planner_destroy(ari_planner_t *p) { free(p); }

int ari_planner_init(ari_planner_t *p, int default_max_output_chars) {
    if (!p) return -1;
    p->default_max_output_chars = (default_max_output_chars > 0)
                                   ? default_max_output_chars : 2048;
    p->initialized = 1;
    return 0;
}

/* ── Helper: add a step ──────────────────────────────────────────────────── */
static void add_step(ari_plan_t *plan, const char *action,
                     const char *tool, const char *reason,
                     int needs_ctx, int is_internal) {
    if (plan->step_count >= ARI_PLAN_MAX_STEPS) return;
    ari_plan_step_t *s = &plan->steps[plan->step_count++];
    s->id               = plan->step_count;
    s->requires_context = needs_ctx;
    s->internal         = is_internal;
    strncpy(s->action, action, sizeof(s->action) - 1);
    strncpy(s->tool,   tool,   sizeof(s->tool)   - 1);
    strncpy(s->reason, reason, sizeof(s->reason) - 1);
}

/* ── Main planning function ──────────────────────────────────────────────── */
int ari_planner_plan(ari_planner_t                *p,
                     const ari_reasoning_result_t *reasoning,
                     const ari_ctx_result_t       *ctx,
                     const char                   *lang_code,
                     ari_plan_t                   *out) {
    if (!p || !reasoning || !out) return -1;
    memset(out, 0, sizeof(*out));

    int max_chars = p->default_max_output_chars;
    strncpy(out->lang_code, lang_code ? lang_code : "en",
            sizeof(out->lang_code) - 1);
    out->total_confidence  = reasoning->strategy_confidence;
    out->max_output_chars  = max_chars;
    out->include_sources   = 0;
    out->include_confidence = 0;

    switch (reasoning->strategy) {

        case ARI_STRATEGY_DIRECT:
            if (reasoning->intent == ARI_INTENT_GREETING) {
                out->mode = ARI_RESPONSE_GREETING;
                add_step(out, "generate-greeting", "arivular",
                         "Emit language-appropriate greeting from template", 0, 0);
            } else {
                out->mode = ARI_RESPONSE_PLAN;
                add_step(out, "interpret-intent",  "arivular",
                         "Classify operational intent from vocabulary", 0, 0);
                add_step(out, "generate-response", "arivular",
                         "Assemble direct response from knowledge", 0, 0);
            }
            break;

        case ARI_STRATEGY_RETRIEVAL:
            if (reasoning->intent == ARI_INTENT_QUESTION ||
                reasoning->intent == ARI_INTENT_CLARIFY) {
                out->mode = ARI_RESPONSE_QA;
            } else {
                out->mode = ARI_RESPONSE_PLAN;
            }
            out->include_sources    = (ctx && ctx->chunk_count > 0) ? 1 : 0;
            out->include_confidence = (reasoning->strategy_confidence < 0.70f) ? 1 : 0;
            add_step(out, "retrieve-context", "porool",
                     "Retrieve contextual evidence for query", 1, 1);
            add_step(out, "validate-plan",    "madhiporool",
                     "Validate confidence and semantic consistency", 1, 1);
            add_step(out, "generate-plan",    "arivular",
                     "Assemble retrieval-grounded operational plan", 1, 1);
            break;

        case ARI_STRATEGY_HYBRID:
            out->mode               = ARI_RESPONSE_PLAN;
            out->include_confidence = 1;
            add_step(out, "retrieve-context",    "porool",
                     "Partial context available", 1, 1);
            add_step(out, "validate-confidence", "madhiporool",
                     "Low confidence — validation required", 1, 1);
            add_step(out, "generate-response",   "arivular",
                     "Hybrid retrieval-grounded response", 0, 1);
            break;

        case ARI_STRATEGY_ESCALATE:
            out->mode = ARI_RESPONSE_ERROR;
            add_step(out, "escalate", "arivular",
                     "Insufficient context for confident response", 0, 0);
            break;

        case ARI_STRATEGY_CLARIFY:
            out->mode = ARI_RESPONSE_CLARIFY;
            add_step(out, "request-clarification", "arivular",
                     "Intent unclear — disambiguation required", 0, 0);
            break;

        default:
            out->mode = ARI_RESPONSE_ERROR;
            add_step(out, "fallback", "arivular",
                     "Unhandled strategy — escalating", 0, 0);
            break;
    }

    ARI_LOG_D("plan", "mode=%s steps=%d budget=%d src=%d",
              ari_response_mode_name(out->mode), out->step_count,
              out->max_output_chars, out->include_sources);
    return 0;
}
