/*
 * tharavu_coordinator.h — Arivular interface to the THARAVU binary data layer.
 *
 * THARAVU is the lowest-level storage layer in the Arivular architecture.
 * It provides raw binary chunk access that Sorkuvai (vocabulary) and Porool
 * (context retrieval) build upon.  Arivular does not call THARAVU directly
 * for normal queries, but it owns the lifecycle: it initialises THARAVU
 * before the higher-level layers and shuts it down last.
 *
 * Build-time control:
 *   -DARIVULAR_WITH_THARAVU=ON   Link against THARAVU.dll/libtharavu.so
 *                                 (requires THARAVU_DIR to point to the repo)
 *   (default OFF)                 Coordinator runs in stub mode — Sorkuvai and
 *                                 Porool must find THARAVU themselves via PATH.
 */
#ifndef ARIVULAR_THARAVU_COORDINATOR_H
#define ARIVULAR_THARAVU_COORDINATOR_H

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

#ifdef __cplusplus
extern "C" {
#endif

/* ── Coordinator handle (opaque) ─────────────────────────────────────────── */
typedef struct ari_tharavu_coord ari_tharavu_coord_t;

ARI_API ari_tharavu_coord_t *ari_tharavu_create (void);
ARI_API void                 ari_tharavu_destroy(ari_tharavu_coord_t *tc);

/*
 * Initialize THARAVU.
 *   data_path   : root directory of THARAVU databases; NULL → use default
 *                 search path (environment variable or current directory)
 *   ini_path    : path to tharavu.ini; NULL → let THARAVU locate it
 *
 * Returns 0 on success.  On failure the coordinator enters stub mode and
 * reports ari_tharavu_is_ready() == 0.  Sorkuvai and Porool may still find
 * THARAVU independently — stub mode is not fatal.
 */
ARI_API int  ari_tharavu_init   (ari_tharavu_coord_t *tc,
                                  const char          *data_path,
                                  const char          *ini_path);

/* Release THARAVU global state.  Must be called after Sorkuvai/Porool are
 * shut down to avoid use-after-free in the shared data layer. */
ARI_API void ari_tharavu_cleanup(ari_tharavu_coord_t *tc);

/* 1 if THARAVU was successfully initialized, 0 in stub mode. */
ARI_API int  ari_tharavu_is_ready(const ari_tharavu_coord_t *tc);

/* Return the data root path THARAVU was initialized with, or NULL. */
ARI_API const char *ari_tharavu_data_path(const ari_tharavu_coord_t *tc);

/* Return version string from THARAVU library, or "(stub)" in stub mode. */
ARI_API const char *ari_tharavu_version(const ari_tharavu_coord_t *tc);

#ifdef __cplusplus
}
#endif

#endif /* ARIVULAR_THARAVU_COORDINATOR_H */
