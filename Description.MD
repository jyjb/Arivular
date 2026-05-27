# ARIVULAR Ecosystem — Complete Module & Dependency Reference

**Generated:** 2026-05-25  
**Session:** ANALYSIS-2026-05-25 → FINAL-AUDIT-2026-05-25  
**Scope:** All 9 source modules + build artifacts + wiring state  
**Status:** v1.0.0 — Parallel Cognitive Pipeline architecture (KANNIPPU transformer + POROOL lane → SORPOROOL)

---

## 1. Ecosystem Overview

ARIVULAR (அறிவுலர்) is a cognitive operational intelligence engine. It is **not** a RAG system — it is a cognitive orchestration layer that coordinates specialized subsystem libraries to process natural language and produce machine-native S-expression operational plans.

### Processing Pipeline (7 Stages — Parallel Architecture)

```
Input (UTF-8, max 16 384 B)
  │
  ├─ Stage 1 — Language Detection        [language_detector.c]
  ├─ Stage 2 — Text Normalization        [transformation_coordinator.c → built-in (KANNIPPU kn_normalize not exported)]
  │              └─ AARIVAALAN per-request vocabulary normalization (AD-W01 resolved)
  ├─ Stage 3 — Vocabulary Processing     [vocabulary_coordinator.c → SORKUVAI]
  │
  ├─ Stage 4 — Parallel Retrieval (two lanes):
  │   ├─ Lane A: KANNIPPU transformer encode        [vocabulary_coordinator.c → kn_encode()]
  │   │            4-head self-attention, dim=64 → attended_sequence_vector (L2-normalized)
  │   └─ Lane B: POROOL context retrieval           [context_coordinator.c → POROOL]
  │                query vector = attended_sequence (Lane A) or mean-pooled SORKUVAI fallback
  │
  │              ── SORPOROOL Cognitive Pass (post Stage 4, pre Stage 5) ──
  │              ari_sp_process_session() receives kn_result (Lane A) + ctx_result (Lane B)
  │              → entity extraction + contradiction detection + THARAVU persistence
  │              → (cognitive_state ...) injected into plan output
  │
  ├─ Stage 5 — Reasoning                 [reasoning_engine.c + MADHIPOROOL confidence gate]
  │              SORPOROOL cognitive state biases: contradiction penalty, workflow block,
  │              policy violation escalation
  ├─ Stage 6 — Planning                  [planning_engine.c + MADHIPOROOL plan validation]
  └─ Stage 7 — Response Generation       [response_generator.c]
                │
                └─ Output: (ari:plan ...) S-expression
                   + (cognitive_state (session ...) (contradictions N) ...) when sorporool_active=1
```

### Runtime Constraints

| Constraint | Value |
|---|---|
| Max input length | 16 384 bytes (ARI_MAX_INPUT_LEN) |
| Max registered tools | 16 |
| Max modules in registry | 8 (ari_gen_registry_t) |
| Singleton enforcement | One engine per process |
| Output format | S-expression operational plan |

---

## 2. Module Inventory

### 2.1 THARAVU — Binary Storage Engine

| Property | Value |
|---|---|
| Version | 1.0 |
| Language | C99 |
| DLL | `build/tharavu.dll` ✓ |
| Public header | `src/include/tharavu_dll.h` |
| API prefix | `tde_*` |
| ABI version | 2 |

**Purpose:** Foundation storage layer for the entire ecosystem. Provides three purpose-built binary file formats — tabular data (ODAT), vocabulary hash maps (OVOC), and dense float vector stores (OVEC) — without requiring a database server. All writes are atomic (write-to-temp then rename). All reads are zero-copy mmap where possible.

**File formats:**
- `.odat` — row/column table, mmap-backed, typed cells (INT32, INT64, FLOAT, STRING, BLOB)
- `.ovoc` — vocabulary hash map: word → token_id (O(1)), plus reverse lookup, 64-bit flags, embedded float vector per entry
- `.ovec` — fixed-stride float array store: row_id → float[dim], with brute-force cosine top-k search

**API groups:**

| Group | Key functions |
|---|---|
| Lifecycle & Config | `tde_config_load(ini_path)`, `tde_set_base_path()`, `tde_open()`, `tde_close()`, `tde_save()` |
| Schema | `tde_create()`, `tde_row_count()`, `tde_col_count()`, `tde_col_name()`, `tde_file_type()` |
| Cell read | `tde_get_cell_type()`, `tde_get_int32()`, `tde_get_float32()`, `tde_get_string()` |
| Row write | `tde_row_begin()`, `tde_row_set_*()`, `tde_row_commit()`, `tde_row_discard()` |
| Cell update / delete | `tde_update_int32/float32/string()`, `tde_delete_row()` |
| Query | `tde_find()`, `tde_find_ids()` |
| Vocab lookup (OVOC) | `tde_vocab_lookup()`, `tde_vocab_reverse_lookup()`, `tde_vocab_lookup_batch()` |
| Vector ops (OVEC) | `tde_vector_get_row()`, `tde_vector_get_ptr()`, `tde_vector_search_topk()` |
| File builders | `tde_build_vocab()`, `tde_build_vectors()` |
| Export | `tde_export_csv()` |
| Errors | `tde_last_error()`, `tde_strerror()` |

**Internal architecture:**
- `data_engine.c` — ODAT/OVOC/OVEC implementation, mmap management
- `platform.c` — OS abstraction (mmap, LockFileEx / fcntl, endian-safe I/O)
- Locking: `.lock` sidecar file, multi-process safe
- Logical name resolution: `"db.table"` → `{base_path}/db/table.{odat|ovoc|ovec}`

**Dependencies:** libc, libm only.

**Used by:** SORKUVAI (vocab storage), POROOL (index + chunks), SORPAYIR (output .ovoc), SORPOROOL (cognitive state tables), ARIVULAR (via tharavu_coordinator.c).

---

### 2.2 SORKUVAI — Vocabulary & Embedding Engine

| Property | Value |
|---|---|
| Version | 1.0 |
| Language | C99 |
| DLL | `build/sorkuvai.dll` ✓ |
| Public header | `include/sorkuvai_dll.h` |
| API prefix | `ve_*` / `sk_*` |

