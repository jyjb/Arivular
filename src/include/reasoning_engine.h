/*
 * reasoning_engine.h — Intent classification and response-strategy selection.
 *
 * Classifies user intent via keyword matching, then selects an execution
 * strategy based on intent confidence and the quality of retrieved context.
 * No external dependencies — pure C.
 */
#ifndef ARIVULAR_REASONING_ENGINE_H
#define ARIVULAR_REASONING_ENGINE_H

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

#include "context_coordinator.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ── Intent classes ──────────────────────────────────────────────────────── */
typedef enum {
    ARI_INTENT_UNKNOWN   = 0,
    ARI_INTENT_QUESTION  = 1,   /* what, how, why, when, who, which … */
    ARI_INTENT_COMMAND   = 2,   /* find, list, create, generate … */
    ARI_INTENT_STATEMENT = 3,   /* declarative sentence */
    ARI_INTENT_GREETING  = 4,   /* hello, hi, vanakkam, namaste … */
    ARI_INTENT_CLARIFY   = 5,   /* explain, elaborate, describe … */
    ARI_INTENT_CONFIRM   = 6,   /* yes, no, ok */
    ARI_INTENT_COUNT
} ari_intent_t;

/* ── Response strategies ─────────────────────────────────────────────────── */
typedef enum {
    ARI_STRATEGY_RETRIEVAL = 0,  /* use retrieved context directly        */
    ARI_STRATEGY_DIRECT    = 1,  /* canned/template answer, no retrieval  */
    ARI_STRATEGY_HYBRID    = 2,  /* frame context with structural prose   */
    ARI_STRATEGY_ESCALATE  = 3,  /* no reliable context → signal unknown  */
    ARI_STRATEGY_CLARIFY   = 4,  /* request clarification                 */
    ARI_STRATEGY_COUNT
} ari_strategy_t;

/* ── Reasoning result ────────────────────────────────────────────────────── */
typedef struct {
    ari_intent_t   intent;
    float          intent_confidence;   /* 0.0–1.0 */
    ari_strategy_t strategy;
    float          strategy_confidence;
    float          context_relevance;   /* 0.0–1.0, driven by ctx quality  */
    int            evidence_count;
    char           intent_label  [24];
    char           strategy_label[24];
} ari_reasoning_result_t;

/* ── Engine handle (opaque) ──────────────────────────────────────────────── */
typedef struct ari_reasoning ari_reasoning_t;

ARI_API ari_reasoning_t *ari_reasoning_create (void);
ARI_API void             ari_reasoning_destroy(ari_reasoning_t *r);
ARI_API int              ari_reasoning_init   (ari_reasoning_t *r);

/*
 * Register one domain keyword from the THARAVU intent_keywords table.
 * Called by cognitive_core during startup — NOT part of the per-request path.
 * intent must be a valid ari_intent_t value; weight is 1–10.
 * Returns 0 on success, -1 on capacity overflow or invalid args.
 */
ARI_API int ari_reasoning_add_keyword(ari_reasoning_t *r,
                                       const char      *word,
                                       ari_intent_t     intent,
                                       int              weight);

/*
 * Full reasoning step: classify intent + select strategy.
 *   input_utf8 : original user input
 *   lang_code  : ISO 639-1 code from language detector ("en", "ta", …)
 *   ctx        : retrieved context result (may be NULL if retrieval skipped)
 * Returns 0 on success.
 */
ARI_API int ari_reasoning_analyze(ari_reasoning_t              *r,
                                   const char                   *input_utf8,
                                   const char                   *lang_code,
                                   const ari_ctx_result_t       *ctx,
                                   ari_reasoning_result_t       *out);

/* Classify intent only (skips strategy selection). */
ARI_API ari_intent_t ari_reasoning_classify_intent(ari_reasoning_t *r,
                                                    const char      *input_utf8,
                                                    const char      *lang_code,
                                                    float           *confidence_out);

/* Select strategy from pre-computed inputs. */
ARI_API ari_strategy_t ari_reasoning_select_strategy(ari_reasoning_t *r,
                                                      ari_intent_t     intent,
                                                      float            intent_confidence,
                                                      float            ctx_quality,
                                                      float            ctx_top_score);

ARI_API const char *ari_intent_name  (ari_intent_t   i);
ARI_API const char *ari_strategy_name(ari_strategy_t s);

#ifdef __cplusplus
}
#endif

#endif /* ARIVULAR_REASONING_ENGINE_H */
