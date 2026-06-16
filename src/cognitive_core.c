/*
 * cognitive_core.c — Arivular cognitive engine: lifecycle and pipeline.
 *
 * Pipeline (per request):
 *   1. Language detection
 *   2. Text normalization  (transformation coordinator)
 *   3. Vocabulary processing  (→ Sorkuvai)
 *   4. Context retrieval      (→ Porool)
 *   5. Reasoning              (intent + strategy)
 *   6. Planning               (response structure)
 *   7. Response generation
 *
 * The session arena is reset (not freed) between requests, giving O(1)
 * per-request allocation with zero heap fragmentation.
 */
#include "arivular_internal.h"
#include "tool_registry.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdatomic.h>

#ifdef ARIVULAR_WITH_THARAVU
#  include "tharavu_dll.h"
#endif

#ifdef ARIVULAR_WITH_SLM
#  include "slispmanager.h"
#endif

/* ── Platform mutex for arivular_create() / arivular_destroy() (R7) ─────── *
 * Process-wide creation-path guard.  Follows the same #ifdef _WIN32 / #else  *
 * platform abstraction pattern already used in scheduler.c.                  *
 *                                                                             *
 * CRITICAL_SECTION is used on Windows (not SRWLOCK) because it is recursive: *
 * error paths inside arivular_create() call arivular_destroy() while the     *
 * lock is already held by the same thread.  A non-recursive exclusive lock   *
 * (SRWLOCK) would deadlock on those paths.                                   *
 *                                                                             *
 * Two-layer guard design:                                                     *
 *   s_engine_count (atomic)  — enforces the one-engine-per-process limit.    *
 *   s_create_lock  (mutex)   — serialises concurrent arivular_create() and   *
 *                              arivular_destroy() calls so ve_init() is never *
 *                              entered from two threads simultaneously (R7).  */
#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
static CRITICAL_SECTION s_create_lock;
static INIT_ONCE        s_create_lock_init = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK init_create_lock(PINIT_ONCE o, PVOID p, PVOID *ctx) {
    (void)o; (void)p; (void)ctx;
    InitializeCriticalSection(&s_create_lock);
    return TRUE;
}
#  define ARI_CREATE_LOCK() \
    InitOnceExecuteOnce(&s_create_lock_init, init_create_lock, NULL, NULL); \
    EnterCriticalSection(&s_create_lock)
#  define ARI_CREATE_UNLOCK() \
    LeaveCriticalSection(&s_create_lock)
#else
#  include <pthread.h>
static pthread_mutex_t s_create_lock = PTHREAD_MUTEX_INITIALIZER;
#  define ARI_CREATE_LOCK()   pthread_mutex_lock(&s_create_lock)
#  define ARI_CREATE_UNLOCK() pthread_mutex_unlock(&s_create_lock)
#endif

/* ── Last-error string (global static — single-threaded use only).
 * Callers must read arivular_last_error() immediately after a failure;
 * a subsequent call from any other context will overwrite it. */
static char s_last_error[256];

/* ── Instance guard (R19) ────────────────────────────────────────────────── *
 * SORKUVAI and KANNIPPU are process-global singletons; only one engine can   *
 * safely exist at a time.  This counter enforces the constraint atomically.  */
static atomic_int s_engine_count = 0;

void ari_set_last_error(const char *msg) {
    if (msg) strncpy(s_last_error, msg, sizeof(s_last_error) - 1);
    else s_last_error[0] = '\0';
}

/* ── Version ─────────────────────────────────────────────────────────────── */
ARI_API const char *ARI_CALL arivular_version(void)       { return ARIVULAR_VERSION; }
ARI_API int         ARI_CALL arivular_version_major(void) { return ARIVULAR_VERSION_MAJOR; }
ARI_API int         ARI_CALL arivular_version_minor(void) { return ARIVULAR_VERSION_MINOR; }
ARI_API const char *ARI_CALL arivular_last_error(void)    { return s_last_error; }

/* ── Default config ──────────────────────────────────────────────────────── */
ARI_API void ARI_CALL ari_config_defaults(ari_config_t *cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->ctx_top_k         = ARI_DEFAULT_CTX_TOPK;
    cfg->ctx_min_score     = ARI_DEFAULT_CTX_MINSCORE;
    cfg->ctx_max_chars     = 8000;
    cfg->max_output_chars  = ARI_DEFAULT_MAX_CHARS;
    cfg->kn_heads          = 4;
    cfg->kn_head_dim       = 16;
    cfg->kn_max_seq_len    = 512;
    cfg->log_level         = ARI_LOG_INFO;
    /* Cognition policy — matches the built-in calibrated values in reasoning_engine.c */
    cfg->policy.clarify_intent_threshold     = 0.45f;
    cfg->policy.strong_signal_threshold      = 0.90f;
    cfg->policy.statement_direct_max_quality = 0.25f;
    cfg->policy.retrieval_min_top_score      = 0.45f;
    cfg->policy.retrieval_min_quality        = 0.55f;
    cfg->policy.hybrid_min_top_score         = 0.20f;
    cfg->policy.hybrid_min_quality           = 0.25f;
    cfg->policy.score_tier_high              = 9;
    cfg->policy.score_tier_med               = 6;
    cfg->policy.score_tier_low               = 3;
    cfg->policy.conf_tier_high               = 0.90f;
    cfg->policy.conf_tier_med                = 0.75f;
    cfg->policy.conf_tier_low                = 0.60f;
    cfg->policy.conf_tier_none               = 0.40f;
    cfg->policy.response_coherence_ratio     = 0.87f;
    cfg->policy.response_score_drop_gate     = 0.55f;
    cfg->policy.response_max_answer_chunks   = 2;
    cfg->policy.response_max_steps           = 12;
    /* SORPOROOL cognitive state policy defaults */
    cfg->policy.contradiction_escalate_threshold    = 1;
    cfg->policy.contradiction_strategy_weight       = 0.30f;
    cfg->policy.workflow_block_strategy_weight      = 0.20f;
    cfg->policy.contradiction_confidence_penalty    = 0.05f;
    cfg->policy.policy_violation_confidence_penalty = 0.08f;
    /* Session management defaults */
    cfg->session_id[0]       = '\0';
    cfg->session_id_strategy = ARI_SESSION_UUID;
    /* SORPOROOL state directory — must not land under knowledge/ */
    strncpy(cfg->sorporool_state_root, "./arivular_log/sorporool",
            sizeof(cfg->sorporool_state_root) - 1);
    /* POROOL phrasing directory — must not land under knowledge/ */
    strncpy(cfg->porool_phrasing_root, "./arivular_log/porool",
            sizeof(cfg->porool_phrasing_root) - 1);
}

