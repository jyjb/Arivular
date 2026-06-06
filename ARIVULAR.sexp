(module ARIVULAR
  (version "1.0.0"
    (major ARIVULAR_VERSION_MAJOR 1)
    (minor ARIVULAR_VERSION_MINOR 0)
    (patch ARIVULAR_VERSION_PATCH 0)
    (string ARIVULAR_VERSION "1.0.0"))
  (language C)
  (role "cognitive orchestration engine")
  (description "lightweight cognitive orchestration engine; does NOT store knowledge internally; coordinates SORPAYIR/SORKUVAI/POROOL/KANNIPPU/THARAVU; descriptor/contract system; generation registry; observability events; tool registration")
  (process-model
    (arivular_engine_t "opaque; one per process")
    (constraint "SORKUVAI and KANNIPPU are process-global singletons; one engine per process; second create returns NULL"))
  (pipeline
    (step1  "Language Detection (ari_lang_detect)")
    (step2  "Text Normalization (ari_transform_apply ARI_TRANSFORM_NORMALIZE)")
    (lane-ad-w01 "AARIVAALAN per-request normalization (ari_aav_normalize_text) — optional")
    (step3  "Vocabulary Processing (ari_vocab_process)")
    (lane-a "KANNIPPU encode (ari_vocab_kn_encode) — optional; produces attended_sequence")
    (step4  "Context Retrieval via POROOL (ari_ctx_query; uses attended_sequence from KANNIPPU if available else SORKUVAI mean-pool vector)")
    (madhiporool-ev-check "mp_validate_context_evidence — informational WARN only")
    (sorporool-block "ari_sp_process_session (sorporool_coordinator.c) — cognitive state pipeline; ACTUAL POSITION: after step4 POROOL retrieval, before step5 Reasoning; cognitive_core.c:983")
    (step5  "Reasoning (ari_reasoning_analyze); SORPOROOL cognitive state biases applied after: contradiction penalty on strategy_confidence; workflow-block bias toward CLARIFY; policy-violation escalation")
    (correction-loop "ESCALATE + relaxed threshold retry gated by mp_enforce_bounds; mp_validate_recovery; speculative plan validation; mp_budget_consume")
    (clarify-path "ARI_STRATEGY_CLARIFY -> ari_generator_generate_clarify -> return")
    (tool-dispatch "ESCALATE + registered tools -> ari_tool_dispatch; R43 normalized text; R43 plan governance via mp_validate_plan; R45 mp_evaluate_confidence on tool exit path")
    (step6  "Planning (ari_planner_plan); plan validated by mp_validate_plan; REJECT downgrades to ARI_RESPONSE_ERROR")
    (step7  "Response Generation (ari_generator_generate); cognitive_state sexp injected into ari:plan S-expression output when sorporool_active; R45 mp_evaluate_confidence; ari_mp_sp_writeback to SORPOROOL relationship rows"))
  (dependencies
    (sorpayir  "vocabulary ingestion; token-ID assignment; .voc compilation")
    (sorkuvai  "vocabulary/tokenization/embeddings; process-global singleton")
    (porool    "context retrieval and re-ranking")
    (kannippu  "text transformation; optional; falls back to built-in")
    (tharavu   "binary data layer; used by above subsystems; not called directly by ARIVULAR main path")
    (sorporool "cognitive state pipeline; ARIVULAR_WITH_SORPOROOL compile gate; coordinator in sorporool_coordinator.c")
    (madhiporool "validation cortex; called at multiple points in pipeline"))
  (compile-gates
    (ARIVULAR_WITH_SORPOROOL   "enables cognitive state pipeline integration")
    (ARIVULAR_WITH_ARIVUPOROOL "enables ARIVUPOROOL domain knowledge enrichment lane; uses avp_domain_graph from ari_config_t; SLispManager KEPT for domain-knowledge sexp processing at runtime")
    (ARIVULAR_WITH_SLM         "KEPT for plan (ari:plan ...) S-expression processing at runtime; slm_load() REMOVED from arivular_create() — config reading now done by CLI/App before calling create; compile gate stays ON")
    (note "all gates degrade gracefully when not defined; all 10 gates confirmed active in Final Build 2026-05-30"))
  (architectural-decisions
    (decision "DLLs never read config files"
      (status "by-design")
      (date "2026-05-30")
      (rationale
        "Config reading is the initiator's responsibility.
         DLLs receive explicit values from their caller.
         DLLs MAY use SLispManager for runtime S-expression data processing.
         The distinction: slm_load(config_file) is forbidden in DLLs;
         slm_parse(runtime_sexp_string) is permitted.")
      (slispmanager-config-users
        "arivular.exe porool.exe sorpayir.exe THIRAVIYAN")
      (slispmanager-data-users
        "ARIVULAR.dll SORPOROOL.dll ARIVUPOROOL.dll")
      (dll-values-only-v2-changes
        (SORKUVAI   "ve_init ini_path ignored")
        (SORPAYIR   "SorpayirConfig.tharavu_sxp_path removed")
        (POROOL     "porool_create(porool_config_t*) — no config path; SORKUVAI lifecycle caller-managed")
        (KANNIPPU   "kn_init tde_config_load guard removed")
        (ARIVUPOROOL "tharavu_sxp_path removed")
        (SORPOROOL  "sp_config_t.porool_ini_path removed; tde_get_base_path() detection")
        (ARIVULAR   "ari_config_t.ocfg_path removed; explicit fields added; slm_load block removed; retrieval_vector added to fix KANNIPPU/SORKUVAI vector-space mismatch"))))
  (constants
    (ARIVULAR_VERSION       "1.0.0")
    (ARI_OK                  0)
    (ARI_ERR_INIT           -1)
    (ARI_ERR_INPUT          -2)
    (ARI_ERR_MEMORY         -3)
    (ARI_ERR_VOCAB          -4)
    (ARI_ERR_CONTEXT        -5)
    (ARI_ERR_REASON         -6)
    (ARI_ERR_GENERATE       -7)
    (ARI_ERR_CAPACITY       -8)
    (ARI_ERR_INPUT_TOO_LONG -9)
    (ARI_ERR_BUF_TOO_SMALL  -10)
    (ARI_ERR_INVALID_TEMPLATE -11)
    (ARI_ERR_DESCRIPTOR_CORRUPT   -12)
    (ARI_ERR_DESCRIPTOR_UNSIGNED  -13)
    (ARI_ERR_VOCAB_INTEGRITY_FAIL -14)
    (ARI_ERR_AAV_NOT_READY        -15)
    (ARI_ERR_NO_USER_PROMPT       -16)
    (ARI_MAX_INPUT_LEN            16384)
    (ARI_MAX_SYSTEM_PROMPT_LEN     2048)
    (ARI_MAX_USER_PROMPT_LEN       1024)
    (ARI_MAX_PLAN_LEN              2048)
    (ARI_MAX_PREVIOUS_STEPS_LEN    4096)
    (ARI_MAX_PROCESS_CONTEXT_LEN   2048)
    (ARI_MAX_RAG_CONTEXT_LEN       4096)
    (ARI_MAX_DOCUMENT_DATA_LEN    32768)
    (ARI_SESSION_UUID        0)
    (ARI_SESSION_HASH        1)
    (ARI_SESSION_CALLER      2)
    (max-tools               16))
  (types
    (ari_cognition_policy_t
      (clarify_intent_threshold      "float" "default 0.45")
      (strong_signal_threshold       "float" "default 0.90")
      (statement_direct_max_quality  "float" "default 0.25")
      (retrieval_min_top_score       "float" "default 0.45")
      (retrieval_min_quality         "float" "default 0.55")
      (hybrid_min_top_score          "float" "default 0.20")
      (hybrid_min_quality            "float" "default 0.25")
      (score_tier_high               "int"   "default 9")
      (score_tier_med                "int"   "default 6")
      (score_tier_low                "int"   "default 3")
      (conf_tier_high                "float" "default 0.90")
      (conf_tier_med                 "float" "default 0.75")
      (conf_tier_low                 "float" "default 0.60")
      (conf_tier_none                "float" "default 0.40")
      (response_coherence_ratio      "float" "default 0.87; drop chunks below top*ratio")
      (response_score_drop_gate      "float" "default 0.55; stop when score drops by this fraction")
      (response_max_answer_chunks    "int"   "default 2")
      (response_max_steps            "int"   "default 12")
      (contradiction_escalate_threshold     "int"   "default 1; contradictions >= this -> bias ESCALATE/CLARIFY")
      (contradiction_strategy_weight        "float" "default 0.30; strategy_conf reduction per contradiction batch")
      (workflow_block_strategy_weight       "float" "default 0.20; strategy_conf reduction when steps blocked")
      (contradiction_confidence_penalty     "float" "default 0.05; per-contradiction confidence deduction")
      (policy_violation_confidence_penalty  "float" "default 0.08; per-violation confidence deduction"))
    (ari_config_t
      ; ocfg_path REMOVED 2026-05-30 — DLLs never read config files
      ; arivuporool_ocfg_path REMOVED 2026-05-30 — replaced by avp_domain_graph
      (sorpayir_voc_path    "const char*" "NULL=built-in defaults/PATH")
      (sorpayir_csv_path    "const char*")
      (vocab_logical_name   "const char*" "e.g. 'general.english', 'general.tamil' — per-language SORKUVAI vocab")
      (context_target       "const char*" "'ALL'|'db'|'db.table'; NULL->'ALL'")
      (kanippu_path         "const char*" "NULL=off")
      (aarivaalan_voc_path  "const char*" "NULL=none; format auto-detected: .csv->CSV .json->dict-JSON else word-list")
      (avp_domain_graph     "const char*" "logical graph name e.g. 'general.knowledgegraph'; NULL=disabled")
      (ctx_top_k            "int"         "default 5")
      (ctx_min_score        "float"       "default 0.10")
      (ctx_max_chars        "int"         "default 2000")
      (max_output_chars     "int"         "default 2048")
      (kn_heads             "int"         "KANNIPPU attention heads; default 4")
      (kn_head_dim          "int"         "KANNIPPU dims per head; default 16")
      (kn_max_seq_len       "int"         "KANNIPPU max tokens; default 512")
      (policy               "ari_cognition_policy_t" "zero=built-in defaults")
      (log_level            "int"         "0=ERROR 1=WARN 2=INFO 3=DEBUG 4=TRACE")
      (log_callback         "void(*)(int level, const char *module, const char *msg, void *ud)")
      (log_userdata         "void*")
      (session_id           "char[64]"    "''=generate; provide stable value for cross-request continuity")
      (session_id_strategy  "int"         "ARI_SESSION_UUID(default)/HASH/CALLER")
      (note "THARAVU must be pre-configured by caller via tde_set_base_path/tde_set_dim/tde_set_hash_cap before arivular_create(); ari_cli.c reads .ocfg via SLM and calls tde_set_base_path before create")
      (note "retrieval_vector field added to ari_vocab_result_t (plain SORKUVAI mean-pool) to fix vector-space mismatch; POROOL retrieval uses retrieval_vector not KANNIPPU attended_sequence"))
    (ari_response_meta_t
      (lang_code          "char[8]"  "ISO-639-1")
      (script             "char[24]" "detected Unicode script name")
      (lang_confidence    "float")
      (intent             "char[24]" "classified intent label")
      (strategy           "char[24]" "strategy label")
      (context_score      "float"    "highest chunk score")
      (context_chunks     "int"      "number of chunks retrieved")
      (response_confidence "float")
      (response_chars     "int")
      (used_retrieval     "int"      "1 if context was injected")
      (total_us           "long"     "end-to-end latency microseconds")
      (step_us            "long[7]"  "per-pipeline-step latency")
      (tool_invoked       "char[48]" "name of matched tool or '' on main path")
      (via_tool_dispatch  "int"      "1 if response produced by a tool")
      (ambiguity_class    "char[24]" "e.g. 'intent_ambiguous' when strategy=CLARIFY")
      (session_id         "char[64]" "session identifier used by SORPOROOL this request")
      (sorporool_active   "int"      "1=full cognitive pipeline ran; 0=degraded/absent"))
    (ari_tool_fn "int (*)(const char *input_utf8, char *output_utf8, int output_cap, void *userdata)")
    (arivular_engine_t "opaque struct arivular_engine"))
  (public-api
    (header "src/include/arivular.h")
    (functions
      (config
        (ari_config_defaults (cfg:ari_config_t*) -> void
          (note "all paths NULL; sane numeric values")))
      (lifecycle
        (arivular_create  (config:const-ari_config_t*) -> arivular_engine_t*
          (note "one per process; returns NULL if engine already exists; call arivular_last_error() for reason"))
        (arivular_destroy (engine:arivular_engine_t*) -> void))
      (processing
        (arivular_process (engine:arivular_engine_t* input_utf8:const-char*
                           output_utf8:char* output_capacity:int
                           meta_out:ari_response_meta_t*) -> int
          (note "returns bytes written (>=0) or negative ARI_ERR_*; meta_out may be NULL; R16: input > ARI_MAX_INPUT_LEN rejected before any allocation"))
        (arivular_process_structured
          (engine:arivular_engine_t*
           system_prompt:const-char*
           user_prompt:const-char*
           plan:const-char*
           previous_steps:const-char*
           process_context:const-char*
           rag_context:const-char*
           document_data:const-char*
           document_data_len:int
           output_buf:char*
           output_cap:int
           meta_out:ari_response_meta_t*) -> int
          (note "structured multi-part input; user_prompt required (ARI_ERR_NO_USER_PROMPT if NULL);
                 system_prompt governs intent bias; rag_context parsed by SLM — external chunks merged
                 with internal POROOL knowledge retrieval; document_data fed to SORPOROOL Stage 2
                 via ari_sp_parse_doc; plan/previous_steps/process_context fed to SORPOROOL input;
                 CLI: arivular.exe --input path.sexp parses (ari:input ...) via SLM, passes values;
                 backward compat: arivular_process() unchanged")))
      (diagnostics
        (arivular_version       () -> const-char*)
        (arivular_version_major () -> int)
        (arivular_version_minor () -> int)
        (arivular_last_error    () -> const-char*)
        (arivular_get_stats     (engine:arivular_engine_t* total_requests_out:long*
                                  avg_latency_us_out:double*) -> void)
        (arivular_health_check  (engine:arivular_engine_t* report_buf:char* report_cap:int) -> int
          (note "validates all module descriptors; CRC32 integrity; returns ARI_OK or ARI_ERR_INIT")))
      (tool-registration
        (arivular_register_tool (engine:arivular_engine_t* name:const-char*
                                  fn:ari_tool_fn userdata:void* description:const-char*) -> int
          (note "name: CASE-INSENSITIVE whole-word match against input (R12 resolved); name must be registered lowercase; up to 16 tools; returns 0 or -1")))))
  (internal-coordinators
    (sorporool_coordinator.c
      (ari_sp_init           "configures sp_config_t; sets use_tharavu=1 and cog_enabled=1; path params deprecated (NULL) — THARAVU pre-configured by caller via ocfg_path")
      (ari_sp_process_session "internal name for cognitive state pipeline call from arivular_process")
      (ari_sp_parse_doc      "internal document parse call")
      (note "these names are internal to ARIVULAR; public name is sp_process_cognitive in sorporool.h")))
  (capabilities
    (pipeline           "7-step + 2 optional lanes; language detection -> normalization -> vocab -> context -> reasoning -> planning -> generation")
    (cognitive-state    "SORPOROOL integration via compile gate; session continuity via session_id in config; cognitive_state node injected into ari:plan S-expression output")
    (madhiporool-integration "mp_enforce_bounds / mp_validate_plan / mp_validate_context_evidence / mp_evaluate_confidence / mp_validate_recovery / ari_mp_sp_writeback")
    (tool-dispatch      "ESCALATE strategy triggers registered tools; R42 uses normalized text; R43 plan governance; R45 confidence evaluation; up to 16 tools")
    (descriptor-system  "CRC32 integrity; ARI_CONTRACT_MAGIC; generation registry; observability events")
    (session-history    "ring-buffer of recent queries/intents/strategies/latencies")
    (health-check       "cross-module compatibility check via mp_validate_semantic_consistency; health_coverage up to 10/10"))
  (directive-divergences
    (divergence
      id "AR-01"
      severity HIGH
      description "sexp pipeline sorporool-block position described between lane-a and step4 but actual code position is after step4 (POROOL retrieval) at cognitive_core.c:983"
      resolution "added ACTUAL POSITION note to sorporool-block entry")
    (divergence
      id "AR-02"
      severity CRITICAL
      description "ARIVULAR_WITH_ARIVUPOROOL compile gate absent from CMakeLists.txt; arivuporool_coordinator.c has #ifdef guard that is never defined; arivular.dll always runs AVP as stub"
      resolution "RESOLVED 2026-05-29: option() + imported target (arivuporool_imp) + link blocks added; ARIVULAR_WITH_SLM gate added for slm_load() ocfg loading; avp_graph_root[128] added to engine struct")
    (divergence
      id "AR-03"
      severity HIGH
      description "detect_steps() has no fragment filter for steps < 20 chars or pure-numeric content; noisy steps from poorly-segmented chunks pass through to (ari:plan ...) output"
      file "src/response_generator.c"
      resolution "RESOLVED 2026-05-29: step_is_usable() added; filters < 20 chars / < 4 alpha / < 3 words / colon-ending"
      enhancement "ENHANCED 2026-05-31: starts_like_fragment() added (rejects conjunction/preposition starts); has_action_word() added (23 RPA action keywords); step_is_usable() min-len lowered 20->15 with action-word conditional threshold; fallback changed step_count==0->step_count<2 with step_is_usable validation before accepting")
    (divergence
      id "AR-05"
      severity LOW
      description "avp_config_t.domain_graph not wired from ari_config_t.avp_domain_graph; ARIVUPOROOL DLL used its default 'arivuporool.domain' even when ocfg specified different name"
      file "src/arivuporool_coordinator.c:57-62"
      resolution "RESOLVED 2026-05-31: avp_cfg.domain_graph = cfg->avp_domain_graph added before avp_init() call")
    (divergence
      id "AR-04"
      severity LOW
      description "sorporool_active and session_id NOT populated in meta on CLARIFY early-return path"
      file "cognitive_core.c:1198-1215"
      resolution "FIXED 2026-05-29: CLARIFY block now populates context_score, context_chunks, response_confidence, used_retrieval, sorporool_active, session_id, step_us — all fields that normal response path populates"))
  (architectural-decisions

    (decision "SORPOROOL runs post-retrieval not pre-retrieval"
      (status "by-design")
      (rationale
        "SORPOROOL cognitive modeling needs query + retrieved context
         for richest entity extraction and contradiction detection.
         Pre-retrieval query enrichment is ARIVUPOROOL's role via
         avp_enrich_context() which shapes the POROOL search vector.
         These are distinct responsibilities at distinct pipeline positions.")
      (future-enhancement
        "Session-state-driven POROOL vector modification would require
         SORPOROOL to feed back accumulated entity/contradiction signals
         into the retrieval query. Valid future work — not current scope.")
      (pipeline-position "after step4 POROOL retrieval, before step5 reasoning")
      (finding "AR-01")
      (resolution "accepted-by-design")
      (date "2026-05-29"))

    (decision "CLARIFY path populates full meta — AR-04"
      (status "fixed")
      (rationale
        "Ambiguous inputs triggering CLARIFY responses are high-value
         observability turns. Silent telemetry gaps on CLARIFY are
         production liabilities. All meta fields populated on normal
         path must be populated on CLARIFY path.")
      (finding "AR-04")
      (resolution "fixed-2026-05-29")
      (files-changed "cognitive_core.c CLARIFY block")))

  (resolved-findings

    (finding id "R12"
      (description "tool dispatch case-sensitive substring match")
      (resolution "confirmed-already-implemented")
      (fix "name_in_input() in tool_coordinator.c uses tolower() per-char loop; whole-word boundaries enforced; registered keyword must be lowercase, input side lowercased before comparison")
      (date "2026-05-31"))

    (finding id "AR-01"
      (description "SORPOROOL pipeline position post-retrieval")
      (resolution "accepted-by-design")
      (rationale "see architectural-decisions: post-retrieval position is correct and intentional")
      (date "2026-05-29"))

    (finding id "AR-04"
      (description "CLARIFY path skips meta population")
      (resolution "fixed")
      (fix "cognitive_core.c CLARIFY block now populates full meta")
      (date "2026-05-29"))

    (finding id "KANNIPPU-INIT-REGRESSION"
      (description "kn_init() returned -1 since 2026-05-29 config overhaul; kanippu=builtin; R35 regression")
      (root-cause "platform/windows/platform.c and platform/posix/platform.c treated tde_config_load as required symbol (goto fail); THARAVU v1.2 removed tde_config_load; DLL load failed before kn_init reached the config_load call site in core.c")
      (resolution "fixed")
      (fix "tde_config_load made optional in both platform.c files; NULL-guarded call in core.c; ini_path deprecated in kn_config_t; vocabulary_coordinator.c passes NULL ini_path explicitly; kn_log_bridge added to surface KANNIPPU logs in ARI log")
      (date "2026-05-30"))

    (finding id "R35-REGRESSION"
      (description "R35 single flush-reload path depended on kn_init succeeding; was broken by KANNIPPU-INIT-REGRESSION")
      (resolution "resolved — R35 re-confirmed holding")
      (date "2026-05-30")))

  (config-system
    (convention
      (ocfg "operational config — slm_load() at CLI/App layer before calling DLL create functions")
      (sexp "code graphs — never runtime parsed"))
    (split
      (thiraviyan.ocfg "THIRAVIYAN deployment config: arivular/ocfg_path pointer + porool-context + porool-sessions + governance")
      (arivular.ocfg  "ARIVULAR knowledge config: knowledge + retrieval + graphs + pipeline; read by CLI/App before arivular_create(); ARIVULAR_WITH_SLM KEPT for runtime S-expression (ari:plan) processing only; slm_load(config) REMOVED from arivular_create()"))
    (entry-point "thiraviyan.ocfg -> arivular.ocfg_path -> arivular.ocfg")
    (loader "SLispManager slm_load() + slm_find() + slm_attr()")
    (path-resolution "slm_resolve_path() relative to .ocfg file location")
    (pattern
      "(section-name (key value) (key value))")
    (accessor-pattern
      "slm_node_t* s = slm_find(cfg, \"section\");
       const char* v = slm_attr(s, \"key\");
       long        i = slm_attr_i(s, \"key\", default);
       double      f = slm_attr_f(s, \"key\", default);"))
  (known-build-divergences
    (divergence
      id "AB-01"
      severity HIGH
      description "CMakeLists.txt project VERSION 0.1.0 does not match source header version ARIVULAR_VERSION='1.0.0'"
      file "CMakeLists.txt:2"
      actual "project(Arivular VERSION 0.1.0 LANGUAGES C)"
      expected "project(Arivular VERSION 1.0.0 LANGUAGES C)"
      status open))
  (cli
    (executable "arivular.exe  [built from test/sample/ari_cli.c as ari_cli target]")
    (repl-commands
      (:help :? :stats :meta :log :health :monitor :config :new :quit :exit :q))
    (subcommands
      (train
        (added "2026-06-01")
        (modes
          (vocabulary "-i <vocab.csv> -o <db.table>  → knowledge/db/table.ovoc")
          (knowledge  "-j <domain.json> -o <db.table> → knowledge/db/table_knowledge.ogph")
          (semantic   "-j <domain.json> -o <db.table> → knowledge/db/table_semantic.ogph")
          (context    "-f <file> --db <db> --table <table> [--concept] [--tags] [--importance] [--related] [--section] [--type]  → knowledge/db/table.odat + .ovec"))
        (base-path "from arivular.ocfg knowledge.root via configure_from_ocfg / tde_get_base_path")
        (gates
          (ARIVULAR_WITH_SORPAYIR "required for vocabulary / knowledge / semantic modes")
          (ARIVULAR_WITH_POROOL   "required for context mode")))
      (stats
        (added "2026-06-01")
        (flags
          (-v "db.table  → print vocab file path + word count")
          (-g "db.table  → print graph path, nodes, edges for _knowledge / _semantic / bare variants"))
        (gate "ARIVULAR_WITH_SORPAYIR required for output")))
    (dispatch-order
      "train/stats checked BEFORE flag-parse loop; configure_from_ocfg runs first to set base_path"))
  (meta
    (audit-verified "2026-05-31")
    (audit-status   "final-build-complete")
    (audit-notes    "Final Build Sequence 2026-05-30: all 11 DLLs rebuilt. 2026-05-31 Clean Restructure: stale test corpus removed (nerf/conversational-ai/msa), domain knowledge restructured to db.table logical path, vocab renamed general.english->general.languages [MISTAKE — reverted 2026-06-02: 'general.languages' is not a valid per-language name; per-language design requires 'general.english', 'general.tamil' etc.; ARI_DEFAULT_VOCAB_NAME, all fallbacks, ari_cli.c defaults, OVOC_CONTRACT.md corrected; ari_lang_vocab_suffix() added to language_detector], graph renamed arivuporool.domain->general.knowledgegraph (57 nodes 62 edges), arivular.ocfg graphs section changed from (root) to (knowledge, semantics), avp_cfg.domain_graph wired from cfg->avp_domain_graph (AR-05 fixed), 5 domain tables ingested (invoice/browserautomation/windowsautomation/apiintegration/errorrecovery), .sxp files renamed to .ocfg, health_coverage=10/10, E2E conf=0.87.")
    (kannippu-init-fix "2026-05-30: KANNIPPU-INIT-REGRESSION resolved. Root cause was platform.c treating tde_config_load as a required DLL symbol (goto fail) — absent from THARAVU v1.2. Fixed: optional symbol load in both platform/windows/platform.c and platform/posix/platform.c. kanippu=ok, health_coverage=10/10, R35 re-confirmed holding, kn_log_bridge added. E2E conf=0.72 (stable).")
    (pre-production-polish-2026-05-31
      "R12: name_in_input() case-insensitive dispatch confirmed; status updated RESOLVED in ECOSYSTEM.sexp and ARIVULAR.sexp"
      "Plan quality: starts_like_fragment() + has_action_word() added to response_generator.c; step_is_usable() min-len 20->15 with action-word gate; fallback condition < 2 steps; arivular.dll rebuilt"
      "Domain expansion: rpa_domain_v2.json 38 concepts; general.knowledgegraph rebuilt 57 nodes 62 edges (was arivuporool.domain 34/27)"))))
