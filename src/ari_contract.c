/*
 * ari_contract.c — Combined implementation of generation tracking,
 *                  cross-module validation, and runtime observability.
 *
 * Implements: ari_generation.h, ari_validation.h, ari_observability.h
 *
 * Design:
 *   - No heap allocation after context creation; all state lives in
 *     fixed-size structs.
 *   - Generation validity check is O(1) — linear scan over at most
 *     ARI_MAX_TRACKED_MODULES (8) slots.
 *   - Event ring uses power-of-2 index masking for branchless wrap.
 *   - Timestamps are relative to ari_obs_create() using clock().
 */
#include "include/ari_generation.h"
#include "include/ari_validation.h"
#include "include/ari_observability.h"
#include "include/scheduler.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* ══════════════════════════════════════════════════════════════════════════ */
/* GENERATION REGISTRY                                                        */
/* ══════════════════════════════════════════════════════════════════════════ */

typedef struct {
    char     name[16];
    uint64_t generation;
    int      active;
} ari_gen_slot_t;

struct ari_gen_registry {
    ari_gen_slot_t slots[ARI_MAX_TRACKED_MODULES];
};

ari_gen_registry_t *ari_gen_registry_create(void) {
    return (ari_gen_registry_t *)calloc(1, sizeof(ari_gen_registry_t));
}

void ari_gen_registry_destroy(ari_gen_registry_t *reg) {
    free(reg);
}

static ari_gen_slot_t *find_slot(ari_gen_registry_t *reg, const char *name) {
    int i;
    if (!reg || !name) return NULL;
    for (i = 0; i < ARI_MAX_TRACKED_MODULES; i++) {
        if (reg->slots[i].active &&
            strncmp(reg->slots[i].name, name, sizeof(reg->slots[i].name)) == 0)
            return &reg->slots[i];
    }
    return NULL;
}

int ari_gen_register(ari_gen_registry_t *reg,
                      const char         *module_name,
                      uint64_t            initial_gen) {
    ari_gen_slot_t *s;
    int i;
    if (!reg || !module_name) return -1;

    /* Update in place if already registered. */
    s = find_slot(reg, module_name);
    if (s) {
        s->generation = initial_gen ? initial_gen : ARI_GENERATION_INITIAL;
        return 0;
    }

    for (i = 0; i < ARI_MAX_TRACKED_MODULES; i++) {
        if (!reg->slots[i].active) {
            strncpy(reg->slots[i].name, module_name,
                    sizeof(reg->slots[i].name) - 1);
            reg->slots[i].generation = initial_gen
                                       ? initial_gen
                                       : ARI_GENERATION_INITIAL;
            reg->slots[i].active = 1;
            return 0;
        }
    }
    return -1;  /* registry full */
}

uint64_t ari_gen_current(ari_gen_registry_t *reg, const char *module_name) {
    ari_gen_slot_t *s = find_slot(reg, module_name);
    return s ? s->generation : ARI_GENERATION_INVALID;
}

uint64_t ari_gen_bump(ari_gen_registry_t *reg, const char *module_name) {
    ari_gen_slot_t *s = find_slot(reg, module_name);
    if (!s) return ARI_GENERATION_INVALID;
    s->generation++;
    /* Skip past the invalid sentinel on wraparound. */
    if (s->generation == ARI_GENERATION_INVALID)
        s->generation = ARI_GENERATION_INITIAL;
    return s->generation;
}

ari_tracked_handle_t ari_gen_acquire(ari_gen_registry_t *reg,
                                      const char         *module_name,
                                      void               *ptr) {
    ari_tracked_handle_t h;
    unsigned char *p = (unsigned char *)&h;
    size_t i;
    for (i = 0; i < sizeof(h); i++) p[i] = 0;
    h.ptr        = ptr;
    h.generation = ari_gen_current(reg, module_name);
    if (module_name) {
        for (i = 0; module_name[i] && i < sizeof(h.module) - 1; i++)
            h.module[i] = module_name[i];
    }
    return h;
}

