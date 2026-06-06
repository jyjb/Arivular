/*
 * context_coordinator.h — Arivular wrapper for Porool retrieval engine.
 *
 * Retrieves and re-ranks context chunks for a query string, assembles a
 * budget-limited context window, and exposes quality scoring for the
 * reasoning engine to act on.
 *
 * All returned strings are arena-allocated (owned by the caller's arena).
 * Porool-allocated memory is freed internally before returning.
 */
#ifndef ARIVULAR_CONTEXT_COORDINATOR_H
#define ARIVULAR_CONTEXT_COORDINATOR_H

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

#include "memory_manager.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ARI_CTX_MAX_CHUNKS   16
#define ARI_CTX_DEFAULT_TOPK  5
#define ARI_CTX_DEFAULT_CHARS 3072
#define ARI_CTX_MIN_SCORE_DEFAULT 0.10f

/* ── One retrieved chunk ─────────────────────────────────────────────────── */
typedef struct {
    uint32_t    id;
    float       score;
    const char *text;             /* arena-allocated */
    const char *source;           /* arena-allocated */
    const char *chunk_id;         /* arena-allocated: stable chunk identifier */
    const char *concept;          /* arena-allocated: primary concept tag */
    const char *section;          /* arena-allocated: document section */
    const char *type;             /* arena-allocated: "definition", "example", … */
    const char *tags;             /* arena-allocated: comma-separated tags */
    const char *importance;       /* arena-allocated: "high" | "medium" | "low" */
    const char *related_concepts; /* arena-allocated: comma-separated */
} ari_ctx_chunk_t;

/* ── Full context result ─────────────────────────────────────────────────── */
typedef struct {
    ari_ctx_chunk_t chunks[ARI_CTX_MAX_CHUNKS];
    int             chunk_count;
    const char     *assembled;      /* arena-allocated assembled context */
    int             assembled_len;
    float           top_score;
    float           mean_score;
    int             total_chars;
    int             valid;          /* 0 if porool unavailable */
} ari_ctx_result_t;

/* ── Query parameters ────────────────────────────────────────────────────── */
typedef struct {
    int         top_k;        /* <=0 → ARI_CTX_DEFAULT_TOPK */
    int         max_chars;    /* <=0 → ARI_CTX_DEFAULT_CHARS */
    float       min_score;    /* chunks below this are discarded */
    const char *target;       /* "ALL", "db", or "db.table" */
} ari_ctx_query_params_t;

/* ── Coordinator handle (opaque) ─────────────────────────────────────────── */
typedef struct ari_ctx_coord ari_ctx_coord_t;

ARI_API ari_ctx_coord_t *ari_ctx_create (void);
ARI_API void             ari_ctx_destroy(ari_ctx_coord_t *cc);

/*
 * Initialize Porool.
 *   config_path   : path to porool.ocfg; NULL → THARAVU pre-configured by caller
 *   segment_name  : named sub-section to load (e.g. "knowledge"); NULL → root section
 *   phrasing_root : directory for phrasing tables (query_prefixes.odat,
 *                   chunk_markers.odat).  NULL or "" → old behaviour (resolves
 *                   under THARAVU's g_base_path, which pollutes knowledge/).
 *                   Pass e.g. "./arivular_log/porool" from ari_config_t.
 * Returns 0 on success.  On failure the coordinator operates in degraded
 * mode: ari_ctx_query() returns an empty result with valid=0.
 */
ARI_API int ari_ctx_init(ari_ctx_coord_t *cc, const char *config_path,
                          const char *segment_name, const char *phrasing_root);

/* Set default query parameters applied when caller passes NULL params. */
ARI_API void ari_ctx_set_defaults(ari_ctx_coord_t *cc, const ari_ctx_query_params_t *params);

/*
 * Retrieve, re-rank, and assemble context.  All result strings go to arena.
 *
 *   query_text    : raw query string (used for text-based retrieval and
 *                   for Porool's re-rank step)
 *   query_vector  : optional pre-computed embedding from Sorkuvai; when
 *                   non-NULL and Porool supports it, passed directly to
 *                   avoid re-embedding the query.  May be NULL.
 *   vector_dim    : dimensionality of query_vector; ignored when NULL.
 *
 * Returns 0 on success.
 */
ARI_API int ari_ctx_query(ari_ctx_coord_t              *cc,
                           const char                   *query_text,
                           const float                  *query_vector,  /* may be NULL */
                           int                           vector_dim,
                           const ari_ctx_query_params_t *params,        /* NULL → defaults */
                           ari_ctx_result_t             *out,
                           ari_arena_t                  *arena);

/* Quality score in [0,1] — driven by top_score and chunk count. */
ARI_API float ari_ctx_quality_score(const ari_ctx_result_t *res);

/* 1 if quality >= threshold, 0 otherwise. */
ARI_API int   ari_ctx_is_reliable  (const ari_ctx_result_t *res, float threshold);

ARI_API int   ari_ctx_is_ready(ari_ctx_coord_t *cc);

/* Return the embedding dimension reported by Porool after init.
 * Returns 0 if Porool is unavailable or not yet initialized. */
ARI_API int   ari_ctx_get_dim (ari_ctx_coord_t *cc);

/* Release Porool global state. */
ARI_API void ari_ctx_cleanup(ari_ctx_coord_t *cc);

#ifdef __cplusplus
}
#endif

#endif /* ARIVULAR_CONTEXT_COORDINATOR_H */
