/*
 * arivular.h — Public API for the Arivular cognitive engine.
 *
 * Arivular (அறிவுலர்) is a lightweight cognitive orchestration engine.
 * It does NOT store knowledge internally.  Instead it coordinates:
 *   SORPAYIR.dll  — vocabulary ingestion, token-ID assignment, .voc compilation
 *   SORKUVAI.dll  — vocabulary / tokenization / embeddings
 *   POROOL.dll    — context retrieval and re-ranking
 *   KANIPPU.dll   — text transformation (optional; falls back to built-in)
 *   THARAVU.dll   — binary data layer (used by the above, not called directly)
 *
 * Processing pipeline:
 *   Input → Language Detection → Text Normalization → Vocabulary Processing
 *         → Context Retrieval  → Reasoning          → Planning
 *         → Response Generation → Output
 *
 * This is the only header consumers of arivular.dll/so need to include.
 */
#ifndef ARIVULAR_H
#define ARIVULAR_H

#ifdef __cplusplus
extern "C" {
#endif

/* ── DLL export / import ─────────────────────────────────────────────────── */
#ifdef _WIN32
#  ifdef ARIVULAR_BUILD_DLL
#    define ARI_API __declspec(dllexport)
#  else
#    define ARI_API __declspec(dllimport)
#  endif
#  define ARI_CALL __cdecl
#else
#  define ARI_API  __attribute__((visibility("default")))
#  define ARI_CALL
#endif

/* ── Version ─────────────────────────────────────────────────────────────── */
#define ARIVULAR_VERSION_MAJOR 1
#define ARIVULAR_VERSION_MINOR 0
#define ARIVULAR_VERSION_PATCH 0
#define ARIVULAR_VERSION       "1.0.0"

/* ── Error codes ─────────────────────────────────────────────────────────── */
#define ARI_OK                  0
#define ARI_ERR_INIT           -1   /* engine or subsystem init failed    */
#define ARI_ERR_INPUT          -2   /* NULL or empty input                */
#define ARI_ERR_MEMORY         -3   /* arena or heap allocation failed    */
#define ARI_ERR_VOCAB          -4   /* Sorkuvai tokenization failure      */
#define ARI_ERR_CONTEXT        -5   /* Porool retrieval failure           */
#define ARI_ERR_REASON         -6   /* reasoning step failed              */
#define ARI_ERR_GENERATE       -7   /* response generation failed         */
#define ARI_ERR_CAPACITY       -8   /* output buffer too small            */
#define ARI_ERR_INPUT_TOO_LONG -9   /* input exceeds ARI_MAX_INPUT_LEN    */
#define ARI_ERR_BUF_TOO_SMALL  -10  /* output_cap below minimum viable    */
#define ARI_ERR_INVALID_TEMPLATE -11 /* template override failed policy   */
#define ARI_ERR_DESCRIPTOR_CORRUPT   -12 /* CRC32 mismatch on module descriptor   */
#define ARI_ERR_DESCRIPTOR_UNSIGNED  -13 /* descriptor checksum field is zero     */
#define ARI_ERR_VOCAB_INTEGRITY_FAIL -14 /* AARIVAALAN vocabulary integrity check failed */
#define ARI_ERR_AAV_NOT_READY        -15 /* AARIVAALAN not initialized or vocab not loaded */
#define ARI_ERR_NO_USER_PROMPT       -16 /* user_prompt was NULL in arivular_process_structured */

/* Maximum input length accepted by arivular_process() and tool dispatch.
 * Inputs longer than this are rejected with ARI_ERR_INPUT_TOO_LONG before
 * any arena allocation or pipeline step occurs (R16). */
/* Local zero-overhead engine: arena-backed, no per-token cost — sized for
 * full documents and rich multi-part prompts, not API-style token budgets. */
#define ARI_MAX_INPUT_LEN              65536   /* flat input for arivular_process() (64KB)   */
#define ARI_MAX_SYSTEM_PROMPT_LEN       8192   /* structured: system_prompt max bytes        */
#define ARI_MAX_USER_PROMPT_LEN         8192   /* structured: user_prompt max bytes          */
#define ARI_MAX_PLAN_LEN                8192   /* structured: plan S-expression max bytes    */
#define ARI_MAX_PREVIOUS_STEPS_LEN     16384   /* structured: previous_steps max bytes       */
#define ARI_MAX_PROCESS_CONTEXT_LEN     8192   /* structured: process_context max bytes      */
#define ARI_MAX_RAG_CONTEXT_LEN        16384   /* structured: rag_context S-expr max bytes   */
#define ARI_MAX_DOCUMENT_DATA_LEN     262144   /* structured: document_data max bytes (256KB)*/

/* ── Session identity strategies ─────────────────────────────────────────── */
#define ARI_SESSION_UUID   0   /* generate a unique ID per request (default)   */
#define ARI_SESSION_HASH   1   /* FNV-1a hash of first 128 chars of input       */
#define ARI_SESSION_CALLER 2   /* use cfg.session_id exactly as provided        */

/* ── Cognition policy ────────────────────────────────────────────────────── */
/*
 * ari_cognition_policy_t — operational thresholds that govern how ARIVULAR
 * classifies intent, selects a response strategy, and maps keyword scores to
 * confidence values.
 *
 * All fields default to the built-in calibrated values when zero-filled.
 * Call ari_config_defaults() to get a pre-filled policy, then override only
 * the fields that need to change for a specific deployment.
 *
 * Intent classification gates:
 *   clarify_intent_threshold   — confidence below this triggers CLARIFY strategy
 *   strong_signal_threshold    — confidence above this overrides the CLARIFY gate
 *
 * Strategy routing thresholds (ctx_quality and ctx_top_score come from POROOL):
 *   statement_direct_max_quality — STATEMENT with ctx_quality below this → DIRECT
 *   retrieval_min_top_score      — ctx_top_score floor for RETRIEVAL
 *   retrieval_min_quality        — ctx_quality floor for RETRIEVAL
 *   hybrid_min_top_score         — ctx_top_score floor for HYBRID
 *   hybrid_min_quality           — ctx_quality floor for HYBRID
 *
 * Keyword score → intent confidence mapping (score is an integer sum of weights):
 *   score_tier_high / conf_tier_high — score >= score_tier_high → conf_tier_high
 *   score_tier_med  / conf_tier_med  — score >= score_tier_med  → conf_tier_med
 *   score_tier_low  / conf_tier_low  — score >= score_tier_low  → conf_tier_low
 *   conf_tier_none                   — score below all tiers
 */
typedef struct {
    float clarify_intent_threshold;      /* default 0.45f */
    float strong_signal_threshold;       /* default 0.90f */
    float statement_direct_max_quality;  /* default 0.25f */
    float retrieval_min_top_score;       /* default 0.45f */
    float retrieval_min_quality;         /* default 0.55f */
    float hybrid_min_top_score;          /* default 0.20f */
    float hybrid_min_quality;            /* default 0.25f */
    int   score_tier_high;               /* default 9 */
    int   score_tier_med;                /* default 6 */
    int   score_tier_low;                /* default 3 */
    float conf_tier_high;                /* default 0.90f */
    float conf_tier_med;                 /* default 0.75f */
    float conf_tier_low;                 /* default 0.60f */
    float conf_tier_none;                /* default 0.40f */
    /* Response generation limits */
    float response_coherence_ratio;      /* default 0.87f — drop chunks below top*ratio */
    float response_score_drop_gate;      /* default 0.55f — stop when score drops by this fraction */
    int   response_max_answer_chunks;    /* default 2 — max chunks assembled per qa answer */
    int   response_max_steps;            /* default 12 — max numbered steps in an answer */
    /* ── SORPOROOL cognitive state influence ──────────────────────────────────
     * These fields govern how SORPOROOL's cognitive state biases strategy
     * selection and MADHIPOROOL confidence evaluation.
     * All fields zero-initialise to the built-in defaults via ari_config_defaults(). */
    int   contradiction_escalate_threshold;    /* contradictions >= this → bias ESCALATE/CLARIFY; default 1 */
    float contradiction_strategy_weight;       /* strategy_conf reduction per contradiction batch; default 0.30f */
    float workflow_block_strategy_weight;      /* strategy_conf reduction when steps blocked; default 0.20f */
    float contradiction_confidence_penalty;    /* per-contradiction confidence deduction; default 0.05f */
    float policy_violation_confidence_penalty; /* per-violation confidence deduction; default 0.08f */
} ari_cognition_policy_t;

/* ── Engine configuration ────────────────────────────────────────────────── */
/*
 * NOTE: DLLs do not read config files.  The caller (CLI or App) must:
 *   1. Read the .ocfg file using SLispManager.
 *   2. Call tde_set_base_path / tde_set_dim / tde_set_hash_cap (THARAVU).
 *   3. Populate this struct with explicit values.
 *   4. Call arivular_create().
 *
 * ocfg_path and arivuporool_ocfg_path REMOVED 2026-05-30.
 */
typedef struct {
    /* Subsystem paths — NULL → built-in defaults / PATH search */
    const char *sorpayir_voc_path;   /* path to .voc to load or compile into  */
    const char *sorpayir_csv_path;   /* path to CSV for vocabulary ingestion   */
    const char *vocab_logical_name;  /* e.g. "general.english", "general.tamil" */
    const char *context_target;      /* "ALL", "db", "db.table"; NULL → "ALL" */
    const char *kanippu_path;        /* path to KANIPPU.dll, or NULL           */
    const char *aarivaalan_voc_path; /* path to AARIVAALAN vocab file; NULL=none */

    /* Retrieval tuning */
    int   ctx_top_k;           /* chunks to retrieve (default 5)              */
    float ctx_min_score;       /* discard chunks below this (default 0.10)    */
    int   ctx_max_chars;       /* context char budget (default 2000)          */
    int   max_output_chars;    /* response size cap in bytes (default 2048)   */

    /* ARIVUPOROOL — set to enable domain knowledge enrichment.
     * NULL (default) → ARIVUPOROOL disabled (arivuporool=off in health check).
     * Format: "<db>.<logical>" e.g. "arivuporool.domain"                      */
    const char *avp_domain_graph;    /* logical graph name; NULL = disabled   */

    /* KANNIPPU transformer tuning — 0 = use built-in defaults */
    int kn_heads;           /* attention heads (default 4)                    */
    int kn_head_dim;        /* dims per head (default 16)                     */
    int kn_max_seq_len;     /* max tokens per encode (default 512)            */

    /* Cognition policy — zero = use built-in defaults.
     * Call ari_config_defaults() then override individual fields. */
    ari_cognition_policy_t policy;

    /* Logging */
    int   log_level;           /* 0=ERROR 1=WARN 2=INFO 3=DEBUG 4=TRACE       */
    void  (*log_callback)(int level, const char *module,
                          const char *msg, void *ud);
    void *log_userdata;

    /* ── SORPOROOL session management ────────────────────────────────────────
     * session_id: provided by caller to enable cross-request continuity.
     *   empty string (default) → coordinator generates per session_id_strategy.
     * session_id_strategy: ARI_SESSION_UUID / ARI_SESSION_HASH / ARI_SESSION_CALLER.
     *   ARI_SESSION_CALLER requires session_id to be non-empty.                */
    char session_id[64];       /* caller-provided session identifier; "" = generate */
    int  session_id_strategy;  /* ARI_SESSION_UUID (default) / _HASH / _CALLER      */

    /* SORPOROOL state root — directory where SORPOROOL writes its cognitive
     * state tables (entities, relationships, workflow_state, etc.).
     * Empty string = use THARAVU's base_path (wrong — pollutes knowledge/).
     * Default: "./arivular_log/sorporool" (set by ari_config_defaults).     */
    char sorporool_state_root[256];

    /* POROOL phrasing root — directory for POROOL's phrasing tables
     * (query_prefixes.odat, chunk_markers.odat).
     * Empty string = old THARAVU logical-name path (wrong — pollutes knowledge/).
     * Default: "./arivular_log/porool" (set by ari_config_defaults).        */
    char porool_phrasing_root[256];
} ari_config_t;

/* Fill config with safe defaults (all paths NULL, sane numeric values). */
ARI_API void ARI_CALL ari_config_defaults(ari_config_t *cfg);

/* ── Response metadata ───────────────────────────────────────────────────── */
typedef struct {
    char  lang_code       [8];    /* detected language ISO-639-1           */
    char  script          [24];   /* detected Unicode script name          */
    float lang_confidence;
    char  intent          [24];   /* classified intent label               */
    char  strategy        [24];   /* strategy label                        */
    float context_score;          /* highest chunk score                   */
    int   context_chunks;         /* number of chunks retrieved            */
    float response_confidence;
    int   response_chars;
    int   used_retrieval;         /* 1 if context was injected             */
    long  total_us;               /* end-to-end latency in microseconds    */
    long  step_us[7];             /* per-pipeline-step latency             */
    /* Tool dispatch path (R43) */
    char  tool_invoked    [48];   /* name of matched tool, or "" on main path */
    int   via_tool_dispatch;      /* 1 if response was produced by a tool     */
    /* CLARIFY strategy (R46) */
    char  ambiguity_class [24];   /* "INTENT_UNCLEAR" etc. when strategy=CLARIFY */
    /* SORPOROOL cognitive state (populated when sorporool_active == 1) */
    char  session_id      [64];   /* session identifier used by SORPOROOL this request */
    int   sorporool_active;       /* 1 = full cognitive pipeline ran; 0 = degraded/absent */
} ari_response_meta_t;

/* ── Engine handle (opaque) ──────────────────────────────────────────────── */
typedef struct arivular_engine arivular_engine_t;

/*
 * Create and initialize the engine.
 *
 * CONSTRAINT — one engine per process:
 *   SORKUVAI and KANNIPPU are process-global singletons.  Creating a second
 *   engine while one is live causes undefined behaviour in both subsystems.
 *   arivular_create() enforces this: if an engine already exists it returns
 *   NULL and sets arivular_last_error() to a descriptive message.  Destroy
 *   the existing engine before creating a new one.
 *
 * Returns NULL on failure; call arivular_last_error() for the reason.
 */
ARI_API arivular_engine_t *ARI_CALL arivular_create (const ari_config_t *config);

/* Destroy the engine and release all resources. */
ARI_API void               ARI_CALL arivular_destroy(arivular_engine_t *engine);

/*
 * Process one UTF-8 input string and write a UTF-8 response.
 *
 *   input_utf8      : NUL-terminated query / message
 *   output_utf8     : caller-provided buffer for the response
 *   output_capacity : size of output buffer in bytes (including NUL)
 *   meta_out        : optional; receives pipeline metadata (may be NULL)
 *
 * Returns the number of bytes written to output_utf8 (>=0), or a negative
 * ARI_ERR_* code on failure.
 */
ARI_API int ARI_CALL arivular_process(arivular_engine_t   *engine,
                                       const char          *input_utf8,
                                       char                *output_utf8,
                                       int                  output_capacity,
                                       ari_response_meta_t *meta_out);

/*
 * Process a structured multi-part input.
 *
 * Each parameter is an explicit const char* value extracted by the
 * caller (CLI or App) from an (ari:input ...) S-expression.
 * The DLL receives values only — no file reading, no S-expression
 * parsing of the input structure itself.
 *
 * NULL parameters are silently skipped.
 * user_prompt is required — returns ARI_ERR_NO_USER_PROMPT if NULL.
 *
 * Internal S-expression processing (document_data entity extraction,
 * rag_context chunk parsing) uses SLispManager per the established
 * DLL data-processing permission.
 *
 * Returns bytes written (>= 0) or negative ARI_ERR_*.
 * Output is (ari:plan ...) S-expression same as arivular_process().
 */
ARI_API int ARI_CALL arivular_process_structured(
    arivular_engine_t    *engine,
    const char           *system_prompt,    /* NULL = use defaults               */
    const char           *user_prompt,      /* REQUIRED                          */
    const char           *plan,             /* NULL = no current plan            */
    const char           *previous_steps,   /* NULL = no history                 */
    const char           *process_context,  /* NULL = no context                 */
    const char           *rag_context,      /* NULL = use internal POROOL        */
    const char           *document_data,    /* NULL = no document                */
    int                   document_data_len,/* 0 = use strlen                    */
    const char           *tools,            /* NULL = no tool catalog (see below)*/
    char                 *output_buf,
    int                   output_cap,
    ari_response_meta_t  *meta_out);        /* NULL = no meta                    */

/*
 * tools: optional (tools (tool (name ..)(description ..)(params (param ..)..)) ..)
 * S-expression — the generic tool catalog the planner should use, analogous to
 * the `tools` array an LLM receives for function-calling. When supplied, plan
 * steps emit a real tool name (matched against the catalog) plus a best-effort
 * (args (arg (name)(value)) ..) node. NULL → legacy concept-keyword tagging.
 * ARIVULAR stays product-independent: it never assumes any framework's tools.
 */

/* ── Diagnostics ─────────────────────────────────────────────────────────── */
ARI_API const char *ARI_CALL arivular_version     (void);
ARI_API int         ARI_CALL arivular_version_major(void);
ARI_API int         ARI_CALL arivular_version_minor(void);
ARI_API const char *ARI_CALL arivular_last_error  (void);

/* Cumulative stats since engine creation. */
ARI_API void ARI_CALL arivular_get_stats(arivular_engine_t *engine,
                                          long  *total_requests_out,
                                          double *avg_latency_us_out);

/*
 * Run a cross-module compatibility health check on all active subsystems.
 *
 * Validates that all loaded module descriptors are internally consistent
 * and mutually compatible (matching vector dimensions, embedding models,
 * tokenizer profiles where applicable).
 *
 *   report_buf  : optional; receives a one-line human-readable summary.
 *   report_cap  : capacity of report_buf in bytes (including NUL).
 *
 * Returns ARI_OK if all active modules are compatible.
 * Returns ARI_ERR_INIT if any incompatibility is detected or the engine
 * has not been successfully initialised.
 */
ARI_API int ARI_CALL arivular_health_check(arivular_engine_t *engine,
                                            char *report_buf,
                                            int   report_cap);

/*
 * Initialise the SORKUVAI embedding subsystem for standalone tool use
 * (e.g. arivular train context) without creating a full engine.
 * Must be called after tde_set_base_path() and before porool_create().
 * Returns ARI_OK on success, ARI_ERR_VOCAB if SORKUVAI init fails.
 * Passing NULL uses the default vocab name ("general.english").
 */
ARI_API int ARI_CALL arivular_init_embedding(const char *vocab_logical_name);

/* ── Tool registration ───────────────────────────────────────────────────── */

/* A tool function: receives the raw input, writes a UTF-8 response.
 * Returns bytes written (> 0) or 0 / negative on failure. */
typedef int (*ari_tool_fn)(const char *input_utf8,
                            char       *output_utf8,
                            int         output_cap,
                            void       *userdata);

/*
 * Register a tool that the engine will dispatch when standard context
 * retrieval cannot produce a confident answer (ESCALATE strategy).
 *
 * name        : keyword matched against input text (case-sensitive substring).
 * fn          : the tool function.
 * userdata    : passed back unchanged to fn.
 * description : human-readable purpose (may be NULL).
 *
 * Returns 0 on success, -1 if the registry is full or arguments are invalid.
 * Up to 16 tools may be registered per engine instance.
 */
ARI_API int ARI_CALL arivular_register_tool(arivular_engine_t *engine,
                                             const char        *name,
                                             ari_tool_fn        fn,
                                             void              *userdata,
                                             const char        *description);

#ifdef __cplusplus
}
#endif

#endif /* ARIVULAR_H */
