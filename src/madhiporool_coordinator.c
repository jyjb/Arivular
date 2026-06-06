/*
 * madhiporool_coordinator.c — Arivular wrapper for MADHIPOROOL validation cortex.
 *
 * Translates between ari_* pipeline types and mp_* API.
 * When built without ARIVULAR_WITH_MADHIPOROOL, all validation functions return
 * ARI_MP_PASS (graceful stub).  ari_mp_enforce_bounds() always denies when
 * ctx_ready==0, even in stub mode, to close R18.
 */
#include "include/madhiporool_coordinator.h"
#include "include/logger.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#ifdef ARIVULAR_WITH_MADHIPOROOL
#  include "madhiporool.h"
#  define MP_AVAILABLE 1
#else
#  define MP_AVAILABLE 0
#endif

/* THARAVU write-back for SORPOROOL relationship rows */
#ifdef ARIVULAR_WITH_THARAVU
#  include "tharavu_dll.h"
#  define THARAVU_WB_AVAILABLE 1
#else
#  define THARAVU_WB_AVAILABLE 0
#endif

/* ── Internal struct ─────────────────────────────────────────────────────── */
struct ari_madhiporool_coord {
    int   initialized;
    float min_context_score;
    int   min_chunk_count;
    /* SORPOROOL cognitive penalty weights — set via ari_mp_set_cog_penalties() */
    float contradiction_penalty;    /* per-contradiction confidence deduction; default 0.05f */
    float violation_penalty;        /* per-violation confidence deduction;    default 0.08f */
#if MP_AVAILABLE
    mp_ctx_t *mp;
#endif
};

/* ── Lifecycle ───────────────────────────────────────────────────────────── */

ari_madhiporool_coord_t *ari_mp_create(void) {
    return (ari_madhiporool_coord_t *)calloc(1, sizeof(ari_madhiporool_coord_t));
}

void ari_mp_destroy(ari_madhiporool_coord_t *mc) {
    free(mc);
}

int ari_mp_init(ari_madhiporool_coord_t *mc, float min_context_score, int min_chunk_count) {
    if (!mc) return -1;
    mc->min_context_score    = (min_context_score > 0) ? min_context_score : 0.10f;
    mc->min_chunk_count      = (min_chunk_count   > 0) ? min_chunk_count   : 1;
    mc->contradiction_penalty = 0.05f;   /* configurable via ari_mp_set_cog_penalties() */
    mc->violation_penalty     = 0.08f;

#if MP_AVAILABLE
    mc->mp = mp_create();
    if (!mc->mp) {
        ARI_LOG_W("madhiporool", "mp_create() returned NULL");
        return -1;
    }
    int rc = mp_init(mc->mp, mc->min_context_score, mc->min_chunk_count);
    if (rc != 0) {
        ARI_LOG_W("madhiporool", "mp_init() failed (%d)", rc);
        mp_destroy(mc->mp);
        mc->mp = NULL;
        return -1;
    }
    mc->initialized = 1;
    ARI_LOG_I("madhiporool", "MADHIPOROOL %s initialized (min_score=%.2f min_chunks=%d)",
              mp_version(), mc->min_context_score, mc->min_chunk_count);
    return 0;
#else
    mc->initialized = 0;
    ARI_LOG_W("madhiporool", "built without MADHIPOROOL — validation cortex in stub mode");
    return -1;
#endif
}

void ari_mp_cleanup(ari_madhiporool_coord_t *mc) {
    if (!mc || !mc->initialized) return;
#if MP_AVAILABLE
    if (mc->mp) {
        mp_destroy(mc->mp);
        mc->mp = NULL;
    }
#endif
    mc->initialized = 0;
    ARI_LOG_I("madhiporool", "cleanup done");
}

int ari_mp_is_ready(ari_madhiporool_coord_t *mc) {
    return (mc && mc->initialized) ? 1 : 0;
}