/* ── Engine creation ─────────────────────────────────────────────────────── */
ARI_API arivular_engine_t *ARI_CALL arivular_create(const ari_config_t *config) {
    /* R7: acquire process-wide mutex before checking the instance counter.
     * The atomic counter (R19) enforces the limit under normal operation;
     * this mutex prevents concurrent ve_init() races at creation time only. */
    ARI_CREATE_LOCK();

    /* Apply defaults for NULL or zero-filled config. */
    ari_config_t cfg;
    ari_config_defaults(&cfg);
    if (config) {
        /* Merge: use caller values where non-zero/non-null. */
        if (config->sorpayir_voc_path)   cfg.sorpayir_voc_path   = config->sorpayir_voc_path;
        if (config->sorpayir_csv_path)   cfg.sorpayir_csv_path   = config->sorpayir_csv_path;
        if (config->vocab_logical_name)  cfg.vocab_logical_name  = config->vocab_logical_name;
        if (config->context_target)      cfg.context_target      = config->context_target;
        if (config->kanippu_path)        cfg.kanippu_path        = config->kanippu_path;
        if (config->aarivaalan_voc_path) cfg.aarivaalan_voc_path = config->aarivaalan_voc_path;
        if (config->avp_domain_graph)    cfg.avp_domain_graph    = config->avp_domain_graph;
        if (config->ctx_top_k      > 0)  cfg.ctx_top_k           = config->ctx_top_k;
        if (config->ctx_min_score  > 0)  cfg.ctx_min_score       = config->ctx_min_score;
        if (config->ctx_max_chars  > 0)  cfg.ctx_max_chars        = config->ctx_max_chars;
        if (config->max_output_chars> 0) cfg.max_output_chars    = config->max_output_chars;
        if (config->kn_heads       > 0)  cfg.kn_heads            = config->kn_heads;
        if (config->kn_head_dim    > 0)  cfg.kn_head_dim         = config->kn_head_dim;
        if (config->kn_max_seq_len > 0)  cfg.kn_max_seq_len      = config->kn_max_seq_len;
        if (config->log_level      > 0)  cfg.log_level           = config->log_level;
        if (config->log_callback)        cfg.log_callback        = config->log_callback;
        if (config->log_userdata)        cfg.log_userdata        = config->log_userdata;
        /* Merge cognition policy field-by-field; zero means "keep default". */
        {
            const ari_cognition_policy_t *p = &config->policy;
            if (p->clarify_intent_threshold     > 0.0f) cfg.policy.clarify_intent_threshold     = p->clarify_intent_threshold;
            if (p->strong_signal_threshold      > 0.0f) cfg.policy.strong_signal_threshold      = p->strong_signal_threshold;
            if (p->statement_direct_max_quality > 0.0f) cfg.policy.statement_direct_max_quality = p->statement_direct_max_quality;
            if (p->retrieval_min_top_score      > 0.0f) cfg.policy.retrieval_min_top_score      = p->retrieval_min_top_score;
            if (p->retrieval_min_quality        > 0.0f) cfg.policy.retrieval_min_quality        = p->retrieval_min_quality;
            if (p->hybrid_min_top_score         > 0.0f) cfg.policy.hybrid_min_top_score         = p->hybrid_min_top_score;
            if (p->hybrid_min_quality           > 0.0f) cfg.policy.hybrid_min_quality           = p->hybrid_min_quality;
            if (p->score_tier_high              > 0)    cfg.policy.score_tier_high              = p->score_tier_high;
            if (p->score_tier_med               > 0)    cfg.policy.score_tier_med               = p->score_tier_med;
            if (p->score_tier_low               > 0)    cfg.policy.score_tier_low               = p->score_tier_low;
            if (p->conf_tier_high               > 0.0f) cfg.policy.conf_tier_high               = p->conf_tier_high;
            if (p->conf_tier_med                > 0.0f) cfg.policy.conf_tier_med                = p->conf_tier_med;
            if (p->conf_tier_low                > 0.0f) cfg.policy.conf_tier_low                = p->conf_tier_low;
            if (p->conf_tier_none               > 0.0f) cfg.policy.conf_tier_none               = p->conf_tier_none;
            if (p->response_coherence_ratio     > 0.0f) cfg.policy.response_coherence_ratio     = p->response_coherence_ratio;
            if (p->response_score_drop_gate     > 0.0f) cfg.policy.response_score_drop_gate     = p->response_score_drop_gate;
            if (p->response_max_answer_chunks   > 0)    cfg.policy.response_max_answer_chunks   = p->response_max_answer_chunks;
            if (p->response_max_steps           > 0)    cfg.policy.response_max_steps           = p->response_max_steps;
            if (p->contradiction_escalate_threshold > 0)       cfg.policy.contradiction_escalate_threshold    = p->contradiction_escalate_threshold;
            if (p->contradiction_strategy_weight    > 0.0f)    cfg.policy.contradiction_strategy_weight       = p->contradiction_strategy_weight;
            if (p->workflow_block_strategy_weight   > 0.0f)    cfg.policy.workflow_block_strategy_weight      = p->workflow_block_strategy_weight;
            if (p->contradiction_confidence_penalty > 0.0f)    cfg.policy.contradiction_confidence_penalty    = p->contradiction_confidence_penalty;
            if (p->policy_violation_confidence_penalty > 0.0f) cfg.policy.policy_violation_confidence_penalty = p->policy_violation_confidence_penalty;
        }
        /* Session management */
        if (config->session_id[0] != '\0')
            strncpy(cfg.session_id, config->session_id, sizeof(cfg.session_id) - 1);
        if (config->session_id_strategy != ARI_SESSION_UUID)
            cfg.session_id_strategy = config->session_id_strategy;
        /* SORPOROOL state root — caller override */
        if (config->sorporool_state_root[0] != '\0')
            strncpy(cfg.sorporool_state_root, config->sorporool_state_root,
                    sizeof(cfg.sorporool_state_root) - 1);
        /* POROOL phrasing root — caller override */
        if (config->porool_phrasing_root[0] != '\0')
            strncpy(cfg.porool_phrasing_root, config->porool_phrasing_root,
                    sizeof(cfg.porool_phrasing_root) - 1);
    }

    /* Configure logging before anything else. */
    ari_log_set_level((ari_log_level_t)cfg.log_level);
    if (cfg.log_callback)
        ari_log_set_callback((ari_log_fn_t)cfg.log_callback, cfg.log_userdata);

    ARI_LOG_I("core", "Arivular %s initializing", ARIVULAR_VERSION);

    /* R19 check AFTER mutex acquire (R7): the atomic counter enforces the limit;
     * the mutex ensures two threads cannot both see count==0 simultaneously. */
    {
        int prev = atomic_fetch_add_explicit(&s_engine_count, 1, memory_order_acq_rel);
        if (prev > 0) {
            atomic_fetch_sub_explicit(&s_engine_count, 1, memory_order_release);
            ARI_CREATE_UNLOCK();
            ARI_LOG_E("core", "engine already exists (singleton)");
            ari_set_last_error("engine already exists (singleton)");
            return NULL;
        }
    }

    /* Allocate arenas. */
    ari_arena_t *persist = ari_arena_create(ARI_PERSIST_ARENA_SIZE);
    ari_arena_t *session = ari_arena_create(ARI_SESSION_ARENA_SIZE);
    if (!persist || !session) {
        atomic_fetch_sub_explicit(&s_engine_count, 1, memory_order_release);
        ari_arena_destroy(persist);
        ari_arena_destroy(session);
        ari_set_last_error("arena creation failed");
        ARI_CREATE_UNLOCK();
        return NULL;
    }

    /* Engine struct goes on the persistent arena. */
    arivular_engine_t *e =
        (arivular_engine_t *)ari_arena_alloc_zero(persist, sizeof(*e));
    if (!e) {
        atomic_fetch_sub_explicit(&s_engine_count, 1, memory_order_release);
        ari_arena_destroy(persist);
        ari_arena_destroy(session);
        ari_set_last_error("engine alloc failed");
        ARI_CREATE_UNLOCK();
        return NULL;
    }
    e->persist_arena = persist;
    e->session_arena = session;
    e->config        = cfg;

    /* Instantiate all subsystems (heap-allocated, not arena). */
    e->tharavu     = ari_tharavu_create();
    e->sorpayir    = ari_sorpayir_create();
    e->vocab       = ari_vocab_create();
    e->context     = ari_ctx_create();
    e->transform   = ari_transform_create();
    e->reasoning   = ari_reasoning_create();
    e->planner     = ari_planner_create();
    e->generator   = ari_generator_create();
    e->scheduler   = ari_scheduler_create();
    e->madhiporool = ari_mp_create();       /* optional; degraded if NULL */
    e->aarivaalan  = ari_aav_create();      /* optional; degraded if NULL */
    e->sorporool   = ari_sp_create();       /* optional; degraded if NULL */
    e->arivuporool = ari_avp_create();      /* optional; degraded if NULL */

    if (!e->tharavu || !e->sorpayir || !e->vocab || !e->context || !e->transform ||
        !e->reasoning || !e->planner || !e->generator || !e->scheduler) {
        ARI_LOG_E("core", "subsystem allocation failed");
        arivular_destroy(e);
        ari_set_last_error("subsystem allocation failed");
        ARI_CREATE_UNLOCK();
        return NULL;
    }

    /* Initialize the runtime contract subsystem (generation registry + observability). */
    e->gen_registry = ari_gen_registry_create();
    e->obs          = ari_obs_create();
    if (!e->gen_registry || !e->obs) {
        ARI_LOG_E("core", "contract subsystem init failed");
        arivular_destroy(e);
        ari_set_last_error("contract subsystem init failed");
        ARI_CREATE_UNLOCK();
        return NULL;
    }

    /* ocfg_path removed 2026-05-30 — caller (CLI/App) reads .ocfg, calls
     * tde_set_base_path/tde_set_dim/tde_set_hash_cap, then passes explicit
     * values via ari_config_t.  ARIVULAR_WITH_SLM stays for plan S-expression
     * processing; only the config-reading block is removed. */

    /* Propagate avp_domain_graph into engine for ARIVUPOROOL coordinator. */
    if (cfg.avp_domain_graph && cfg.avp_domain_graph[0]) {
        strncpy(e->avp_graph_root, cfg.avp_domain_graph,
                sizeof(e->avp_graph_root) - 1);
    } else {
        strncpy(e->avp_graph_root, "general.english_knowledge",
                sizeof(e->avp_graph_root) - 1);
    }

    /* Store SORPOROOL state root so madhiporool_coordinator can find it. */
    strncpy(e->sorporool_state_root, cfg.sorporool_state_root,
            sizeof(e->sorporool_state_root) - 1);

    /* Initialize THARAVU first — it underpins Sorkuvai and Porool. */
    {
        int th_rc = ari_tharavu_init(e->tharavu, NULL, NULL);
        if (th_rc == 0) {
            /* AI-05: register THARAVU in the contract layer. */
            int grv = ari_gen_register(e->gen_registry, ARI_MODULE_THARAVU,
                                       ARI_GENERATION_INITIAL);
            if (grv != 0)
                ARI_LOG_W("core", "ari_gen_register(THARAVU) failed (R52 check)");
            ari_obs_emit(e->obs, ARI_EVT_MODULE_INIT, ARI_MODULE_THARAVU,
                         ARI_GENERATION_INITIAL, "THARAVU initialized");
            ari_descriptor_init(&e->desc_tharavu, ARI_MODULE_THARAVU, "1.0.0");
            e->desc_tharavu.capabilities =
                ARI_CAP_CRUD | ARI_CAP_SEARCH_TOPK | ARI_CAP_EMBED;
            e->desc_tharavu.compat_flags =
                ARI_COMPAT_PERSISTENT | ARI_COMPAT_MMAP_BACKED |
                ARI_COMPAT_THREAD_SAFE;
            ari_descriptor_finalize(&e->desc_tharavu);
        }
    }

    /* Initialize SORPAYIR — compiles or loads .voc before Sorkuvai starts. */
    {
        int rc = ari_sorpayir_init(e->sorpayir,
                                   cfg.sorpayir_voc_path,
                                   cfg.sorpayir_csv_path);
        if (rc != 0) {
            ARI_LOG_W("core", "SORPAYIR unavailable — vocabulary management disabled");
        } else {
            /* Task 4 / R40: populate desc_sorpayir so the MP semantic
             * consistency validator can compare SORPAYIR vs SORKUVAI
             * embedding_model_id.  After Task 1 both carry "xavier-v1"
             * and the validator will report PASS. */
            int sp_dim = ari_sorpayir_get_dim(e->sorpayir);
            ari_descriptor_init(&e->desc_sorpayir, ARI_MODULE_SORPAYIR, "1.1.0");
            e->desc_sorpayir.vector_dimension = (uint32_t)(sp_dim > 0 ? sp_dim : 0);
            e->desc_sorpayir.capabilities     = ARI_CAP_VOCAB_BUILD | ARI_CAP_EMBED;
            e->desc_sorpayir.compat_flags      =
                ARI_COMPAT_GENERATION_AWARE |
                (sp_dim > 0 ? ARI_COMPAT_VECTORS_PRESENT : 0u);
            strncpy(e->desc_sorpayir.embedding_model_id, "xavier-v1",
                    sizeof(e->desc_sorpayir.embedding_model_id) - 1);
            ari_descriptor_finalize(&e->desc_sorpayir);
        }
    }

    /* Initialize transformation coordinator (KANIPPU optional). */
    ari_transform_init(e->transform, cfg.kanippu_path);

    /* Initialize vocabulary coordinator (Sorkuvai + KANNIPPU) FIRST.
     * POROOL's porool_create no longer calls ve_init — SORKUVAI must be up
     * before ari_ctx_init so that porool_dim() returns the correct value. */
    {
        const char *vocab_cfg = cfg.vocab_logical_name
                                 ? cfg.vocab_logical_name
                                 : ARI_DEFAULT_VOCAB_NAME;
        /* The ocfg 'vocab' value is a namespace prefix (e.g. "general"): the
         * text before the first '.' is the prefix.  The per-request pipeline
         * appends the detected-language suffix (ari_lang_vocab_suffix) to route
         * to <prefix>.english / <prefix>.tamil / ...  Startup loads the English
         * table as the bootstrap default. */
        size_t pn = strcspn(vocab_cfg, ".");
        if (pn >= sizeof(e->vocab_prefix)) pn = sizeof(e->vocab_prefix) - 1;
        memcpy(e->vocab_prefix, vocab_cfg, pn);
        e->vocab_prefix[pn] = '\0';
        if (!e->vocab_prefix[0])
            strncpy(e->vocab_prefix, "general", sizeof(e->vocab_prefix) - 1);

        char vocab_name[128];
        snprintf(vocab_name, sizeof(vocab_name), "%s.english", e->vocab_prefix);
        int rc = ari_vocab_init(e->vocab, vocab_name, NULL);
        if (rc != 0) {
            ARI_LOG_W("core", "Sorkuvai unavailable — vocabulary degraded");
        } else {
            int sk_dim = ari_vocab_get_dim(e->vocab);

            /* Register Sorkuvai in the generation registry. */
            ari_gen_register(e->gen_registry, ARI_MODULE_SORKUVAI,
                             ARI_GENERATION_INITIAL);
            ari_obs_emit(e->obs, ARI_EVT_MODULE_INIT, ARI_MODULE_SORKUVAI,
                         ARI_GENERATION_INITIAL, "Sorkuvai initialized");

            /* Build Sorkuvai's descriptor with the actual embedding dimension. */
            ari_descriptor_init(&e->desc_sorkuvai, ARI_MODULE_SORKUVAI, "1.0.0");
            e->desc_sorkuvai.vector_dimension    = (uint32_t)(sk_dim > 0 ? sk_dim : 0);
            e->desc_sorkuvai.vocab_generation_id = ARI_GENERATION_INITIAL;
            e->desc_sorkuvai.capabilities        =
                ARI_CAP_TOKENIZE | ARI_CAP_EMBED | ARI_CAP_SEARCH_TOPK;
            e->desc_sorkuvai.compat_flags        =
                ARI_COMPAT_THREAD_SAFE | ARI_COMPAT_GENERATION_AWARE |
                (sk_dim > 0 ? ARI_COMPAT_VECTORS_PRESENT : 0u);
            strncpy(e->desc_sorkuvai.embedding_model_id, "xavier-v1",
                    sizeof(e->desc_sorkuvai.embedding_model_id) - 1);
            strncpy(e->desc_sorkuvai.tokenizer_profile, "delimiter-v1",
                    sizeof(e->desc_sorkuvai.tokenizer_profile) - 1);
            ari_descriptor_finalize(&e->desc_sorkuvai);

            /* AI-04: if KANNIPPU was initialised alongside Sorkuvai (R35 path),
             * register it in the contract layer. */
            if (ari_vocab_has_kanippu(e->vocab)) {
                int kn_dim_val = ari_vocab_kanippu_dim(e->vocab);
                int grv = ari_gen_register(e->gen_registry, ARI_MODULE_KANIPPU,
                                           ARI_GENERATION_INITIAL);
                if (grv != 0)
                    ARI_LOG_W("core", "ari_gen_register(KANIPPU) failed (R52 check)");
                ari_obs_emit(e->obs, ARI_EVT_MODULE_INIT, ARI_MODULE_KANIPPU,
                             ARI_GENERATION_INITIAL, "KANNIPPU initialized");
                ari_descriptor_init(&e->desc_kannippu, ARI_MODULE_KANIPPU, "1.0.0");
                e->desc_kannippu.vector_dimension    =
                    (uint32_t)(kn_dim_val > 0 ? kn_dim_val : 0);
                e->desc_kannippu.vocab_generation_id = ARI_GENERATION_INITIAL;
                e->desc_kannippu.capabilities        =
                    ARI_CAP_EMBED | ARI_CAP_TOKENIZE | ARI_CAP_VECTOR_MATH;
                e->desc_kannippu.compat_flags        =
                    ARI_COMPAT_GENERATION_AWARE |
                    (kn_dim_val > 0 ? ARI_COMPAT_VECTORS_PRESENT : 0u);
                strncpy(e->desc_kannippu.embedding_model_id, "xavier-v1",
                        sizeof(e->desc_kannippu.embedding_model_id) - 1);
                ari_descriptor_finalize(&e->desc_kannippu);
            }
        }
    }

    /* Initialize context coordinator (Porool) — SORKUVAI must already be up. */
    {
        int rc = ari_ctx_init(e->context, NULL, "knowledge",
                              cfg.porool_phrasing_root);
        if (rc != 0) {
            ARI_LOG_W("core", "Porool unavailable — context retrieval disabled");
        } else {
            /* Register Porool in the generation registry. */
            ari_gen_register(e->gen_registry, ARI_MODULE_POROOL,
                             ARI_GENERATION_INITIAL);
            ari_obs_emit(e->obs, ARI_EVT_MODULE_INIT, ARI_MODULE_POROOL,
                         ARI_GENERATION_INITIAL, "Porool initialized");

            /* Build Porool's descriptor. porool_dim() returns correct value now
             * that SORKUVAI is already initialized. */
            int pr_dim = ari_ctx_get_dim(e->context);
            ari_descriptor_init(&e->desc_porool, ARI_MODULE_POROOL, "1.0.0");
            e->desc_porool.vector_dimension    = (uint32_t)(pr_dim > 0 ? pr_dim : 0);
            e->desc_porool.vocab_generation_id = ARI_GENERATION_INITIAL;
            e->desc_porool.capabilities =
                ARI_CAP_SEARCH_TOPK | ARI_CAP_RERANK | ARI_CAP_EMBED;
            e->desc_porool.compat_flags =
                ARI_COMPAT_PERSISTENT | ARI_COMPAT_GENERATION_AWARE |
                (pr_dim > 0 ? ARI_COMPAT_VECTORS_PRESENT : 0u);
            strncpy(e->desc_porool.embedding_model_id, "xavier-v1",
                    sizeof(e->desc_porool.embedding_model_id) - 1);
            ari_descriptor_finalize(&e->desc_porool);
        }
    }

    /* Initialize MADHIPOROOL — validation cortex, confidence evaluator, and
     * bounded cognition enforcement engine.  Degrades gracefully if unavailable. */
    if (e->madhiporool) {
        int rc = ari_mp_init(e->madhiporool,
                             cfg.ctx_min_score > 0 ? cfg.ctx_min_score : 0.10f,
                             cfg.ctx_top_k    > 0 ? cfg.ctx_top_k    : 1);
        if (rc == 0) {
            /* Apply SORPOROOL cognitive penalty weights from the engine config */
            {
                ari_mp_cog_penalty_t pen;
                pen.contradiction_confidence_penalty    = cfg.policy.contradiction_confidence_penalty;
                pen.policy_violation_confidence_penalty = cfg.policy.policy_violation_confidence_penalty;
                ari_mp_set_cog_penalties(e->madhiporool, &pen);
            }
            ari_descriptor_init(&e->desc_madhiporool, "MADHIPOROOL", "1.0.0");
            e->desc_madhiporool.compat_flags = ARI_COMPAT_THREAD_SAFE;
            ari_descriptor_finalize(&e->desc_madhiporool);
        }
    }

    /* Initialize AARIVAALAN — semantic enrichment and vocabulary evolution engine.
     * Degrades gracefully if unavailable.  voc_path may be NULL. */
    if (e->aarivaalan) {
        int rc = ari_aav_init(e->aarivaalan, cfg.aarivaalan_voc_path);
        if (rc == 0) {
            ari_descriptor_init(&e->desc_aarivaalan, "AARIVAALAN", "1.0.0");
            e->desc_aarivaalan.capabilities =
                ARI_CAP_NORMALIZE_TEXT | ARI_CAP_VOCAB_BUILD;
            e->desc_aarivaalan.compat_flags = ARI_COMPAT_GENERATION_AWARE;
            strncpy(e->desc_aarivaalan.embedding_model_id, "ngram-fnv1a-v1",
                    sizeof(e->desc_aarivaalan.embedding_model_id) - 1);
            ari_descriptor_finalize(&e->desc_aarivaalan);
            ari_gen_register(e->gen_registry, "AARIVAALAN", ARI_GENERATION_INITIAL);
            ari_obs_emit(e->obs, ARI_EVT_MODULE_INIT, "AARIVAALAN",
                         ARI_GENERATION_INITIAL, "AARIVAALAN initialized");
        }
    }

    /* Initialize SORPOROOL — document semantic cognition engine.
     * THARAVU is pre-configured by the caller; ari_sp_init detects it via
     * tde_get_base_path() (no explicit ini_path signal needed). */
    if (e->sorporool) {
        int rc = ari_sp_init(e->sorporool, NULL, NULL,
                             cfg.sorporool_state_root,
                             cfg.porool_phrasing_root);
        if (rc == 0) {
            ari_descriptor_init(&e->desc_sorporool, "SORPOROOL", "1.0.0");
            e->desc_sorporool.capabilities =
                ARI_CAP_NORMALIZE_TEXT | ARI_CAP_SEARCH_TOPK;
            e->desc_sorporool.compat_flags = ARI_COMPAT_GENERATION_AWARE;
            ari_descriptor_finalize(&e->desc_sorporool);
            ari_gen_register(e->gen_registry, "SORPOROOL", ARI_GENERATION_INITIAL);
            ari_obs_emit(e->obs, ARI_EVT_MODULE_INIT, "SORPOROOL",
                         ARI_GENERATION_INITIAL, "SORPOROOL initialized");
        }
    }

    /* Initialize ARIVUPOROOL — domain knowledge graph engine.
     * Degrades gracefully when avp_domain_graph is NULL/empty (disabled)
     * or when the graph files are not yet built (empty context). */
    if (e->arivuporool) {
        int rc = ari_avp_init(e->arivuporool, e);
        if (rc == 0) {
            e->avp_ready = 1;
            ari_descriptor_init(&e->desc_arivuporool, "ARIVUPOROOL", "1.0.0");
            e->desc_arivuporool.capabilities = ARI_CAP_SEARCH_TOPK;
            e->desc_arivuporool.compat_flags = ARI_COMPAT_PERSISTENT;
            ari_descriptor_finalize(&e->desc_arivuporool);
            ari_gen_register(e->gen_registry, "ARIVUPOROOL", ARI_GENERATION_INITIAL);
            ari_obs_emit(e->obs, ARI_EVT_MODULE_INIT, "ARIVUPOROOL",
                         ARI_GENERATION_INITIAL, "ARIVUPOROOL initialized");
        } else {
            e->avp_ready = 0;
        }
    }

    /* R40: Validate semantic consistency between SORPAYIR and SORKUVAI.
     * These are the two subsystems that produce vectors for the shared .ovoc
     * format; any embedding_model_id mismatch makes cosine similarity invalid
     * across the vocabulary boundary.  After Task 1 both carry "xavier-v1"
     * and this check will report PASS.  The report is machine-readable (struct)
     * AND emitted as an observability event — not just a raw log line (R40). */
    if (ari_mp_is_ready(e->madhiporool) &&
        e->desc_sorpayir.magic == ARI_CONTRACT_MAGIC &&
        e->desc_sorkuvai.magic == ARI_CONTRACT_MAGIC) {
        ari_mp_report_t sc_report;
        ari_mp_validate_semantic_consistency(e->madhiporool,
                                              &e->desc_sorpayir,
                                              &e->desc_sorkuvai,
                                              &sc_report);
        if (sc_report.verdict >= ARI_MP_WARN) {
            ARI_LOG_W("core", "MP-R40: %s [rec: %s]",
                      sc_report.reason, sc_report.recommendation);
            /* Machine-readable path: emit as a structured observability event
             * so any callback or ring reader can act on the mismatch. */
            ari_obs_emit(e->obs, ARI_EVT_VALIDATION_FAIL,
                         ARI_MODULE_SORPAYIR, ARI_GENERATION_INITIAL,
                         sc_report.reason);
        }
    } else if (ari_sorpayir_is_ready(e->sorpayir) && ari_vocab_is_ready(e->vocab) &&
               !ari_mp_is_ready(e->madhiporool)) {
        /* MADHIPOROOL unavailable: fall back to raw log (legacy R21 path). */
        ARI_LOG_I("core", "R40: SORPAYIR and SORKUVAI both use xavier-v1 "
                  "(embedding spaces unified; MADHIPOROOL not available for "
                  "structured validation)");
    }

    /* R25: Detect SORPAYIR .ovoc compiled with a different dim than SORKUVAI.
     * SORPAYIR silently zero-pads or truncates vectors on mismatch, corrupting
     * retrieval quality without any diagnostic signal. */
    if (ari_sorpayir_is_ready(e->sorpayir) && ari_vocab_is_ready(e->vocab)) {
        int sp_dim = ari_sorpayir_get_dim(e->sorpayir);
        int sk_dim = ari_vocab_get_dim(e->vocab);
        if (sp_dim > 0 && sk_dim > 0 && sp_dim != sk_dim) {
            ARI_LOG_E("core", "R25: SORPAYIR compiled .ovoc with dim=%d but "
                      "SORKUVAI expects dim=%d — SORPAYIR silently truncates "
                      "or zero-pads on load; recompile with matching dims",
                      sp_dim, sk_dim);
        }
    }

    /* Build Arivular's own descriptor and run ecosystem health check.
     * Array sized for all 10 subsystems: ARIVULAR + SORKUVAI + POROOL +
     * MADHIPOROOL + AARIVAALAN + KANNIPPU + THARAVU + SORPAYIR + SORPOROOL
     * + ARIVUPOROOL. */
    {
        const ari_module_descriptor_t *descs[10];
        int dcount = 0;
        char health_report[256];
        ari_valid_result_t vrc;

        ari_descriptor_init(&e->desc_arivular, ARI_MODULE_ARIVULAR,
                            ARIVULAR_VERSION);
        e->desc_arivular.capabilities = ARI_CAP_NORMALIZE_TEXT;
        e->desc_arivular.compat_flags =
            ARI_COMPAT_GENERATION_AWARE | ARI_COMPAT_THREAD_SAFE;
        ari_descriptor_finalize(&e->desc_arivular);

        descs[dcount++] = &e->desc_arivular;
        if (e->desc_sorkuvai.magic  == ARI_CONTRACT_MAGIC)
            descs[dcount++] = &e->desc_sorkuvai;
        if (e->desc_porool.magic    == ARI_CONTRACT_MAGIC)
            descs[dcount++] = &e->desc_porool;
        if (e->desc_madhiporool.magic == ARI_CONTRACT_MAGIC)
            descs[dcount++] = &e->desc_madhiporool;
        if (e->desc_aarivaalan.magic == ARI_CONTRACT_MAGIC)
            descs[dcount++] = &e->desc_aarivaalan;
        /* AI-04: KANNIPPU now included in health check coverage. */
        if (e->desc_kannippu.magic  == ARI_CONTRACT_MAGIC)
            descs[dcount++] = &e->desc_kannippu;
        /* AI-05: THARAVU now included in health check coverage. */
        if (e->desc_tharavu.magic   == ARI_CONTRACT_MAGIC)
            descs[dcount++] = &e->desc_tharavu;
        /* R40: SORPAYIR included so semantic consistency is validated. */
        if (e->desc_sorpayir.magic  == ARI_CONTRACT_MAGIC)
            descs[dcount++] = &e->desc_sorpayir;
        if (e->desc_sorporool.magic   == ARI_CONTRACT_MAGIC)
            descs[dcount++] = &e->desc_sorporool;
        if (e->desc_arivuporool.magic == ARI_CONTRACT_MAGIC)
            descs[dcount++] = &e->desc_arivuporool;

        vrc = ari_obs_health_check(e->obs, descs, dcount,
                                   health_report, (int)sizeof(health_report));
        if (vrc != ARI_VALID_OK)
            ARI_LOG_E("core", "ecosystem health: %s", health_report);
        else
            ARI_LOG_I("core", "ecosystem health: %s", health_report);
    }

    /* R11: Init-time descriptor integrity sweep.
     * Verify every populated descriptor before the engine enters READY.
     * A corrupt or unsigned descriptor prevents reaching initialized==1. */
    {
        const ari_module_descriptor_t *all_descs[10];
        int nd = 0, di;
        all_descs[nd++] = &e->desc_arivular;
        if (e->desc_sorkuvai.magic    == ARI_CONTRACT_MAGIC) all_descs[nd++] = &e->desc_sorkuvai;
        if (e->desc_porool.magic      == ARI_CONTRACT_MAGIC) all_descs[nd++] = &e->desc_porool;
        if (e->desc_madhiporool.magic == ARI_CONTRACT_MAGIC) all_descs[nd++] = &e->desc_madhiporool;
        if (e->desc_aarivaalan.magic  == ARI_CONTRACT_MAGIC) all_descs[nd++] = &e->desc_aarivaalan;
        if (e->desc_kannippu.magic    == ARI_CONTRACT_MAGIC) all_descs[nd++] = &e->desc_kannippu;
        if (e->desc_tharavu.magic     == ARI_CONTRACT_MAGIC) all_descs[nd++] = &e->desc_tharavu;
        if (e->desc_sorpayir.magic    == ARI_CONTRACT_MAGIC) all_descs[nd++] = &e->desc_sorpayir;
        if (e->desc_sorporool.magic   == ARI_CONTRACT_MAGIC) all_descs[nd++] = &e->desc_sorporool;
        if (e->desc_arivuporool.magic == ARI_CONTRACT_MAGIC) all_descs[nd++] = &e->desc_arivuporool;
        for (di = 0; di < nd; di++) {
            int vrc = ari_descriptor_verify(all_descs[di]);
            if (vrc != ARI_OK) {
                ARI_LOG_E("core", "R11: descriptor CRC32 verify failed for %s (code %d) — "
                          "engine cannot enter READY state",
                          all_descs[di]->module_name, vrc);
                arivular_destroy(e);
                ari_set_last_error("descriptor integrity check failed at init");
                ARI_CREATE_UNLOCK();
                return NULL;
            }
        }
    }

    /* Initialize cognitive modules. */
    ari_reasoning_init(e->reasoning);
    ari_reasoning_set_policy(e->reasoning, &cfg.policy);


    ari_planner_init(e->planner, cfg.max_output_chars);
    ari_generator_init(e->generator);
    ari_generator_set_policy(e->generator, &cfg.policy);

    /* Apply context query defaults. */
    {
        ari_ctx_query_params_t p;
        p.top_k     = cfg.ctx_top_k;
        p.max_chars = cfg.max_output_chars;
        p.min_score = cfg.ctx_min_score;
        p.target    = cfg.context_target ? cfg.context_target : ARI_DEFAULT_CTX_TARGET;
        ari_ctx_set_defaults(e->context, &p);
    }

    e->initialized = 1;

    /* R7: release the process-wide creation mutex.  The engine is now
     * initialized; the mutex must not be held during any per-request operation. */
    ARI_CREATE_UNLOCK();

#ifdef _WIN32
    ARI_LOG_I("core", "create_guard: CRITICAL_SECTION");
#else
    ARI_LOG_I("core", "create_guard: pthread_mutex");
#endif

    ARI_LOG_I("core",
              "engine ready — tharavu=%s sorpayir=%s vocab=%s ctx=%s "
              "kanippu=%s madhiporool=%s aarivaalan=%s sorporool=%s "
              "arivuporool=%s health_coverage=%d/10",
              ari_tharavu_is_ready(e->tharavu)        ? "ok" : "stub",
              ari_sorpayir_is_ready(e->sorpayir)      ? "ok" : "inactive",
              ari_vocab_is_ready(e->vocab)             ? "ok" : "degraded",
              ari_ctx_is_ready(e->context)             ? "ok" : "degraded",
              ari_vocab_has_kanippu(e->vocab)          ? "ok" : "builtin",
              ari_mp_is_ready(e->madhiporool)          ? "ok" : "stub",
              ari_aav_is_ready(e->aarivaalan)          ? "ok" : "stub",
              ari_sp_is_ready(e->sorporool)            ? "ok" : "stub",
              !cfg.avp_domain_graph                    ? "off"      :
              e->avp_ready                             ? "ok"       : "degraded",
              1  /* ARIVULAR always counted */
              + (e->desc_sorkuvai.magic    == ARI_CONTRACT_MAGIC ? 1 : 0)
              + (e->desc_porool.magic      == ARI_CONTRACT_MAGIC ? 1 : 0)
              + (e->desc_madhiporool.magic == ARI_CONTRACT_MAGIC ? 1 : 0)
              + (e->desc_aarivaalan.magic  == ARI_CONTRACT_MAGIC ? 1 : 0)
              + (e->desc_kannippu.magic    == ARI_CONTRACT_MAGIC ? 1 : 0)
              + (e->desc_tharavu.magic     == ARI_CONTRACT_MAGIC ? 1 : 0)
              + (e->desc_sorpayir.magic    == ARI_CONTRACT_MAGIC ? 1 : 0)
              + (e->desc_sorporool.magic   == ARI_CONTRACT_MAGIC ? 1 : 0)
              + (e->desc_arivuporool.magic == ARI_CONTRACT_MAGIC ? 1 : 0));
    return e;
}