int ari_gen_handle_valid(ari_gen_registry_t         *reg,
                          const ari_tracked_handle_t *handle) {
    uint64_t current;
    if (!reg || !handle) return 0;
    if (handle->generation == ARI_GENERATION_INVALID) return 0;
    current = ari_gen_current(reg, handle->module);
    return (current != ARI_GENERATION_INVALID &&
            current == handle->generation) ? 1 : 0;
}

/* ══════════════════════════════════════════════════════════════════════════ */
/* VALIDATION                                                                 */
/* ══════════════════════════════════════════════════════════════════════════ */

const char *ari_valid_result_name(ari_valid_result_t code) {
    switch (code) {
    case ARI_VALID_OK:                     return "OK";
    case ARI_VALID_ERR_NULL_DESCRIPTOR:    return "NULL_DESCRIPTOR";
    case ARI_VALID_ERR_MAGIC_CORRUPT:      return "MAGIC_CORRUPT";
    case ARI_VALID_ERR_CONTRACT_VERSION:   return "CONTRACT_VERSION";
    case ARI_VALID_ERR_DIMENSION_MISMATCH: return "DIMENSION_MISMATCH";
    case ARI_VALID_ERR_VOCAB_INCOMPATIBLE: return "VOCAB_INCOMPATIBLE";
    case ARI_VALID_ERR_GENERATION_STALE:   return "GENERATION_STALE";
    case ARI_VALID_ERR_TOKENIZER_MISMATCH: return "TOKENIZER_MISMATCH";
    case ARI_VALID_ERR_NORM_MISMATCH:      return "NORM_MISMATCH";
    case ARI_VALID_ERR_CAPABILITY_MISSING: return "CAPABILITY_MISSING";
    case ARI_VALID_ERR_CHECKSUM_FAIL:      return "CHECKSUM_FAIL";
    case ARI_VALID_ERR_MODEL_MISMATCH:     return "MODEL_MISMATCH";
    default:                               return "UNKNOWN";
    }
}

static void fill_report(ari_valid_report_t *r,
                         ari_valid_result_t  code,
                         const char         *module_a,
                         const char         *module_b,
                         const char         *msg) {
    if (!r) return;
    r->code        = code;
    r->module_a[0] = r->module_b[0] = r->message[0] = '\0';
    if (module_a) strncpy(r->module_a, module_a, sizeof(r->module_a) - 1);
    if (module_b) strncpy(r->module_b, module_b, sizeof(r->module_b) - 1);
    if (msg)      strncpy(r->message,  msg,      sizeof(r->message)  - 1);
}

ari_valid_result_t ari_validate_descriptor(const ari_module_descriptor_t *desc,
                                            ari_valid_report_t            *report) {
    const char *name;
    int i;

    if (!desc) {
        fill_report(report, ARI_VALID_ERR_NULL_DESCRIPTOR, "?", NULL,
                    "descriptor pointer is NULL");
        return ARI_VALID_ERR_NULL_DESCRIPTOR;
    }

    name = desc->module_name[0] ? desc->module_name : "?";

    if (desc->magic != ARI_CONTRACT_MAGIC) {
        char msg[96];
        snprintf(msg, sizeof(msg), "magic=0x%08X expected=0x%08X",
                 desc->magic, ARI_CONTRACT_MAGIC);
        fill_report(report, ARI_VALID_ERR_MAGIC_CORRUPT, name, NULL, msg);
        return ARI_VALID_ERR_MAGIC_CORRUPT;
    }

    if (desc->contract_version != ARI_CONTRACT_VERSION) {
        char msg[96];
        snprintf(msg, sizeof(msg), "contract_version=%u expected=%u",
                 desc->contract_version, ARI_CONTRACT_VERSION);
        fill_report(report, ARI_VALID_ERR_CONTRACT_VERSION, name, NULL, msg);
        return ARI_VALID_ERR_CONTRACT_VERSION;
    }

    /* Reserved fields must be zero — non-zero signals an ABI version mismatch. */
    for (i = 0; i < 4; i++) {
        if (desc->_reserved[i] != 0) {
            fill_report(report, ARI_VALID_ERR_MAGIC_CORRUPT, name, NULL,
                        "non-zero reserved field (ABI version mismatch?)");
            return ARI_VALID_ERR_MAGIC_CORRUPT;
        }
    }

    if (report) fill_report(report, ARI_VALID_OK, name, NULL, "descriptor valid");
    return ARI_VALID_OK;
}

