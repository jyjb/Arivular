/*
 * context_coordinator.c — Porool retrieval wrapper.
 *
 * Uses the lower-level Porool pipeline (embed → retrieve → rerank → build)
 * so we can capture per-chunk scores for quality assessment.  All heap
 * memory allocated by Porool is freed before returning; results are copied
 * into the caller's arena.
 */
#include "include/context_coordinator.h"
#include "include/logger.h"

#include <stdlib.h>
#include <string.h>

#ifdef ARIVULAR_WITH_POROOL
#  include "porool.h"
#  define PR_AVAILABLE 1
#else
#  define PR_AVAILABLE 0
#endif

/* ── Internal struct ─────────────────────────────────────────────────────── */
struct ari_ctx_coord {
    int                    initialized;
    int                    vector_dim;   /* porool_dim() captured at init time */
    ari_ctx_query_params_t defaults;
    char                   config_path[256];
};

/* ── Lifecycle ───────────────────────────────────────────────────────────── */
ari_ctx_coord_t *ari_ctx_create(void) {
    ari_ctx_coord_t *cc = (ari_ctx_coord_t *)calloc(1, sizeof(*cc));
    if (cc) {
        cc->defaults.top_k     = ARI_CTX_DEFAULT_TOPK;
        cc->defaults.max_chars = ARI_CTX_DEFAULT_CHARS;
        cc->defaults.min_score = ARI_CTX_MIN_SCORE_DEFAULT;
        cc->defaults.target    = "ALL";
    }
    return cc;
}

void ari_ctx_destroy(ari_ctx_coord_t *cc) { free(cc); }

int ari_ctx_init(ari_ctx_coord_t *cc, const char *config_path) {
    if (!cc) return -1;
    if (config_path)
        strncpy(cc->config_path, config_path, sizeof(cc->config_path) - 1);

#if PR_AVAILABLE
    int rc = porool_init(config_path);
    if (rc != 0) {
        ARI_LOG_W("ctx", "porool_init failed (%d) — context retrieval degraded", rc);
        cc->initialized = 0;
        return -1;
    }
    cc->initialized = 1;
    cc->vector_dim  = porool_dim();
    ARI_LOG_I("ctx", "Porool init OK cfg=%s dim=%d",
              config_path ? config_path : "(default)", cc->vector_dim);
    return 0;
#else
    ARI_LOG_W("ctx", "built without POROOL — context retrieval unavailable");
    cc->initialized = 0;
    return -1;
#endif
}

void ari_ctx_set_defaults(ari_ctx_coord_t *cc,
                           const ari_ctx_query_params_t *params) {
    if (cc && params) cc->defaults = *params;
}

/* ── Quality helpers ─────────────────────────────────────────────────────── */
float ari_ctx_quality_score(const ari_ctx_result_t *res) {
    if (!res || !res->valid || res->chunk_count == 0) return 0.0f;
    /* Blend top score and chunk density. */
    float density = (float)res->chunk_count / (float)ARI_CTX_MAX_CHUNKS;
    return res->top_score * 0.7f + density * 0.3f;
}

int ari_ctx_is_reliable(const ari_ctx_result_t *res, float threshold) {
    return ari_ctx_quality_score(res) >= threshold;
}

int ari_ctx_is_ready(ari_ctx_coord_t *cc) {
    return (cc && cc->initialized) ? 1 : 0;
}

int ari_ctx_get_dim(ari_ctx_coord_t *cc) {
    return (cc && cc->initialized) ? cc->vector_dim : 0;
}

