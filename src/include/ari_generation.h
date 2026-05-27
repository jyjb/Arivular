/*
 * ari_generation.h — Generation-aware lifecycle tracking.
 *
 * Associates each loaded resource (vocabulary, retrieval index, embedding
 * model) with a monotonic counter.  When a resource reloads, its counter
 * increments.  Any handle acquired at a prior generation is instantly
 * detectable as stale — no silent use of freed or replaced state.
 *
 * Design constraints:
 *   - Registry allocates once at creation; no heap in the validity hot path.
 *   - Generation 0 (ARI_GENERATION_INVALID) is never assigned to live handles.
 *   - Single-threaded: caller serialises all registry mutations.
 */
#ifndef ARI_GENERATION_H
#define ARI_GENERATION_H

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

#include <stdint.h>

#define ARI_GENERATION_INVALID  UINT64_C(0)
#define ARI_GENERATION_INITIAL  UINT64_C(1)

/* Maximum modules tracked simultaneously (one slot per module name). */
#define ARI_MAX_TRACKED_MODULES 8

/* ── Generation registry (opaque) ────────────────────────────────────────── */
typedef struct ari_gen_registry ari_gen_registry_t;

ARI_API ari_gen_registry_t *ari_gen_registry_create(void);
ARI_API void                ari_gen_registry_destroy(ari_gen_registry_t *reg);

/*
 * Register or update a module's generation counter.
 * If initial_gen is 0, uses ARI_GENERATION_INITIAL.
 * Returns 0 on success, -1 if the registry is full or module_name is NULL.
 */
ARI_API int ari_gen_register(ari_gen_registry_t *reg,
                              const char         *module_name,
                              uint64_t            initial_gen);

/* Current generation for a named module; ARI_GENERATION_INVALID if unknown. */
ARI_API uint64_t ari_gen_current(ari_gen_registry_t *reg, const char *module_name);

/*
 * Increment a module's generation counter (call after every reload).
 * Returns the new generation, or ARI_GENERATION_INVALID if the module is
 * not registered.
 */
ARI_API uint64_t ari_gen_bump(ari_gen_registry_t *reg, const char *module_name);

/* ── Tracked handle ──────────────────────────────────────────────────────── */
/*
 * Wraps any raw pointer with the generation stamp at the moment of acquisition.
 * A mismatch between handle->generation and the module's current generation
 * means the handle is stale and must not be used.
 */
typedef struct {
    void     *ptr;          /* raw pointer or opaque handle                */
    uint64_t  generation;   /* registry generation at acquisition time      */
    char      module[16];   /* owning module name (NUL-terminated)          */
} ari_tracked_handle_t;

/*
 * Wrap a raw pointer as a tracked handle stamped with the module's current
 * generation.  If the module is not registered, generation is
 * ARI_GENERATION_INVALID and the handle is immediately stale.
 */
ARI_API ari_tracked_handle_t ari_gen_acquire(ari_gen_registry_t *reg,
                                              const char         *module_name,
                                              void               *ptr);

/*
 * Returns 1 if handle->generation matches the module's current generation.
 * Returns 0 if stale, module unknown, ptr is NULL, or generation is INVALID.
 */
ARI_API int ari_gen_handle_valid(ari_gen_registry_t         *reg,
                                  const ari_tracked_handle_t *handle);

#ifdef __cplusplus
}
#endif

#endif /* ARI_GENERATION_H */
