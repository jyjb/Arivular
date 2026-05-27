/*
 * aarivaalan_coordinator.h — Arivular wrapper for the AARIVAALAN semantic
 *                            enrichment and vocabulary evolution subsystem.
 *
 * Translates between Arivular pipeline types (ari_*) and AARIVAALAN av_* API.
 * Provides graceful degradation when AARIVAALAN.dll is not linked.
 *
 * Wiring points in cognitive_core.c:
 *   init    : ari_aav_create() + ari_aav_init()
 *             Registers desc_aarivaalan descriptor; emits ARI_EVT_MODULE_INIT.
 *             If voc_path is non-NULL, ingests the vocabulary file at startup.
 *   destroy : ari_aav_cleanup() + ari_aav_destroy()
 *
 * Per-request integration (AD-W01):
 *   ari_aav_normalize_text() is called by cognitive_core.c after Step 2 (text
 *   normalization) to apply AARIVAALAN's vocabulary-aware term canonicalization
 *   to the full normalized input.  Each whitespace-delimited token is passed to
 *   av_normalize_term(); canonical replacements are rejoined into the output
 *   buffer.  If AARIVAALAN is unavailable, out_buf is left unchanged (passthrough).
 *   ari_aav_normalize() is still exposed for single-term callers.
 *
 * Health and drift API (R41):
 *   ari_aav_check_integrity(), ari_aav_drift_score(), ari_aav_evolution_count(),
 *   ari_aav_evolution_export() forward to the AARIVAALAN DLL; callable any time
 *   after init.  All return ARI_ERR_AAV_NOT_READY in stub mode or when
 *   vocab_loaded == 0.
 */
#ifndef ARIVULAR_AARIVAALAN_COORDINATOR_H
#define ARIVULAR_AARIVAALAN_COORDINATOR_H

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

/* ── Coordinator handle (opaque) ─────────────────────────────────────────── */
typedef struct ari_aarivaalan_coord ari_aav_coord_t;

/* ── Evolution ring entry (R41) ──────────────────────────────────────────── */
typedef struct {
    uint64_t timestamp_us;   /* microseconds since AARIVAALAN init         */
    char     term      [64]; /* canonical form of the evolving term        */
    char     change_type[24];/* "ADD", "MERGE", "DRIFT", "RETIRE", etc.    */
    float    drift_delta;    /* signed drift contribution of this entry    */
} ari_aav_evolution_entry_t;

/* ── Lifecycle ───────────────────────────────────────────────────────────── */

ARI_API ari_aav_coord_t *ari_aav_create (void);
ARI_API void             ari_aav_destroy(ari_aav_coord_t *ac);

/*
 * Initialise the AARIVAALAN context.
 *
 *   voc_path : optional path to a vocabulary file to ingest at startup.
 *              Format is auto-detected from extension: .csv → CSV,
 *              .json → DICT_JSON, anything else → word-list.
 *              NULL or "" → no vocabulary loaded at startup.
 *
 * Returns 0 on success; -1 if AARIVAALAN is unavailable (stub mode).
 */
ARI_API int  ari_aav_init   (ari_aav_coord_t *ac, const char *voc_path);
ARI_API void ari_aav_cleanup(ari_aav_coord_t *ac);
ARI_API int  ari_aav_is_ready(ari_aav_coord_t *ac);

/* ── Term normalization ───────────────────────────────────────────────────── */

/*
 * Derive the canonical (lowercased + trimmed + whitespace-collapsed) form of
 * a term or short phrase.  Writes the canonical string into out_buf.
 *
 * NOTE: out_buf capacity must be >= 128 bytes.  Inputs longer than 127 chars
 * are silently truncated to the canonical form of the first 127 chars.
 *
 * Returns 0 on success; -1 if AARIVAALAN is unavailable or input is NULL.
 * On -1 return, out_buf is unchanged.
 */
ARI_API int ari_aav_normalize(ari_aav_coord_t *ac,
                               const char      *input,
                               char            *out_buf,
                               int              out_cap);

/*
 * Normalize a full text string by applying av_normalize_term() to each
 * whitespace-delimited token and rejoining with single spaces.
 * Tokens whose canonical form is unknown are passed through unchanged.
 *
 *   input   : UTF-8 text to normalize (may be the same pointer as out_buf)
 *   out_buf : caller-provided output buffer (must be >= strlen(input)+1 bytes)
 *   out_cap : size of out_buf in bytes
 *
 * Returns 0 on success (even if no tokens were changed).
 * Returns -1 if AARIVAALAN is unavailable or input/out_buf is NULL;
 * in that case out_buf is not written.
 */
ARI_API int ari_aav_normalize_text(ari_aav_coord_t *ac,
                                    const char      *input,
                                    char            *out_buf,
                                    int              out_cap);

/* ── Introspection ───────────────────────────────────────────────────────── */

/* Number of terms in the vocabulary; -1 if not ready. */
ARI_API int ari_aav_term_count(ari_aav_coord_t *ac);

/* Slot utilization as integer percent [0, 100]; -1 if not ready. */
ARI_API int ari_aav_slot_pct(ari_aav_coord_t *ac);

/*
 * Write a one-line status string (version, term count, drift config, etc.)
 * into buf.  Returns bytes written, clamped to cap-1.
 */
ARI_API int ari_aav_status(ari_aav_coord_t *ac, char *buf, int cap);

/* ── Health and drift API (R41) ───────────────────────────────────────────── */

/*
 * Run the AARIVAALAN internal integrity check on the vocabulary catalog.
 *
 * Returns ARI_OK on success.
 * Returns ARI_ERR_VOCAB_INTEGRITY_FAIL if the check detects corruption.
 * Returns ARI_ERR_AAV_NOT_READY if AARIVAALAN is not initialized or
 *   vocab_loaded == 0 (no vocabulary was loaded at init time).
 */
ARI_API int ari_aav_check_integrity(ari_aav_coord_t *ac);

/*
 * Retrieve the current semantic drift score from the AARIVAALAN evolution ring.
 * Writes the score into *out_score.
 *
 * Returns ARI_OK on success.
 * Returns ARI_ERR_AAV_NOT_READY if AARIVAALAN is not ready or vocab not loaded.
 */
ARI_API int ari_aav_drift_score(ari_aav_coord_t *ac, float *out_score);

/*
 * Retrieve the number of evolution entries currently recorded in the 512-entry
 * ring.  Writes the count into *out_count.
 *
 * Returns ARI_OK on success.
 * Returns ARI_ERR_AAV_NOT_READY if AARIVAALAN is not ready or vocab not loaded.
 */
ARI_API int ari_aav_evolution_count(ari_aav_coord_t *ac, uint32_t *out_count);

/*
 * Export up to cap entries from the AARIVAALAN evolution ring into buf.
 * Writes the number of entries exported into *out_written.
 *
 * Returns ARI_OK on success (even if out_written == 0).
 * Returns ARI_ERR_AAV_NOT_READY if AARIVAALAN is not ready or vocab not loaded.
 */
ARI_API int ari_aav_evolution_export(ari_aav_coord_t        *ac,
                                      ari_aav_evolution_entry_t *buf,
                                      uint32_t                cap,
                                      uint32_t               *out_written);

#ifdef __cplusplus
}
#endif

#endif /* ARIVULAR_AARIVAALAN_COORDINATOR_H */