void ari_mp_set_cog_penalties(ari_madhiporool_coord_t     *mc,
                               const ari_mp_cog_penalty_t  *pen) {
    if (!mc) return;
    if (pen) {
        mc->contradiction_penalty = (pen->contradiction_confidence_penalty > 0.0f)
                                     ? pen->contradiction_confidence_penalty : 0.05f;
        mc->violation_penalty     = (pen->policy_violation_confidence_penalty > 0.0f)
                                     ? pen->policy_violation_confidence_penalty : 0.08f;
    } else {
        mc->contradiction_penalty = 0.05f;
        mc->violation_penalty     = 0.08f;
    }
}

/* ── Translation helpers (compiled only when MP available) ───────────────── */

#if MP_AVAILABLE

static mp_ctx_evidence_t s_ctx_to_mp(const ari_ctx_result_t *c) {
    mp_ctx_evidence_t e;
    memset(&e, 0, sizeof(e));
    if (!c) return e;
    e.top_score    = c->top_score;
    e.mean_score   = c->mean_score;
    e.chunk_count  = c->chunk_count;
    e.valid        = c->valid;
    e.context_chars = c->total_chars;
    return e;
}

static mp_module_compat_t s_desc_to_mp(const ari_module_descriptor_t *d) {
    mp_module_compat_t m;
    memset(&m, 0, sizeof(m));
    if (!d || d->magic != ARI_CONTRACT_MAGIC) return m;
    m.valid            = 1;
    m.vector_dimension = (unsigned)d->vector_dimension;
    m.has_vectors      = (d->compat_flags & ARI_COMPAT_VECTORS_PRESENT) ? 1 : 0;
    strncpy(m.embedding_model_id, d->embedding_model_id,
            sizeof(m.embedding_model_id) - 1);
    strncpy(m.module_name, d->module_name, sizeof(m.module_name) - 1);
    return m;
}

static ari_mp_report_t s_mp_report(const mp_validation_report_t *r) {
    ari_mp_report_t out;
    memset(&out, 0, sizeof(out));
    out.verdict    = (ari_mp_verdict_t)(int)r->verdict;
    out.confidence = r->confidence;
    strncpy(out.reason,         r->reason,         sizeof(out.reason)         - 1);
    strncpy(out.recommendation, r->recommendation, sizeof(out.recommendation) - 1);
    return out;
}

static mp_cognition_budget_t s_budget_to_mp(const ari_mp_budget_t *b) {
    mp_cognition_budget_t m;
    memset(&m, 0, sizeof(m));
    if (!b) return m;
    m.max_retries = b->max_retries;
    m.consumed    = b->consumed;
    return m;
}

#endif /* MP_AVAILABLE */

/* ── Confidence evaluation ───────────────────────────────────────────────── */

void ari_mp_evaluate_confidence(ari_madhiporool_coord_t      *mc,
                                 const ari_reasoning_result_t *reason,
                                 const ari_ctx_result_t       *ctx,
                                 const ari_sp_mp_evidence_t   *sp_ev,
                                 ari_mp_conf_t                *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));