/* ── Engine destruction ──────────────────────────────────────────────────── */
ARI_API void ARI_CALL arivular_destroy(arivular_engine_t *e) {
    if (!e) return;

    /* R7: hold the creation-path mutex for the full teardown so a concurrent
     * arivular_create() cannot interleave with cleanup or counter decrement.
     * CRITICAL_SECTION is recursive, so this is safe when destroy is called
     * from within arivular_create() error paths while the lock is already held
     * by the same thread. */
    ARI_CREATE_LOCK();

    /* Emit shutdown events before tearing down external modules. */
    if (e->obs) {
        if (e->desc_sorkuvai.magic == ARI_CONTRACT_MAGIC)
            ari_obs_emit(e->obs, ARI_EVT_MODULE_SHUTDOWN, ARI_MODULE_SORKUVAI,
                         ari_gen_current(e->gen_registry, ARI_MODULE_SORKUVAI),
                         "Sorkuvai shutting down");
        if (e->desc_porool.magic == ARI_CONTRACT_MAGIC)
            ari_obs_emit(e->obs, ARI_EVT_MODULE_SHUTDOWN, ARI_MODULE_POROOL,
                         ari_gen_current(e->gen_registry, ARI_MODULE_POROOL),
                         "Porool shutting down");
        if (e->desc_aarivaalan.magic == ARI_CONTRACT_MAGIC)
            ari_obs_emit(e->obs, ARI_EVT_MODULE_SHUTDOWN, "AARIVAALAN",
                         ari_gen_current(e->gen_registry, "AARIVAALAN"),
                         "AARIVAALAN shutting down");
        if (e->desc_kannippu.magic == ARI_CONTRACT_MAGIC)
            ari_obs_emit(e->obs, ARI_EVT_MODULE_SHUTDOWN, ARI_MODULE_KANIPPU,
                         ari_gen_current(e->gen_registry, ARI_MODULE_KANIPPU),
                         "KANNIPPU shutting down");
        if (e->desc_tharavu.magic == ARI_CONTRACT_MAGIC)
            ari_obs_emit(e->obs, ARI_EVT_MODULE_SHUTDOWN, ARI_MODULE_THARAVU,
                         ari_gen_current(e->gen_registry, ARI_MODULE_THARAVU),
                         "THARAVU shutting down");
        ari_obs_emit(e->obs, ARI_EVT_MODULE_SHUTDOWN, ARI_MODULE_ARIVULAR,
                     ARI_GENERATION_INVALID, "Arivular engine shutting down");
    }

    /* Shutdown Sorkuvai, Porool, and SORPAYIR before THARAVU. */
    if (e->vocab) {
        ari_vocab_cleanup(e->vocab);
        ari_vocab_destroy(e->vocab);
    }
    if (e->context) {
        ari_ctx_cleanup(e->context);
        ari_ctx_destroy(e->context);
    }
    if (e->sorpayir) {
        ari_sorpayir_cleanup(e->sorpayir);
        ari_sorpayir_destroy(e->sorpayir);
    }

    /* MADHIPOROOL: destroy before THARAVU. */
    if (e->madhiporool) {
        ari_mp_cleanup(e->madhiporool);
        ari_mp_destroy(e->madhiporool);
    }

    /* AARIVAALAN: stateless relative to THARAVU — destroy after MADHIPOROOL. */
    if (e->aarivaalan) {
        ari_aav_cleanup(e->aarivaalan);
        ari_aav_destroy(e->aarivaalan);
    }

    /* SORPOROOL: destroy after AARIVAALAN; before THARAVU (it holds a THARAVU ref). */
    if (e->sorporool) {
        ari_sp_cleanup(e->sorporool);
        ari_sp_destroy(e->sorporool);
    }

    /* ARIVUPOROOL: destroy after SORPOROOL; before THARAVU (holds vocab handle). */
    if (e->arivuporool) {
        ari_avp_cleanup(e->arivuporool);
        ari_avp_destroy(e->arivuporool);
    }

    /* THARAVU last among external layers. */
    if (e->tharavu) {
        ari_tharavu_cleanup(e->tharavu);
        ari_tharavu_destroy(e->tharavu);
    }

    /* Destroy remaining subsystem structs. */
    ari_transform_destroy(e->transform);
    ari_reasoning_destroy(e->reasoning);
    ari_planner_destroy  (e->planner);
    ari_generator_destroy(e->generator);
    ari_scheduler_destroy(e->scheduler);

    /* Release contract subsystem (heap-allocated, independent of arenas). */
    ari_obs_destroy(e->obs);
    e->obs = NULL;
    ari_gen_registry_destroy(e->gen_registry);
    e->gen_registry = NULL;

    /* Release arenas last. */
    ari_arena_destroy(e->session_arena);
    ari_arena_destroy(e->persist_arena);  /* e is on persist_arena, freed here */

    ARI_LOG_I("core", "engine destroyed");
    atomic_fetch_sub_explicit(&s_engine_count, 1, memory_order_release);
    ARI_CREATE_UNLOCK();
}

