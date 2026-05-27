/*
 * transformation_coordinator.h — Text normalization and transformation layer.
 *
 * Tries to load KANIPPU.dll/so at runtime via dynamic linking.  If the
 * library is unavailable, applies built-in fallback transforms (normalize,
 * trim, lowercase).  Callers always see the same interface regardless of
 * which path was taken.
 *
 * All result text is arena-allocated.
 */
#ifndef ARIVULAR_TRANSFORMATION_COORDINATOR_H
#define ARIVULAR_TRANSFORMATION_COORDINATOR_H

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

#ifdef __cplusplus
extern "C" {
#endif

/* ── Transform flags (bitmask) ───────────────────────────────────────────── */
typedef enum {
    ARI_TRANSFORM_NONE      = 0,
    ARI_TRANSFORM_NORMALIZE = (1 << 0),  /* lowercase, trim, dedup whitespace */
    ARI_TRANSFORM_EXPAND    = (1 << 1),  /* abbreviation expansion (KANIPPU)  */
    ARI_TRANSFORM_SEGMENT   = (1 << 2),  /* sentence segmentation (KANIPPU)   */
    ARI_TRANSFORM_STEM      = (1 << 3),  /* stemming / lemmatization (KANIPPU)*/
    ARI_TRANSFORM_DEFAULT   = ARI_TRANSFORM_NORMALIZE
} ari_transform_flags_t;

/* ── Transform result ────────────────────────────────────────────────────── */
typedef struct {
    const char          *text;          /* arena-allocated transformed text  */
    int                  text_len;
    ari_transform_flags_t flags_applied;
    int                  used_kanippu;  /* 1 if KANIPPU.dll handled this     */
} ari_transform_result_t;

/* ── Coordinator handle (opaque) ─────────────────────────────────────────── */
typedef struct ari_transform_coord ari_transform_coord_t;

ARI_API ari_transform_coord_t *ari_transform_create (void);
ARI_API void                   ari_transform_destroy(ari_transform_coord_t *tc);

/*
 * Attempt to load KANIPPU from kanippu_path (may be NULL to use PATH search).
 * Always succeeds — falls back to built-in transforms if DLL not found.
 * Returns 1 if KANIPPU loaded, 0 if using built-in fallback.
 */
ARI_API int ari_transform_init(ari_transform_coord_t *tc, const char *kanippu_path);

/* Apply transforms.  Result text is allocated on arena.  Returns 0 on ok. */
ARI_API int ari_transform_apply(ari_transform_coord_t  *tc,
                                 const char             *input_utf8,
                                 int                     input_len,  /* <=0 → strlen */
                                 ari_transform_flags_t   flags,
                                 const char             *lang_code,
                                 ari_transform_result_t *out,
                                 ari_arena_t            *arena);

ARI_API int ari_transform_has_kanippu(ari_transform_coord_t *tc);

#ifdef __cplusplus
}
#endif

#endif /* ARIVULAR_TRANSFORMATION_COORDINATOR_H */