#if MP_AVAILABLE
    if (!mc || !mc->initialized || !mc->mp) return;

    mp_intent_evidence_t ie;
    memset(&ie, 0, sizeof(ie));
    if (reason) {
        ie.confidence          = reason->intent_confidence;
        ie.intent_class        = (int)reason->intent;
        ie.strategy_confidence = reason->strategy_confidence;
        ie.strategy_class      = (int)reason->strategy;
    }

    /* When sp_ev is present, supplement w_semantic and w_coherence inputs.
     * retrieval_top_score supplements ctx_top; plan_coherence supplements
     * strategy coherence; mean_session_confidence supplements semantic factor. */
    mp_ctx_evidence_t ce = ctx ? s_ctx_to_mp(ctx) : s_ctx_to_mp(NULL);
    if (sp_ev) {
        /* Blend session-level context quality into evidence */
        if (sp_ev->retrieval_top_score > ce.top_score)
            ce.top_score = sp_ev->retrieval_top_score;
        /* Supplement strategy confidence with plan coherence from SORPOROOL */
        if (sp_ev->plan_coherence_ratio > 0.0f && ie.strategy_confidence < sp_ev->plan_coherence_ratio)
            ie.strategy_confidence = (ie.strategy_confidence + sp_ev->plan_coherence_ratio) * 0.5f;
        /* Supplement semantic factor via mean session confidence */
        if (sp_ev->mean_session_confidence > 0.0f && ie.confidence < sp_ev->mean_session_confidence)
            ie.confidence = (ie.confidence + sp_ev->mean_session_confidence) * 0.5f;
    }

    mp_conf_t mp_conf;
    mp_evaluate_confidence(mc->mp, &ie, &ce, &mp_conf);
    out->total = mp_conf.total;
    strncpy(out->reason, mp_conf.reason, sizeof(out->reason) - 1);

    /* Apply SORPOROOL cognitive state penalties (capped at 0.3 total deduction) */
    if (sp_ev && (sp_ev->contradiction_count > 0 || sp_ev->policy_violation_count > 0)) {
        float penalty = 0.0f;
        penalty += (float)sp_ev->contradiction_count  * mc->contradiction_penalty;
        penalty += (float)sp_ev->policy_violation_count * mc->violation_penalty;
        if (penalty > 0.3f) penalty = 0.3f;  /* hard cap per directive */
        out->total -= penalty;
        if (out->total < 0.0f) out->total = 0.0f;
        /* Append penalty trace to reason string */
        {
            char pen_buf[64];
            snprintf(pen_buf, sizeof(pen_buf),
                     " cog_penalty=%.2f(c%u/v%u)",
                     penalty,
                     sp_ev->contradiction_count,
                     sp_ev->policy_violation_count);
            strncat(out->reason, pen_buf,
                    sizeof(out->reason) - strlen(out->reason) - 1);
        }
        ARI_LOG_D("madhiporool",
                  "cog penalty=%.3f (contradictions=%u violations=%u) → total=%.3f",
                  penalty, sp_ev->contradiction_count,
                  sp_ev->policy_violation_count, out->total);
    }
#else
    (void)mc; (void)reason; (void)ctx; (void)sp_ev;
#endif
}

/* ── SORPOROOL THARAVU write-back ────────────────────────────────────────── */

void ari_mp_sp_writeback(ari_madhiporool_coord_t *mc,
                          const char              *session_id,
                          const ari_mp_conf_t     *conf,
                          const char              *sp_state_root) {
    (void)mc;
    if (!session_id || session_id[0] == '\0') return;
    if (!conf) return;

#if THARAVU_WB_AVAILABLE
    tde_handle_t rel_tbl = NULL;
    if (sp_state_root && sp_state_root[0]) {
        char path[640];
        snprintf(path, sizeof path, "%s/relationships.odat", sp_state_root);
        rel_tbl = tde_open(path);
    } else {
        rel_tbl = tde_open_odat("sorporool.relationships");
    }
    if (!rel_tbl) {
        ARI_LOG_D("madhiporool", "sp_writeback: sorporool.relationships not found — skip");
        return;
    }

    /* Locate the mp_confidence_gate and mp_validation_score columns */
    int gate_col = -1, score_col = -1;
    int ncols = tde_col_count(rel_tbl);
    {
        int c;
        for (c = 0; c < ncols; c++) {
            const char *cn = tde_col_name(rel_tbl, c);
            if (!cn) continue;
            if (strcmp(cn, "mp_confidence_gate")  == 0) gate_col  = c;
            if (strcmp(cn, "mp_validation_score") == 0) score_col = c;
        }
    }

    if (gate_col < 0 || score_col < 0) {
        ARI_LOG_W("madhiporool",
                  "sp_writeback: mp_confidence_gate/mp_validation_score columns "
                  "not found in sorporool.relationships — schema may need update");
        tde_close(rel_tbl);
        return;
    }

    /* MADHIPOROOL verdict: PASS=1.0, WARN=0.5, REJECT=0.0 (threshold: 0.5) */
    float gate_value = (conf->total >= 0.5f) ? 1.0f : 0.0f;

    /* Find rows matching session_id and update them */
    int ids[64];
    int count = tde_find_ids(rel_tbl, "session_id", session_id, ids, 64);
    if (count > 0) {
        int n = (count > 64) ? 64 : count;
        int i;
        for (i = 0; i < n; i++) {
            tde_update_float32(rel_tbl, ids[i], gate_col,  gate_value);
            tde_update_float32(rel_tbl, ids[i], score_col, conf->total);
        }
        if (sp_state_root && sp_state_root[0]) {
            char path[640];
            snprintf(path, sizeof path, "%s/relationships.odat", sp_state_root);
            tde_save(rel_tbl, path);
        } else {
            tde_save_logical(rel_tbl, "sorporool.relationships");
        }
        ARI_LOG_D("madhiporool",
                  "sp_writeback: session=%s rows=%d gate=%.1f score=%.3f",
                  session_id, n, gate_value, conf->total);
    } else {
        ARI_LOG_D("madhiporool",
                  "sp_writeback: no relationship rows for session=%s", session_id);
    }

    tde_close(rel_tbl);
#else
    (void)session_id; (void)conf;
    ARI_LOG_D("madhiporool", "sp_writeback: THARAVU not linked — skip");
#endif
}

