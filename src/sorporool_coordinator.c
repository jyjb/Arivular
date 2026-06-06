/*
 * sorporool_coordinator.c — Arivular wrapper for the SORPOROOL document
 *                           semantic cognition subsystem.
 *
 * When built without ARIVULAR_WITH_SORPOROOL, all functions degrade gracefully:
 *   ari_sp_init()            returns -1 (logs a WARN)
 *   ari_sp_is_ready()        returns 0
 *   ari_sp_parse_doc()       returns -1; result->status = -1
 *   ari_sp_process_session() returns result with ok=0
 *   ari_sp_status()          writes "SORPOROOL stub mode (not linked)"
 */
#include "arivular_internal.h"
#include "include/logger.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#ifdef ARIVULAR_WITH_SORPOROOL
#  include "sorporool.h"
#  define SP_AVAILABLE 1
#else
#  define SP_AVAILABLE 0
#endif

#ifdef ARIVULAR_WITH_THARAVU
#  include "tharavu_dll.h"
#endif

/* ── Internal struct ─────────────────────────────────────────────────────── */

struct ari_sorporool_coord {
    int initialized;
#if SP_AVAILABLE
    sp_ctx_t *sp;
#endif
};

/* ── Lifecycle ───────────────────────────────────────────────────────────── */

ari_sp_coord_t *ari_sp_create(void) {
    return (ari_sp_coord_t *)calloc(1, sizeof(ari_sp_coord_t));
}

void ari_sp_destroy(ari_sp_coord_t *sc) {
    free(sc);
}

int ari_sp_init(ari_sp_coord_t *sc,
                const char     *tharavu_ini_path,
                const char     *porool_ini_path,
                const char     *state_root,
                const char     *porool_phrasing_root) {
    if (!sc) return -1;
    (void)tharavu_ini_path;  /* deprecated 2026-05-30 — detect via tde_get_base_path() */
    (void)porool_ini_path;   /* deprecated 2026-05-30 — porool_ini_path removed from sp_config_t */

#if SP_AVAILABLE
    sp_config_t cfg;
    sp_config_defaults(&cfg);

    /* Detect THARAVU availability via tde_get_base_path() — no path param needed.
     * ARIVULAR pre-configures THARAVU before ari_sp_init is called. */
#ifdef ARIVULAR_WITH_THARAVU
    {
        const char *bp = tde_get_base_path();
        if (bp && bp[0] != '\0') {
            cfg.use_tharavu = 1;
            cfg.cog_enabled = 1;
        }
    }
#endif

    /* Route SORPOROOL state to the log directory — never under knowledge/ */
    if (state_root && state_root[0] != '\0')
        cfg.state_root = state_root;
    else
        cfg.state_root = "./arivular_log/sorporool";

    /* Route SORPOROOL's internal POROOL phrasing tables — same dir as main POROOL */
    if (porool_phrasing_root && porool_phrasing_root[0] != '\0')
        cfg.porool_phrasing_root = porool_phrasing_root;

    cfg.log_level = SP_LOG_WARN;

    sc->sp = sp_create();
    if (!sc->sp) {
        ARI_LOG_W("sorporool", "sp_create() returned NULL");
        return -1;
    }

    int rc = sp_init(sc->sp, &cfg);
    if (rc != SP_OK) {
        ARI_LOG_W("sorporool", "sp_init() failed (%d)", rc);
        sp_destroy(sc->sp);
        sc->sp = NULL;
        return -1;
    }

    sc->initialized = 1;
    ARI_LOG_I("sorporool", "SORPOROOL %s ready (tharavu=%s)",
              sp_version(),
              cfg.use_tharavu ? "configured" : "off");
    return 0;

#else
    ARI_LOG_W("sorporool",
              "built without SORPOROOL — document parsing in stub mode");
    return -1;
#endif
}

void ari_sp_cleanup(ari_sp_coord_t *sc) {
    if (!sc || !sc->initialized) return;
#if SP_AVAILABLE
    if (sc->sp) {
        sp_destroy(sc->sp);
        sc->sp = NULL;
    }
#endif
    sc->initialized = 0;
    ARI_LOG_I("sorporool", "cleanup done");
}