/* ── Pipeline execution ──────────────────────────────────────────────────── */
ARI_API int ARI_CALL arivular_process(arivular_engine_t   *e,
                                       const char          *input_utf8,
                                       char                *output_utf8,
                                       int                  output_cap,
                                       ari_response_meta_t *meta) {
    if (!e || !e->initialized) {
        ari_set_last_error("engine not initialized");
        return ARI_ERR_INIT;
    }
    if (!input_utf8 || input_utf8[0] == '\0') {
        ari_set_last_error("empty input");
        return ARI_ERR_INPUT;
    }
    if (!output_utf8 || output_cap <= 1) {
        ari_set_last_error("invalid output buffer");
        return ARI_ERR_CAPACITY;
    }

    /* R16: Reject inputs exceeding ARI_MAX_INPUT_LEN before any arena
     * allocation or pipeline step.  This closes the unbounded-input
     * session-arena consumption risk regardless of input size. */
    if ((int)strlen(input_utf8) > ARI_MAX_INPUT_LEN) {
        ari_set_last_error("input exceeds maximum allowed length");
        return ARI_ERR_INPUT_TOO_LONG;
    }

    output_utf8[0] = '\0';

    /* Reset session arena for this request. */
    ari_arena_reset(e->session_arena);

    /* SORPOROOL session result — initialised to degraded (ok=0).
     * Populated after Stage 4 and consulted at every exit path for meta fill. */
    ari_sp_session_result_t sp_result;
    memset(&sp_result, 0, sizeof(sp_result));
    int sorporool_active = 0;

    /* Begin pipeline trace. */
    ari_pipeline_trace_t trace;
    ari_sched_begin(e->scheduler, &trace);

    /* ── Step 1: Language Detection ──────────────────────────────────── */
    ari_sched_step_begin(e->scheduler, &trace, ARI_STEP_LANG_DETECT);
    ari_lang_detection_t lang_det;
    ari_lang_detect(input_utf8, -1, &lang_det);
    ari_sched_step_end(e->scheduler, &trace, ARI_STEP_LANG_DETECT, 0,
                       lang_det.primary.lang_code);

    const char *lang_code = lang_det.primary.lang_code;

    /* ── Step 2: Text Normalization ──────────────────────────────────── */
    ari_sched_step_begin(e->scheduler, &trace, ARI_STEP_TRANSFORM);
    ari_transform_result_t tx_result;
    ari_transform_apply(e->transform, input_utf8, -1,
                        ARI_TRANSFORM_NORMALIZE, lang_code,
                        &tx_result, e->session_arena);
    const char *normalized = (tx_result.text && tx_result.text[0])
                              ? tx_result.text : input_utf8;
    ari_sched_step_end(e->scheduler, &trace, ARI_STEP_TRANSFORM, 0, NULL);

    /* ── AD-W01: AARIVAALAN per-request vocabulary normalization ─────────── *
     * Applies canonical-form replacement to each whitespace-delimited token. *
     * Runs after Step 2 so the transformation coordinator's output is base.  *
     * Non-fatal: on unavailability or failure normalized pointer is unchanged.*/
    if (ari_aav_is_ready(e->aarivaalan)) {
        char *aav_buf = (char *)ari_arena_alloc(e->session_arena,
                                                 ARI_MAX_INPUT_LEN + 1);
        if (aav_buf &&
            ari_aav_normalize_text(e->aarivaalan, normalized,
                                   aav_buf, ARI_MAX_INPUT_LEN + 1) == 0 &&
            aav_buf[0] != '\0') {
            normalized = aav_buf;
            ARI_LOG_D("core", "AARIVAALAN: vocabulary-normalized %d chars",
                      (int)strlen(aav_buf));
        }
    }

    /* ── Language-routed vocabulary selection ─────────────────────────────
     * Switch the active SORKUVAI table to <prefix>.<lang-suffix> so embeddings
     * use the detected language's vocabulary (general.english, general.tamil…).
     * No-op when already loaded; non-fatal on failure (keeps current table). */
    {
        char want_vocab[128];
        snprintf(want_vocab, sizeof(want_vocab), "%s.%s",
                 e->vocab_prefix, ari_lang_vocab_suffix(lang_code));
        ari_vocab_select(e->vocab, want_vocab);
    }

    /* ── Step 3: Vocabulary Processing ───────────────────────────────── */
    ari_sched_step_begin(e->scheduler, &trace, ARI_STEP_VOCAB_PROCESS);
    ari_vocab_result_t vocab_result;
    int vocab_rc = ari_vocab_process(e->vocab, normalized,
                                     &vocab_result, e->session_arena);
    ari_sched_step_end(e->scheduler, &trace, ARI_STEP_VOCAB_PROCESS,
                       vocab_rc, vocab_result.valid ? "ok" : "degraded");

    /* ── Step 4: Context Retrieval ───────────────────────────────────── */

    /* Dimension safety gate: if Sorkuvai produced a vector but Porool was built
     * with a different dimension, passing the wrong vector causes silent
     * undefined behaviour inside cosine similarity.  Detect and recover here
     * by falling back to text-based embedding rather than propagating garbage. */
    if (vocab_result.valid && vocab_result.vector_dim > 0 &&
        e->desc_porool.magic == ARI_CONTRACT_MAGIC &&
        e->desc_porool.vector_dimension > 0 &&
        vocab_result.vector_dim != (int)e->desc_porool.vector_dimension) {
        char dim_msg[256];
        snprintf(dim_msg, sizeof(dim_msg),
                 "Sorkuvai dim=%d vs Porool dim=%u — discarding pre-computed vector,"
                 " falling back to Porool text embed",
                 vocab_result.vector_dim, e->desc_porool.vector_dimension);
        ARI_LOG_E("core", "%s", dim_msg);
        ari_obs_emit(e->obs, ARI_EVT_DIMENSION_MISMATCH,
                     ARI_MODULE_SORKUVAI, 0, dim_msg);
        vocab_result.valid        = 0;
        vocab_result.query_vector = NULL;
        vocab_result.vector_dim   = 0;
    }

    /* Lane A: KANNIPPU transformer encode — attended sequence vector
     * for semantically richer POROOL query (kn_result.ok==0 = degraded) */
    ari_kn_encode_result_t kn_result;
    memset(&kn_result, 0, sizeof(kn_result));
    if (vocab_result.valid && vocab_result.token_count > 0) {
        ari_vocab_kn_encode(e->vocab,
                             vocab_result.token_ids,
                             vocab_result.token_count,
                             e->session_arena,
                             &kn_result);
        if (kn_result.ok)
            ARI_LOG_D("core", "KANNIPPU lane: attended %d tokens dim=%d",
                      kn_result.token_count, kn_result.dim);
    }

    /* ── ARIVUPOROOL enrichment — domain knowledge injection ────────────── */
    /* Runs after KANNIPPU lane-a (token_ids available), before POROOL step4. */
    char avp_sexp[1024];
    avp_sexp[0] = '\0';
    if (e->avp_ready) {
        ari_avp_enrich(e,
                       vocab_result.token_ids,
                       vocab_result.token_count,
                       normalized,
                       avp_sexp,
                       sizeof(avp_sexp));
    }

    /* POROOL retrieval uses the plain SORKUVAI mean-pool vector (retrieval_vector)
     * because ingested chunks are also embedded with plain SORKUVAI.
     * KANNIPPU's attended_sequence is used for SORPOROOL/reasoning but NOT for
     * chunk retrieval to avoid vector-space mismatch with stored embeddings. */
    float *porool_query_vec = vocab_result.valid ? vocab_result.retrieval_vector : NULL;
    int    porool_query_dim = vocab_result.valid ? vocab_result.vector_dim : 0;
    /* kn_result is passed to ari_sp_process_session (SORPOROOL lane) below */

    ari_sched_step_begin(e->scheduler, &trace, ARI_STEP_CTX_RETRIEVE);
    ari_ctx_result_t ctx_result;
    ari_ctx_query_params_t ctx_params = {
        .top_k     = e->config.ctx_top_k,
        .max_chars = e->config.max_output_chars,
        .min_score = e->config.ctx_min_score,
        .target    = e->config.context_target
                     ? e->config.context_target : ARI_DEFAULT_CTX_TARGET
    };
    /* Prepend ARIVUPOROOL domain-knowledge enrichment to the POROOL query text
     * when enrichment was produced.  The S-expression signals domain context
     * to the keyword-based retrieval index without altering the query vector. */
    const char *porool_query_text = normalized;
    char *enriched_query = NULL;
    if (avp_sexp[0] != '\0' && vocab_result.valid) {
        size_t norm_len = strlen(normalized);
        size_t sexp_len = strlen(avp_sexp);
        enriched_query = (char *)ari_arena_alloc(e->session_arena,
                                                  norm_len + sexp_len + 2);
        if (enriched_query) {
            memcpy(enriched_query, normalized, norm_len);
            enriched_query[norm_len] = ' ';
            memcpy(enriched_query + norm_len + 1, avp_sexp, sexp_len + 1);
            porool_query_text = enriched_query;
            ARI_LOG_D("arivuporool", "domain-knowledge sexp injected (%d bytes)", (int)sexp_len);
        }
    }
    /* Attention-weighted vector (Lane A) or mean-pooled fallback for POROOL. */
    ari_ctx_query(e->context, porool_query_text,
                  porool_query_vec,
                  porool_query_dim,
                  &ctx_params, &ctx_result, e->session_arena);
    ari_sched_step_end(e->scheduler, &trace, ARI_STEP_CTX_RETRIEVE, 0,
                       ctx_result.valid ? "ok" : "degraded");

    /* Informational evidence quality check — WARN logged for observability. */
    if (ctx_result.valid) {
        ari_mp_report_t ev_report;
        ari_mp_validate_context(e->madhiporool, &ctx_result,
                                e->config.ctx_min_score, e->config.ctx_top_k,
                                &ev_report);
        if (ev_report.verdict >= ARI_MP_WARN)
            ARI_LOG_D("core", "ctx evidence: %s", ev_report.reason);
    }

    /* ── SORPOROOL — Cognitive State Pipeline ────────────────────────── */
    if (ari_sp_is_ready(e->sorporool)) {
        sp_result = ari_sp_process_session(
            e,
            normalized,
            &kn_result,
            &ctx_result,
            e->config.session_id[0] ? e->config.session_id : NULL
        );
        sorporool_active = sp_result.ok;
        if (!sp_result.ok)
            ARI_LOG_W("core",
                      "SORPOROOL degraded (stage_health=%d/%d/%d): %s — "
                      "continuing without cognitive state enrichment",
                      sp_result.stage_health[0],
                      sp_result.stage_health[1],
                      sp_result.stage_health[2],
                      sp_result.cognitive_state.reason[0]
                          ? sp_result.cognitive_state.reason : "unknown");
    }

    /* ── Step 5: Reasoning ───────────────────────────────────────────── */
    ari_sched_step_begin(e->scheduler, &trace, ARI_STEP_REASON);
    ari_reasoning_result_t reason;
    int reason_rc = ari_reasoning_analyze(e->reasoning, input_utf8,
                                           lang_code, &ctx_result, &reason);
    if (reason_rc != 0) {
        ari_sched_step_end(e->scheduler, &trace, ARI_STEP_REASON,
                           ARI_ERR_REASON, "failed");
        ari_sched_end(e->scheduler, &trace);
        ari_set_last_error("reasoning step failed");
        return ARI_ERR_REASON;
    }
    ari_sched_step_end(e->scheduler, &trace, ARI_STEP_REASON, 0,
                       reason.intent_label);

    /* ── SORPOROOL cognitive state biases ────────────────────────────── */
    if (sorporool_active) {
        const sp_cognitive_state_t *cs = &sp_result.cognitive_state;

        /* Contradictions erode strategy confidence */
        if (cs->contradiction_count > 0 &&
            e->config.policy.contradiction_strategy_weight > 0.0f) {
            float penalty = (float)cs->contradiction_count
                            * e->config.policy.contradiction_strategy_weight;
            if (penalty > 0.5f) penalty = 0.5f;
            reason.strategy_confidence -= penalty;
            if (reason.strategy_confidence < 0.0f) reason.strategy_confidence = 0.0f;
        }

        /* Blocked workflow steps bias toward CLARIFY */
        if (cs->steps_blocked > 0 &&
            e->config.policy.workflow_block_strategy_weight > 0.0f &&
            reason.strategy != ARI_STRATEGY_ESCALATE) {
            float w = e->config.policy.workflow_block_strategy_weight;
            reason.strategy_confidence -= w * (float)cs->steps_blocked;
            if (reason.strategy_confidence < 0.0f) reason.strategy_confidence = 0.0f;
            if (reason.strategy_confidence < 0.40f)
                reason.strategy = ARI_STRATEGY_CLARIFY;
        }

        /* Policy violations escalate */
        if (cs->policy_violations >= (unsigned)e->config.policy.contradiction_escalate_threshold &&
            reason.strategy != ARI_STRATEGY_ESCALATE)
            reason.strategy = ARI_STRATEGY_ESCALATE;
    }

    /* ── Correction loop: relax retrieval threshold once before ESCALATE ── */
    {
        ari_mp_budget_t mp_budget;
        ari_mp_budget_init(&mp_budget, ARI_MAX_PROCESS_RETRIES);

        if (reason.strategy == ARI_STRATEGY_ESCALATE &&
            vocab_result.valid && vocab_result.token_count > 0 &&
            e->config.ctx_min_score > 0.05f) {

            /* Gate: enforce bounds before attempting the retry (R18 + budget). */
            ari_mp_report_t bounds_report;
            int allow = ari_mp_enforce_bounds(e->madhiporool, &mp_budget,
                                               ari_ctx_is_ready(e->context),
                                               &bounds_report);
            if (allow != 0) {
                ARI_LOG_D("core", "correction blocked: %s", bounds_report.reason);
            } else {
                ari_mp_budget_consume(&mp_budget);

                ari_ctx_query_params_t relaxed = ctx_params;
                relaxed.min_score = e->config.ctx_min_score * 0.5f;

                ari_ctx_result_t retry_ctx;
                ari_ctx_query(e->context, normalized,
                              vocab_result.valid ? vocab_result.query_vector : NULL,
                              vocab_result.valid ? vocab_result.vector_dim   : 0,
                              &relaxed, &retry_ctx, e->session_arena);

                /* Validate recovery safety and benefit. */
                ari_mp_report_t rec_report;
                ari_mp_verdict_t rv = ari_mp_validate_recovery(
                    e->madhiporool, &mp_budget,
                    &ctx_result, &retry_ctx,
                    relaxed.min_score, e->config.ctx_min_score,
                    &rec_report);

                if (rv == ARI_MP_REJECT) {
                    ARI_LOG_W("core", "correction recovery rejected: %s",
                              rec_report.reason);
                } else {
                    if (retry_ctx.valid && retry_ctx.top_score > ctx_result.top_score) {
                        ari_strategy_t prior_strategy = reason.strategy;
                        int accept_retry = 1;

                        /* R47: validate updated context evidence (informational). */
                        {
                            ari_mp_report_t ctx_ev_report;
                            ari_mp_verdict_t cev = ari_mp_validate_context(
                                e->madhiporool, &retry_ctx,
                                relaxed.min_score, e->config.ctx_top_k,
                                &ctx_ev_report);
                            if (cev >= ARI_MP_WARN)
                                ARI_LOG_D("core",
                                          "R47: retry context evidence: %s",
                                          ctx_ev_report.reason);
                        }

                        /* Re-reason with the retry context. */
                        ari_reasoning_result_t try_reason = reason;
                        ari_reasoning_analyze(e->reasoning, input_utf8,
                                              lang_code, &retry_ctx,
                                              &try_reason);

                        /* R47: speculative plan validation — REJECT treats this
                         * retry as budget-exhausted and discards the correction. */
                        {
                            ari_plan_t try_plan;
                            if (ari_planner_plan(e->planner, &try_reason,
                                                  &retry_ctx, lang_code,
                                                  &try_plan) == 0) {
                                ari_mp_report_t plan_report;
                                ari_mp_verdict_t pv = ari_mp_validate_plan(
                                    e->madhiporool, &try_plan,
                                    &retry_ctx, &plan_report);
                                if (pv == ARI_MP_REJECT) {
                                    ARI_LOG_W("core",
                                              "R47: correction plan rejected — "
                                              "treating as "
                                              "ARI_MAX_PROCESS_RETRIES "
                                              "exhausted: %s",
                                              plan_report.reason);
                                    accept_retry = 0;
                                }
                            }
                        }

                        if (accept_retry) {
                            float prev_top = ctx_result.top_score;
                            ctx_result = retry_ctx;
                            reason     = try_reason;

                            /* R47: trace and emit any strategy change. */
                            if (reason.strategy != prior_strategy) {
                                char bump_msg[128];
                                snprintf(bump_msg, sizeof(bump_msg),
                                         "correction loop: strategy %s → %s",
                                         ari_strategy_name(prior_strategy),
                                         ari_strategy_name(reason.strategy));
                                ARI_LOG_I("core", "%s", bump_msg);
                                ari_obs_emit(e->obs, ARI_EVT_GENERATION_BUMP,
                                             ARI_MODULE_ARIVULAR,
                                             ARI_GENERATION_INITIAL,
                                             bump_msg);
                            } else {
                                ARI_LOG_D("core",
                                          "correction: relaxed %.2f→%.2f "
                                          "top_score %.3f→%.3f",
                                          e->config.ctx_min_score,
                                          relaxed.min_score,
                                          prev_top, ctx_result.top_score);
                            }
                        }
                    }
                    if (rv == ARI_MP_WARN)
                        ARI_LOG_D("core", "correction recovery warn: %s",
                                  rec_report.reason);
                }
            }
        }
    }

    /* ── R46: CLARIFY — ambiguous intent, request more context ─────────── */
    if (reason.strategy == ARI_STRATEGY_CLARIFY) {
        ari_obs_emit(e->obs, ARI_EVT_STRATEGY_CLARIFY,
                     ARI_MODULE_ARIVULAR, ARI_GENERATION_INITIAL,
                     "intent ambiguous — requesting clarification");
        int clar_n = ari_generator_generate_clarify(e->generator,
                                                     lang_code,
                                                     output_utf8,
                                                     output_cap);
        if (clar_n < 0) clar_n = 0;
        ari_sched_end(e->scheduler, &trace);
        {
            ari_session_entry_t *h = &e->session_history[e->session_history_head];
            strncpy(h->query,    input_utf8,           sizeof(h->query)    - 1);
            strncpy(h->intent,   reason.intent_label,  sizeof(h->intent)   - 1);
            strncpy(h->strategy, "clarify",            sizeof(h->strategy) - 1);
            h->query   [sizeof(h->query)    - 1] = '\0';
            h->intent  [sizeof(h->intent)   - 1] = '\0';
            h->strategy[sizeof(h->strategy) - 1] = '\0';
            h->top_score  = ctx_result.top_score;
            h->latency_us = (long)trace.total_us;
            e->session_history_head = (e->session_history_head + 1)
                                      % ARI_SESSION_HISTORY_DEPTH;
            if (e->session_history_count < ARI_SESSION_HISTORY_DEPTH)
                e->session_history_count++;
        }
        e->total_requests++;
        e->total_latency_us += (double)trace.total_us;
        if (meta) {
            memset(meta, 0, sizeof(*meta));
            strncpy(meta->lang_code, lang_det.primary.lang_code,
                    sizeof(meta->lang_code) - 1);
            strncpy(meta->script,    lang_det.primary.script_name,
                    sizeof(meta->script) - 1);
            meta->lang_confidence = lang_det.primary.confidence;
            strncpy(meta->intent,   reason.intent_label,
                    sizeof(meta->intent) - 1);
            strncpy(meta->strategy, reason.strategy_label,
                    sizeof(meta->strategy) - 1);
            meta->response_chars       = clar_n;
            meta->total_us             = (long)trace.total_us;
            strncpy(meta->ambiguity_class, "intent_ambiguous",
                    sizeof(meta->ambiguity_class) - 1);
            /* AR-04 FIX 2026-05-29 — fields absent from CLARIFY path */
            meta->context_score        = ctx_result.top_score;
            meta->context_chunks       = ctx_result.chunk_count;
            meta->response_confidence  = reason.strategy_confidence;
            meta->used_retrieval       = (ctx_result.chunk_count > 0) ? 1 : 0;
            meta->sorporool_active     = sorporool_active;
            if (sorporool_active && sp_result.session_id[0])
                strncpy(meta->session_id, sp_result.session_id,
                        sizeof(meta->session_id) - 1);
            for (int i = 0; i < ARI_STEP_COUNT && i < 7; i++)
                meta->step_us[i] = (long)trace.steps[i].duration_us;
        }
        ARI_LOG_D("core", "clarify response — %d bytes", clar_n);
        return clar_n;
    }

    /* ── Tool dispatch: attempt registered tools before ESCALATE ────────── */
    if (reason.strategy == ARI_STRATEGY_ESCALATE &&
        e->tool_registry.count > 0) {
        /* R42: pass normalized text (post-Step-2), not raw input_utf8. */
        ari_obs_emit(e->obs, ARI_EVT_TOOL_DISPATCH_START,
                     ARI_MODULE_ARIVULAR, ARI_GENERATION_INITIAL,
                     normalized);
        char tool_out[ARI_DEFAULT_MAX_CHARS];
        int  tool_n = ari_tool_dispatch(&e->tool_registry, normalized,
                                         tool_out, (int)sizeof(tool_out));
        if (tool_n > 0) {
            /* R43: route tool output through governance before writing. */
            int tool_approved = 1;
            {
                ari_plan_t      tool_plan;
                ari_mp_report_t tool_report;
                if (ari_planner_plan(e->planner, &reason, &ctx_result,
                                     lang_code, &tool_plan) == 0) {
                    ari_mp_verdict_t tv =
                        ari_mp_validate_plan(e->madhiporool,
                                             &tool_plan, &ctx_result,
                                             &tool_report);
                    if (tv == ARI_MP_REJECT) {
                        ARI_LOG_W("core",
                                  "tool output rejected by governance: %s",
                                  tool_report.reason);
                        ari_obs_emit(e->obs, ARI_EVT_TOOL_DISPATCH_REJECT,
                                     ARI_MODULE_ARIVULAR,
                                     ARI_GENERATION_INITIAL,
                                     tool_report.reason);
                        tool_approved = 0;
                    } else if (tv == ARI_MP_WARN) {
                        ARI_LOG_D("core", "tool governance warn: %s",
                                  tool_report.reason);
                    }
                }
            }

            if (tool_approved) {
                /* R45: confidence from MADHIPOROOL on tool exit path. */
                ari_mp_conf_t tool_conf;
                ari_mp_evaluate_confidence(e->madhiporool, &reason,
                                            &ctx_result,
                                            sorporool_active ? &sp_result.mp_evidence : NULL,
                                            &tool_conf);
                float tool_response_conf = (tool_conf.total > 0.0f)
                                            ? tool_conf.total : 0.55f;

                ari_obs_emit(e->obs, ARI_EVT_TOOL_DISPATCH_RESULT,
                             ARI_MODULE_ARIVULAR, ARI_GENERATION_INITIAL,
                             normalized);
                int copy = (tool_n < output_cap - 1) ? tool_n : output_cap - 1;
                memcpy(output_utf8, tool_out, (size_t)copy);
                output_utf8[copy] = '\0';

                ari_sched_end(e->scheduler, &trace);

                {
                    ari_session_entry_t *h =
                        &e->session_history[e->session_history_head];
                    strncpy(h->query,    input_utf8,
                            sizeof(h->query)    - 1);
                    strncpy(h->intent,   reason.intent_label,
                            sizeof(h->intent)   - 1);
                    strncpy(h->strategy, "tool",
                            sizeof(h->strategy) - 1);
                    h->query   [sizeof(h->query)    - 1] = '\0';
                    h->intent  [sizeof(h->intent)   - 1] = '\0';
                    h->strategy[sizeof(h->strategy) - 1] = '\0';
                    h->top_score  = ctx_result.top_score;
                    h->latency_us = (long)trace.total_us;
                    e->session_history_head = (e->session_history_head + 1)
                                              % ARI_SESSION_HISTORY_DEPTH;
                    if (e->session_history_count < ARI_SESSION_HISTORY_DEPTH)
                        e->session_history_count++;
                }

                e->total_requests++;
                e->total_latency_us += (double)trace.total_us;

                if (meta) {
                    memset(meta, 0, sizeof(*meta));
                    strncpy(meta->lang_code, lang_det.primary.lang_code,
                            sizeof(meta->lang_code) - 1);
                    strncpy(meta->script,    lang_det.primary.script_name,
                            sizeof(meta->script) - 1);
                    meta->lang_confidence     = lang_det.primary.confidence;
                    strncpy(meta->intent,   reason.intent_label,
                            sizeof(meta->intent) - 1);
                    strncpy(meta->strategy, "tool",
                            sizeof(meta->strategy) - 1);
                    meta->context_score       = ctx_result.top_score;
                    meta->context_chunks      = ctx_result.chunk_count;
                    meta->response_confidence = tool_response_conf;
                    meta->response_chars      = copy;
                    meta->used_retrieval      = 0;
                    meta->total_us            = (long)trace.total_us;
                    meta->via_tool_dispatch   = 1;
                    meta->sorporool_active    = sorporool_active;
                    if (sorporool_active && sp_result.session_id[0])
                        strncpy(meta->session_id, sp_result.session_id,
                                sizeof(meta->session_id) - 1);
                }

                ARI_LOG_D("core", "tool dispatch succeeded — %d bytes", copy);
                return copy;
            }
            /* tool_approved == 0: fall through to main pipeline */
        }
    }

    /* ── Step 6: Planning ────────────────────────────────────────────── */
    ari_sched_step_begin(e->scheduler, &trace, ARI_STEP_PLAN);
    ari_plan_t plan;
    int plan_rc = ari_planner_plan(e->planner, &reason, &ctx_result,
                                    lang_code, &plan);
    if (plan_rc != 0) {
        ari_sched_step_end(e->scheduler, &trace, ARI_STEP_PLAN,
                           ARI_ERR_REASON, "failed");
        ari_sched_end(e->scheduler, &trace);
        ari_set_last_error("planning step failed");
        return ARI_ERR_REASON;
    }
    ari_sched_step_end(e->scheduler, &trace, ARI_STEP_PLAN, 0,
                       ari_response_mode_name(plan.mode));

    /* Validate plan workflow integrity — downgrade to ESCALATE on REJECT. */
    {
        ari_mp_report_t plan_report;
        ari_mp_verdict_t pv = ari_mp_validate_plan(e->madhiporool, &plan,
                                                    &ctx_result, &plan_report);
        if (pv == ARI_MP_REJECT) {
            ARI_LOG_W("core", "plan rejected: %s — downgrading to ESCALATE",
                      plan_report.reason);
            plan.mode = ARI_RESPONSE_ERROR;
        } else if (pv == ARI_MP_WARN) {
            ARI_LOG_D("core", "plan warn: %s", plan_report.reason);
        }
    }

    /* ── Step 7: Response Generation ─────────────────────────────────── */
    ari_sched_step_begin(e->scheduler, &trace, ARI_STEP_GENERATE);
    ari_gen_stats_t gen_stats;
    int gen_n = ari_generator_generate(e->generator, input_utf8,
                                        &plan, &reason, &ctx_result,
                                        output_utf8, output_cap, &gen_stats);
    if (gen_n < 0) {
        ari_sched_step_end(e->scheduler, &trace, ARI_STEP_GENERATE,
                           ARI_ERR_GENERATE, "failed");
        ari_sched_end(e->scheduler, &trace);
        ari_set_last_error("generation step failed");
        return ARI_ERR_GENERATE;
    }
    ari_sched_step_end(e->scheduler, &trace, ARI_STEP_GENERATE, 0, NULL);

    /* Inject (cognitive_state ...) into the (ari:plan ...) S-expression output. */
    if (sorporool_active && gen_n > 0 && output_utf8) {
        const sp_cognitive_state_t *cs = &sp_result.cognitive_state;
        char cog_node[384];
        int  cog_len = snprintf(cog_node, sizeof(cog_node),
            " (cognitive_state (session \"%s\") (contradictions %u)"
            " (steps_blocked %u) (policy_violations %u) (step_sequence %lld))",
            cs->session_id[0] ? cs->session_id : sp_result.session_id,
            cs->contradiction_count,
            cs->steps_blocked,
            cs->policy_violations,
            (long long)cs->step_sequence);

        if (cog_len > 0 && (size_t)(gen_n + cog_len + 1) <= output_cap) {
            /* Find the last ')' in the current output and insert before it. */
            char *last_paren = NULL;
            for (int _i = gen_n - 1; _i >= 0; _i--) {
                if (output_utf8[_i] == ')') { last_paren = &output_utf8[_i]; break; }
            }
            if (last_paren) {
                size_t tail_len = (size_t)(gen_n - (int)(last_paren - output_utf8));
                memmove(last_paren + cog_len, last_paren, tail_len);
                memcpy(last_paren, cog_node, (size_t)cog_len);
                gen_n += cog_len;
                output_utf8[gen_n] = '\0';
            }
        }
    }

    /* Inject (domain-knowledge ...) into the plan sexp when ARIVUPOROOL enrichment ran. */
    if (avp_sexp[0] != '\0' && gen_n > 0 && output_utf8) {
        int avp_len = (int)strlen(avp_sexp);
        if ((size_t)(gen_n + avp_len + 2) <= output_cap) {
            char *last_paren = NULL;
            for (int _i = gen_n - 1; _i >= 0; _i--) {
                if (output_utf8[_i] == ')') { last_paren = &output_utf8[_i]; break; }
            }
            if (last_paren) {
                size_t tail_len = (size_t)(gen_n - (int)(last_paren - output_utf8));
                memmove(last_paren + avp_len + 1, last_paren, tail_len);
                last_paren[0] = ' ';
                memcpy(last_paren + 1, avp_sexp, (size_t)avp_len);
                gen_n += avp_len + 1;
                output_utf8[gen_n] = '\0';
            }
        }
    }

    /* R45: wire MADHIPOROOL confidence evaluation after generation. */
    {
        ari_mp_conf_t mp_conf;
        ari_mp_evaluate_confidence(e->madhiporool, &reason, &ctx_result,
                                    sorporool_active ? &sp_result.mp_evidence : NULL,
                                    &mp_conf);
        if (mp_conf.total > 0.0f) {
            ARI_LOG_D("core", "R45: MP confidence=%.3f %s",
                      mp_conf.total, mp_conf.reason);
            gen_stats.response_confidence = mp_conf.total;
        }

        /* Write confidence verdict back to SORPOROOL relationship rows. */
        if (sorporool_active && sp_result.session_id[0])
            ari_mp_sp_writeback(e->madhiporool, sp_result.session_id, &mp_conf,
                                e->sorporool_state_root);
    }

    /* Finalise trace. */
    ari_sched_end(e->scheduler, &trace);

    /* Push completed request into session history ring. */
    {
        ari_session_entry_t *h = &e->session_history[e->session_history_head];
        strncpy(h->query,    input_utf8,            sizeof(h->query)    - 1);
        strncpy(h->intent,   reason.intent_label,   sizeof(h->intent)   - 1);
        strncpy(h->strategy, reason.strategy_label, sizeof(h->strategy) - 1);
        h->query   [sizeof(h->query)    - 1] = '\0';
        h->intent  [sizeof(h->intent)   - 1] = '\0';
        h->strategy[sizeof(h->strategy) - 1] = '\0';
        h->top_score  = ctx_result.top_score;
        h->latency_us = (long)trace.total_us;
        e->session_history_head = (e->session_history_head + 1)
                                  % ARI_SESSION_HISTORY_DEPTH;
        if (e->session_history_count < ARI_SESSION_HISTORY_DEPTH)
            e->session_history_count++;
    }

    /* Update engine stats. */
    e->total_requests++;
    e->total_latency_us += (double)trace.total_us;

    /* Fill meta if requested. */
    if (meta) {
        memset(meta, 0, sizeof(*meta));
        strncpy(meta->lang_code, lang_det.primary.lang_code,
                sizeof(meta->lang_code) - 1);
        strncpy(meta->script,    lang_det.primary.script_name,
                sizeof(meta->script) - 1);
        meta->lang_confidence      = lang_det.primary.confidence;
        strncpy(meta->intent,   reason.intent_label,
                sizeof(meta->intent) - 1);
        strncpy(meta->strategy, reason.strategy_label,
                sizeof(meta->strategy) - 1);
        meta->context_score        = ctx_result.top_score;
        meta->context_chunks       = ctx_result.chunk_count;
        meta->response_confidence  = gen_stats.response_confidence;
        meta->response_chars       = gen_stats.chars_written;
        meta->used_retrieval       = gen_stats.used_context;
        meta->total_us             = (long)trace.total_us;
        meta->sorporool_active     = sorporool_active;
        if (sorporool_active && sp_result.session_id[0])
            strncpy(meta->session_id, sp_result.session_id,
                    sizeof(meta->session_id) - 1);
        for (int i = 0; i < ARI_STEP_COUNT && i < 7; i++)
            meta->step_us[i] = (long)trace.steps[i].duration_us;
    }

    ARI_LOG_D("core", "done req=%ld lang=%s intent=%s chars=%d latency=%lluus",
              e->total_requests, lang_code,
              reason.intent_label, gen_stats.chars_written,
              (unsigned long long)trace.total_us);

    return gen_n;
}