/* ── Context evidence validation ─────────────────────────────────────────── */

ari_mp_verdict_t ari_mp_validate_context(ari_madhiporool_coord_t *mc,
                                          const ari_ctx_result_t  *ctx,
                                          float                    min_score,
                                          int                      min_chunks,
                                          ari_mp_report_t         *report) {
    if (!report) return ARI_MP_PASS;
    memset(report, 0, sizeof(*report));

#if MP_AVAILABLE
    if (!mc || !mc->initialized || !mc->mp) return ARI_MP_PASS;
    mp_ctx_evidence_t ce = s_ctx_to_mp(ctx);
    mp_validation_report_t mr;
    mp_verdict_t v = mp_validate_context_evidence(mc->mp, &ce, min_score, min_chunks, &mr);
    *report = s_mp_report(&mr);
    return (ari_mp_verdict_t)(int)v;
#else
    (void)mc; (void)ctx; (void)min_score; (void)min_chunks;
    return ARI_MP_PASS;
#endif
}

/* ── Plan validation ─────────────────────────────────────────────────────── */

ari_mp_verdict_t ari_mp_validate_plan(ari_madhiporool_coord_t *mc,
                                       const ari_plan_t        *plan,
                                       const ari_ctx_result_t  *ctx,
                                       ari_mp_report_t         *report) {
    if (!report) return ARI_MP_PASS;
    memset(report, 0, sizeof(*report));

#if MP_AVAILABLE
    if (!mc || !mc->initialized || !mc->mp) return ARI_MP_PASS;

    mp_plan_desc_t pd;
    memset(&pd, 0, sizeof(pd));
    if (plan) {
        int i;
        pd.mode             = (int)plan->mode;
        pd.step_count       = plan->step_count;
        pd.total_confidence = plan->total_confidence;
        pd.include_sources  = plan->include_sources;
        for (i = 0; i < plan->step_count; i++) {
            if (plan->steps[i].requires_context) {
                pd.context_required = 1;
                break;
            }
        }
    }
    mp_ctx_evidence_t ce = s_ctx_to_mp(ctx);
    mp_validation_report_t mr;
    mp_verdict_t v = mp_validate_plan(mc->mp, &pd, &ce, &mr);
    *report = s_mp_report(&mr);
    return (ari_mp_verdict_t)(int)v;
#else
    (void)mc; (void)plan; (void)ctx;
    return ARI_MP_PASS;
#endif
}

/* ── Semantic consistency validation ─────────────────────────────────────── */

ari_mp_verdict_t ari_mp_validate_semantic_consistency(
        ari_madhiporool_coord_t       *mc,
        const ari_module_descriptor_t *desc_a,
        const ari_module_descriptor_t *desc_b,
        ari_mp_report_t               *report) {
    if (!report) return ARI_MP_PASS;
    memset(report, 0, sizeof(*report));

#if MP_AVAILABLE
    if (!mc || !mc->initialized || !mc->mp) return ARI_MP_PASS;
    mp_module_compat_t ma = s_desc_to_mp(desc_a);
    mp_module_compat_t mb = s_desc_to_mp(desc_b);
    mp_validation_report_t mr;
    mp_verdict_t v = mp_validate_semantic_consistency(mc->mp, &ma, &mb, &mr);
    *report = s_mp_report(&mr);
    return (ari_mp_verdict_t)(int)v;
#else
    (void)mc; (void)desc_a; (void)desc_b;
    return ARI_MP_PASS;
#endif
}