ari_valid_result_t ari_validate_compat(const ari_module_descriptor_t *a,
                                        const ari_module_descriptor_t *b,
                                        ari_valid_report_t            *report) {
    ari_valid_result_t rc;
    int a_has_vec, b_has_vec, a_tok, b_tok;
    const char *na, *nb;

    rc = ari_validate_descriptor(a, report);
    if (rc != ARI_VALID_OK) return rc;
    rc = ari_validate_descriptor(b, report);
    if (rc != ARI_VALID_OK) return rc;

    na = a->module_name;
    nb = b->module_name;

    /* Vector dimension and model check — only when BOTH sides carry vectors. */
    a_has_vec = (a->compat_flags & ARI_COMPAT_VECTORS_PRESENT) &&
                (a->vector_dimension > 0);
    b_has_vec = (b->compat_flags & ARI_COMPAT_VECTORS_PRESENT) &&
                (b->vector_dimension > 0);

    if (a_has_vec && b_has_vec) {
        if (a->vector_dimension != b->vector_dimension) {
            char msg[230];
            snprintf(msg, sizeof(msg),
                     "%s dim=%u vs %s dim=%u — "
                     "cross-module vector operations will produce undefined results",
                     na, a->vector_dimension, nb, b->vector_dimension);
            fill_report(report, ARI_VALID_ERR_DIMENSION_MISMATCH, na, nb, msg);
            return ARI_VALID_ERR_DIMENSION_MISMATCH;
        }

        /* Embedding model check — only when both advertise one. */
        if (a->embedding_model_id[0] && b->embedding_model_id[0] &&
            strncmp(a->embedding_model_id, b->embedding_model_id,
                    sizeof(a->embedding_model_id)) != 0) {
            char msg[230];
            snprintf(msg, sizeof(msg),
                     "%s model='%s' vs %s model='%s' — embedding spaces differ",
                     na, a->embedding_model_id, nb, b->embedding_model_id);
            fill_report(report, ARI_VALID_ERR_MODEL_MISMATCH, na, nb, msg);
            return ARI_VALID_ERR_MODEL_MISMATCH;
        }
    }

    /* Tokenizer check — only when BOTH sides tokenize and declare a profile. */
    a_tok = (a->capabilities & ARI_CAP_TOKENIZE) && a->tokenizer_profile[0];
    b_tok = (b->capabilities & ARI_CAP_TOKENIZE) && b->tokenizer_profile[0];
    if (a_tok && b_tok &&
        strncmp(a->tokenizer_profile, b->tokenizer_profile,
                sizeof(a->tokenizer_profile)) != 0) {
        char msg[230];
        snprintf(msg, sizeof(msg),
                 "%s tokenizer='%s' vs %s tokenizer='%s'",
                 na, a->tokenizer_profile, nb, b->tokenizer_profile);
        fill_report(report, ARI_VALID_ERR_TOKENIZER_MISMATCH, na, nb, msg);
        return ARI_VALID_ERR_TOKENIZER_MISMATCH;
    }

    if (report) fill_report(report, ARI_VALID_OK, na, nb, "compatible");
    return ARI_VALID_OK;
}

ari_valid_result_t ari_validate_capabilities(const ari_module_descriptor_t *desc,
                                              uint32_t                        required,
                                              ari_valid_report_t             *report) {
    ari_valid_result_t rc = ari_validate_descriptor(desc, report);
    uint32_t missing;

    if (rc != ARI_VALID_OK) return rc;

    missing = required & ~desc->capabilities;
    if (missing) {
        char msg[200];
        snprintf(msg, sizeof(msg),
                 "%s missing capability bits 0x%08X",
                 desc->module_name, missing);
        fill_report(report, ARI_VALID_ERR_CAPABILITY_MISSING,
                    desc->module_name, NULL, msg);
        return ARI_VALID_ERR_CAPABILITY_MISSING;
    }
    return ARI_VALID_OK;
}