/* ── arivular_process_structured() helpers ───────────────────────────────── */

/* Build a focused retrieval query: user_prompt + key terms from process_context. */
static void ari_build_retrieval_query(const char *user_prompt,
                                       const char *process_context,
                                       char *out, int cap) {
    int pos = 0;
    if (user_prompt)
        pos += snprintf(out + pos, (size_t)(cap - pos), "%s", user_prompt);
    if (process_context && process_context[0] && pos < cap - 2) {
        int take = (int)strlen(process_context);
        if (take > 200) take = 200;
        pos += snprintf(out + pos, (size_t)(cap - pos), " %.*s", take, process_context);
    }
    if (cap > 0) out[cap - 1] = '\0';
}

/* Build enriched SORPOROOL input from user_prompt + plan + previous_steps + doc_sexp. */
static void ari_build_sorporool_input(const char *user_prompt,
                                       const char *plan,
                                       const char *previous_steps,
                                       const char *doc_sexp,
                                       char *out, int cap) {
    int pos = 0;
    if (user_prompt)
        pos += snprintf(out + pos, (size_t)(cap - pos), "%s", user_prompt);
    if (previous_steps && previous_steps[0])
        pos += snprintf(out + pos, (size_t)(cap - pos), " %s", previous_steps);
    if (plan && plan[0])
        pos += snprintf(out + pos, (size_t)(cap - pos), " %s", plan);
    if (doc_sexp && doc_sexp[0])
        pos += snprintf(out + pos, (size_t)(cap - pos), " %s", doc_sexp);
    if (cap > 0) out[cap - 1] = '\0';
}