**Purpose:** Tokenization, vocabulary management, and deterministic embedding generation. Maintains a persistent THARAVU .ovoc vocabulary with per-token domain+intent flags (64-bit bitmask) and a synonym/antonym/relation graph. Generates deterministic Xavier LCG embeddings seeded by FNV-1a hash of each word.

**Embedding algorithm:** FNV-1a hash seed → LCG PRNG → Xavier-initialized floats → L2-normalize. Dimension configurable at compile time (default 64, `SK_DEFAULT_DIM`).

**API groups:**

| Group | Key functions |
|---|---|
| Lifecycle | `ve_init(vocab_logical_name, ini_path)`, `ve_cleanup()` |
| Tokenization | `ve_tokenize()`, `ve_process_text()`, `ve_free_tokens()`, `ve_free_ids()` |
| Vocab lookup | `ve_get_token_id()`, `ve_get_word()` |
| Embeddings | `ve_get_vector()`, `ve_generate_vector()` |
| Similarity | `ve_cosine_similarity()` |
| Flags (domain+intent) | `ve_set_word_flags()`, `ve_get_word_flags()`, `ve_word_has_flag()`, `ve_flag_id()` |
| Synonym/relation graph | `ve_add_synonym()`, `ve_synonym_lookup()`, `ve_add_relation()`, `ve_get_relations()` |
| Pluggable tokenizer | `ve_set_tokenizer(fn, userdata)` |
| Reload | `ve_reload_vocab()` |
| Introspection | `sk_get_dim()`, `sk_vocab_size()` |
| Logging | `sk_set_log_fn()` |
| Errors | `ve_last_error()`, `ve_strerror()` |

**Defined flag domains:** GENERAL, FOOD, TECHNOLOGY, SCIENCE, MATHEMATICS, LANGUAGE, ARTS, HISTORY, GEOGRAPHY, MEDICAL, LAW, BUSINESS, NATURE, SPORTS, RELIGION, POLITICS, AUTOMATION, PHYSICS, CHEMISTRY, COMPUTING, LINGUISTICS

**Defined intent flags (bits 32–36):** COMMAND, QUESTION, CLARIFY, GREETING, CONFIRM

**Internal architecture:**
- Core engine (vocab hash, reverse index), embedding generation, flag storage
- Synonym engine, relation engine (PARENT/CHILD/ANTONYM/RELATED directed graph)
- Hot-reload manager (discards unsaved in-memory changes on reload)
- Thread-safety: `ve_init`/`ve_cleanup`/`ve_set_tokenizer` must be single-threaded; all other calls are thread-safe

**Dependencies:** THARAVU (for .ovoc persistence).

**Used by:** POROOL (internal ve_init for query embedding), SORPAYIR (relationship registration), ARIVULAR via vocabulary_coordinator.c.

**Note:** SORKUVAI is a process-global singleton. Only one vocabulary active per process. This is the root cause of the ARIVULAR singleton constraint.

---

### 2.3 POROOL — Context Retrieval & Re-ranking Engine

| Property | Value |
|---|---|
| Version | — (unversioned) |
| Language | C99 |
| DLL | `build/porool.dll` ✓ |
| Public header | `src/include/porool.h` (source dir misnamed `scr/`) |
| API prefix | `porool_*` |

**Purpose:** Multi-format document ingestion, chunking, embedding, and retrieval. Ingests documents (txt, pdf, jpg, png, docx, xlsx), chunks them, embeds chunks via an internal SORKUVAI instance, indexes in THARAVU, and provides top-k semantic search with query-aware re-ranking.

**API groups:**

| Group | Key functions |
|---|---|
| Lifecycle | `porool_init(config_path)`, `porool_refresh()`, `porool_shutdown()` |
| Embedding | `porool_embed_query(query, embedding, dim)` |
| Retrieval | `porool_retrieve()`, `porool_retrieve_from()`, `porool_retrieve_target()` |
| Re-ranking | `porool_rerank()`, `porool_rerank_query()` |
| Context assembly | `porool_build_context()` |
| All-in-one pipelines | `porool_query()`, `porool_query_from()`, `porool_query_target()` |
| Ingestion | `porool_ingest()`, `porool_ingest_with_meta()` |
| Query expansion | `porool_synonym_add()`, `porool_phrasing_reload()`, `porool_phrasing_add()` |
| Memory | `porool_free()`, `porool_free_results()` |
| Introspection | `porool_dim()` |

**Target syntax for retrieval:** `"ALL"`, `"db"`, `"db.table"`

**Re-ranking weights:** cosine similarity + length score + source priority + definitional bonus + term-overlap bonus

**Internal architecture:**
- `porool.c` — main API, retrieval, re-ranking, context assembly
- `porool_extract.c` — document extraction, chunking, format handling
- External tool dependencies for non-txt formats: pdftotext, tesseract, docx2txt, xlsx2csv

**Dependencies:** THARAVU (index/chunk storage), SORKUVAI (internal ve_init).

**Used by:** ARIVULAR via context_coordinator.c, SORPOROOL Stage 2.

**R31 resolved (2026-05-25):** `porool_build_context()` now accepts `float ctx_min_score` parameter; chunks scoring below threshold are skipped (`porool.c:935`). All three query call sites pass `g_cfg.ctx_min_score`. Default 0.0 (no filtering). INI key `ctx_min_score` is parsed and stored.

---

### 2.4 KANNIPPU — Text Transformation Engine

| Property | Value |
|---|---|
| Version | 1.0 |
| Language | C17 |
| DLL | `build/kannippu.dll` ✓ |
| Public header | `src/include/kannippu.h` (aggregates sub-headers) |
| API prefix | `kn_*` |

**Purpose:** Transformer-enhanced text encoding engine. Implements scaled dot-product multi-head self-attention over SORKUVAI token embeddings, producing attention-weighted sequence vectors for semantically richer retrieval. Also handles agglutinative/morphological text transformation (abbreviation expansion, word segmentation, stemming, normalization — Stage 2 text normalization not yet exported; built-in ARIVULAR normalizer used for Stage 2).

