/*
 * madhiporool_coordinator.h — Arivular wrapper for MADHIPOROOL validation cortex.
 *
 * Translates between Arivular pipeline types (ari_*) and MADHIPOROOL mp_* API.
 * Provides graceful degradation when MADHIPOROOL.dll is not linked.
 *
 * Wiring points in cognitive_core.c:
 *   init    : ari_mp_create() + ari_mp_init()
 *           + ari_mp_set_cog_penalties()  — configure SORPOROOL penalty weights
 *           + ari_mp_validate_semantic_consistency() to surface R21 structurally
 *   process : ari_mp_validate_context()   — after Step 4 (informational)
 *             ari_mp_enforce_bounds()     — before correction loop (R18 fix)
 *             ari_mp_validate_recovery()  — after retry
 *             ari_mp_validate_plan()      — after Step 6 (REJECT → ESCALATE)
 *             ari_mp_evaluate_confidence() — on tool dispatch and post-generation
 *               receives ari_sp_mp_evidence_t when SORPOROOL ran (nullable)
 *             ari_mp_sp_writeback()       — THARAVU write-back after confidence eval
 *   destroy : ari_mp_cleanup() + ari_mp_destroy()
 */
#ifndef ARIVULAR_MADHIPOROOL_COORDINATOR_H
#define ARIVULAR_MADHIPOROOL_COORDINATOR_H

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

#include "context_coordinator.h"
#include "planning_engine.h"
#include "ari_contract.h"
#include "reasoning_engine.h"
#include "sorporool_coordinator.h"   /* ari_sp_mp_evidence_t */