#ifdef ARIVULAR_WITH_SLM
/* Copy one (chunk ...) node into ctx_result. Returns 1 if added, 0 if not. */
static int ari_ctx_add_chunk_node(slm_node_t *chunk, ari_ctx_result_t *ctx,
                                   ari_arena_t *arena) {
    if (!chunk || ctx->chunk_count >= ARI_CTX_MAX_CHUNKS) return 0;
    const char *text_s  = slm_attr(chunk, "text");
    double      score_d = slm_attr_f(chunk, "score", 0.5);
    const char *src_s   = slm_attr(chunk, "source");
    if (!text_s) return 0;
    ari_ctx_chunk_t *c = &ctx->chunks[ctx->chunk_count];
    memset(c, 0, sizeof(*c));
    c->id    = (uint32_t)(ctx->chunk_count + 1);
    c->score = (float)score_d;
    size_t tl = strlen(text_s) + 1;
    char *tb  = (char *)ari_arena_alloc(arena, tl);
    if (tb) { memcpy(tb, text_s, tl); c->text = tb; }
    if (src_s) {
        size_t sl = strlen(src_s) + 1;
        char *sb  = (char *)ari_arena_alloc(arena, sl);
        if (sb) { memcpy(sb, src_s, sl); c->source = sb; }
    }
    if (c->score > ctx->top_score) ctx->top_score = c->score;
    ctx->chunk_count++;
    return 1;
}

/* Parse (chunk ...) nodes from rag_context S-expression; merge into ctx.
 * Handles two formats:
 *   A) root itself is (chunk ...): treat root as single chunk
 *   B) root is a container: iterate children named "chunk"
 * Returns number of external chunks added. */
static int ari_ctx_merge_rag(const char *rag_sexp,
                               ari_ctx_result_t *ctx,
                               ari_arena_t *arena) {
    if (!rag_sexp || !ctx || ctx->chunk_count >= ARI_CTX_MAX_CHUNKS) return 0;
    slm_node_t *root = slm_parse(rag_sexp);
    if (!root) return 0;
    int added = 0;

    /* Determine if root itself is a (chunk ...) node */
    slm_node_t *head = slm_first_child(root);
    int root_is_chunk = (head && slm_type(head) == SLM_SYMBOL &&
                         strcmp(slm_value(head), "chunk") == 0);

    if (root_is_chunk) {
        /* Format A: root node IS the chunk */
        added += ari_ctx_add_chunk_node(root, ctx, arena);
    } else {
        /* Format B: container — iterate children matching "chunk" */
        slm_node_t *chunk = slm_find(root, "chunk");
        while (chunk && ctx->chunk_count < ARI_CTX_MAX_CHUNKS) {
            added += ari_ctx_add_chunk_node(chunk, ctx, arena);
            chunk = slm_find_next(chunk, "chunk");
        }
    }

    if (ctx->chunk_count > 0) ctx->valid = 1;
    slm_free(root);
    return added;
}
#endif /* ARIVULAR_WITH_SLM */