int ari_sp_is_ready(ari_sp_coord_t *sc) {
    return (sc && sc->initialized) ? 1 : 0;
}

/* ── Document parsing ────────────────────────────────────────────────────── */

int ari_sp_parse_doc(ari_sp_coord_t        *sc,
                      const char            *text,
                      size_t                 len,
                      char                  *out,
                      size_t                 out_cap,
                      ari_sp_parse_result_t *result) {
    if (!result) return -1;
    memset(result, 0, sizeof(*result));
    result->status = -1;

#if SP_AVAILABLE
    if (!sc || !sc->initialized || !sc->sp) return -1;

    /* Reset state from any previous document before ingesting a new one. */
    sp_reset(sc->sp);

    int rc = sp_ingest(sc->sp, text, len);
    if (rc != SP_OK) {
        result->status = rc;
        return rc;
    }

    sp_extract_report_t report;
    rc = sp_extract(sc->sp, out, out_cap, &report);

    result->status         = report.status;
    result->segment_count  = report.segment_count;
    result->node_count     = report.node_count;
    result->avg_confidence = report.avg_confidence;
    strncpy(result->doc_type_label, report.doc_type_label,
            sizeof(result->doc_type_label) - 1);
    strncpy(result->reason, report.reason,
            sizeof(result->reason) - 1);

    if (rc != SP_OK) return rc;

    ARI_LOG_I("sorporool", "parsed doc: type=%s segs=%u nodes=%u conf=%.2f",
              result->doc_type_label, result->segment_count,
              result->node_count, result->avg_confidence);
    return 0;

#else
    (void)sc; (void)text; (void)len; (void)out; (void)out_cap;
    return -1;
#endif
}

/* ── Session cognitive state pipeline ────────────────────────────────────── */

