/*
 * vocabulary_coordinator.h — Arivular wrapper for Sorkuvai vocabulary engine.
 *
 * Provides tokenization and mean-pooled query-vector construction.
 * All result memory is arena-allocated; calling code owns the arena lifetime.
 *
 * Threading: init/cleanup must be called from one thread.  Process calls are
 * safe to issue concurrently after init (Sorkuvai's ve_process_text is
 * thread-safe per its docs).
 */
#ifndef ARIVULAR_VOCABULARY_COORDINATOR_H
#define ARIVULAR_VOCABULARY_COORDINATOR_H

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

#include "language_detector.h"
#include "memory_manager.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ARI_VOCAB_MAX_TOKENS 1024

/* ── Vocabulary processing result ────────────────────────────────────────── */
typedef struct {
    uint32_t *token_ids;          /* arena-allocated uint32_t[token_count] */
    int       token_count;
    float    *query_vector;       /* arena-allocated float[vector_dim]; KANNIPPU
                                   * attended_sequence when available, else mean-pool */
    float    *retrieval_vector;   /* arena-allocated float[vector_dim]; plain
                                   * SORKUVAI mean-pool for POROOL retrieval —
                                   * matches the embedding space of ingested chunks */
    int       vector_dim;
    int       oov_count;          /* tokens generated (not found) in vocab */
    int       valid;              /* 0 if sorkuvai unavailable */
} ari_vocab_result_t;

/* ── Coordinator handle (opaque) ─────────────────────────────────────────── */
typedef struct ari_vocab_coord ari_vocab_coord_t;

ARI_API ari_vocab_coord_t *ari_vocab_create (void);
ARI_API void               ari_vocab_destroy(ari_vocab_coord_t *vc);

/*
 * Initialize Sorkuvai.
 *   vocab_logical_name : e.g. "general.english", "general.tamil"  (see sorkuvai_dll.h)
 *   ini_path           : path to tharavu.ini, or NULL if already configured
 * Returns 0 on success.  On failure the coordinator operates in degraded
 * mode: ari_vocab_process() returns an empty result with valid=0.
 */
ARI_API int ari_vocab_init(ari_vocab_coord_t *vc,
                            const char        *vocab_logical_name,
                            const char        *ini_path);

/*
 * Switch the active SORKUVAI vocabulary table to a different logical name
 * (e.g. "general.tamil") for language-routed embedding. No-op when the
 * requested table is already loaded. On change, re-initialises SORKUVAI
 * (ve_init flush-reload); SORKUVAI persists word additions immediately, so the
 * outgoing table loses no state. A table whose embedding dimension differs from
 * the active one is refused (would corrupt POROOL/KANNIPPU) and the previous
 * table is restored. Returns 0 on success (including no-op), -1 on failure.
 */
ARI_API int ari_vocab_select(ari_vocab_coord_t *vc,
                             const char        *vocab_logical_name);

/* Tokenize text, map tokens to IDs, build mean-pooled query vector.
 * All result arrays are allocated from arena (freed with the arena).
 * Returns 0 on success. */
ARI_API int ari_vocab_process(ari_vocab_coord_t  *vc,
                               const char         *utf8_text,
                               ari_vocab_result_t *out,
                               ari_arena_t        *arena);

ARI_API int   ari_vocab_get_dim      (ari_vocab_coord_t *vc);
ARI_API int   ari_vocab_get_size     (ari_vocab_coord_t *vc);
ARI_API int   ari_vocab_is_ready     (ari_vocab_coord_t *vc);

/* 1 if KANNIPPU was successfully initialised alongside Sorkuvai, 0 otherwise. */
ARI_API int   ari_vocab_has_kanippu  (ari_vocab_coord_t *vc);

/* Embedding dimension as reported by KANNIPPU (equals Sorkuvai dim when both
 * are active; 0 if KANNIPPU unavailable). */
ARI_API int   ari_vocab_kanippu_dim  (ari_vocab_coord_t *vc);

/* Cosine similarity between two dim-dimensional vectors. */
ARI_API float ari_vocab_cosine_sim(const float *a, const float *b, int dim);

/* ── KANNIPPU transformer encode result ─────────────────────────────────────
 * Mirrors kn_attended_result_t from kannippu/core.h.
 * Defined here so cognitive_core.c and sorporool_coordinator.c can use the
 * type without pulling in KANNIPPU headers directly.                        */
typedef struct {
    float *attended_tokens;    /* [token_count × dim], arena-allocated         */
    float *attended_sequence;  /* [dim], L2-normalised, arena-allocated        */
    float *attention_weights;  /* [token_count × token_count], arena-allocated */
    int    token_count;
    int    dim;
    int    ok;                 /* 1 = attention ran; 0 = mean-pool fallback    */
} ari_kn_encode_result_t;

/*
 * Encode vocab_result.token_ids through KANNIPPU multi-head self-attention.
 * Wraps kn_encode() when KANNIPPU is available (KN_AVAILABLE).
 * On success, out->ok == 1 and out->attended_sequence holds the L2-normalised
 * attention-weighted sequence vector suitable as a POROOL query vector.
 * On KANNIPPU unavailability, out->ok == 0 and the caller falls back to the
 * mean-pooled vocab_result.query_vector.
 * arena is used for all output allocations.
 * Returns 0 on success (including graceful ok=0 degraded path).
 */
ARI_API int ari_vocab_kn_encode(ari_vocab_coord_t        *vc,
                                 const uint32_t           *token_ids,
                                 int                       token_count,
                                 ari_arena_t              *arena,
                                 ari_kn_encode_result_t   *out);

/* Release Sorkuvai global state (call once at engine shutdown). */
ARI_API void ari_vocab_cleanup(ari_vocab_coord_t *vc);

#ifdef __cplusplus
}
#endif

#endif /* ARIVULAR_VOCABULARY_COORDINATOR_H */