/* ── Recovery validation ─────────────────────────────────────────────────── */

ari_mp_verdict_t ari_mp_validate_recovery(ari_madhiporool_coord_t *mc,
                                           const ari_mp_budget_t   *budget,
                                           const ari_ctx_result_t  *before,
                                           const ari_ctx_result_t  *after,
                                           float                    relaxed_threshold,
                                           float                    original_threshold,
                                           ari_mp_report_t         *report) {
    if (!report) return ARI_MP_PASS;
    memset(report, 0, sizeof(*report));

#if MP_AVAILABLE
    if (!mc || !mc->initialized || !mc->mp) return ARI_MP_PASS;
    mp_cognition_budget_t mpb = budget
                                 ? s_budget_to_mp(budget)
                                 : s_budget_to_mp(NULL);
    mp_ctx_evidence_t be = s_ctx_to_mp(before);
    mp_ctx_evidence_t ae = s_ctx_to_mp(after);
    mp_validation_report_t mr;
    mp_verdict_t v = mp_validate_recovery(mc->mp, &mpb, &be, &ae,
                                           relaxed_threshold, original_threshold, &mr);
    *report = s_mp_report(&mr);
    return (ari_mp_verdict_t)(int)v;
#else
    (void)mc; (void)budget; (void)before; (void)after;
    (void)relaxed_threshold; (void)original_threshold;
    return ARI_MP_PASS;
#endif
}

/* ── Bounds enforcement ──────────────────────────────────────────────────── */

int ari_mp_enforce_bounds(ari_madhiporool_coord_t *mc,
                           const ari_mp_budget_t  *budget,
                           int                     ctx_ready,
                           ari_mp_report_t        *report) {
    if (report) memset(report, 0, sizeof(*report));

    /* R18: deny if context retrieval unavailable — retry cannot succeed.
     * Enforced in both stub and full-MP modes to close R18 regardless of
     * whether MADHIPOROOL.dll was present at build time. */
    if (!ctx_ready) {
        if (report) {
            report->verdict = ARI_MP_REJECT;
            strncpy(report->reason,
                    "correction denied: Porool unavailable — retry cannot retrieve",
                    sizeof(report->reason) - 1);
            strncpy(report->recommendation,
                    "wait for Porool to be available before retrying",
                    sizeof(report->recommendation) - 1);
        }
        return -1;
    }

#if MP_AVAILABLE
    if (mc && mc->initialized && mc->mp) {
        mp_cognition_budget_t mpb = budget
                                     ? s_budget_to_mp(budget)
                                     : s_budget_to_mp(NULL);
        mp_validation_report_t mr;
        int rc = mp_enforce_bounds(mc->mp, &mpb, ctx_ready, &mr);
        if (report) *report = s_mp_report(&mr);
        return rc;
    }
#endif

    /* Stub path: ctx is ready; enforce budget ceiling directly. */
    if (budget && budget->consumed >= budget->max_retries) {
        if (report) {
            report->verdict = ARI_MP_REJECT;
            snprintf(report->reason, sizeof(report->reason),
                     "correction denied: budget exhausted (%d/%d)",
                     budget->consumed, budget->max_retries);
        }
        return -1;
    }
    if (report) report->verdict = ARI_MP_PASS;
    return 0;
}

/* ── Budget helpers ──────────────────────────────────────────────────────── */

void ari_mp_budget_init(ari_mp_budget_t *b, int max_retries) {
    if (!b) return;
    b->max_retries = (max_retries < 0) ? 0 : max_retries;
    b->consumed    = 0;
}

int ari_mp_budget_consume(ari_mp_budget_t *b) {
    if (!b || b->consumed >= b->max_retries) return -1;
    b->consumed++;
    return 0;
}