**Sub-headers exposed via `kannippu.h`:**
- `kanippu/platform.h` — OS abstraction
- `kanippu/log.h` — logging subsystem
- `kanippu/memory.h` — arena allocation (`kn_scratch_acquire/release`)
- `kanippu/transform.h` — main transformation API
- `kanippu/sequence.h` — sequence/token operations
- `kanippu/transition.h` — state transition model
- `kanippu/attention.h` — multi-head self-attention (`kn_softmax`, `kn_multihead_attention`)
- `kanippu/pool.h` — attention pooling + dot product (`kn_attention_pool`, `kn_dot_product`)
- `kanippu/context.h` — execution context
- `kanippu/scheduler.h` — task scheduler
- `kanippu/core.h` — engine init/teardown + transformer encode API

**Transformer configuration (runtime-configurable via `kn_config_t`):**

| Parameter | Default | Description |
|---|---|---|
| `heads` | 4 | Number of attention heads |
| `head_dim` | 16 | Dimensions per head |
| `max_seq_len` | 512 | Maximum tokens per `kn_encode()` call |
| `attention_temp` | 1.0 | Softmax temperature |
| `top_k_attention` | 5 | Top-k for `kn_token_attention()` |

Invariant enforced at init: `heads × head_dim == embedding_dim` (auto-adjusts or falls back to 1 head).

**Key functions:**

| Function | Description |
|---|---|
| `kn_init(cfg)` | Initialize; loads THARAVU+SORKUVAI, sets transformer globals |
| `kn_dim()` | Embedding dimension (64 default, from SORKUVAI) |
| `kn_encode(token_ids, n, arena, out)` | Full transformer encode → L2-normalized sequence vector |
| `kn_context_embed(ctx, text, buf, dim)` | Text → embedding (calls `kn_encode` internally; upgraded from mean-pool) |
| `kn_token_similarity(result, pos_a, pos_b)` | Attention weight between two token positions |
| `kn_token_attention(result, pos, top_k)` | Top-k attending tokens for a given position |
| `kn_sequence_similarity(seq_a, seq_b, dim)` | Cosine similarity between two sequence vectors |
| `kn_dot_product(a, b, dim)` | Raw dot product |
| `kn_heads()`, `kn_head_dim()`, `kn_max_seq_len()` | Runtime introspection |
| `kn_scratch_acquire/release()` | Arena lifecycle |

**`kn_encode()` algorithm:**
1. Fetch SORKUVAI embeddings for each token_id → E matrix [n × dim]
2. Run `kn_multihead_attention(E, n, dim, heads, head_dim, temp)` — scaled dot-product per head, outputs attended tokens O [n × dim] + mean attention weights W [n × n]
3. `kn_attention_pool(O, W, n, dim)` — importance-weighted sum (column sums of W → softmax → weighted sum of O) → L2-normalized sequence vector

**Internal architecture:**
- `core.c` — singleton init/destroy, `kn_encode()`, attention similarity queries
- `attention.c` — `kn_softmax()`, `kn_multihead_attention()` (scaled dot-product, arena-only)
- `pool.c` — `kn_attention_pool()` (L2-normalized pooling), `kn_dot_product()`
- `context.c`, `sequence.c`, `transform.c`, `transition.c` — pipeline stages
- `memory.c` — arena allocator
- `scheduler.c` — task scheduling
- `log.c` — internal logging

**Memory model:** All hot-path allocations from caller-provided arena — no malloc/free in `kn_encode`, `kn_multihead_attention`, or `kn_attention_pool`. Peak arena for 512-token sequence ≈ 1.18MB (well under 10MB budget).

**Dependencies:** THARAVU (vocabulary), SORKUVAI (embedding base).

**Used by:** ARIVULAR via `vocabulary_coordinator.c` (Lane A of parallel pipeline — `kn_encode` called per-request when KANNIPPU configured and tokens available). Also via `transformation_coordinator.c` for optional Stage 2 text normalization (currently inactive — R20/OG-02).

**Open issues:**
- R20/OG-02: Stage 2 text normalization (`kn_normalize`) not exported by KANNIPPU. `transformation_coordinator.c` uses built-in normalizer. KANNIPPU IS active for Stage 4 transformer encode (Lane A). Documented accepted behavior.
- R33: KANNIPPU loads THARAVU/SORKUVAI by relative DLL paths (DLL planting risk on Windows). Accepted LOW.

---

### 2.5 SORPAYIR — Vocabulary Training Engine

| Property | Value |
|---|---|
| Version | 1.1 |
| Language | C99 |
| DLL | `build/sorpayir.dll` ✓ |
| Public header | `src/include/sorpayir.h` |
| API prefix | `sorpayir_*` |

**Purpose:** Vocabulary acquisition, curation, and export. Reads CSV glossaries, adds new words with deterministic vectors to THARAVU .ovoc files, nudges existing word vectors toward synonym vectors (alpha blending), and registers synonym/antonym relationships via SORKUVAI.

**Embedding algorithm:** Xavier LCG seeded by FNV-1a — **exactly matches SORKUVAI's `ve_generate_vector()`** (rewritten 2026-05-24, R21 resolved). Comment in `vector.c`: *"Algorithm matches SORKUVAI's ve_generate_vector() exactly — R21 root fix"*.

**API groups:**

| Group | Key functions |
|---|---|
| Config & lifecycle | `sorpayir_init(cfg)`, `sorpayir_shutdown(ctx)` |
| Vocab loading | `sorpayir_load_ovoc()`, `sorpayir_load_ovoc_logical()` |
| Ingestion | `sorpayir_ingest_csv(ctx, csv_path)`, `sorpayir_ingest_word()` |
| Export | `sorpayir_write_ovoc()`, `sorpayir_write_ovoc_logical()` |
| Diagnostics | `sorpayir_vocab_count()`, `sorpayir_stats()`, `sorpayir_error_str()`, `sorpayir_version()` |

**Configuration (`SorpayirConfig`):** `vector_dim` (default 64), `nudge_alpha` (default 0.2 — synonym vector blend weight), `log_level`, `log_path`, `subjects_path`