ari_valid_result_t ari_validate_ecosystem(const ari_module_descriptor_t * const *descs,
                                           int                                    count,
                                           ari_valid_report_t                    *report) {
    int i, j;

    for (i = 0; i < count; i++) {
        ari_valid_result_t rc;
        if (!descs[i]) continue;
        rc = ari_validate_descriptor(descs[i], report);
        if (rc != ARI_VALID_OK) return rc;
    }

    for (i = 0; i < count; i++) {
        if (!descs[i]) continue;
        for (j = i + 1; j < count; j++) {
            ari_valid_result_t rc;
            if (!descs[j]) continue;
            rc = ari_validate_compat(descs[i], descs[j], report);
            if (rc != ARI_VALID_OK) return rc;
        }
    }

    if (report) fill_report(report, ARI_VALID_OK, "ALL", NULL, "ecosystem valid");
    return ARI_VALID_OK;
}

/* ══════════════════════════════════════════════════════════════════════════ */
/* OBSERVABILITY                                                              */
/* ══════════════════════════════════════════════════════════════════════════ */

struct ari_obs_ctx {
    ari_lifecycle_event_t ring[ARI_OBS_RING_SIZE];
    int                   head;           /* next write slot index            */
    int                   count;          /* total events emitted (unbounded) */
    ari_obs_callback_t    callback;
    void                 *callback_ud;
    uint64_t              epoch_clock;    /* clock() ticks at creation        */
    /* R48: re-entrancy guard for callback dispatch.
     * Per-context (not global) so independent ari_obs_ctx_t instances do not
     * interfere.  Guards the callback chain only — the ring write is a
     * separate protection domain (TG-01 MITIGATED) and must not be gated here. */
    uint8_t               emitting;
};

static uint64_t obs_elapsed_us(const ari_obs_ctx_t *ctx) {
    uint64_t now = ari_sched_now_us();
    return (now >= ctx->epoch_clock) ? (now - ctx->epoch_clock) : 0;
}

ari_obs_ctx_t *ari_obs_create(void) {
    ari_obs_ctx_t *ctx = (ari_obs_ctx_t *)calloc(1, sizeof(ari_obs_ctx_t));
    if (ctx) ctx->epoch_clock = ari_sched_now_us();
    return ctx;
}

void ari_obs_destroy(ari_obs_ctx_t *ctx) {
    free(ctx);
}

void ari_obs_set_callback(ari_obs_ctx_t     *ctx,
                           ari_obs_callback_t cb,
                           void              *userdata) {
    if (!ctx) return;
    ctx->callback    = cb;
    ctx->callback_ud = userdata;
}

void ari_obs_emit(ari_obs_ctx_t    *ctx,
                   ari_event_type_t  type,
                   const char       *module,
                   uint64_t          generation,
                   const char       *message) {
    ari_lifecycle_event_t *evt;
    unsigned char *p;
    size_t i;
    int reentrant;

    if (!ctx) return;

    /* R48: detect re-entrant entry (a callback calling back into ari_obs_emit).
     * The ring write proceeds on both paths — it is an independent, safe operation.
     * Callback dispatch is suppressed on the re-entrant path to prevent
     * the adversarial callback-chain corruption demonstrated by AT-08:
     * the ring record is preserved; only the callback chain is suppressed. */
    reentrant = ctx->emitting;
    if (!reentrant) ctx->emitting = 1;

    evt = &ctx->ring[ctx->head & (ARI_OBS_RING_SIZE - 1)];
    p   = (unsigned char *)evt;
    for (i = 0; i < sizeof(*evt); i++) p[i] = 0;

    evt->type         = type;
    evt->generation   = generation;
    evt->timestamp_us = obs_elapsed_us(ctx);
    if (module)  strncpy(evt->module,  module,  sizeof(evt->module)  - 1);
    if (message) strncpy(evt->message, message, sizeof(evt->message) - 1);

    ctx->head = (ctx->head + 1) & (ARI_OBS_RING_SIZE - 1);
    ctx->count++;

    /* Fire callback only on non-re-entrant entry, after the ring slot is
     * committed and head advanced.  Any re-entrant emit inside the callback
     * will write to the next slot and return without re-firing the callback. */
    if (!reentrant && ctx->callback) ctx->callback(evt, ctx->callback_ud);

    if (!reentrant) ctx->emitting = 0;
}

