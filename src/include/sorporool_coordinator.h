/*
 * sorporool_coordinator.h — Arivular wrapper for the SORPOROOL document
 *                            semantic cognition subsystem.
 *
 * Translates between Arivular pipeline types (ari_*) and SORPOROOL sp_* API.
 * Provides graceful degradation when SORPOROOL.dll is not linked.
 *
 * Wiring points in cognitive_core.c:
 *   init    : ari_sp_create() + ari_sp_init()
 *             THARAVU is pre-configured by caller (ocfg_path pattern);
 *             both path params are NULL — SORPOROOL degrades gracefully
 *             without its subsystem dependencies.
 *   destroy : ari_sp_cleanup() + ari_sp_destroy()
 *
 * Per-request integration (main conversational path):
 *   ari_sp_process_session() runs the three-stage cognitive state pipeline
 *   (sp_stage1 → sp_stage2 → sp_stage3) after Stage 4 context retrieval.
 *   Returns ari_sp_session_result_t; result.ok==0 → degraded mode (request
 *   continues without cognitive state enrichment).
 *
 * Per-request integration (document tool dispatch):
 *   ari_sp_parse_doc() converts document text into an S-expression cognition
 *   tree; called only for document-oriented inputs via tool dispatch.
 */
#ifndef ARIVULAR_SORPOROOL_COORDINATOR_H
#define ARIVULAR_SORPOROOL_COORDINATOR_H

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

#include <stddef.h>
#include <stdint.h>
#include "context_coordinator.h"
#include "vocabulary_coordinator.h"

/* Forward declaration: full definition in arivular.h / arivular_internal.h   */
#ifndef ARIVULAR_ENGINE_FWD_DECL
#define ARIVULAR_ENGINE_FWD_DECL
typedef struct arivular_engine arivular_engine_t;
#endif

/* ── SORPOROOL cognitive state types ──────────────────────────────────────── *
 * When ARIVULAR_WITH_SORPOROOL is defined, sp_cognitive_state_t and           *
 * sp_mp_evidence_t are the actual types from sorporool.h.                     *
 * When not defined, stub types with identical field names are provided so     *
 * cognitive_core.c compiles in both build configurations.                     */
#ifdef ARIVULAR_WITH_SORPOROOL
#  include "sorporool.h"   /* sp_cognitive_state_t, sp_mp_evidence_t, etc.   */
#else
#  ifndef SP_SESSION_ID_MAX
#    define SP_SESSION_ID_MAX 64u
#  endif
#  ifndef SP_COG_SEXP_MAX
#    define SP_COG_SEXP_MAX 1u   /* stub: no S-expression generated            */
#  endif
/* Stub sp_cognitive_state_t — field names match sorporool.h exactly.          */
typedef struct {
    char     session_id[SP_SESSION_ID_MAX];
    uint32_t schema_version;
    int64_t  step_sequence;
    int64_t  last_updated;
    unsigned entity_count;
    unsigned relationship_count;
    unsigned contradiction_count;
    unsigned new_contradiction_count;
    unsigned workflow_count;
    unsigned policy_count;
    float    mean_confidence;
    float    retrieval_confidence;
    unsigned steps_blocked;
    unsigned steps_complete;
    unsigned steps_failed;
    unsigned steps_pending;
    unsigned steps_active;
    unsigned policy_violations;
    char     state_sexp[SP_COG_SEXP_MAX];
    int      stage1_ok;
    int      stage2_ok;
    int      stage3_ok;
    int      status;
    char     reason[192];
} sp_cognitive_state_t;
/* Stub sp_mp_evidence_t — field names match sorporool.h exactly.              */
typedef struct {
    float    intent_confidence;
    float    context_quality;
    float    plan_coherence;
    unsigned contradiction_count;
    unsigned policy_violation_count;
} sp_mp_evidence_t;
#endif /* ARIVULAR_WITH_SORPOROOL */

/* ── MADHIPOROOL adapter ──────────────────────────────────────────────────── *
 * Coordinator-layer wrapper around sp_mp_evidence_t with renamed fields that  *
 * clarify the mapping to MADHIPOROOL's 6-factor confidence model.             */
typedef struct {
    float    mean_session_confidence;   /* ← sp_mp_evidence_t.intent_confidence  */
    float    retrieval_top_score;       /* ← sp_mp_evidence_t.context_quality    */
    float    plan_coherence_ratio;      /* ← sp_mp_evidence_t.plan_coherence     */
    unsigned contradiction_count;
    unsigned policy_violation_count;
} ari_sp_mp_evidence_t;

/* ── Session cognitive pipeline result ───────────────────────────────────── */
typedef struct {
    sp_cognitive_state_t  cognitive_state;   /* Stage 3 output; fields always valid */
    ari_sp_mp_evidence_t  mp_evidence;       /* MADHIPOROOL confidence adapter       */
    char                  session_id[64];    /* resolved session identifier          */
    int                   stage_health[3];   /* 0=ok, non-zero=error code per stage  */
    int                   ok;               /* 1=all stages ok; 0=degraded           */
} ari_sp_session_result_t;