**CSV ingestion (two-pass):** Pass 1 adds all words with deterministic Xavier vectors. Pass 2 links synonyms (nudge vectors toward synonym vectors by nudge_alpha) and registers antonyms via SORKUVAI.

**Internal architecture:**
- `sorpayir.c` — main API and lifecycle
- `csv_ingest.c` — CSV parsing, two-pass ingestion
- `vector.c` — Xavier LCG vector generation (R21-fixed)
- `synonym.c` — synonym blending logic
- `subject.c` — subject/domain classification
- `log.c`, `memory.c` — infrastructure

**Dependencies:** THARAVU (read/write .ovoc), SORKUVAI (relationship registration: `ve_add_synonym`, `ve_add_relation`).

**Used by:** ARIVULAR via sorpayir_coordinator.c (vocabulary building step).

---

### 2.6 MADHIPOROOL — Validation & Confidence Reasoning Engine

| Property | Value |
|---|---|
| Version | 1.0 |
| Language | C99 |
| DLL | `build/madhiporool.dll` ✓ |
| Public header | `src/include/madhiporool.h` |
| API prefix | `mp_*` |

**Purpose:** Explainable confidence evaluation and operational validation cortex. Computes a 6-factor confidence breakdown from observable pipeline state; validates operational plans for consistency; enforces bounded cognition (retry budget); checks context evidence quality; verifies semantic consistency between module descriptors. All scoring is deterministic weighted sum — no learned parameters.

**6-factor confidence model:**
1. Intent evidence (intent classification confidence × weight)
2. Context quality (mean chunk score × weight)
3. Retrieval top score (best chunk score × weight)
4. Evidence coverage (chunk count, capped)
5. Plan coherence (step count, context_required flag)
6. Semantic alignment (cross-module compat penalty)

**API groups:**

| Group | Key functions |
|---|---|
| Lifecycle | `mp_create()`, `mp_init()`, `mp_destroy()` |
| Weights | `mp_weights_default()`, `mp_set_weights()` |
| Confidence eval | `mp_evaluate_confidence(ctx, intent, evidence, out)`, `mp_conf_explain()` |
| Plan validation | `mp_validate_plan()` |
| Context validation | `mp_validate_context_evidence()` |
| Semantic check | `mp_validate_semantic_consistency()` |
| Recovery validation | `mp_validate_recovery()` |
| Bounds enforcement | `mp_enforce_bounds(ctx, budget, ctx_ready, report)` |
| Budget | `mp_budget_init()`, `mp_budget_consume()` |
| Utilities | `mp_version()`, `mp_verdict_name()` |

**Verdict enum:** `PASS=0`, `WARN=1`, `REJECT=2`

**Key types:** `mp_weights_t`, `mp_intent_evidence_t`, `mp_ctx_evidence_t`, `mp_module_compat_t`, `mp_plan_desc_t`, `mp_conf_t` (with reason string), `mp_validation_report_t`, `mp_cognition_budget_t`

**Design invariants:**
1. All scoring is deterministic weighted sum of observable pipeline factors
2. Every report carries a traced reason string (explainable)
3. Retry approval governed solely by `mp_cognition_budget_t`
4. No heap allocation in hot path (all value structs, stack-allocated)
5. Read-only — never modifies pipeline state

**ARIVULAR wiring (madhiporool_coordinator.c):**
- 4 active pipeline points: Step 4 ctx evidence check, correction loop gate (R18 fix), recovery validation, Step 6 plan validation + ESCALATE downgrade on REJECT
- Translation helpers: `ari_ctx_result_t → mp_ctx_evidence_t`, `ari_plan_t → mp_plan_desc_t`
- `sp_mp_evidence_t` from SORPOROOL blended into confidence evaluation (wired 2026-05-24)
- `ari_mp_sp_writeback()` updates THARAVU `sorporool.relationships` table with confidence gate and score per session

**Dependencies:** none (standalone computation module).

**Used by:** ARIVULAR via madhiporool_coordinator.c.

**Test status:** 85/85 unit tests passing.

---

### 2.7 AARIVAALAN — Semantic Enrichment & Vocabulary Evolution Engine

| Property | Value |
|---|---|
| Version | 1.0 |
| Language | C99 |
| DLL | `build/aarivaalan.dll` + `build/libaarivaalan.dll` ✓ |
| Public header | `src/include/aarivaalan.h` |
| API prefix | `av_*` |

**Purpose:** Vocabulary evolution engine and adaptive lexical augmentation layer. Acquires terms from external files (CSV, JSON dict, word-lists), verifies semantic consistency via drift detection, manages a bounded ontology graph, and maintains an immutable audit log of all lexical changes. Designed as an upstream preprocessing step before SORPAYIR ingestion.