int ari_obs_get_recent(ari_obs_ctx_t        *ctx,
                        ari_lifecycle_event_t *out,
                        int                    max_count) {
    int stored, n, start, skip, i;

    if (!ctx || !out || max_count <= 0) return 0;

    stored = (ctx->count > ARI_OBS_RING_SIZE) ? ARI_OBS_RING_SIZE : ctx->count;
    n      = (stored < max_count) ? stored : max_count;
    skip   = stored - n;
    start  = (ctx->head - stored + ARI_OBS_RING_SIZE) & (ARI_OBS_RING_SIZE - 1);
    start  = (start + skip) & (ARI_OBS_RING_SIZE - 1);

    for (i = 0; i < n; i++)
        out[i] = ctx->ring[(start + i) & (ARI_OBS_RING_SIZE - 1)];
    return n;
}

const char *ari_obs_event_name(ari_event_type_t type) {
    switch (type) {
    case ARI_EVT_MODULE_INIT:        return "MODULE_INIT";
    case ARI_EVT_MODULE_RELOAD:      return "MODULE_RELOAD";
    case ARI_EVT_MODULE_SHUTDOWN:    return "MODULE_SHUTDOWN";
    case ARI_EVT_GENERATION_BUMP:    return "GENERATION_BUMP";
    case ARI_EVT_HANDLE_STALE:       return "HANDLE_STALE";
    case ARI_EVT_VALIDATION_FAIL:    return "VALIDATION_FAIL";
    case ARI_EVT_VALIDATION_OK:      return "VALIDATION_OK";
    case ARI_EVT_HEALTH_CHECK:       return "HEALTH_CHECK";
    case ARI_EVT_PIPELINE_START:     return "PIPELINE_START";
    case ARI_EVT_PIPELINE_STEP:      return "PIPELINE_STEP";
    case ARI_EVT_PIPELINE_END:       return "PIPELINE_END";
    case ARI_EVT_DIMENSION_MISMATCH:   return "DIMENSION_MISMATCH";
    case ARI_EVT_TOOL_DISPATCH_START:  return "TOOL_DISPATCH_START";
    case ARI_EVT_TOOL_DISPATCH_RESULT: return "TOOL_DISPATCH_RESULT";
    case ARI_EVT_TOOL_DISPATCH_REJECT: return "TOOL_DISPATCH_REJECT";
    case ARI_EVT_STRATEGY_CLARIFY:     return "STRATEGY_CLARIFY";
    default:                           return "UNKNOWN";
    }
}

ari_valid_result_t ari_obs_health_check(
    ari_obs_ctx_t                        *ctx,
    const ari_module_descriptor_t * const *descs,
    int                                    count,
    char                                  *report_buf,
    int                                    report_cap) {

    ari_valid_report_t vr;
    ari_valid_result_t rc;
    char msg[512];
    unsigned char *p = (unsigned char *)&vr;
    size_t i;
    for (i = 0; i < sizeof(vr); i++) p[i] = 0;

    rc = ari_validate_ecosystem(descs, count, &vr);

    if (rc == ARI_VALID_OK) {
        snprintf(msg, sizeof(msg),
                 "ecosystem healthy (%d module(s) validated)", count);
        ari_obs_emit(ctx, ARI_EVT_HEALTH_CHECK, "ALL", 0, msg);
        ari_obs_emit(ctx, ARI_EVT_VALIDATION_OK, "ALL", 0,
                     "all compatibility checks passed");
    } else {
        snprintf(msg, sizeof(msg),
                 "FAILED %s: %s<->%s — %s",
                 ari_valid_result_name(rc),
                 vr.module_a[0] ? vr.module_a : "?",
                 vr.module_b[0] ? vr.module_b : "?",
                 vr.message);
        ari_obs_emit(ctx, ARI_EVT_VALIDATION_FAIL,
                     vr.module_a[0] ? vr.module_a : "?", 0, msg);
    }

    if (report_buf && report_cap > 0)
        strncpy(report_buf, msg, (size_t)(report_cap - 1));
    return rc;
}
