/*
 * sorpayir_coordinator.h — Arivular wrapper for SORPAYIR vocabulary manager.
 *
 * SORPAYIR ingests vocabulary data (CSV files or individual words), assigns
 * stable deterministic token IDs, and compiles binary .voc files that
 * SORKUVAI consumes at runtime.
 *
 * This coordinator initialises SORPAYIR once per engine lifetime.  It is a
 * setup-time layer only — it has no per-request processing interface.
 * Typical sequence inside arivular_create():
 *   1. ari_sorpayir_init() — load existing .voc or ingest CSV and compile
 *   2. ari_vocab_init()    — Sorkuvai picks up the compiled .voc by name
 *
 * Threading: init/cleanup must be called from one thread.
 */
#ifndef ARIVULAR_SORPAYIR_COORDINATOR_H
#define ARIVULAR_SORPAYIR_COORDINATOR_H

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

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ── Coordinator handle (opaque) ─────────────────────────────────────────── */
typedef struct ari_sorpayir_coord ari_sorpayir_coord_t;

ARI_API ari_sorpayir_coord_t *ari_sorpayir_create (void);
ARI_API void                  ari_sorpayir_destroy(ari_sorpayir_coord_t *sc);

/*
 * Initialise SORPAYIR.
 *
 *   voc_path  : path to an existing .voc to load, or the output path when
 *               csv_path is given.  NULL → SORPAYIR not used.
 *   csv_path  : path to a CSV vocabulary file to ingest.  When non-NULL the
 *               vocabulary is ingested and compiled to voc_path.  Existing
 *               token IDs are preserved if voc_path already exists.
 *
 * On failure the coordinator operates in degraded mode: all query functions
 * return safe zero/NULL values so the rest of the engine is unaffected.
 * Returns 0 on success, -1 on failure.
 */
ARI_API int ari_sorpayir_init(ari_sorpayir_coord_t *sc,
                               const char           *voc_path,
                               const char           *csv_path);

/* 1 if SORPAYIR initialised successfully, 0 otherwise. */
ARI_API int ari_sorpayir_is_ready(ari_sorpayir_coord_t *sc);

/* Number of vocabulary entries in the loaded/compiled vocabulary, or 0. */
ARI_API uint32_t ari_sorpayir_vocab_count(ari_sorpayir_coord_t *sc);

/* Vector dimension used when compiling the .ovoc (0 = unknown or not ready).
 * Compare against ari_vocab_get_dim() to detect dim mismatch (R25). */
ARI_API int ari_sorpayir_get_dim(ari_sorpayir_coord_t *sc);

/* Path to the .voc that was compiled or loaded (empty string if not ready). */
ARI_API const char *ari_sorpayir_get_voc_path(ari_sorpayir_coord_t *sc);

/* SORPAYIR library version string, or "(unavailable)". */
ARI_API const char *ari_sorpayir_version(void);

/* Release SORPAYIR context (call once at engine shutdown). */
ARI_API void ari_sorpayir_cleanup(ari_sorpayir_coord_t *sc);

#ifdef __cplusplus
}
#endif

#endif /* ARIVULAR_SORPAYIR_COORDINATOR_H */