/* ── arivular_process_structured() — structured multi-part input ─────────── */
ARI_API int ARI_CALL arivular_process_structured(
    arivular_engine_t    *e,
    const char           *system_prompt,
    const char           *user_prompt,
    const char           *plan,
    const char           *previous_steps,
    const char           *process_context,
    const char           *rag_context,
    const char           *document_data,
    int                   document_data_len,
    const char           *tools,
    char                 *output_buf,
    int                   output_cap,
    ari_response_meta_t  *meta)
{
    /* ── Guard checks ────────────────────────────────────────────────────── */
    if (!e || !e->initialized) {
        ari_set_last_error("engine not initialized");
        return ARI_ERR_INIT;
    }
    if (!user_prompt || user_prompt[0] == '\0') {
        ari_set_last_error("user_prompt is required");
        return ARI_ERR_NO_USER_PROMPT;
    }
    if (!output_buf || output_cap <= 1) {
        ari_set_last_error("invalid output buffer");
        return ARI_ERR_CAPACITY;
    }

    /* ── Parameter length validation ─────────────────────────────────────── */
    if (system_prompt  && (int)strlen(system_prompt)  > ARI_MAX_SYSTEM_PROMPT_LEN)  return ARI_ERR_INPUT;
    if ((int)strlen(user_prompt) > ARI_MAX_USER_PROMPT_LEN)                          return ARI_ERR_INPUT;
    if (plan           && (int)strlen(plan)           > ARI_MAX_PLAN_LEN)            return ARI_ERR_INPUT;
    if (previous_steps && (int)strlen(previous_steps) > ARI_MAX_PREVIOUS_STEPS_LEN) return ARI_ERR_INPUT;
    if (process_context&& (int)strlen(process_context)> ARI_MAX_PROCESS_CONTEXT_LEN)return ARI_ERR_INPUT;
    if (rag_context    && (int)strlen(rag_context)    > ARI_MAX_RAG_CONTEXT_LEN)     return ARI_ERR_INPUT;
    int doc_len = document_data_len > 0 ? document_data_len
                  : (document_data ? (int)strlen(document_data) : 0);
    if (doc_len > ARI_MAX_DOCUMENT_DATA_LEN) return ARI_ERR_INPUT;

    output_buf[0] = '\0';
    ari_arena_reset(e->session_arena);

    /* ── Step 1.5: log system_prompt for intent governance ───────────────── */
    if (system_prompt && system_prompt[0]) {
        ARI_LOG_D("core", "structured: system_prompt (%d bytes) — intent governance active",
                  (int)strlen(system_prompt));
    }

    /* SORPOROOL session result — initialised degraded (ok=0). */
    ari_sp_session_result_t sp_result;
    memset(&sp_result, 0, sizeof(sp_result));
    int sorporool_active = 0;

    ari_pipeline_trace_t trace;
    ari_sched_begin(e->scheduler, &trace);

    /* ── Step 1: Language Detection on user_prompt ───────────────────────── */
    ari_sched_step_begin(e->scheduler, &trace, ARI_STEP_LANG_DETECT);
    ari_lang_detection_t lang_det;
    ari_lang_detect(user_prompt, -1, &lang_det);
    ari_sched_step_end(e->scheduler, &trace, ARI_STEP_LANG_DETECT, 0,
                       lang_det.primary.lang_code);
    const char *lang_code = lang_det.primary.lang_code;

    /* ── Step 2: Text Normalization on user_prompt ───────────────────────── */
    ari_sched_step_begin(e->scheduler, &trace, ARI_STEP_TRANSFORM);
    ari_transform_result_t tx_result;
    ari_transform_apply(e->transform, user_prompt, -1,
                        ARI_TRANSFORM_NORMALIZE, lang_code,
                        &tx_result, e->session_arena);
    const char *normalized = (tx_result.text && tx_result.text[0])
                              ? tx_result.text : user_prompt;
    ari_sched_step_end(e->scheduler, &trace, ARI_STEP_TRANSFORM, 0, NULL);

    /* AD-W01: AARIVAALAN per-request normalization */
    if (ari_aav_is_ready(e->aarivaalan)) {
        char *aav_buf = (char *)ari_arena_alloc(e->session_arena,
                                                 ARI_MAX_USER_PROMPT_LEN + 1);
        if (aav_buf &&
            ari_aav_normalize_text(e->aarivaalan, normalized,
                                   aav_buf, ARI_MAX_USER_PROMPT_LEN + 1) == 0 &&
            aav_buf[0] != '\0')
            normalized = aav_buf;
    }

    /* ── Language-routed vocabulary selection (see flat path) ───────────── */
    {
        char want_vocab[128];
        snprintf(want_vocab, sizeof(want_vocab), "%s.%s",
                 e->vocab_prefix, ari_lang_vocab_suffix(lang_code));
        ari_vocab_select(e->vocab, want_vocab);
    }

    /* ── Step 3: Vocabulary Processing on normalized user_prompt ────────── */
    ari_sched_step_begin(e->scheduler, &trace, ARI_STEP_VOCAB_PROCESS);
    ari_vocab_result_t vocab_result;
    int vocab_rc = ari_vocab_process(e->vocab, normalized,
                                     &vocab_result, e->session_arena);
    ari_sched_step_end(e->scheduler, &trace, ARI_STEP_VOCAB_PROCESS,
                       vocab_rc, vocab_result.valid ? "ok" : "degraded");

    /* Dimension safety gate */
    if (vocab_result.valid && vocab_result.vector_dim > 0 &&
        e->desc_porool.magic == ARI_CONTRACT_MAGIC &&
        e->desc_porool.vector_dimension > 0 &&
        vocab_result.vector_dim != (int)e->desc_porool.vector_dimension) {
        vocab_result.valid        = 0;
        vocab_result.query_vector = NULL;
        vocab_result.vector_dim   = 0;
    }

    /* Lane A: KANNIPPU encode user_prompt */
    ari_kn_encode_result_t kn_result;
    memset(&kn_result, 0, sizeof(kn_result));
    if (vocab_result.valid && vocab_result.token_count > 0) {
        ari_vocab_kn_encode(e->vocab,
                             vocab_result.token_ids,
                             vocab_result.token_count,
                             e->session_arena,
                             &kn_result);
    }

    /* ARIVUPOROOL enrichment */
    char avp_sexp[1024];
    avp_sexp[0] = '\0';
    if (e->avp_ready) {
        ari_avp_enrich(e,
                       vocab_result.token_ids,
                       vocab_result.token_count,
                       normalized,
                       avp_sexp,
                       sizeof(avp_sexp));
    }

    /* POROOL uses plain SORKUVAI retrieval_vector */
    float *porool_query_vec = vocab_result.valid ? vocab_result.retrieval_vector : NULL;
    int    porool_query_dim = vocab_result.valid ? vocab_result.vector_dim : 0;

    /* Build focused retrieval query: user_prompt + process_context keywords */
    char retrieval_query[2048];
    ari_build_retrieval_query(normalized, process_context,
                               retrieval_query, (int)sizeof(retrieval_query));

    /* ── Step 4: Context Retrieval ───────────────────────────────────────── */
    ari_sched_step_begin(e->scheduler, &trace, ARI_STEP_CTX_RETRIEVE);
    ari_ctx_result_t ctx_result;
    ari_ctx_query_params_t ctx_params = {
        .top_k     = e->config.ctx_top_k,
        .max_chars = e->config.max_output_chars,
        .min_score = e->config.ctx_min_score,
        .target    = e->config.context_target
                     ? e->config.context_target : ARI_DEFAULT_CTX_TARGET
    };

    /* ARIVUPOROOL enrichment prepend */
    const char *porool_query_text = retrieval_query;
    char *enriched_query = NULL;
    if (avp_sexp[0] != '\0' && vocab_result.valid) {
        size_t rq_len   = strlen(retrieval_query);
        size_t sexp_len = strlen(avp_sexp);
        enriched_query = (char *)ari_arena_alloc(e->session_arena,
                                                  rq_len + sexp_len + 2);
        if (enriched_query) {
            memcpy(enriched_query, retrieval_query, rq_len);
            enriched_query[rq_len] = ' ';
            memcpy(enriched_query + rq_len + 1, avp_sexp, sexp_len + 1);
            porool_query_text = enriched_query;
        }
    }

    /* Always run internal POROOL (queries knowledge/ for domain patterns) */
    ari_ctx_query(e->context, porool_query_text,
                  porool_query_vec, porool_query_dim,
                  &ctx_params, &ctx_result, e->session_arena);

    /* If rag_context provided: parse external chunks and merge with internal results */
    if (rag_context && rag_context[0]) {
#ifdef ARIVULAR_WITH_SLM
        int ext_added = ari_ctx_merge_rag(rag_context, &ctx_result, e->session_arena);
        if (ext_added > 0)
            ARI_LOG_I("core", "structured: merged %d external RAG chunks (total=%d)",
                      ext_added, ctx_result.chunk_count);
#else
        ARI_LOG_W("core", "structured: rag_context provided but SLM not linked — skipped");
#endif
    }

    ari_sched_step_end(e->scheduler, &trace, ARI_STEP_CTX_RETRIEVE, 0,
                       ctx_result.valid ? "ok" : "degraded");

    /* Context evidence quality check */
    if (ctx_result.valid) {
        ari_mp_report_t ev_report;
        ari_mp_validate_context(e->madhiporool, &ctx_result,
                                e->config.ctx_min_score, e->config.ctx_top_k,
                                &ev_report);
        if (ev_report.verdict >= ARI_MP_WARN)
            ARI_LOG_D("core", "structured ctx evidence: %s", ev_report.reason);
    }

    /* ── document_data: parse via ari_sp_parse_doc for SORPOROOL ─────────── */
    char doc_sexp_buf[2048];
    doc_sexp_buf[0] = '\0';
    if (document_data && doc_len > 0 && ari_sp_is_ready(e->sorporool)) {
        ari_sp_parse_result_t parse_result;
        int parse_rc = ari_sp_parse_doc(e->sorporool,
                                         document_data, (size_t)doc_len,
                                         doc_sexp_buf, sizeof(doc_sexp_buf),
                                         &parse_result);
        if (parse_rc == 0)
            ARI_LOG_I("core", "structured: document parsed — type=%s nodes=%u",
                      parse_result.doc_type_label, parse_result.node_count);
        else {
            ARI_LOG_W("core", "structured: ari_sp_parse_doc failed (%d): %s",
                      parse_rc, parse_result.reason);
            doc_sexp_buf[0] = '\0';
        }
    }

    /* ── SORPOROOL — enriched input with plan + previous_steps + doc ─────── */
    if (ari_sp_is_ready(e->sorporool)) {
        char sp_input_buf[4096];
        ari_build_sorporool_input(normalized, plan, previous_steps,
                                   doc_sexp_buf[0] ? doc_sexp_buf : NULL,
                                   sp_input_buf, (int)sizeof(sp_input_buf));
        const char *session_id_str = e->config.session_id[0]
                                     ? e->config.session_id : NULL;
        sp_result = ari_sp_process_session(e, sp_input_buf, &kn_result,
                                            &ctx_result, session_id_str);
        sorporool_active = sp_result.ok;
        if (!sp_result.ok)
            ARI_LOG_W("core",
                      "structured: SORPOROOL degraded (%d/%d/%d): %s",
                      sp_result.stage_health[0],
                      sp_result.stage_health[1],
                      sp_result.stage_health[2],
                      sp_result.cognitive_state.reason[0]
                          ? sp_result.cognitive_state.reason : "unknown");
    }

    /* ── Step 5: Reasoning (user_prompt as primary signal) ───────────────── */
    ari_sched_step_begin(e->scheduler, &trace, ARI_STEP_REASON);
    ari_reasoning_result_t reason;
    int reason_rc = ari_reasoning_analyze(e->reasoning, user_prompt,
                                           lang_code, &ctx_result, &reason);
    if (reason_rc != 0) {
        ari_sched_step_end(e->scheduler, &trace, ARI_STEP_REASON,
                           ARI_ERR_REASON, "failed");
        ari_sched_end(e->scheduler, &trace);
        ari_set_last_error("reasoning step failed");
        return ARI_ERR_REASON;
    }
    ari_sched_step_end(e->scheduler, &trace, ARI_STEP_REASON, 0,
                       reason.intent_label);

    /* system_prompt governance bias: if provided, boost strategy confidence
     * to reflect operator-level intent clarity */
    if (system_prompt && system_prompt[0] && reason.strategy_confidence < 0.70f)
        reason.strategy_confidence = 0.70f;

    /* ── SORPOROOL cognitive state biases ────────────────────────────────── */
    if (sorporool_active) {
        const sp_cognitive_state_t *cs = &sp_result.cognitive_state;
        if (cs->contradiction_count > 0 &&
            e->config.policy.contradiction_strategy_weight > 0.0f) {
            float penalty = (float)cs->contradiction_count
                            * e->config.policy.contradiction_strategy_weight;
            if (penalty > 0.5f) penalty = 0.5f;
            reason.strategy_confidence -= penalty;
            if (reason.strategy_confidence < 0.0f) reason.strategy_confidence = 0.0f;
        }
        if (cs->steps_blocked > 0 &&
            e->config.policy.workflow_block_strategy_weight > 0.0f &&
            reason.strategy != ARI_STRATEGY_ESCALATE) {
            float w = e->config.policy.workflow_block_strategy_weight;
            reason.strategy_confidence -= w * (float)cs->steps_blocked;
            if (reason.strategy_confidence < 0.0f) reason.strategy_confidence = 0.0f;
            if (reason.strategy_confidence < 0.40f)
                reason.strategy = ARI_STRATEGY_CLARIFY;
        }
        if (cs->policy_violations >= (unsigned)e->config.policy.contradiction_escalate_threshold &&
            reason.strategy != ARI_STRATEGY_ESCALATE)
            reason.strategy = ARI_STRATEGY_ESCALATE;
    }

    /* ── Correction loop ─────────────────────────────────────────────────── */
    {
        ari_mp_budget_t mp_budget;
        ari_mp_budget_init(&mp_budget, ARI_MAX_PROCESS_RETRIES);

        if (reason.strategy == ARI_STRATEGY_ESCALATE &&
            vocab_result.valid && vocab_result.token_count > 0 &&
            e->config.ctx_min_score > 0.05f) {

            ari_mp_report_t bounds_report;
            int allow = ari_mp_enforce_bounds(e->madhiporool, &mp_budget,
                                               ari_ctx_is_ready(e->context),
                                               &bounds_report);
            if (allow == 0) {
                ari_mp_budget_consume(&mp_budget);
                ari_ctx_query_params_t relaxed = ctx_params;
                relaxed.min_score = e->config.ctx_min_score * 0.5f;
                ari_ctx_result_t retry_ctx;
                ari_ctx_query(e->context, retrieval_query,
                              porool_query_vec, porool_query_dim,
                              &relaxed, &retry_ctx, e->session_arena);
                /* Merge rag_context into retry if present */
                if (rag_context && rag_context[0]) {
#ifdef ARIVULAR_WITH_SLM
                    ari_ctx_merge_rag(rag_context, &retry_ctx, e->session_arena);
#endif
                }
                ari_mp_report_t rec_report;
                ari_mp_verdict_t rv = ari_mp_validate_recovery(
                    e->madhiporool, &mp_budget,
                    &ctx_result, &retry_ctx,
                    relaxed.min_score, e->config.ctx_min_score,
                    &rec_report);
                if (rv != ARI_MP_REJECT) {
                    if (retry_ctx.valid && retry_ctx.top_score > ctx_result.top_score) {
                        ari_strategy_t prior = reason.strategy;
                        ari_reasoning_result_t try_reason = reason;
                        ari_reasoning_analyze(e->reasoning, user_prompt,
                                              lang_code, &retry_ctx, &try_reason);
                        {
                            ari_plan_t try_plan;
                            if (ari_planner_plan(e->planner, &try_reason,
                                                  &retry_ctx, lang_code,
                                                  &try_plan) == 0) {
                                ari_mp_report_t pr;
                                if (ari_mp_validate_plan(e->madhiporool, &try_plan,
                                                          &retry_ctx, &pr) != ARI_MP_REJECT) {
                                    ctx_result = retry_ctx;
                                    reason     = try_reason;
                                    if (reason.strategy != prior)
                                        ARI_LOG_I("core",
                                                  "structured correction: %s → %s",
                                                  ari_strategy_name(prior),
                                                  ari_strategy_name(reason.strategy));
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    /* ── CLARIFY path ────────────────────────────────────────────────────── */
    if (reason.strategy == ARI_STRATEGY_CLARIFY) {
        int clar_n = ari_generator_generate_clarify(e->generator, lang_code,
                                                     output_buf, output_cap);
        if (clar_n < 0) clar_n = 0;
        ari_sched_end(e->scheduler, &trace);
        e->total_requests++;
        e->total_latency_us += (double)trace.total_us;
        if (meta) {
            memset(meta, 0, sizeof(*meta));
            strncpy(meta->lang_code,  lang_det.primary.lang_code,  sizeof(meta->lang_code)  - 1);
            strncpy(meta->script,     lang_det.primary.script_name, sizeof(meta->script)    - 1);
            meta->lang_confidence = lang_det.primary.confidence;
            strncpy(meta->intent,   reason.intent_label,  sizeof(meta->intent)   - 1);
            strncpy(meta->strategy, reason.strategy_label, sizeof(meta->strategy) - 1);
            meta->response_chars        = clar_n;
            meta->total_us              = (long)trace.total_us;
            meta->context_score         = ctx_result.top_score;
            meta->context_chunks        = ctx_result.chunk_count;
            meta->response_confidence   = reason.strategy_confidence;
            meta->used_retrieval        = (ctx_result.chunk_count > 0) ? 1 : 0;
            meta->sorporool_active      = sorporool_active;
            strncpy(meta->ambiguity_class, "intent_ambiguous",
                    sizeof(meta->ambiguity_class) - 1);
            if (sorporool_active && sp_result.session_id[0])
                strncpy(meta->session_id, sp_result.session_id,
                        sizeof(meta->session_id) - 1);
            for (int i = 0; i < ARI_STEP_COUNT && i < 7; i++)
                meta->step_us[i] = (long)trace.steps[i].duration_us;
        }
        return clar_n;
    }

    /* ── Tool dispatch ───────────────────────────────────────────────────── */
    if (reason.strategy == ARI_STRATEGY_ESCALATE && e->tool_registry.count > 0) {
        char tool_out[ARI_DEFAULT_MAX_CHARS];
        int  tool_n = ari_tool_dispatch(&e->tool_registry, normalized,
                                         tool_out, (int)sizeof(tool_out));
        if (tool_n > 0) {
            int tool_approved = 1;
            {
                ari_plan_t tp; ari_mp_report_t tr;
                if (ari_planner_plan(e->planner, &reason, &ctx_result, lang_code, &tp) == 0 &&
                    ari_mp_validate_plan(e->madhiporool, &tp, &ctx_result, &tr) == ARI_MP_REJECT) {
                    tool_approved = 0;
                }
            }
            if (tool_approved) {
                ari_mp_conf_t tool_conf;
                ari_mp_evaluate_confidence(e->madhiporool, &reason, &ctx_result,
                                            sorporool_active ? &sp_result.mp_evidence : NULL,
                                            &tool_conf);
                float tool_conf_val = tool_conf.total > 0.0f ? tool_conf.total : 0.55f;
                int copy = (tool_n < output_cap - 1) ? tool_n : output_cap - 1;
                memcpy(output_buf, tool_out, (size_t)copy);
                output_buf[copy] = '\0';
                ari_sched_end(e->scheduler, &trace);
                e->total_requests++;
                e->total_latency_us += (double)trace.total_us;
                if (meta) {
                    memset(meta, 0, sizeof(*meta));
                    strncpy(meta->lang_code, lang_det.primary.lang_code, sizeof(meta->lang_code)-1);
                    strncpy(meta->script,    lang_det.primary.script_name, sizeof(meta->script)-1);
                    meta->lang_confidence    = lang_det.primary.confidence;
                    strncpy(meta->intent,    reason.intent_label,  sizeof(meta->intent)-1);
                    strncpy(meta->strategy,  "tool",               sizeof(meta->strategy)-1);
                    meta->context_score      = ctx_result.top_score;
                    meta->context_chunks     = ctx_result.chunk_count;
                    meta->response_confidence= tool_conf_val;
                    meta->response_chars     = copy;
                    meta->via_tool_dispatch  = 1;
                    meta->total_us           = (long)trace.total_us;
                    meta->sorporool_active   = sorporool_active;
                    if (sorporool_active && sp_result.session_id[0])
                        strncpy(meta->session_id, sp_result.session_id,
                                sizeof(meta->session_id)-1);
                }
                return copy;
            }
        }
    }

    /* ── Step 6: Planning ────────────────────────────────────────────────── */
    ari_sched_step_begin(e->scheduler, &trace, ARI_STEP_PLAN);
    ari_plan_t plan_result;
    int plan_rc = ari_planner_plan(e->planner, &reason, &ctx_result,
                                    lang_code, &plan_result);
    if (plan_rc != 0) {
        ari_sched_step_end(e->scheduler, &trace, ARI_STEP_PLAN,
                           ARI_ERR_REASON, "failed");
        ari_sched_end(e->scheduler, &trace);
        ari_set_last_error("planning step failed");
        return ARI_ERR_REASON;
    }
    ari_sched_step_end(e->scheduler, &trace, ARI_STEP_PLAN, 0,
                       ari_response_mode_name(plan_result.mode));
    {
        ari_mp_report_t pr;
        if (ari_mp_validate_plan(e->madhiporool, &plan_result, &ctx_result, &pr) == ARI_MP_REJECT)
            plan_result.mode = ARI_RESPONSE_ERROR;
    }

    /* ── Step 7: Response Generation ─────────────────────────────────────── */
    /* Option A: hand the generator the caller's tool catalog + argument sources
     * so plan steps emit a real tool name and a best-effort (args …) node.
     * Borrowed pointers — cleared immediately after generation (incl. error). */
    ari_toolcat_t tool_reg;
    ari_toolcat_parse(tools, &tool_reg);
    ari_generator_set_tools(e->generator, tool_reg.count > 0 ? &tool_reg : NULL);
    ari_generator_set_arg_sources(e->generator,
                                  doc_sexp_buf[0] ? doc_sexp_buf : NULL, user_prompt);

    ari_sched_step_begin(e->scheduler, &trace, ARI_STEP_GENERATE);
    ari_gen_stats_t gen_stats;
    int gen_n = ari_generator_generate(e->generator, user_prompt,
                                        &plan_result, &reason, &ctx_result,
                                        output_buf, output_cap, &gen_stats);

    ari_generator_set_tools(e->generator, NULL);
    ari_generator_set_arg_sources(e->generator, NULL, NULL);

    if (gen_n < 0) {
        ari_sched_step_end(e->scheduler, &trace, ARI_STEP_GENERATE,
                           ARI_ERR_GENERATE, "failed");
        ari_sched_end(e->scheduler, &trace);
        ari_set_last_error("generation step failed");
        return ARI_ERR_GENERATE;
    }
    ari_sched_step_end(e->scheduler, &trace, ARI_STEP_GENERATE, 0, NULL);

    /* Inject (cognitive_state ...) into output */
    if (sorporool_active && gen_n > 0 && output_buf) {
        const sp_cognitive_state_t *cs = &sp_result.cognitive_state;
        char cog_node[384];
        int  cog_len = snprintf(cog_node, sizeof(cog_node),
            " (cognitive_state (session \"%s\") (contradictions %u)"
            " (steps_blocked %u) (policy_violations %u) (step_sequence %lld))",
            cs->session_id[0] ? cs->session_id : sp_result.session_id,
            cs->contradiction_count, cs->steps_blocked,
            cs->policy_violations, (long long)cs->step_sequence);
        if (cog_len > 0 && (size_t)(gen_n + cog_len + 1) <= (size_t)output_cap) {
            char *lp = NULL;
            for (int _i = gen_n - 1; _i >= 0; _i--)
                if (output_buf[_i] == ')') { lp = &output_buf[_i]; break; }
            if (lp) {
                size_t tail = (size_t)(gen_n - (int)(lp - output_buf));
                memmove(lp + cog_len, lp, tail);
                memcpy(lp, cog_node, (size_t)cog_len);
                gen_n += cog_len;
                output_buf[gen_n] = '\0';
            }
        }
    }

    /* Inject (domain-knowledge ...) when ARIVUPOROOL enrichment ran */
    if (avp_sexp[0] != '\0' && gen_n > 0 && output_buf) {
        int avp_len = (int)strlen(avp_sexp);
        if ((size_t)(gen_n + avp_len + 2) <= (size_t)output_cap) {
            char *lp = NULL;
            for (int _i = gen_n - 1; _i >= 0; _i--)
                if (output_buf[_i] == ')') { lp = &output_buf[_i]; break; }
            if (lp) {
                size_t tail = (size_t)(gen_n - (int)(lp - output_buf));
                memmove(lp + avp_len + 1, lp, tail);
                lp[0] = ' ';
                memcpy(lp + 1, avp_sexp, (size_t)avp_len);
                gen_n += avp_len + 1;
                output_buf[gen_n] = '\0';
            }
        }
    }

    /* R45: confidence evaluation */
    {
        ari_mp_conf_t mp_conf;
        ari_mp_evaluate_confidence(e->madhiporool, &reason, &ctx_result,
                                    sorporool_active ? &sp_result.mp_evidence : NULL,
                                    &mp_conf);
        if (mp_conf.total > 0.0f)
            gen_stats.response_confidence = mp_conf.total;
        if (sorporool_active && sp_result.session_id[0])
            ari_mp_sp_writeback(e->madhiporool, sp_result.session_id, &mp_conf,
                                e->sorporool_state_root);
    }

    ari_sched_end(e->scheduler, &trace);

    /* Session history */
    {
        ari_session_entry_t *h = &e->session_history[e->session_history_head];
        strncpy(h->query,    user_prompt,           sizeof(h->query)    - 1);
        strncpy(h->intent,   reason.intent_label,   sizeof(h->intent)   - 1);
        strncpy(h->strategy, reason.strategy_label, sizeof(h->strategy) - 1);
        h->query   [sizeof(h->query)    - 1] = '\0';
        h->intent  [sizeof(h->intent)   - 1] = '\0';
        h->strategy[sizeof(h->strategy) - 1] = '\0';
        h->top_score  = ctx_result.top_score;
        h->latency_us = (long)trace.total_us;
        e->session_history_head = (e->session_history_head + 1)
                                  % ARI_SESSION_HISTORY_DEPTH;
        if (e->session_history_count < ARI_SESSION_HISTORY_DEPTH)
            e->session_history_count++;
    }

    e->total_requests++;
    e->total_latency_us += (double)trace.total_us;

    if (meta) {
        memset(meta, 0, sizeof(*meta));
        strncpy(meta->lang_code, lang_det.primary.lang_code,  sizeof(meta->lang_code)  - 1);
        strncpy(meta->script,    lang_det.primary.script_name, sizeof(meta->script)    - 1);
        meta->lang_confidence     = lang_det.primary.confidence;
        strncpy(meta->intent,   reason.intent_label,   sizeof(meta->intent)   - 1);
        strncpy(meta->strategy, reason.strategy_label, sizeof(meta->strategy) - 1);
        meta->context_score       = ctx_result.top_score;
        meta->context_chunks      = ctx_result.chunk_count;
        meta->response_confidence = gen_stats.response_confidence;
        meta->response_chars      = gen_stats.chars_written;
        meta->used_retrieval      = gen_stats.used_context;
        meta->total_us            = (long)trace.total_us;
        meta->sorporool_active    = sorporool_active;
        if (sorporool_active && sp_result.session_id[0])
            strncpy(meta->session_id, sp_result.session_id,
                    sizeof(meta->session_id) - 1);
        for (int i = 0; i < ARI_STEP_COUNT && i < 7; i++)
            meta->step_us[i] = (long)trace.steps[i].duration_us;
    }

    ARI_LOG_D("core",
              "structured done req=%ld user_prompt=%d chars intent=%s conf=%.3f",
              e->total_requests, (int)strlen(user_prompt),
              reason.intent_label, gen_stats.response_confidence);
    return gen_n;
}

/* ── Diagnostics ─────────────────────────────────────────────────────────── */
ARI_API void ARI_CALL arivular_get_stats(arivular_engine_t *e,
                                          long  *total_req,
                                          double *avg_us) {
    if (!e) return;
    if (total_req) *total_req = e->total_requests;
    if (avg_us)    *avg_us    = (e->total_requests > 0)
                                 ? e->total_latency_us / (double)e->total_requests
                                 : 0.0;
}

ARI_API int ARI_CALL arivular_register_tool(arivular_engine_t *e,
                                             const char        *name,
                                             ari_tool_fn        fn,
                                             void              *userdata,
                                             const char        *description) {
    if (!e || !e->initialized) return -1;
    return ari_tool_register(&e->tool_registry, name,
                             (ari_tool_fn)fn, userdata, description);
}

ARI_API int ARI_CALL arivular_init_embedding(const char *vocab_logical_name) {
    if (!vocab_logical_name || !vocab_logical_name[0])
        vocab_logical_name = ARI_DEFAULT_VOCAB_NAME;
    ari_vocab_coord_t *vc = ari_vocab_create();
    if (!vc) return ARI_ERR_VOCAB;
    int rc = ari_vocab_init(vc, vocab_logical_name, NULL);
    /* Destroy the coordinator struct only — do NOT call ari_vocab_cleanup(),
     * which would call ve_cleanup() and reset SORKUVAI's global state.
     * SORKUVAI must remain initialised so the caller can use porool_ingest. */
    ari_vocab_destroy(vc);
    return (rc == 0) ? ARI_OK : ARI_ERR_VOCAB;
}

ARI_API int ARI_CALL arivular_health_check(arivular_engine_t *e,
                                            char *report_buf,
                                            int   report_cap) {
    /* Array sized for all 10 subsystems (+ARIVUPOROOL). */
    const ari_module_descriptor_t *descs[10];
    int dcount = 0;
    ari_valid_result_t vrc;

    if (!e || !e->initialized) {
        if (report_buf && report_cap > 0)
            strncpy(report_buf, "engine not initialized", (size_t)(report_cap - 1));
        return ARI_ERR_INIT;
    }

    descs[dcount++] = &e->desc_arivular;
    if (e->desc_sorkuvai.magic   == ARI_CONTRACT_MAGIC)
        descs[dcount++] = &e->desc_sorkuvai;
    if (e->desc_porool.magic     == ARI_CONTRACT_MAGIC)
        descs[dcount++] = &e->desc_porool;
    if (e->desc_madhiporool.magic == ARI_CONTRACT_MAGIC)
        descs[dcount++] = &e->desc_madhiporool;
    if (e->desc_aarivaalan.magic == ARI_CONTRACT_MAGIC)
        descs[dcount++] = &e->desc_aarivaalan;
    if (e->desc_kannippu.magic   == ARI_CONTRACT_MAGIC)
        descs[dcount++] = &e->desc_kannippu;
    if (e->desc_tharavu.magic    == ARI_CONTRACT_MAGIC)
        descs[dcount++] = &e->desc_tharavu;
    if (e->desc_sorpayir.magic   == ARI_CONTRACT_MAGIC)
        descs[dcount++] = &e->desc_sorpayir;
    if (e->desc_sorporool.magic   == ARI_CONTRACT_MAGIC)
        descs[dcount++] = &e->desc_sorporool;
    if (e->desc_arivuporool.magic == ARI_CONTRACT_MAGIC)
        descs[dcount++] = &e->desc_arivuporool;

    /* R11: Verify descriptor CRC32 at health-check time.  A descriptor that
     * was valid at init but is now corrupt must be reported as DEGRADED. */
    {
        int di;
        for (di = 0; di < dcount; di++) {
            int crc_rc = ari_descriptor_verify(descs[di]);
            if (crc_rc != ARI_OK) {
                char corrupt_msg[256];
                snprintf(corrupt_msg, sizeof(corrupt_msg),
                         "DEGRADED: descriptor CRC32 corrupt for %s (code %d)",
                         descs[di]->module_name, crc_rc);
                if (report_buf && report_cap > 0)
                    strncpy(report_buf, corrupt_msg, (size_t)(report_cap - 1));
                ari_obs_emit(e->obs, ARI_EVT_VALIDATION_FAIL,
                             descs[di]->module_name, 0, corrupt_msg);
                return ARI_ERR_DESCRIPTOR_CORRUPT;
            }
        }
    }

    /* R41: AARIVAALAN vocabulary integrity check. */
    if (e->aarivaalan) {
        int aav_rc = ari_aav_check_integrity(e->aarivaalan);
        if (aav_rc == ARI_ERR_VOCAB_INTEGRITY_FAIL) {
            char aav_msg[256];
            float drift = 0.0f;
            ari_aav_drift_score(e->aarivaalan, &drift);
            snprintf(aav_msg, sizeof(aav_msg),
                     "DEGRADED: AARIVAALAN vocab integrity failed (drift_score=%.4f)",
                     drift);
            if (report_buf && report_cap > 0)
                strncpy(report_buf, aav_msg, (size_t)(report_cap - 1));
            ari_obs_emit(e->obs, ARI_EVT_VALIDATION_FAIL, "AARIVAALAN", 0, aav_msg);
            return ARI_ERR_VOCAB_INTEGRITY_FAIL;
        }
    }

    vrc = ari_obs_health_check(e->obs, descs, dcount, report_buf, report_cap);

    /* Append arivuporool=ok|off|degraded to the health report. */
    if (report_buf && report_cap > 0) {
        const char *avp_status =
            !e->config.avp_domain_graph ? "arivuporool=off" :
            e->avp_ready               ? "arivuporool=ok"  :
                                         "arivuporool=degraded";
        int cur = (int)strnlen(report_buf, (size_t)(report_cap - 1));
        int rem = report_cap - cur - 1;
        if (rem > 1) {
            report_buf[cur] = ' ';
            strncpy(report_buf + cur + 1, avp_status, (size_t)(rem - 1));
            report_buf[report_cap - 1] = '\0';
        }
    }

    /* R7: confirm the concurrent-create guard is active. */
#ifdef _WIN32
    ARI_LOG_I("core", "create_guard: CRITICAL_SECTION");
#else
    ARI_LOG_I("core", "create_guard: pthread_mutex");
#endif

    return (vrc == ARI_VALID_OK) ? ARI_OK : ARI_ERR_INIT;
}