/* ── Retrieve, rerank, assemble ──────────────────────────────────────────── */
int ari_ctx_query(ari_ctx_coord_t              *cc,
                  const char                   *query_text,
                  const float                  *query_vector,
                  int                           vector_dim,
                  const ari_ctx_query_params_t *params,
                  ari_ctx_result_t             *out,
                  ari_arena_t                  *arena) {
    if (!out) return -1;
    memset(out, 0, sizeof(*out));

    if (!cc || !cc->initialized || !query_text || !arena) {
        out->valid = 0;
        return 0;   /* degraded — not fatal */
    }

    const ari_ctx_query_params_t *p = params ? params : &cc->defaults;
    int   top_k     = (p->top_k     > 0) ? p->top_k     : ARI_CTX_DEFAULT_TOPK;
    int   max_chars = (p->max_chars > 0) ? p->max_chars : ARI_CTX_DEFAULT_CHARS;
    float min_score = p->min_score;
    const char *target = p->target ? p->target : "ALL";
    /* suppress unused-variable warnings in non-Porool builds */
    (void)max_chars; (void)min_score; (void)target;

    if (top_k > ARI_CTX_MAX_CHUNKS) top_k = ARI_CTX_MAX_CHUNKS;

#if PR_AVAILABLE
    /* 1. Obtain query embedding.
     *    If the vocab coordinator pre-computed one (Sorkuvai path), copy it
     *    onto the arena so we skip a redundant embed call.  Otherwise ask
     *    Porool to embed query_text itself. */
    float *embedding = NULL;
    int    dim       = 0;
    int    own_embedding = 0;   /* 1 → we must call porool_free on it */

    if (query_vector && vector_dim > 0) {
        /* Use pre-computed Sorkuvai embedding — avoid re-embedding. */
        embedding = (float *)ari_arena_alloc(arena,
                                             (size_t)vector_dim * sizeof(float));
        if (!embedding) {
            ARI_LOG_E("ctx", "arena alloc failed for query vector");
            out->valid = 0;
            return 0;
        }
        memcpy(embedding, query_vector, (size_t)vector_dim * sizeof(float));
        dim = vector_dim;
    } else {
        /* Porool embeds the query text internally. */
        if (porool_embed_query(query_text, &embedding, &dim) != 0 || !embedding) {
            ARI_LOG_W("ctx", "porool_embed_query failed");
            out->valid = 0;
            return 0;
        }
        own_embedding = 1;
    }

    /* 2. Retrieve. */
    int           result_count = 0;
    SearchResult *results = porool_retrieve_target(embedding, target,
                                                    top_k, &result_count);
    if (own_embedding) { porool_free((char *)embedding); }
    embedding = NULL;

    if (!results || result_count <= 0) {
        ARI_LOG_D("ctx", "no results for query: %s", query_text);
        if (results) porool_free_results(results, result_count);
        out->valid = 1;   /* valid retrieval, zero results */
        return 0;
    }

    /* 3. Re-rank with query-aware scoring. */
    porool_rerank_query(results, result_count, query_text);

    /* 4. Copy results to arena, applying min_score filter. */
    float score_sum = 0.0f;
    for (int i = 0; i < result_count && out->chunk_count < ARI_CTX_MAX_CHUNKS; i++) {
        if (results[i].score < min_score) continue;
        ari_ctx_chunk_t *c = &out->chunks[out->chunk_count];
        c->id              = results[i].id;
        c->score           = results[i].score;
        c->text            = ari_arena_strdup(arena, results[i].text             ? results[i].text             : "");
        c->source          = ari_arena_strdup(arena, results[i].source           ? results[i].source           : "");
        c->chunk_id        = ari_arena_strdup(arena, results[i].chunk_id         ? results[i].chunk_id         : "");
        c->concept         = ari_arena_strdup(arena, results[i].concept          ? results[i].concept          : "");
        c->section         = ari_arena_strdup(arena, results[i].section          ? results[i].section          : "");
        c->type            = ari_arena_strdup(arena, results[i].type             ? results[i].type             : "");
        c->tags            = ari_arena_strdup(arena, results[i].tags             ? results[i].tags             : "");
        c->importance      = ari_arena_strdup(arena, results[i].importance       ? results[i].importance       : "");
        c->related_concepts= ari_arena_strdup(arena, results[i].related_concepts ? results[i].related_concepts : "");
        score_sum += c->score;
        out->chunk_count++;
    }

    if (out->chunk_count > 0) {
        out->top_score  = out->chunks[0].score;
        out->mean_score = score_sum / (float)out->chunk_count;
    }

    /* 5. Build assembled context string from the filtered out->chunks[] set.
     *
     * R31: porool_build_context() previously received the unfiltered results
     * array (all retrieved chunks regardless of min_score).  The assembled
     * string is now constructed from out->chunks[], which already contains
     * only the chunks that passed the min_score threshold in step 4.  This
     * ensures the assembled context window is always a subset of the scored,
     * filtered set — not a union of scored and unscored raw results. */
    porool_free_results(results, result_count);
    results = NULL;

    {
        char *assembled_buf = (char *)ari_arena_alloc(arena,
                                                       (size_t)(max_chars + 1));
        if (assembled_buf) {
            int pos = 0;
            for (int i = 0; i < out->chunk_count && pos < max_chars - 2; i++) {
                if (!out->chunks[i].text || !out->chunks[i].text[0]) continue;
                int tlen = (int)strlen(out->chunks[i].text);
                int avail = max_chars - pos - 3; /* reserve room for "\n\n\0" */
                if (avail <= 0) break;
                if (tlen > avail) tlen = avail;
                memcpy(assembled_buf + pos, out->chunks[i].text, (size_t)tlen);
                pos += tlen;
                if (pos < max_chars - 2) {
                    assembled_buf[pos++] = '\n';
                    assembled_buf[pos++] = '\n';
                }
            }
            assembled_buf[pos] = '\0';
            out->assembled_len = pos;
            out->assembled     = assembled_buf;
            out->total_chars   = pos;
        }
    }

    out->valid = 1;
    ARI_LOG_D("ctx", "retrieved %d chunks top_score=%.3f mean=%.3f",
              out->chunk_count, out->top_score, out->mean_score);
    return 0;
#else
    out->valid = 0;
    return 0;
#endif
}

/* ── Cleanup ─────────────────────────────────────────────────────────────── */
void ari_ctx_cleanup(ari_ctx_coord_t *cc) {
    if (!cc || !cc->initialized) return;
#if PR_AVAILABLE
    porool_shutdown();
#endif
    cc->initialized = 0;
    ARI_LOG_I("ctx", "Porool shutdown done");
}
