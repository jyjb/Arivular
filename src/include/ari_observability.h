/*
 * ari_observability.h — Runtime lifecycle event tracking and health reporting.
 *
 * Events are stored in a fixed-size power-of-2 ring buffer so that the emit
 * path never allocates.  An optional callback fires synchronously before each
 * event is committed to the ring.
 *
 * Threading: single-threaded (matches the Arivular engine model).
 */
#ifndef ARI_OBSERVABILITY_H
#define ARI_OBSERVABILITY_H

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
#include "ari_validation.h"

/* ── Event types ─────────────────────────────────────────────────────────── */
typedef enum {
    ARI_EVT_MODULE_INIT          = 0,   /* module successfully initialised        */
    ARI_EVT_MODULE_RELOAD        = 1,   /* module reloaded; generation bumped     */
    ARI_EVT_MODULE_SHUTDOWN      = 2,   /* module shutting down                   */
    ARI_EVT_GENERATION_BUMP      = 3,   /* generation counter incremented         */
    ARI_EVT_HANDLE_STALE         = 4,   /* stale handle detected at use site      */
    ARI_EVT_VALIDATION_FAIL      = 5,   /* ari_validate_* returned non-OK         */
    ARI_EVT_VALIDATION_OK        = 6,   /* validation passed                      */
    ARI_EVT_HEALTH_CHECK         = 7,   /* health check summary                   */
    ARI_EVT_PIPELINE_START       = 8,   /* request pipeline entered               */
    ARI_EVT_PIPELINE_STEP        = 9,   /* single pipeline step completed         */
    ARI_EVT_PIPELINE_END         = 10,  /* request pipeline completed             */
    ARI_EVT_DIMENSION_MISMATCH   = 11,  /* vector dim mismatch caught at runtime  */
    /* Tool dispatch governance (R43) */
    ARI_EVT_TOOL_DISPATCH_START  = 12,  /* tool dispatch entered (tool, input_len)*/
    ARI_EVT_TOOL_DISPATCH_RESULT = 13,  /* tool dispatch completed (output_len)   */
    ARI_EVT_TOOL_DISPATCH_REJECT = 14,  /* plan validation rejected tool output   */
    /* CLARIFY strategy (R46) */
    ARI_EVT_STRATEGY_CLARIFY     = 15,  /* CLARIFY selected; clarification emitted*/
} ari_event_type_t;

/* ── Lifecycle event ─────────────────────────────────────────────────────── */
#define ARI_OBS_MSG_LEN   256
#define ARI_OBS_RING_SIZE  64   /* must be a power of 2 */

typedef struct {
    ari_event_type_t type;
    char             module    [16];
    uint64_t         generation;
    uint64_t         timestamp_us;   /* microseconds since ari_obs_create()  */
    char             message   [ARI_OBS_MSG_LEN];
} ari_lifecycle_event_t;

/* ── Event callback ──────────────────────────────────────────────────────── */
typedef void (*ari_obs_callback_t)(const ari_lifecycle_event_t *evt, void *userdata);

/* ── Context (opaque) ────────────────────────────────────────────────────── */
typedef struct ari_obs_ctx ari_obs_ctx_t;

ARI_API ari_obs_ctx_t *ari_obs_create(void);
ARI_API void           ari_obs_destroy(ari_obs_ctx_t *ctx);

/* Set or replace the event callback (NULL = disable). */
ARI_API void ari_obs_set_callback(ari_obs_ctx_t     *ctx,
                                   ari_obs_callback_t cb,
                                   void              *userdata);

/*
 * Emit a lifecycle event.  Fires the callback synchronously (if set), then
 * writes the event to the ring — overwriting the oldest entry when full.
 */
ARI_API void ari_obs_emit(ari_obs_ctx_t    *ctx,
                           ari_event_type_t  type,
                           const char       *module,
                           uint64_t          generation,
                           const char       *message);

/*
 * Copy the most recent min(stored, max_count) events into out[], oldest first.
 * Returns the number of events actually copied.
 */
ARI_API int ari_obs_get_recent(ari_obs_ctx_t        *ctx,
                                ari_lifecycle_event_t *out,
                                int                    max_count);

/*
 * Validate all descriptors via ari_validate_ecosystem(), emit health events,
 * and write a one-line summary into report_buf (if non-NULL).
 *
 * NULL entries in descs[] are silently skipped.
 * Returns ARI_VALID_OK if all modules pass; first failure code otherwise.
 */
ARI_API ari_valid_result_t ari_obs_health_check(
    ari_obs_ctx_t                        *ctx,
    const ari_module_descriptor_t * const *descs,
    int                                    count,
    char                                  *report_buf,
    int                                    report_cap);

/* Human-readable event type name (never returns NULL). */
ARI_API const char *ari_obs_event_name(ari_event_type_t type);

#ifdef __cplusplus
}
#endif

#endif /* ARI_OBSERVABILITY_H */
