/*
 * arivular_internal.h - Internal engine struct and shared constants.
 * NOT part of the public API.  Include only from src/ files.
 */
#ifndef ARIVULAR_INTERNAL_H
#define ARIVULAR_INTERNAL_H

#include "include/arivular.h"
#include "include/logger.h"
#include "include/memory_manager.h"
#include "include/language_detector.h"
#include "include/vocabulary_coordinator.h"
#include "include/context_coordinator.h"
#include "include/transformation_coordinator.h"
#include "include/sorpayir_coordinator.h"
#include "include/tharavu_coordinator.h"
#include "include/reasoning_engine.h"
#include "include/planning_engine.h"
#include "include/response_generator.h"
#include "include/scheduler.h"
#include "include/ari_contract.h"
#include "include/ari_generation.h"
#include "include/ari_validation.h"
#include "include/ari_observability.h"
#include "include/ari_crc32.h"
#include "include/tool_coordinator.h"
#include "include/madhiporool_coordinator.h"
#include "include/aarivaalan_coordinator.h"
#include "include/sorporool_coordinator.h"
#include "include/arivuporool_coordinator.h"

/* ── Capacity constants ──────────────────────────────────────────────────── */
#define ARI_SESSION_ARENA_SIZE   (8 * 1024 * 1024) /* 8 MB per request: backs 64KB+
                                                    * inputs, 256KB docs, and the
                                                    * O(n^2) KANNIPPU attention bridge */
#define ARI_PERSIST_ARENA_SIZE   (256 * 1024)   /* 256 KB for engine lifetime */
#define ARI_DEFAULT_MAX_CHARS    8192
#define ARI_DEFAULT_CTX_TOPK     5
#define ARI_DEFAULT_CTX_MINSCORE 0.10f
#define ARI_DEFAULT_CTX_TARGET   "ALL"
#define ARI_DEFAULT_VOCAB_NAME   "general.english"

/* Correction loop: max retries with relaxed retrieval threshold before ESCALATE */
#define ARI_MAX_PROCESS_RETRIES  1

/* Session history ring depth */
#define ARI_SESSION_HISTORY_DEPTH 8

/* ── Session history entry ───────────────────────────────────────────────── */
typedef struct {
    char  query   [256];   /* first 255 chars of input text */
    char  intent  [24];    /* classified intent label       */
    char  strategy[24];    /* strategy label                */
    float top_score;       /* best retrieval score          */
    long  latency_us;      /* end-to-end latency            */
} ari_session_entry_t;

/* ── Full engine definition ──────────────────────────────────────────────── */
struct arivular_engine {
    ari_config_t            config;
    ari_arena_t            *persist_arena;  /* engine lifetime             */
    ari_arena_t            *session_arena;  /* reset each request          */

    ari_tharavu_coord_t    *tharavu;   /* data layer — init first, free last */
    ari_sorpayir_coord_t   *sorpayir; /* vocab manager — init after tharavu  */
    ari_vocab_coord_t      *vocab;
    ari_ctx_coord_t        *context;
    ari_transform_coord_t  *transform;
    ari_reasoning_t        *reasoning;
    ari_planner_t          *planner;
    ari_generator_t        *generator;
    ari_scheduler_t        *scheduler;

    long                   total_requests;
    double                 total_latency_us;

    int                    initialized;

    /* ── Session history ring ───────────────────────────────────────────── */
    ari_session_entry_t session_history[ARI_SESSION_HISTORY_DEPTH];
    int                 session_history_head;   /* next write index (0-based) */
    int                 session_history_count;  /* entries filled (0..DEPTH)  */

    /* ── Tool registry ──────────────────────────────────────────────────── */
    ari_tool_registry_t tool_registry;

    /* ── MADHIPOROOL validation cortex ─────────────────────────────────── */
    ari_madhiporool_coord_t *madhiporool;    /* confidence + bounds enforcer   */

    /* ── AARIVAALAN semantic enrichment ─────────────────────────────────── */
    ari_aav_coord_t         *aarivaalan;     /* vocabulary evolution engine    */

    /* ── SORPOROOL document cognition ──────────────────────────────────── */
    ari_sp_coord_t          *sorporool;      /* document parsing + S-expression */

    /* ── ARIVUPOROOL domain knowledge graph ─────────────────────────────── */
    ari_avp_coord_t         *arivuporool;    /* domain concept + relation graph  */
    int                      avp_ready;     /* 1 = ready; 0 = off/degraded      */
    char                     avp_graph_root[128]; /* logical name from ocfg (graphs.knowledge) */
    char                     sorporool_state_root[128]; /* SORPOROOL log dir, not under knowledge/ */
    char                     vocab_prefix[64];   /* vocab namespace from ocfg (e.g. "general");
                                                  * per-request lang suffix appended for routing */

    /* ── Runtime contract subsystem ─────────────────────────────────────── */
    ari_gen_registry_t     *gen_registry;    /* module generation counters     */
    ari_obs_ctx_t          *obs;             /* lifecycle event ring           */

    /* Per-module descriptors — populated when the module successfully inits.
     * Zero-initialised until init; check magic == ARI_CONTRACT_MAGIC before use. */
    ari_module_descriptor_t desc_sorkuvai;    /* Sorkuvai embedding/tokenizer  */
    ari_module_descriptor_t desc_porool;      /* Porool retrieval engine       */
    ari_module_descriptor_t desc_arivular;    /* this engine's own descriptor  */
    ari_module_descriptor_t desc_madhiporool; /* MADHIPOROOL validation cortex */
    ari_module_descriptor_t desc_aarivaalan;  /* AARIVAALAN semantic enrichment*/
    ari_module_descriptor_t desc_kannippu;    /* KANNIPPU contextual encoder   */
    ari_module_descriptor_t desc_tharavu;     /* THARAVU storage layer         */
    ari_module_descriptor_t desc_sorpayir;    /* SORPAYIR vocabulary training  */
    ari_module_descriptor_t desc_sorporool;   /* SORPOROOL document cognition  */
    ari_module_descriptor_t desc_arivuporool; /* ARIVUPOROOL knowledge graph   */
};

/* Per-call last-error string (global static — single-threaded use only).
 * Set by cognitive_core on failure; callers must read immediately. */
void ari_set_last_error(const char *msg);

/* Inject deployment-specific cognition policy into the reasoning engine.
 * Called once from cognitive_core.c during arivular_create(), after
 * ari_reasoning_init().  Not part of the per-request path. */
void ari_reasoning_set_policy(ari_reasoning_t *r, const ari_cognition_policy_t *p);

/* Inject deployment-specific cognition policy into the response generator.
 * Called once from cognitive_core.c after ari_generator_init(). */
void ari_generator_set_policy(ari_generator_t *g, const ari_cognition_policy_t *p);

#endif /* ARIVULAR_INTERNAL_H */