/* ── Coordinator handle (opaque) ─────────────────────────────────────────── */
typedef struct ari_sorporool_coord ari_sp_coord_t;

/* ── Document parse result ───────────────────────────────────────────────── */
typedef struct {
    int      status;             /* 0 = ok; negative = SP_ERR_* code          */
    unsigned segment_count;      /* number of clauses/fields segmented         */
    unsigned node_count;         /* S-expression nodes in the output tree      */
    float    avg_confidence;     /* mean segmentation confidence               */
    char     doc_type_label[32]; /* inferred document type ("contract" etc.)   */
    char     reason[192];        /* error detail, or empty on success          */
} ari_sp_parse_result_t;

/* ── Lifecycle ───────────────────────────────────────────────────────────── */

ARI_API ari_sp_coord_t *ari_sp_create (void);
ARI_API void            ari_sp_destroy(ari_sp_coord_t *sc);

/*
 * Initialise the SORPOROOL context.
 *
 *   tharavu_ini_path : deprecated — pass NULL; THARAVU pre-configured by caller
 *   porool_ini_path  : deprecated — pass NULL; THARAVU pre-configured by caller
 *   state_root       : directory for SORPOROOL cognitive state tables
 *                      (entities, relationships, workflow_state, etc.).
 *                      Pass NULL or "" to use THARAVU's base_path (wrong —
 *                      pollutes knowledge/).  Arivular passes
 *                      engine->config.sorporool_state_root here.
 *
 * Returns 0 on success; -1 if SORPOROOL is unavailable (stub mode) or init fails.
 */
ARI_API int  ari_sp_init   (ari_sp_coord_t *sc,
                             const char     *tharavu_ini_path,
                             const char     *porool_ini_path,
                             const char     *state_root,
                             const char     *porool_phrasing_root);
ARI_API void ari_sp_cleanup(ari_sp_coord_t *sc);

/*
 * Returns 1 if the coordinator was successfully initialised, 0 otherwise.
 * Safe to call on NULL (returns 0).
 */
ARI_API int  ari_sp_is_ready(ari_sp_coord_t *sc);

/* ── Document parsing ────────────────────────────────────────────────────── */

/*
 * Parse a document: ingest text, run the extraction pipeline, and write the
 * serialised S-expression to out[0..out_cap-1].
 *
 *   text    : UTF-8 document text (NUL terminator not required)
 *   len     : byte length of text
 *   out     : caller-provided buffer for the serialised S-expression
 *   out_cap : size of out in bytes (including NUL terminator)
 *   result  : always populated regardless of outcome (must not be NULL)
 *
 * Returns SP_OK (0) on success, or a negative SP_ERR_* code on failure.
 * In stub mode (SORPOROOL not linked) always returns -1.
 */
ARI_API int ari_sp_parse_doc(ari_sp_coord_t        *sc,
                              const char            *text,
                              size_t                 len,
                              char                  *out,
                              size_t                 out_cap,
                              ari_sp_parse_result_t *result);

/* ── Session cognitive state pipeline ────────────────────────────────────── */

/*
 * Run the three-stage SORPOROOL cognitive state pipeline for a conversational
 * request.  Called from cognitive_core.c after Stage 4 (context retrieval)
 * and before Stage 5 (reasoning).
 *
 *   engine     : the Arivular engine handle (config + sorporool coordinator).
 *   input_text : normalized query text (Stage 2 output).
 *   kn_result  : KANNIPPU transformer output for Lane A; may be NULL or ok==0.
 *                When present and ok==1, supplies attended_tokens and
 *                attention_weights for SORPOROOL entity salience and
 *                relationship edge weight enrichment.
 *   ctx_result : Stage 4 POROOL output for supplementary context; may be NULL.
 *   session_id : caller-provided session ID; NULL → generate per engine config.
 *
 * Returns ari_sp_session_result_t by value (always initialised, never NULL).
 * result.ok == 0 → degraded mode; cognitive_core.c continues the request
 * without cognitive state enrichment; request must still complete.
 *
 * In stub mode (ARIVULAR_WITH_SORPOROOL not defined), always returns ok=0.
 */
ARI_API ari_sp_session_result_t ari_sp_process_session(
    arivular_engine_t              *engine,
    const char                     *input_text,
    const ari_kn_encode_result_t   *kn_result,
    const ari_ctx_result_t         *ctx_result,
    const char                     *session_id);

/* ── Introspection ───────────────────────────────────────────────────────── */

/*
 * Write a one-line status string (version, ready state, etc.) into buf.
 * Returns bytes written, clamped to cap-1.
 */
ARI_API int ari_sp_status(ari_sp_coord_t *sc, char *buf, int cap);

#ifdef __cplusplus
}
#endif

#endif /* ARIVULAR_SORPOROOL_COORDINATOR_H */
