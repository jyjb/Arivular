/*
 * arivuporool_coordinator.h — Arivular wrapper for the ARIVUPOROOL domain
 *                             knowledge graph engine.
 *
 * Translates between Arivular pipeline types (ari_*) and the avp_* API.
 * Provides graceful degradation when ARIVUPOROOL is not configured
 * (arivuporool_sxp_path == NULL in ari_config_t).
 *
 * Wiring points in cognitive_core.c:
 *   init    : ari_avp_create() + ari_avp_init()
 *             Called at arivular_create() after THARAVU is configured.
 *   destroy : ari_avp_cleanup() + ari_avp_destroy()
 *
 * Per-request integration (pipeline):
 *   ari_avp_enrich() runs after KANNIPPU lane-a, before POROOL step4.
 *   Receives vocab_result.token_ids, converts to word strings via the
 *   THARAVU vocab handle, then calls avp_* queries for each matched
 *   concept and serialises as (domain-knowledge ...) S-expression.
 *   Returns 0 when no enrichment was produced (pipeline continues).
 *
 * Health status:
 *   arivuporool=ok       — init succeeded and graph loaded
 *   arivuporool=off      — arivuporool_ocfg_path was NULL (disabled)
 *   arivuporool=degraded — init failed or graph could not be opened
 */
#ifndef ARIVULAR_ARIVUPOROOL_COORDINATOR_H
#define ARIVULAR_ARIVUPOROOL_COORDINATOR_H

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

#include <stdint.h>

/* Forward declaration */
#ifndef ARIVULAR_ENGINE_FWD_DECL
#define ARIVULAR_ENGINE_FWD_DECL
typedef struct arivular_engine arivular_engine_t;
#endif

/* Forward declaration from arivular.h */
typedef struct ari_config_s ari_config_t_fwd;

/* ── Coordinator handle (opaque) ─────────────────────────────────────────── */
typedef struct ari_avp_coord ari_avp_coord_t;

/* ── Lifecycle ───────────────────────────────────────────────────────────── */

ARI_API ari_avp_coord_t *ari_avp_create (void);
ARI_API void             ari_avp_destroy(ari_avp_coord_t *ac);

/*
 * Initialise the ARIVUPOROOL context.
 *   engine : full engine handle (config + subsystem coordinators)
 *   cfg    : engine config — uses cfg->arivuporool_ocfg_path and
 *            cfg->vocab_logical_name for vocab reverse-lookup
 *
 * Returns 0 on success, -1 if disabled or init fails (degraded mode).
 */
ARI_API int  ari_avp_init   (ari_avp_coord_t *ac,
                              arivular_engine_t *engine);
ARI_API void ari_avp_cleanup(ari_avp_coord_t *ac);

/*
 * Returns 1 if the coordinator was successfully initialised, 0 otherwise.
 * Safe to call on NULL (returns 0).
 */
ARI_API int  ari_avp_is_ready(ari_avp_coord_t *ac);

/* ── Per-request enrichment ──────────────────────────────────────────────── */

/*
 * Match query token_ids against concept vocabulary.  For each match,
 * serialise concept type and relationships into (domain-knowledge ...) sexp.
 *
 *   engine      : the Arivular engine handle
 *   token_ids   : from vocab_result.token_ids (SORKUVAI tokenisation output)
 *   token_count : number of valid token IDs
 *   out_sexp    : caller buffer; receives the S-expression string
 *   out_cap     : capacity of out_sexp (capped at 1024 by ARIVUPOROOL)
 *
 * Returns bytes written (>0) or 0 if no concepts matched / disabled.
 * In degraded mode always returns 0.
 */
ARI_API int ari_avp_enrich(arivular_engine_t *engine,
                             const uint32_t    *token_ids,
                             int                token_count,
                             const char        *query_text,
                             char              *out_sexp,
                             int                out_cap);

/* ── Introspection ───────────────────────────────────────────────────────── */

/*
 * Write a one-line status string into buf.
 * Returns bytes written, clamped to cap-1.
 */
ARI_API int ari_avp_status(ari_avp_coord_t *ac, char *buf, int cap);

#ifdef __cplusplus
}
#endif

#endif /* ARIVULAR_ARIVUPOROOL_COORDINATOR_H */