**NOT the vocabulary trainer** (that is SORPAYIR's role). NOT a natural language generator. Does NOT connect to live external APIs (external acquisition connectors not implemented — only file-based acquisition available).

**Drift detection:** Character n-gram FNV-1a L2 embeddings (internal use only — not for retrieval pipeline). New term accepted only if cosine similarity to corpus ≥ `min_drift_cosine` (default 0.25).

**Capacity defaults (all bounded):**

| Resource | Limit |
|---|---|
| Vocab slots | 4 096 |
| Ontology nodes | 2 048 |
| Edges per node | 8 |
| BFS depth | 6 levels |
| Synonyms per term | 8 |
| Antonyms per term | 4 |
| Evolution log | 512-entry ring buffer |

**API groups:**

| Group | Key functions |
|---|---|
| Config & lifecycle | `av_config_defaults()`, `av_create()`, `av_init()`, `av_destroy()` |
| Acquisition | `av_acquire_term()`, `av_acquire_file()` |
| Semantic enrichment | `av_add_synonym()`, `av_verify_antonym()`, `av_normalize_term()` |
| Ontology | `av_ontology_link()`, `av_ontology_query_term()`, `av_ontology_dump()` |
| Drift detection | `av_compute_drift()`, `av_drift_check_new()` |
| Evolution audit log | `av_evolution_count()`, `av_evolution_get()`, `av_evolution_export()` |
| Integrity check | `av_check_integrity()` |
| Status | `av_term_count()`, `av_slot_utilization_pct()`, `av_term_describe()`, `av_status()` |

**Internal architecture:**
- `av_core.c` — init/destroy/config
- `av_acquire.c` — term acquisition (drift gate applied)
- `av_enrich.c` — synonym/antonym enrichment
- `av_drift.c` — embedding computation and drift gating
- `av_ontology.c` — iterative BFS ontology graph (no recursion; bounded depth)
- `av_evolution.c` — append-only ring buffer audit log
- `av_integrity.c` — full integrity pass

**ARIVULAR wiring (aarivaalan_coordinator.c):**
- Lifecycle: `ari_aav_create/init(voc_path)/cleanup/destroy`
- `aarivaalan_voc_path` in `ari_config_t`; auto-detects format (.csv/.json/wordlist)
- `ari_aav_normalize()` exposed for callers
- **AD-W01 resolved (2026-05-25):** `ari_aav_normalize_text()` called per-request in `cognitive_core.c` after Stage 2 text normalization. Splits text on whitespace, applies `av_normalize_term()` per token, rejoins. Non-fatal: on unavailability, normalized pointer unchanged.
- Descriptor: `ARI_CAP_NORMALIZE_TEXT | ARI_CAP_VOCAB_BUILD`, `embedding_model_id="ngram-fnv1a-v1"`

**Dependencies:** none (standalone; uses only libc/libm).

**Used by:** ARIVULAR via aarivaalan_coordinator.c.

**Test status:** 7/7 integration tests passing.

---

### 2.8 SORPOROOL — Document Semantic Cognition Engine

| Property | Value |
|---|---|
| Version | 2.0 |
| Language | C99 |
| DLL | `build/sorporool.dll` ✓ |
| Public header | `src/include/sorporool.h` |
| API prefix | `sp_*` |

**Purpose:** Document semantic cognition layer. Transforms textual and semi-structured documents into machine-native S-expression cognition structures via a **three-stage cognitive pipeline**: (1) document ingestion + segmentation + entity extraction, (2) pattern retrieval via POROOL + semantic enrichment + contradiction detection, (3) relationship synthesis + policy validation + cognitive state persistence to THARAVU.

**Document types understood:** INVOICE, CONTRACT, SOW, LEASE, PURCHASE_ORDER, EMAIL, SOP, WORKFLOW, FORM, REPORT

**S-expression semantic primitives:**
OBJECT, ACTOR, ACTION, STATE, GOAL, DEPENDENCY, CONSTRAINT, RESOURCE, RELATIONSHIP, TRANSITION, CONTEXT, VALIDATION, FAILURE, RECOVERY, POLICY, CONTRADICTION

**Capacity bounds:**

| Resource | Limit |
|---|---|
| Document buffer | 65 536 bytes |
| Max segments | 256 |
| S-expression depth | 8 levels |
| Segment text | 512 bytes |
| Cognitive state S-expression | 16 384 bytes |
| Session ID | 64 bytes |

**API groups:**

| Group | Key functions |
|---|---|
| Config & lifecycle | `sp_config_defaults()`, `sp_create()`, `sp_init()`, `sp_destroy()`, `sp_is_ready()` |
| Document processing | `sp_ingest()`, `sp_extract()`, `sp_reset()` |
| Cognitive pipeline | `sp_process_cognitive(ctx, session_id, text, len, out)` |
| MADHIPOROOL adapter | `sp_mp_evidence_from_cognitive(cst, mp_out)` |
| Introspection | `sp_segment_count()`, `sp_segment_get()`, `sp_version()`, `sp_strerror()` |

**Three-stage cognitive pipeline (`sp_process_cognitive`):**
1. **Stage 1:** `sp_ingest` → segmentation → entity extraction (actors/actions/obligations/timelines)
2. **Stage 2:** POROOL keyword + vector retrieval → semantic enrichment → contradiction detection (4 types: STATE_CONFLICT, POLICY_VIOLATION, THRESHOLD_OVERRIDE, CONSTRAINT_BREACH); F-02 LOW_CONFIDENCE flagging; INT64 timestamps
3. **Stage 3:** Relationship synthesis → policy validation → THARAVU persistence scoped by session_id → S-expression serialization

**Session ID strategies:** SP_SESSION_UUID (default), SP_SESSION_HASH, SP_SESSION_CALLER, SP_SESSION_SEQUENTIAL

**MADHIPOROOL adapter (`sp_mp_evidence_t`):** Surfaces `intent_confidence`, `context_quality`, `plan_coherence`, `contradiction_count`, `policy_violation_count` for MADHIPOROOL confidence evaluation.

**Embedding provenance tracking:** SORPAYIR_ORIGIN, SORKUVAI_ORIGIN, MIXED (F-02 mixed-space penalty applied in Stage 2)

**Internal architecture:**
- `sp_core.c` — main API
- `sp_entity.c` — entity extraction
- `sp_segment.c` — document segmentation (clause/field/block/list_item/header)
- `sp_pattern.c` — pattern matching (retrieval integration)
- `sp_keyword.c` — keyword extraction (loads from THARAVU .odat)
- `sp_cog_sexp.c` — S-expression serialization
- `sp_cog_util.c` — cognitive utilities
- `sp_domain.c` — domain mapping

**ARIVULAR wiring (sorporool_coordinator.c) — wired 2026-05-24:**
- `ari_sp_process_session()` implemented — full session entry point with UUID/HASH/CALLER strategy resolution
- Called in `cognitive_core.c` after Stage 4 context retrieval, before Stage 5 reasoning
- Cognitive state biases strategy selection: `contradiction_count` reduces `strategy_confidence`, `steps_blocked` biases CLARIFY, `policy_violations` escalates
- `(cognitive_state ...)` node injected into output S-expression when `sorporool_active == 1`
- `sp_mp_evidence_t → ari_mp_evaluate_confidence()` connected

**Dependencies:** THARAVU (cognitive state persistence), POROOL (Stage 2 retrieval — F-07 compliant).

**Used by:** ARIVULAR via sorporool_coordinator.c.

**Historical note:** Prior to 2026-05-24, the three-stage pipeline was never called from `cognitive_core.c` — only `ari_sp_parse_doc()` (document parsing) existed in the coordinator. Session continuity and contradiction detection were unreachable. Fully resolved by WIRE-2026-05-24 session.

---

### 2.9 ARIVULAR — Cognitive Orchestration Engine

| Property | Value |
|---|---|
| Version | 1.0.0 |
| Language | C17 |
| DLL | `build/arivular.dll` + `build/arivular_debug.dll` ✓ |
| Public header | `include/arivular.h` |
| API prefix | `ari_*` / `arivular_*` |

**Purpose:** Cognitive orchestration engine. Coordinates all 8 subsystem libraries through a parallel pipeline architecture — KANNIPPU transformer lane + POROOL retrieval lane → SORPOROOL cognitive state — to process natural language input and produce `(ari:plan ...)` S-expression operational plans. Does NOT store knowledge internally — all knowledge lives in THARAVU files under `knowledge/`.

**Singleton constraint:** Only one engine active per process. Enforced by `atomic_int s_engine_count` in cognitive_core.c. Root cause: SORKUVAI and KANNIPPU are process-global singletons.

**Configuration (`ari_config_t`):**

| Field group | Fields |
|---|---|
| Subsystem paths | `sorpayir_voc_path`, `sorpayir_csv_path`, `vocab_logical_name`, `tharavu_ini_path`, `context_ini_path`, `context_target`, `kanippu_path`, `aarivaalan_voc_path` |
| Retrieval tuning | `ctx_top_k`, `ctx_min_score`, `max_output_chars` |
| Cognition policy | `ari_cognition_policy_t` (intent/strategy thresholds, contradiction weights, keyword score tiers) |
| Session | `session_id[64]`, `session_id_strategy` |
| Logging | `log_level`, `log_callback`, `log_userdata` |

**Public API:**

| Group | Key functions |
|---|---|
| Lifecycle | `arivular_create(config)`, `arivular_destroy(engine)` |
| Processing | `arivular_process(engine, input, output, cap, meta_out)` |
| Tools | `arivular_register_tool(engine, name, fn, userdata, description)` |
| Diagnostics | `arivular_version()`, `arivular_last_error()`, `arivular_get_stats()`, `arivular_health_check()` |

**Response metadata (`ari_response_meta_t`):** lang_code, script, lang_confidence, intent, strategy, context_score, context_chunks, response_confidence, response_chars, used_retrieval, latency_us, step_us[7], tool_invoked, via_tool_dispatch, ambiguity_class, session_id, sorporool_active.
Note: `used_kanippu` not exposed in public meta (L-01 finding); KANNIPPU lane state tracked internally via `kn_result.ok` and DEBUG log.

**Coordinator files (bridge layer — one per subsystem):**

| Coordinator | Subsystem | Key exposed function |
|---|---|---|
| `tharavu_coordinator.c` | THARAVU | Data layer init/cleanup |
| `vocabulary_coordinator.c` | SORKUVAI | Tokenize + embed (routes through `kn_context_embed`) |
| `context_coordinator.c` | POROOL | Vector search + rerank + context assembly |
| `transformation_coordinator.c` | KANNIPPU | Runtime dlopen; text normalization (falls back to built-in — R20) |
| `sorpayir_coordinator.c` | SORPAYIR | Vocabulary building |
| `aarivaalan_coordinator.c` | AARIVAALAN | Semantic enrichment |
| `sorporool_coordinator.c` | SORPOROOL | `ari_sp_process_session()` — three-stage cognitive pipeline |
| `madhiporool_coordinator.c` | MADHIPOROOL | Confidence eval, plan validation, bounds enforcement |
| `tool_coordinator.c` | — | Tool dispatch (whole-word memcmp matching) |

**Pipeline source files:**
- `cognitive_core.c` — engine lifecycle + 7-stage orchestration
- `reasoning_engine.c` — intent classification + strategy selection
- `planning_engine.c` — response structure planning
- `response_generator.c` — UTF-8 S-expression composition
- `language_detector.c` — ISO-639-1 language + Unicode script detection

**Infrastructure files:**
- `memory_manager.c` — arena allocator (per-request, freed together)
- `logger.c` — logging with callback
- `scheduler.c` — task scheduling + `ari_sched_now_us()` (QPC on Windows, CLOCK_MONOTONIC on POSIX)
- `ari_contract.c` — ABI module descriptor system + observability ring
- `ari_crc32.c` — CRC32 for module descriptor integrity
- `intent_keywords_init.c` — keyword table initialization

**Runtime contract system (headers in `include/`):**
- `ari_contract.h` — `ari_module_descriptor_t` ABI struct + `ARI_CAP_*` + `ARI_COMPAT_*` flags + `ari_descriptor_init()`
- `ari_generation.h` — generation registry (max 8 slots), bump/acquire/validity API
- `ari_validation.h` — `ari_valid_result_t` + `ari_valid_report_t` + cross-module validation functions
- `ari_observability.h` — 64-entry ring, `ari_lifecycle_event_t`, health check callback

**Degradation modes:**

| Missing module | Effect |
|---|---|
| THARAVU | SORKUVAI and POROOL non-functional |
| SORKUVAI | Falls back to POROOL-only embedding |
| POROOL | Response generated without injected context |
| KANNIPPU | Built-in normalizer used (always active today via R20) |
| SORPOROOL | Cognitive state pipeline skipped; `sorporool_active = 0` |
| MADHIPOROOL | Confidence validation skipped; plan proceeds without bounds enforcement |
| AARIVAALAN | Semantic enrichment skipped |

**Dependencies:** All 8 subsystem DLLs (optional at runtime except THARAVU+SORKUVAI for retrieval).

---

## 3. Cross-Module Dependency Graph

```
                       ┌─────────────────────────────────┐
                       │           ARIVULAR v1.0.0        │
                       │   9 coordinators + cognitive_core│
                       └──────────────┬──────────────────┘
                                      │
         ┌──────────┬────────┬────────┼────────┬──────────┬──────────┬──────────┐
         ▼          ▼        ▼        ▼        ▼          ▼          ▼          ▼
     THARAVU    SORKUVAI  POROOL  KANNIPPU SORPAYIR  AARIVAALAN SORPOROOL MADHIPOROOL
      v1.0       v1.0      v—      v1.0     v1.1       v1.0      v2.0       v1.0
     (data)   (vocab+emb)(retrv) (xform)  (train)   (enrich)  (cognit)   (valid)
         ▲          ▲        ▲                │         │          │
         └──────────┴────────┘                │         │          │
           POROOL uses SORKUVAI               │         │          │
           for internal embedding             │         │          │
                                             ▼         │          │
                                       SORPAYIR writes .ovoc      │
                                       reads THARAVU .ovoc        │
                                                       │          │
                                             AARIVAALAN feeds     │
                                             terms upstream       │
                                             before SORPAYIR      │
                                                                  ▼
                                                        SORPOROOL persists
                                                        cognitive state to
                                                        THARAVU per session
                                                        sp_mp_evidence_t →
                                                        MADHIPOROOL
                                                        MADHIPOROOL writes
                                                        back to THARAVU
```

**Dependency matrix:**

| Module | Depends on |
|---|---|
| THARAVU | libc, libm only |
| SORKUVAI | THARAVU |
| POROOL | THARAVU, SORKUVAI (internal ve_init) |
| KANNIPPU | THARAVU, SORKUVAI |
| SORPAYIR | THARAVU, SORKUVAI |
| AARIVAALAN | libc, libm only |
| SORPOROOL | THARAVU, POROOL |
| MADHIPOROOL | libc, libm only |
| ARIVULAR | All above (optional at runtime) |

---

## 4. Build Matrix

All DLLs are present in `z:\._repos\ARIVULAR\build\` (post-build copy target).

| Module | DLL in ARIVULAR build/ | Version | Build method | Source repo |
|---|---|---|---|---|
| THARAVU | `tharavu.dll` ✓ | 1.0 | Root Makefile | Z:\._repos\Tharavu |
| SORKUVAI | `sorkuvai.dll` ✓ | 1.0 | Root Makefile | Z:\._repos\Sorkuvai |
| POROOL | `porool.dll` ✓ | — | Root Makefile | Z:\._repos\Porool (source dir: `scr/`) |
| KANNIPPU | `kannippu.dll` ✓ | 1.0 | Root Makefile | Z:\._repos\KANNIPPU |
| SORPAYIR | `sorpayir.dll` ✓ | 1.1 | Root Makefile | Z:\._repos\SORPAYIR |
| MADHIPOROOL | `madhiporool.dll` ✓ | 1.0 | CMake (Unix Makefiles) | Z:\._repos\MADHIPOROOL |
| AARIVAALAN | `aarivaalan.dll` + `libaarivaalan.dll` ✓ | 1.0 | CMake (Unix Makefiles) | Z:\._repos\AARIVAALAN |
| SORPOROOL | `sorporool.dll` ✓ | 2.0 | CMake (Unix Makefiles) | Z:\._repos\SORPOROOL |
| ARIVULAR | `arivular.dll` + `arivular_debug.dll` ✓ | 1.0.0 | CMake (Unix Makefiles) | Z:\._repos\ARIVULAR |

**Full ARIVULAR CMake configure command:**
```
cmake build \
  -DARIVULAR_WITH_SORPAYIR=ON \
  -DARIVULAR_WITH_THARAVU=ON \
  -DARIVULAR_WITH_SORKUVAI=ON \
  -DARIVULAR_WITH_POROOL=ON \
  -DARIVULAR_WITH_KANIPPU=ON \
  -DARIVULAR_WITH_MADHIPOROOL=ON \
  -DARIVULAR_WITH_AARIVAALAN=ON \
  -DARIVULAR_WITH_SORPOROOL=ON
cmake --build build
```

**Compiler:** GCC 15.2 x86_64-w64-mingw32 (`D:/programing/msys64/ucrt64/bin/gcc.exe`)  
**Make:** GNU Make 4.4 (`D:/programing/msys64/usr/bin/make.exe`)

---

## 5. Runtime Data Layout

All runtime data lives under `knowledge/` (renamed from `data/` on 2026-05-23).

```
knowledge/
  {vocab_db}/
    vocabulary.ovoc       ← SORKUVAI active vocabulary
                            (Xavier-v1 embeddings, 1 696 entries as of 2026-05-24)
  {context_db}/
    chunks.odat           ← POROOL chunk metadata
    chunks.ovec           ← POROOL chunk vectors (dim=64, 61 chunks as of 2026-05-24)
  sorporool/
    relationships.odat    ← MADHIPOROOL writeback
                            (session_id → mp_confidence_gate, mp_validation_score)
    [per-session cognitive state tables]

config/
  tharavu.ini             ← data_dir = ./knowledge
  porool.ini              ← data_dir = ./knowledge
```

---

## 6. Design Patterns Common Across Ecosystem

| Pattern | Description | Where used |
|---|---|---|
| Opaque handle | typedef'd struct pointers, no direct member access | All modules |
| Arena memory | Per-request pool; all temp freed together; zero per-call malloc | ARIVULAR, KANNIPPU |
| Thread-local errors | `*_last_error()` via TLS; no exception mechanism | All modules |
| Two-call pattern | First call size=0 returns required bytes; second call fills buffer | THARAVU, SORKUVAI, MADHIPOROOL, AARIVAALAN |
| Zero-copy mmap | Return direct mmap pointers (valid until handle closed) | THARAVU, SORKUVAI |
| Logical name resolution | `"db.table"` → `{base_path}/db/table.{ext}`, auto-creates dirs | THARAVU, SORKUVAI, POROOL, SORPOROOL |
| Atomic file I/O | Write to temp file then atomic rename | THARAVU |
| Bounded data structures | Fixed-size arrays everywhere; no unbounded growth | AARIVAALAN, SORPOROOL, MADHIPOROOL |
| Explainable results | Every verdict carries a traced reason string | MADHIPOROOL, AARIVAALAN |
| Immutable audit log | Append-only ring buffer for all state changes | AARIVAALAN (512-entry) |
| Module ABI descriptors | CRC32-checksummed capability/compat struct per module | ARIVULAR ari_contract.h |
| Graceful degradation | All ARIVULAR subsystems optional; engine continues with reduced capability | ARIVULAR |

---

## 7. Open Issues & Known Deviations

**Remaining open items (accepted or low-severity):**

| ID | Severity | Module | Description |
|---|---|---|---|
| R13 | ACCEPTED LOW | ARIVULAR | Tool output buffer fixed at 2 048 bytes regardless of `output_cap`; by design |
| R20/OG-02 | ACCEPTED LOW | KANNIPPU/ARIVULAR | Stage 2 text normalization (`kn_normalize`) not exported by KANNIPPU; built-in normalizer active for Stage 2. KANNIPPU IS active for Stage 4 transformer encode (Lane A). Documented. |
| R33 | ACCEPTED LOW | KANNIPPU | Loads THARAVU/SORKUVAI by relative DLL paths (DLL planting risk on Windows) |
| R34 | LOW | ARIVULAR | Session history UTF-8 truncation in log strings only (not data path) |
| F-07 | ROOT UNRESOLVED | POROOL | `porool.c:423` calls `ve_init()` at POROOL init; double ve_init when KANNIPPU also active. Current ve_init is idempotent so no crash; root risk accepted. |
| L-01 | LOW | ARIVULAR | `meta.used_kanippu` not in public `ari_response_meta_t`; KANNIPPU lane state tracked internally only |
| M-01 | MEDIUM | ARIVULAR/SORPOROOL | `(cognitive_state ...)` S-expression simplified: entity salience scores persisted to THARAVU but NOT surfaced in plan output |
| AARIVAALAN-API-GAP | ACCEPTED OPEN_GAP | AARIVAALAN | External dictionary API connectors not implemented; only file-based acquisition available |

**Resolved issues (confirmed by final audit 2026-05-25):**

| ID | Severity | Resolution | Session |
|---|---|---|---|
| SORPOROOL_PIPELINE_UNWIRED | CRITICAL | `ari_sp_process_session()` implemented and wired to main path | WIRE-2026-05-24 |
| R21 | HIGH | SORPAYIR vector algorithm unified with SORKUVAI (Xavier LCG) | WIRE-2026-05-24 |
| R19 | HIGH | Singleton guard (`atomic_int s_engine_count`) in cognitive_core.c | initial |
| R29 | HIGH | Early return in `ari_vocab_cleanup()` | initial |
| R7 | MOD | CRITICAL_SECTION + INIT_ONCE mutex; arivular_destroy() locked; singleton message corrected | R7-FIX-2026-05-25 |
| R12 | MOD | Case-insensitive whole-word tool dispatch (tolower on haystack side) | SMALL-FIXES-V1-2026-05-25 |
| R18 | MOD | `ari_mp_enforce_bounds()` gates correction loop | initial |
| R16 | MOD | `ARI_MAX_INPUT_LEN` enforced at cognitive_core.c:781 | initial |
| R25 | MOD | Resolved as consequence of R21; dim consistency confirmed | WIRE-2026-05-24 |
| R31 | LOW | `porool_build_context()` score filter active (porool.c:935) | SMALL-FIXES-V1-2026-05-25 |
| R35 | LOW | Single SORKUVAI flush-reload via KANNIPPU; logged at runtime | WIRE-2026-05-24 |
| R37 | LOW | `desc_porool.embedding_model_id = "xavier-lcg-v1"` set (cognitive_core.c:338) | SMALL-FIXES-V1-2026-05-25 |
| AD-W01 | NOTE | `ari_aav_normalize_text()` called per-request after Stage 2 | PARALLEL-PIPELINE-2026-05-25 |

---

## 8. Ecosystem Status Summary (2026-05-25 — v1.0.0 Final Audit)

**All 11 DLLs built and present in `z:\._repos\ARIVULAR\build\`.**

| Module | Version | Status | Notes |
|---|---|---|---|
| THARAVU | 1.0 | Fully operational | Foundation; no open issues |
| SORKUVAI | 1.0 | Fully operational | 1 696 vocab entries, Xavier-v1, dim=64 |
| POROOL | — | Fully operational | 61 chunks indexed; R31 resolved (score filter active) |
| KANNIPPU | 1.0.0 | Fully operational | kn_encode 4-head transformer active (Lane A); text normalization Stage 2 built-in (OG-02 accepted) |
| SORPAYIR | 1.1 | Fully operational | R21 resolved; algo=xavier-v1 matches SORKUVAI |
| MADHIPOROOL | 1.0 | Fully operational | 85/85 tests passing; sp_mp_evidence_t blended; THARAVU writeback active |
| AARIVAALAN | 1.0 | Fully operational | 7/7 tests passing; per-request normalization active (AD-W01 resolved); file-based acquisition |
| SORPOROOL | 2.0 | Fully operational (parallel pipeline) | Three-stage pipeline wired; receives KANNIPPU Lane A + POROOL Lane B; cognitive state persisted to THARAVU |
| ARIVULAR | 1.0.0 | Fully operational | Parallel pipeline active; `(ari:plan ...)` + `(cognitive_state ...)` confirmed; health check 9/9; 60/60+32/32+37/37+76/76 tests pass |

**Ecosystem verdict (FINAL-AUDIT-2026-05-25):**
> **OPERATIONAL AS COGNITIVE TASK INTELLIGENCE — PARALLEL PIPELINE**

**Output format (v1.0.0):**
```
(ari:plan
  (lang en)
  (objective ...)
  (confidence 0.60-0.77)
  (step (id 1) (action retrieve-context) (tool porool) (reason ...))
  ...
  (cognitive_state         ; injected when sorporool_active=1
    (session "...")
    (contradictions N)
    (steps_blocked N)
    (policy_violations N)
    (step_sequence N))
)
```

**Pending enhancements (post-v1.0.0):**
- M-01: Surface entity salience from SORPOROOL into `(cognitive_state ...)` S-expression node
- L-01: Add `used_kanippu` field to `ari_response_meta_t` public API