ari_sp_session_result_t ari_sp_process_session(
        arivular_engine_t              *engine,
        const char                     *input_text,
        const ari_kn_encode_result_t   *kn_result,
        const ari_ctx_result_t         *ctx_result,
        const char                     *session_id) {

    ari_sp_session_result_t res;
    memset(&res, 0, sizeof(res));
    /* ok == 0 by default — degraded unless all stages succeed */

#if SP_AVAILABLE
    if (!engine || !engine->sorporool ||
        !engine->sorporool->initialized || !engine->sorporool->sp) {
        ARI_LOG_W("sorporool", "process_session: coordinator not initialized");
        return res;
    }
    if (!input_text || input_text[0] == '\0') {
        ARI_LOG_W("sorporool", "process_session: empty input text");
        return res;
    }

    /* ── Step 1: Resolve session_id per configured strategy ─────────────── */
    char resolved_id[64];
    memset(resolved_id, 0, sizeof(resolved_id));

    if (session_id && session_id[0] != '\0') {
        strncpy(resolved_id, session_id, sizeof(resolved_id) - 1);
    } else if (engine->config.session_id_strategy == ARI_SESSION_CALLER &&
               engine->config.session_id[0] != '\0') {
        strncpy(resolved_id, engine->config.session_id, sizeof(resolved_id) - 1);
    } else if (engine->config.session_id_strategy == ARI_SESSION_HASH) {
        /* FNV-1a hash of first 128 chars for a stable, input-derived ID */
        uint32_t h = 2166136261u;
        const unsigned char *p = (const unsigned char *)input_text;
        int n = 0;
        while (*p && n < 128) { h ^= *p++; h *= 16777619u; n++; }
        snprintf(resolved_id, sizeof(resolved_id), "hash-%08x", h);
    }
    /* SESSION_UUID (0, default): leave resolved_id empty — SORPOROOL generates */

    /* ── Step 2: Supplement logging — ctx_result is passed for Stage 1 ─────
     * SORPOROOL Stage 1 makes its own POROOL call for operational structures.
     * The ctx_result from Stage 4 is available for merging; both calls serve
     * different retrieval targets.  Log availability for observability.        */
    if (ctx_result && ctx_result->valid && ctx_result->chunk_count > 0)
        ARI_LOG_D("sorporool",
                  "process_session: Stage-4 ctx supplement available "
                  "(%d chunks top=%.3f)",
                  ctx_result->chunk_count, ctx_result->top_score);

    /* ── Step 2b: Supply KANNIPPU lane to SORPOROOL ──────────────────────── */
    if (kn_result && kn_result->ok) {
        sp_set_kn_context(engine->sorporool->sp,
                          kn_result->attended_tokens,
                          kn_result->attention_weights,
                          kn_result->token_count,
                          kn_result->dim);
        ARI_LOG_D("sorporool",
                  "process_session: KANNIPPU lane active (%d tokens dim=%d)",
                  kn_result->token_count, kn_result->dim);
    }

    /* ── Step 3: Run three-stage cognitive pipeline ──────────────────────── */
    sp_cognitive_state_t cog_state;
    memset(&cog_state, 0, sizeof(cog_state));

    int rc = sp_process_cognitive(engine->sorporool->sp,
                                   resolved_id[0] ? resolved_id : NULL,
                                   input_text,
                                   strlen(input_text),
                                   &cog_state);

    /* Copy cognitive state regardless of success (partial state is useful) */
    res.cognitive_state = cog_state;
    strncpy(res.session_id, cog_state.session_id, sizeof(res.session_id) - 1);

    /* Record per-stage health from the cognitive state flags */
    res.stage_health[0] = cog_state.stage1_ok ? 0 : (rc != SP_OK ? rc : -1);
    res.stage_health[1] = cog_state.stage2_ok ? 0 : (rc != SP_OK ? rc : -1);
    res.stage_health[2] = cog_state.stage3_ok ? 0 : (rc != SP_OK ? rc : -1);

    /* Build MADHIPOROOL adapter from cognitive state (even on partial result) */
    {
        sp_mp_evidence_t raw_ev;
        memset(&raw_ev, 0, sizeof(raw_ev));
        sp_mp_evidence_from_cognitive(&cog_state, &raw_ev);
        res.mp_evidence.mean_session_confidence = raw_ev.intent_confidence;
        res.mp_evidence.retrieval_top_score      = raw_ev.context_quality;
        res.mp_evidence.plan_coherence_ratio     = raw_ev.plan_coherence;
        res.mp_evidence.contradiction_count      = raw_ev.contradiction_count;
        res.mp_evidence.policy_violation_count   = raw_ev.policy_violation_count;
    }

    if (rc != SP_OK) {
        ARI_LOG_W("sorporool",
                  "process_session: sp_process_cognitive rc=%d stage=%d/%d/%d: %s",
                  rc,
                  cog_state.stage1_ok, cog_state.stage2_ok, cog_state.stage3_ok,
                  cog_state.reason[0] ? cog_state.reason : "no detail");
        res.ok = 0;
        return res;
    }

    res.ok = 1;
    ARI_LOG_D("sorporool",
              "process_session ok: session=%s seq=%lld "
              "entities=%u contradictions=%u blocked=%u violations=%u",
              res.session_id,
              (long long)cog_state.step_sequence,
              cog_state.entity_count,
              cog_state.contradiction_count,
              cog_state.steps_blocked,
              cog_state.policy_violations);

#else   /* SP_AVAILABLE == 0 */
    (void)engine; (void)input_text; (void)kn_result; (void)ctx_result; (void)session_id;
    ARI_LOG_D("sorporool", "process_session: stub mode — ok=0");
#endif

    return res;
}

/* ── Introspection ───────────────────────────────────────────────────────── */

int ari_sp_status(ari_sp_coord_t *sc, char *buf, int cap) {
    if (!buf || cap < 1) return 0;
#if SP_AVAILABLE
    if (!sc || !sc->initialized || !sc->sp) {
        int n = snprintf(buf, (size_t)cap, "SORPOROOL not initialized");
        return (n < 0) ? 0 : (n >= cap ? cap - 1 : n);
    }
    {
        int n = snprintf(buf, (size_t)cap, "SORPOROOL %s ready", sp_version());
        return (n < 0) ? 0 : (n >= cap ? cap - 1 : n);
    }
#else
    (void)sc;
    {
        int n = snprintf(buf, (size_t)cap, "SORPOROOL stub mode (not linked)");
        return (n < 0) ? 0 : (n >= cap ? cap - 1 : n);
    }
#endif
}