#ifdef __cplusplus
extern "C" {
#endif

/* ── Validation verdict ──────────────────────────────────────────────────── */
typedef enum {
    ARI_MP_PASS   = 0,   /* validation passed; proceed normally        */
    ARI_MP_WARN   = 1,   /* passed with caveats; log but do not abort  */
    ARI_MP_REJECT = 2    /* validation failed; take corrective action  */
} ari_mp_verdict_t;

/* ── Per-request cognition budget ────────────────────────────────────────── */
typedef struct {
    int max_retries;   /* hard upper bound set at ari_mp_budget_init() */
    int consumed;      /* retries consumed this request                */
} ari_mp_budget_t;

/* ── Validation report ───────────────────────────────────────────────────── */
typedef struct {
    ari_mp_verdict_t verdict;
    float            confidence;
    char             reason[192];
    char             recommendation[128];
} ari_mp_report_t;

/* ── Explainable confidence result ───────────────────────────────────────── */
typedef struct {
    float total;          /* deterministic weighted sum across all factors */
    char  reason[128];    /* traced factor values, e.g. "intent=0.90 → 0.71" */
} ari_mp_conf_t;

/* ── SORPOROOL cognitive penalty configuration ────────────────────────────── *
 * Governs how sp_mp_evidence_t fields reduce the MADHIPOROOL confidence score. *
 * Set once at engine init via ari_mp_set_cog_penalties().                      *
 * When not set, built-in defaults are used (see ari_mp_set_cog_penalties()).   */
typedef struct {
    float contradiction_confidence_penalty;    /* per contradiction; default 0.05f */
    float policy_violation_confidence_penalty; /* per violation;    default 0.08f */
} ari_mp_cog_penalty_t;

/* ── Coordinator handle (opaque) ─────────────────────────────────────────── */
typedef struct ari_madhiporool_coord ari_madhiporool_coord_t;

/* ── Lifecycle ───────────────────────────────────────────────────────────── */

ARI_API ari_madhiporool_coord_t *ari_mp_create (void);
ARI_API void                     ari_mp_destroy(ari_madhiporool_coord_t *mc);

/*
 * Init with quality thresholds derived from the engine config.
 *   min_context_score : from cfg.ctx_min_score
 *   min_chunk_count   : minimum chunk count for confident evidence (>= 1)
 * Returns 0 on success; -1 if MADHIPOROOL unavailable (coordinator stubs all ops).
 */
ARI_API int  ari_mp_init(ari_madhiporool_coord_t *mc,
                          float                    min_context_score,
                          int                      min_chunk_count);

ARI_API void ari_mp_cleanup (ari_madhiporool_coord_t *mc);
ARI_API int  ari_mp_is_ready(ari_madhiporool_coord_t *mc);

/*
 * Set SORPOROOL cognitive state penalty weights.  Call once after ari_mp_init(),
 * before the first ari_mp_evaluate_confidence() call.
 * Passing NULL resets to built-in defaults.
 */
ARI_API void ari_mp_set_cog_penalties(ari_madhiporool_coord_t     *mc,
                                       const ari_mp_cog_penalty_t  *pen);

/* ── Confidence evaluation ───────────────────────────────────────────────── */

/*
 * Compute explainable confidence from live pipeline state.
 * No-op (out->total = 0) when MADHIPOROOL unavailable.
 *
 *   sp_ev : SORPOROOL cognitive evidence adapter; NULL when SORPOROOL is
 *           in degraded mode (ok==0).  When non-NULL, the fields supplement
 *           the 6-factor scoring and contradiction/violation penalties are
 *           applied (capped at 0.3 total deduction).
 */
ARI_API void ari_mp_evaluate_confidence(
                 ari_madhiporool_coord_t      *mc,
                 const ari_reasoning_result_t *reason,
                 const ari_ctx_result_t       *ctx,
                 const ari_sp_mp_evidence_t   *sp_ev,   /* nullable */
                 ari_mp_conf_t                *out);

/*
 * Write MADHIPOROOL confidence verdict back to SORPOROOL's relationship rows
 * in THARAVU.  Must be called after ari_mp_evaluate_confidence() when sp_ev
 * was non-NULL.
 *
 *   session_id : SORPOROOL session identifier from ari_sp_session_result_t.
 *                If empty string, write-back is skipped silently.
 *   conf       : confidence result from the preceding evaluate call.
 *
 * Writes mp_confidence_gate (verdict as 1.0/0.5/0.0) and
 * mp_validation_score (total confidence) to matching relationship rows.
 */
ARI_API void ari_mp_sp_writeback(ari_madhiporool_coord_t *mc,
                                  const char              *session_id,
                                  const ari_mp_conf_t     *conf,
                                  const char              *sp_state_root);

/* ── Context evidence validation ─────────────────────────────────────────── */

/*
 * Validate retrieval evidence quality against engine thresholds.
 * Always WARN or PASS, never REJECT — informational only; caller logs and continues.
 */
ARI_API ari_mp_verdict_t ari_mp_validate_context(
                              ari_madhiporool_coord_t *mc,
                              const ari_ctx_result_t  *ctx,
                              float                    min_score,
                              int                      min_chunks,
                              ari_mp_report_t         *report);

/* ── Plan validation ─────────────────────────────────────────────────────── */

/*
 * Validate plan workflow integrity.
 * REJECT: step_count==0, QA mode without context, context required but unavailable.
 * WARN:   sparse evidence for SUMMARY mode, low total_confidence.
 * Caller should downgrade plan.mode to ARI_RESPONSE_ERROR on REJECT.
 */
ARI_API ari_mp_verdict_t ari_mp_validate_plan(
                              ari_madhiporool_coord_t *mc,
                              const ari_plan_t        *plan,
                              const ari_ctx_result_t  *ctx,
                              ari_mp_report_t         *report);

/* ── Semantic consistency validation ─────────────────────────────────────── */

/*
 * Validate semantic compatibility between two ecosystem module descriptors.
 * Called at engine init to surface R21 (SORKUVAI Xavier vs SORPAYIR n-gram)
 * through a structured report rather than a raw log line.
 */
ARI_API ari_mp_verdict_t ari_mp_validate_semantic_consistency(
                              ari_madhiporool_coord_t       *mc,
                              const ari_module_descriptor_t *desc_a,
                              const ari_module_descriptor_t *desc_b,
                              ari_mp_report_t               *report);

/* ── Recovery validation ─────────────────────────────────────────────────── */

/*
 * Validate that a correction-loop retry was safe and beneficial.
 * Call AFTER the retry context has been retrieved, BEFORE accepting the result.
 *   budget             : the active per-request budget (after consume)
 *   before             : context evidence before the retry
 *   after              : context evidence after the retry
 *   relaxed_threshold  : min_score used in the retry
 *   original_threshold : the engine's original ctx_min_score
 */
ARI_API ari_mp_verdict_t ari_mp_validate_recovery(
                              ari_madhiporool_coord_t *mc,
                              const ari_mp_budget_t   *budget,
                              const ari_ctx_result_t  *before,
                              const ari_ctx_result_t  *after,
                              float                    relaxed_threshold,
                              float                    original_threshold,
                              ari_mp_report_t         *report);

/* ── Bounds enforcement ──────────────────────────────────────────────────── */

/*
 * Gate function — MUST be called before any correction-loop attempt.
 * Returns 0 (allow) or -1 (deny); always populates *report.
 *
 * Denies when:
 *   - ctx_ready == 0  (Porool unavailable — retry cannot retrieve)  [R18 fix]
 *   - budget.consumed >= budget.max_retries  (budget exhausted)
 *
 * The ctx_ready==0 check is enforced in BOTH stub and full-MP modes so that
 * R18 is fixed regardless of whether MADHIPOROOL.dll is present at build time.
 */
ARI_API int ari_mp_enforce_bounds(ari_madhiporool_coord_t *mc,
                                   const ari_mp_budget_t  *budget,
                                   int                     ctx_ready,
                                   ari_mp_report_t        *report);

/* ── Budget helpers ──────────────────────────────────────────────────────── */

/* Initialise a per-request budget.  max_retries clamped to >= 0. */
ARI_API void ari_mp_budget_init   (ari_mp_budget_t *b, int max_retries);

/* Consume one retry slot.  Returns 0 if available, -1 if exhausted. */
ARI_API int  ari_mp_budget_consume(ari_mp_budget_t *b);

#ifdef __cplusplus
}
#endif

#endif /* ARIVULAR_MADHIPOROOL_COORDINATOR_H */
