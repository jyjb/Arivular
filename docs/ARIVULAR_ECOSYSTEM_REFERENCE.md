# ARIVULAR Ecosystem — Technical Reference

**Version:** 0.1.0 (Arivular), 1.0.0 (Tharavu/Sorkuvai/Kannippu), 1.1.0 (Sorpayir)  
**C Standards:** C17 (Arivular, Kannippu), C99 (all others)  
**Platform:** Windows (primary), POSIX (supported)  
**Documentation basis:** Source headers, implementation files, config files, CMakeLists.txt — no speculation.

---

## Table of Contents

1. [Executive Architecture Summary](#1-executive-architecture-summary)
2. [Ecosystem Component Map](#2-ecosystem-component-map)
3. [Runtime Dependency Graph](#3-runtime-dependency-graph)
4. [Runtime Lifecycle](#4-runtime-lifecycle)
5. [THARAVU API Reference](#5-tharavu-api-reference)
6. [SORKUVAI API Reference](#6-sorkuvai-api-reference)
7. [POROOL API Reference](#7-porool-api-reference)
8. [SORPAYIR API Reference](#8-sorpayir-api-reference)
9. [KANNIPPU API Reference](#9-kannippu-api-reference)
10. [ARIVULAR API Reference](#10-arivular-api-reference)
11. [File Format Specification](#11-file-format-specification)
12. [Configuration Reference](#12-configuration-reference)
13. [Runtime Workflow Guide](#13-runtime-workflow-guide)
14. [Integration Guide](#14-integration-guide)
15. [Risk and Gap Assessment](#15-risk-and-gap-assessment)
16. [Practical Examples](#16-practical-examples)

---

## 1. Executive Architecture Summary

ARIVULAR is a deterministic, retrieval-augmented response pipeline implemented entirely in C. It does **not** contain a neural network, generative model, transformer, or any learned weights. It does **not** perform natural language generation. Every response is assembled from retrieved document chunks using template-driven formatting rules.

### What the system actually does

1. Accepts a UTF-8 text query.
2. Detects its language and Unicode script from character ranges.
3. Normalizes the text (lowercase, whitespace, optional abbreviation expansion via KANNIPPU).
4. Tokenizes and embeds the query using SORKUVAI (deterministic Xavier-initialized floats keyed by FNV-1a hash of word bytes).
5. Retrieves the top-k most similar document chunks from a binary vector store via brute-force cosine similarity (POROOL → THARAVU).
6. Re-ranks retrieved chunks by a weighted composite score (cosine × w1 + length score × w2 + source priority × w3 + optional definitional bonus × w4 + term-overlap bonus × w5).
7. Classifies input intent (QUESTION/COMMAND/STATEMENT/GREETING/CLARIFY/CONFIRM) and selects a response strategy (RETRIEVAL/DIRECT/HYBRID/ESCALATE/CLARIFY) using rule-based heuristics.
8. Plans the response structure (PARAGRAPH/QA/SUMMARY/GREETING/ESCALATE mode).
9. Assembles a response by concatenating retrieved text with deterministic formatting templates.
10. Emits lifecycle events to a 64-entry ring buffer for observability.

### What the system does not do

- Does not generate novel text from a language model.
- Does not learn from queries or update embeddings at query time.
- Does not perform attention or transformer operations.
- Does not perform approximate nearest-neighbor search (ANN); search is brute-force linear scan.
- Does not support multimodal input natively (OCR requires external tools: tesseract, pdftotext, docx2txt, xlsx2csv).
- Does not maintain conversation history beyond the current request (session ring depth = 8, but each `arivular_process` call is independent).

### Computational model

| Capability | Mechanism | Present |
|---|---|---|
| Tokenization | Delimiter-based, configurable | Yes |
| Dense embeddings | Deterministic FNV-1a/Xavier float vectors | Yes |
| Semantic retrieval | Brute-force cosine similarity top-k | Yes |
| Re-ranking | Weighted multi-signal scoring | Yes |
| Intent classification | Rule-based string pattern matching | Yes |
| Response generation | Template concatenation of retrieved chunks | Yes |
| Vocabulary training | Character n-gram FNV-1a + synonym nudge | Yes |
| Hot reload | SORKUVAI vocab reload with generation tracking | Yes |
| Approximate nearest neighbor | — | No |
| Neural/transformer inference | — | No |
| Generative text synthesis | — | No |
| Learned similarity | — | No |

---

## 2. Ecosystem Component Map

```
┌─────────────────────────────────────────────────────────────────────┐
│                        ARIVULAR (0.1.0)                             │
│                    arivular.dll / arivular.exe                      │
│                                                                     │
│  ┌──────────────┐  ┌──────────────┐  ┌──────────────┐             │
│  │  Language    │  │  Reasoning   │  │  Planning    │             │
│  │  Detector    │  │  Engine      │  │  Engine      │             │
│  └──────────────┘  └──────────────┘  └──────────────┘             │
│  ┌──────────────┐  ┌──────────────┐  ┌──────────────┐             │
│  │  Response    │  │  Tool        │  │  Scheduler   │             │
│  │  Generator   │  │  Coordinator │  │  (tracing)   │             │
│  └──────────────┘  └──────────────┘  └──────────────┘             │
│  ┌──────────────────────────────────────────────────┐             │
│  │  Contract / Generation / Validation / Observ.   │             │
│  │  ari_contract.h  ari_generation.h               │             │
│  │  ari_validation.h  ari_observability.h           │             │
│  └──────────────────────────────────────────────────┘             │
│                                                                     │
│  Coordinators (DLL loading + error mapping + arena buffering):      │
│  ┌────────────────┐  ┌─────────────────┐  ┌──────────────────┐    │
│  │ vocab_coord    │  │ context_coord   │  │ transform_coord  │    │
│  │ → SORKUVAI     │  │ → POROOL        │  │ → KANNIPPU(opt.) │    │
│  └────────────────┘  └─────────────────┘  └──────────────────┘    │
│  ┌────────────────┐  ┌─────────────────┐                           │
│  │ sorpayir_coord │  │ tharavu_coord   │                           │
│  │ → SORPAYIR     │  │ → THARAVU       │                           │
│  └────────────────┘  └─────────────────┘                           │
└─────────────────────────────────────────────────────────────────────┘
         │                    │                    │
         ▼                    ▼                    ▼
  SORKUVAI (1.0.0)     POROOL (n/a)        SORPAYIR (1.1.0)
  sorkuvai.dll         porool.dll          sorpayir.dll
  Tokenize/Embed       RAG pipeline        Vocab training
         │                    │
         └──────────┬─────────┘
                    ▼
            THARAVU (1.0.0)
            tharavu.dll
            Binary data layer
            ODAT / OVOC / OVEC

  KANNIPPU (1.0.0)
  kannippu.dll
  Text transforms (optional, runtime-loaded)
```

### Repository locations

| Repository | DLL | Static lib | Version | C std |
|---|---|---|---|---|
| `Z:\._repos\Tharavu` | `tharavu.dll` | `libtharavu_dll.a` | 1.0.0 | C99 |
| `Z:\._repos\Sorkuvai` | `sorkuvai.dll` | `libsorkuvai_dll.a` | 1.0.0 | C99 |
| `Z:\._repos\KANNIPPU` | `kannippu.dll` | `libkannippu.a` | 1.0.0 | C17 |
| `Z:\._repos\Porool` | `porool.dll` | `libporool.a` | — | C99 |
| `Z:\._repos\SORPAYIR` | `sorpayir.dll` | `libsorpayir.a` | 1.1.0 | C99 |
| `Z:\._repos\Arivular` | `arivular.dll` | — | 0.1.0 | C17 |

All build outputs land in each repo's `build/` subdirectory. Arivular's CMake post-build step copies all subsystem DLLs and EXEs into `Z:\._repos\Arivular\build\`.

---

## 3. Runtime Dependency Graph

Arrows mean "depends on at link/load time":

```
arivular.dll
  ├── sorkuvai.dll   (vocabulary, embeddings)
  │     └── tharavu.dll  (binary storage)
  ├── porool.dll     (context retrieval)
  │     ├── sorkuvai.dll
  │     └── tharavu.dll
  ├── sorpayir.dll   (vocabulary training, pre-init)
  │     ├── tharavu.dll
  │     └── sorkuvai.dll
  └── kannippu.dll   (optional, runtime dlopen)
        (no link-time dependency; loaded by kn_dll_open / LoadLibrary)
```

THARAVU has no dependencies on other ecosystem DLLs. It is the foundation layer.

SORKUVAI and POROOL both independently call into THARAVU. They each hold separate tde_handle_t instances for their respective data files. There is no shared global THARAVU state between them.

KANNIPPU is never linked at compile time by Arivular. Arivular's `transformation_coordinator.c` uses the platform's runtime loader (`kn_dll_open` / `LoadLibrary`) to open it. If the DLL is absent, the coordinator falls back to built-in normalization (lowercase + whitespace collapse); `arivular_create` still succeeds.

---

## 4. Runtime Lifecycle

### Initialization order (arivular_create)

```
1. Allocate arivular_engine_t + persistent arena (64 KB)
2. Initialize logger (level, callback)
3. Initialize observability ring (ari_obs_create)
4. Initialize generation registry (ari_gen_registry_create)
5. Initialize scheduler
6. Initialize memory manager
7. Initialize language detector (no external deps)
8. Initialize transformation coordinator
   └── Attempt KANNIPPU dlopen (non-fatal if absent)
9. Initialize sorpayir coordinator
   └── sorpayir_init → sorpayir_load_ovoc OR sorpayir_ingest_csv
   └── sorpayir_write_ovoc (compile .voc file for Sorkuvai)
10. Initialize vocabulary coordinator
    └── ve_init(vocab_logical_name, ini_path)
    └── Register SORKUVAI descriptor + generation + emit EVT_MODULE_INIT
11. Initialize context coordinator
    └── porool_init(context_ini_path)
    └── Register POROOL descriptor + generation + emit EVT_MODULE_INIT
12. Register ARIVULAR self-descriptor
13. Run ari_obs_health_check (ecosystem-wide validation)
    └── Emit EVT_VALIDATION_OK or EVT_VALIDATION_FAIL
14. Return engine handle (or NULL if any step 9-11 fails fatally)
```

Steps 9–11 are all fatal: if SORPAYIR, SORKUVAI, or POROOL fail to initialize, `arivular_create` returns NULL.

### Per-request pipeline (arivular_process)

```
Step 0  LANG_DETECT   ari_lang_detect(input_utf8)
Step 1  TRANSFORM     ari_transform_apply(NORMALIZE [+ KANIPPU flags if loaded])
Step 2  VOCAB_PROCESS ari_vocab_process → ve_process_text → mean-pool query vector
Step 3  CTX_RETRIEVE  ari_ctx_query → porool_embed_query + porool_retrieve + rerank
                      [DIMENSION SAFETY GATE: if sk_get_dim ≠ porool_dim, discard
                       Sorkuvai vector; Porool re-embeds internally]
Step 4  REASON        ari_reasoning_analyze(input, lang, ctx_result)
Step 5  PLAN          ari_planner_plan(reasoning, ctx, lang)
Step 6  GENERATE      ari_generator_generate(input, plan, reasoning, ctx, buf, cap)
        [Tool dispatch: if strategy == ESCALATE, ari_tool_dispatch scanned first]

Each step is timed by ari_sched_step_begin/end.
Results written to ari_response_meta_t.step_us[0..6].
```

### Shutdown (arivular_destroy)

```
1. ari_obs_emit(EVT_MODULE_SHUTDOWN) for SORKUVAI, POROOL, ARIVULAR
2. ari_ctx_cleanup → porool_shutdown
3. ari_vocab_cleanup → ve_cleanup (flushes vocab to disk, saves .ovec)
4. ari_sorpayir_cleanup → sorpayir_shutdown
5. ari_tharavu_cleanup → tde_close all handles
6. ari_transform_cleanup → FreeLibrary(kannippu) if loaded
7. Destroy generation registry
8. Destroy observability context
9. Destroy arena allocators
10. free(engine)
```

**Critical ordering constraint:** THARAVU coordinator cleanup must occur AFTER Sorkuvai and Porool shutdown. Both subsystems hold tde_handle_t values backed by THARAVU mmap regions. Closing THARAVU first would dereference freed mmap memory.

---

## 5. THARAVU API Reference

**Header:** `Z:\._repos\Tharavu\src\include\tharavu_dll.h`  
**DLL:** `tharavu.dll`  
**Prefix:** `tde_`  
**Calling convention:** `__cdecl` (Windows), default (POSIX)  
**ABI version:** 1 (`THARAVU_ABI_VERSION`)

THARAVU is the binary data layer. It manages three file formats (ODAT, OVOC, OVEC), resolves logical names to file paths, and provides O(1) vocabulary lookup and brute-force top-k vector search.

### Version and ABI check

```c
int tde_version_major(void);    // returns 1
int tde_version_minor(void);    // returns 0
int tde_abi_version(void);      // returns THARAVU_ABI_VERSION (1)
```

Consumers should assert `tde_abi_version() == THARAVU_ABI_VERSION` at startup to detect header/DLL mismatches.

### Error codes

| Constant | Value | Meaning |
|---|---|---|
| `TDE_OK` | 0 | Success |
| `TDE_ERR_IO` | -1 | File I/O failure |
| `TDE_ERR_CORRUPT` | -2 | Bad magic bytes or checksum |
| `TDE_ERR_MEM` | -3 | Allocation failure |
| `TDE_ERR_LOCK` | -4 | File lock conflict |
| `TDE_ERR_NOTFOUND` | -5 | Row/column/token not found |
| `TDE_ERR_INVAL` | -6 | NULL or out-of-range argument |

### Cell types

| Constant | Value | C type |
|---|---|---|
| `TDE_TYPE_NULL` | 0 | — |
| `TDE_TYPE_INT32` | 1 | `int32_t` |
| `TDE_TYPE_INT64` | 2 | `int64_t` |
| `TDE_TYPE_FLOAT` | 3 | `float` |
| `TDE_TYPE_STRING` | 4 | NUL-terminated `char *` |
| `TDE_TYPE_BLOB` | 5 | raw bytes |

### Global configuration

```c
void tde_set_base_path(const char *path);
```
Sets the root directory for logical name resolution ("dbname.tablename" → filesystem path). Default: `"./data"`. Must be called before any `tde_open_*` or `tde_build_*` call that uses logical names.

```c
int tde_config_load(const char *ini_path);
```
Loads `data_dir`, `dim`, and `hash_cap` from an INI file. Calls `tde_set_base_path` with the loaded `data_dir`. **Warning:** creates the INI file and data directory if absent (dev-friendly, dangerous in production). Returns `TDE_OK` or negative error.

INI format:
```ini
[paths]
data_dir = ./data

[engine]
dim = 64
hash_cap = 131072
```

### Handle lifecycle

```c
tde_handle_t tde_open(const char *filepath);
tde_handle_t tde_open_odat(const char *logical_name);  // "db.table" → data/db/table.odat
tde_handle_t tde_open_ovoc(const char *logical_name);  // "db.table" → data/db/table.ovoc
tde_handle_t tde_open_ovec(const char *logical_name);  // "db.table" → data/db/table.ovec
```

`tde_open` detects file type from magic bytes. Returns NULL on failure; call `tde_last_error()` for the code. OVOC and OVEC files are opened with mmap for zero-copy access.

```c
tde_handle_t tde_create(const char **col_names, int col_count);
int          tde_save(tde_handle_t h, const char *filepath);
int          tde_save_logical(tde_handle_t h, const char *logical_name);
void         tde_close(tde_handle_t h);
```

`tde_save` writes atomically (write to temp file, rename). Always call `tde_close` when done — forgetting leaks mmap regions, especially for OVOC and OVEC files.

### Schema / metadata

```c
int         tde_row_count(tde_handle_t h);
int         tde_col_count(tde_handle_t h);
int         tde_file_type(tde_handle_t h);     // TDE_FILE_ODAT/OVOC/OVEC
const char *tde_col_name(tde_handle_t h, int col);  // valid until tde_close
```

### Cell read accessors

```c
int tde_get_cell_type(tde_handle_t h, int row, int col);  // TDE_TYPE_* or TDE_ERR_INVAL
int tde_get_int32  (tde_handle_t h, int row, int col, int32_t *out);
int tde_get_float32(tde_handle_t h, int row, int col, float   *out);
int tde_get_string (tde_handle_t h, int row, int col, char *buf, int buf_size);
```

`tde_get_string` uses a two-call pattern: pass `buf=NULL, buf_size=0` to get the required buffer size (including NUL); then pass a buffer of that size to copy the string.

### Row insertion (ODAT)

```c
tde_handle_t tde_row_begin(tde_handle_t table_h);
int  tde_row_set_int32  (tde_handle_t row_h, int col, int32_t    val);
int  tde_row_set_float32(tde_handle_t row_h, int col, float      val);
int  tde_row_set_string (tde_handle_t row_h, int col, const char *val);
int  tde_row_commit (tde_handle_t row_h);   // inserts row, invalidates row_h
void tde_row_discard(tde_handle_t row_h);   // cancels, invalidates row_h
```

### Cell update / row delete (ODAT, in-memory only)

```c
int  tde_update_int32  (tde_handle_t h, int row, int col, int32_t    val);
int  tde_update_float32(tde_handle_t h, int row, int col, float      val);
int  tde_update_string (tde_handle_t h, int row, int col, const char *val);
int  tde_delete_row    (tde_handle_t h, int row);
```

Changes are in-memory until `tde_save` or `tde_save_logical`.

### Query

```c
tde_handle_t tde_find(tde_handle_t h, const char *column, const char *value);
```
Returns a new independent table of matching rows. Caller must `tde_close` the result. Returns NULL if no match or on error.

```c
int tde_find_ids(tde_handle_t h, const char *column, const char *value,
                 int *ids_out, int max_results);
```
Zero-allocation row-index query. Returns total match count (may exceed `max_results`; detect truncation when return > max_results). Safe for hot loops.

### Vocabulary operations (OVOC files)

```c
#define TDE_TOKEN_UNKNOWN UINT32_MAX

int tde_vocab_lookup(tde_handle_t h, const char *word, uint32_t *out_id);
int tde_vocab_lookup_batch(tde_handle_t h, const char **words, int count,
                           uint32_t *tokens_out);   // missing → TDE_TOKEN_UNKNOWN
```
O(1) hash-based word→token lookup.

```c
const char *tde_vocab_reverse_lookup(tde_handle_t h, uint32_t token_id,
                                     uint16_t *out_len);
const char *tde_vocab_reverse_lookup_ex(tde_handle_t h, uint32_t token_id,
                                        uint16_t *out_len, uint16_t *out_flags,
                                        const float **out_vec);
int tde_vocab_reverse_batch(tde_handle_t h, const uint32_t *token_ids,
                            int count, const char **words_out);
```
O(1) token→word. Returns zero-copy pointer directly into the mmap region. Valid until `tde_close`. Returns NULL for files built without a reverse index (pre-v1.1 files have `reverse_offset = 0`). `tde_vocab_reverse_lookup_ex` also returns per-token flags and the embedded float vector pointer (NULL when `dim == 0`).

### Vector operations (OVEC files)

```c
int tde_vector_get_row(tde_handle_t h, uint32_t row_id,
                       float *buf, uint32_t buf_floats, uint32_t *out_dim);
const float *tde_vector_get_ptr(tde_handle_t h, uint32_t row_id, uint32_t *out_dim);
int tde_vector_get_batch(tde_handle_t h, const uint32_t *row_ids, int count,
                         float *out_buf, uint32_t *out_dim);
```

`tde_vector_get_ptr` returns a zero-copy pointer into the mmap region. Valid until `tde_close`. Missing row IDs in batch fetch are filled with `0.0f`.

```c
int tde_vector_search_topk(tde_handle_t h, const float *query_vec,
                           uint32_t dim, uint32_t k,
                           uint32_t *ids_out, float *scores_out);
```
Brute-force cosine similarity top-k over all rows in the OVEC file. Results sorted best-first. `dim` must match the file's stored dimension or the function returns an error. Caller allocates `ids_out[k]` and `scores_out[k]`.

### File builders

```c
int tde_build_vocab(const char *filepath, const char **words, int count,
                    const float *vectors, uint32_t dim, const uint16_t *flags);
int tde_build_vocab_logical(const char *logical_name, ...);

int tde_build_vectors(const char *filepath, const float *data, int count, uint32_t dim);
int tde_build_vectors_logical(const char *logical_name, ...);
```
`tde_build_vocab`: token IDs equal array index. `vectors` is row-major `float[count * dim]` or NULL. `flags` is per-token `uint16_t[count]` or NULL.  
`tde_build_vectors`: `data` is row-major `float[count * dim]`.

### Export

```c
int tde_export_csv(tde_handle_t h, const char *csv_filepath);
```
Writes ODAT table to CSV with header row.

### Error handling

```c
const char *tde_strerror(int code);
int         tde_last_error(void);   // thread-local; reset at every API entry
```

---

## 6. SORKUVAI API Reference

**Header:** `Z:\._repos\Sorkuvai\src\include\sorkuvai_dll.h`  
**DLL:** `sorkuvai.dll`  
**Prefix:** `ve_` (vocabulary engine), `sk_` (sorkuvai global)  
**Version:** 1.0.0

SORKUVAI owns tokenization, vocabulary persistence, and embedding generation. Embeddings are deterministic: the same word always produces the same float vector regardless of when or how many times it is requested. The algorithm is FNV-1a hash of the word bytes used as a PRNG seed, feeding Xavier initialization of a `SK_DEFAULT_DIM`-float vector.

### Thread safety

| Operation | Thread-safe |
|---|---|
| `ve_init`, `ve_cleanup` | No — single-threaded only |
| `ve_set_tokenizer`, `sk_set_log_fn` | No — call before `ve_init` |
| All other API calls | Yes — fully thread-safe |
| `ve_last_error()` | Yes — thread-local storage |

Custom tokenizer functions are called **without** holding the internal lock. It is safe to call back into the Sorkuvai API from inside a custom tokenizer.

### Error codes

| Constant | Value | Meaning |
|---|---|---|
| `VE_OK` | 0 | Success |
| `VE_ERR_INIT` | -1 | Init or tde_* setup failed |
| `VE_ERR_MEM` | -2 | Allocation failure |
| `VE_ERR_NOTFOUND` | -3 | Word or token_id not in vocab |
| `VE_ERR_INVAL` | -4 | NULL or invalid argument |
| `VE_ERR_STATE` | -5 | Called before `ve_init` |

### Lifecycle

```c
int  ve_init(const char *vocab_logical_name, const char *ini_path);
void ve_cleanup(void);   // flushes vocab, rebuilds+saves .ovec
```

`ve_init` must be called exactly once before any other API. It loads the vocabulary from the logical name's `.ovoc` file via THARAVU, loads synonym/relation tables, and builds in-memory hash indexes.

`ve_cleanup` flushes all in-memory vocabulary additions to disk and rebuilds the `.ovec` file.

### Embedding constants

```c
#ifndef SK_DEFAULT_DIM
#  define SK_DEFAULT_DIM 64
#endif
```

The dimension is fixed at init time. `sk_get_dim()` returns it.

### Tokenization

```c
int  ve_tokenize(const char *text, char ***tokens, int *count);
void ve_free_tokens(char **tokens, int count);
```

Splits text on delimiters from the `{db}.tokenize.odat` table. Returns DLL-heap-allocated array of `*count` NUL-terminated strings. Release with `ve_free_tokens` — do **not** call `free()` directly (CRT heap boundary on Windows).

### Vocabulary lookup

```c
int ve_get_token_id(const char *word);
```
Returns the token ID (≥ 0) for `word`, auto-assigning a new ID with a deterministic Xavier embedding if not found. Persists new entries immediately.

```c
int ve_get_word(uint32_t token_id, char *buffer, int buffer_size);
```
Two-call pattern: `buffer=NULL, buffer_size=0` returns required size including NUL; second call with that buffer copies the word.

### Main pipeline

```c
int  ve_process_text(const char *text, uint32_t **token_ids, int *count);
void ve_free_ids(uint32_t *ids);
```
Tokenizes and maps every token to a persistent token ID. Auto-inserts new words. Returns DLL-allocated `uint32_t[*count]`. Release with `ve_free_ids`.

### Embeddings

```c
int  ve_get_vector(uint32_t token_id, float *out_vec, int dim);
void ve_generate_vector(const char *word, float *out_vec, int dim);
```
`ve_get_vector` copies the stored embedding; `dim` must equal `sk_get_dim()`.  
`ve_generate_vector` computes the deterministic vector without lookup — useful for OOV words without inserting them into the vocabulary.

### Similarity

```c
float ve_cosine_similarity(uint32_t token_a, uint32_t token_b);
```
Returns cosine similarity in `[-1.0, 1.0]`, or `-2.0f` on error (either token not found or not initialized).

### Global state

```c
int      sk_get_dim(void);        // embedding dimension, read-only after ve_init
uint32_t sk_vocab_size(void);     // current word count
```

### Custom tokenizer

```c
typedef int (*sk_tokenize_fn)(const char *text, char ***tokens,
                               int *count, void *userdata);
void ve_set_tokenizer(sk_tokenize_fn fn, void *userdata);
```
Install or remove (fn=NULL → built-in). Must allocate the token array on the DLL heap. Safe to call between queries.

### Domain flags

```c
#define SK_FLAG_GENERAL    0x0000u
#define SK_FLAG_CHEMISTRY  0x0001u
#define SK_FLAG_LEGAL      0x0002u
#define SK_FLAG_PHYSICS    0x0004u

int ve_flag_id(const char *name);                                          // name → bitmask or -1
int ve_set_word_flags(uint32_t token_id, const uint16_t *flags, int count); // OR into stored flags
int ve_get_word_flags(uint32_t token_id, uint16_t *buf, int max, int *out_count);
int ve_word_has_flag(uint32_t token_id, uint16_t flag);
int ve_set_word_flag(uint32_t token_id, uint16_t flag);
int ve_get_word_flag(uint32_t token_id, uint16_t *out_flag);
```

### Synonym / relation API

```c
int ve_add_synonym(uint32_t token_a, uint32_t token_b);      // bidirectional, idempotent
int ve_synonym_lookup(uint32_t token_id, uint32_t *out_ids, int max, int *out_count);

#define SK_REL_PARENT   1
#define SK_REL_CHILD    2
#define SK_REL_ANTONYM  3
#define SK_REL_RELATED  4
#define SK_REL_ANY      0   // wildcard

int ve_add_relation(uint32_t token_a, int rel_type, uint32_t token_b);  // directed
int ve_get_relations(uint32_t token_id, int rel_type,
                     uint32_t *out_ids, int max, int *out_count);
```

### Hot reload

```c
int ve_reload_vocab(void);
```
Hot-reloads vocabulary from disk without calling `ve_cleanup`/`ve_init`. Acquires write lock for full duration. Discards any in-memory additions not yet flushed. Returns `VE_OK` or negative error. Call this after SORPAYIR has written a new `.ovoc` file.

### Logging

```c
#define SK_LOG_ERROR  0
#define SK_LOG_WARN   1
#define SK_LOG_INFO   2

typedef void (*sk_log_fn)(int level, const char *msg, void *ud);
void sk_set_log_fn(sk_log_fn fn, void *ud);   // call before ve_init; not thread-safe
```

### Error handling

```c
int         ve_last_error(void);        // thread-local last VE_ERR_* code
const char *ve_strerror(int code);
```

---

## 7. POROOL API Reference

**Header:** `Z:\._repos\Porool\src\include\porool.h`  
**DLL:** `porool.dll`  
**Prefix:** `porool_`  
**Source directory:** `scr/` (typo — canonical source is in `scr/`, not `src/`)

POROOL implements a complete RAG (Retrieval-Augmented Generation) pipeline: embed → retrieve → re-rank → context assembly. It delegates embedding to SORKUVAI and storage to THARAVU.

### Init codes

| Return | Meaning |
|---|---|
| 0 | Success |
| -1 | `config_path` is NULL |
| -2 | INI parse error |
| -3 | `tde_config_load` failed |
| -4 | `ve_init` failed |

### Types

```c
typedef struct {
    const char *concept;          // e.g. "NERF"
    const char *section;          // e.g. "description"
    const char *type;             // e.g. "definition"
    const char *tags;             // comma-separated: "intro,basics"
    const char *importance;       // "high" | "medium" | "low"
    const char *related_concepts; // comma-separated
    const char *language;         // NULL → first vocabulary in [vocabularies]
} ChunkMeta;

typedef struct {
    uint32_t id;
    float    score;           // composite re-ranked score
    char    *text;
    char    *source;
    char    *chunk_id;
    char    *concept;
    char    *section;
    char    *type;
    char    *tags;
    char    *importance;
    char    *related_concepts;
    char    *language;
} SearchResult;
```

All `char *` fields in `SearchResult` are heap-allocated by POROOL. Release the entire array with `porool_free_results()`. Do not call `free()` on individual fields.

### Lifecycle

```c
int  porool_init(const char *config_path);     // must be first; not thread-safe
int  porool_refresh(void);                     // re-open handles after external reload
void porool_shutdown(void);                    // release all resources
int  porool_dim(void);                         // embedding dimension (0 if not init'd)
```

`porool_refresh` is intended for use after `ve_reload_vocab()` has been called or after ingest pipelines have rebuilt ODAT/OVEC files.

### Embedding

```c
int porool_embed_query(const char *query, float **embedding, int *dim);
```
Embeds query text via SORKUVAI (mean-pooled token embeddings). `*embedding` is heap-allocated; release with `porool_free(embedding)`.

### Retrieval

```c
SearchResult *porool_retrieve(float *query_vector, int top_k, int *result_count);
SearchResult *porool_retrieve_from(float *query_vector, const char *db,
                                   const char *table_name, int top_k, int *result_count);
SearchResult *porool_retrieve_target(float *query_vector, const char *target,
                                     int top_k, int *result_count);
```

`target` syntax for `porool_retrieve_target`:  
- `"ALL"` — search all registered tables  
- `"db"` — all tables in the named database  
- `"db.table"` — single named table  

Returns heap-allocated `SearchResult[*result_count]` or NULL on error.

### Re-ranking

```c
void porool_rerank(SearchResult *results, int count);
void porool_rerank_query(SearchResult *results, int count, const char *query);
```

`porool_rerank`: composite score = cosine×w1 + length_score×w2 + source_score×w3  
`porool_rerank_query`: adds w4 definitional bonus (triggers on "what is", "define", etc.) and w5 term-overlap bonus.  

Weights configured in `porool.ini [scoring]`. Sort is descending by new score.

### Context assembly

```c
char *porool_build_context(SearchResult *results, int count, int max_chars);
```
Builds deduplicated context string from re-ranked results within `max_chars` budget. Returns heap-allocated NUL-terminated string. Release with `porool_free()`.

### All-in-one pipeline

```c
char *porool_query(const char *query, int top_k, int max_chars);
char *porool_query_from(const char *query, const char *db,
                        const char *table_name, int top_k, int max_chars);
char *porool_query_target(const char *query, const char *target,
                          int top_k, int max_chars);
```
`top_k ≤ 0` uses INI default; `max_chars ≤ 0` uses INI default.  
Internally: embed → retrieve → rerank_query → build_context.  
Returns heap-allocated context string; release with `porool_free()`.

### Ingest

```c
int porool_ingest(const char *file_path, const char *db, const char *table);
int porool_ingest_with_meta(const char *file_path, const char *db,
                             const char *table, const ChunkMeta *meta);
```

Supported file types: `.txt`, `.pdf`, `.jpg`, `.jpeg`, `.png`, `.docx`, `.xlsx`  
External dependencies for non-.txt types: `pdftotext`, `tesseract`, `docx2txt`, `xlsx2csv` — must be on PATH.

`porool_ingest_with_meta` returns `1` if the file is already present (skipped), `0` on success, negative on error.

### Query expansion / phrasing

```c
int  porool_synonym_add(const char *from, const char *to);    // 0=ok, -1=dup, -2=bad, -3=full
void porool_phrasing_reload(void);
int  porool_phrasing_add(const char *pattern, int is_prefix); // 0=ok, -1=dup, -2=err
```

`porool_synonym_add`: whole-word case-insensitive; `from` → `to` appended before embedding.  
`porool_phrasing_add`: `is_prefix=1` → `phrasing.query_prefixes` table; `is_prefix=0` → `phrasing.chunk_markers` table.

### Memory management

```c
void porool_free(char *ptr);                             // for embedded/context strings
void porool_free_results(SearchResult *results, int count);
```

---

## 8. SORPAYIR API Reference

**Header:** `Z:\._repos\SORPAYIR\src\include\sorpayir.h`  
**DLL:** `sorpayir.dll` / CLI: `sorpayir.exe`  
**Prefix:** `sorpayir_`  
**Version:** 1.1.0

SORPAYIR is the vocabulary training and compilation engine. It reads CSV glossaries or accepts words programmatically, computes character n-gram FNV-1a vectors, applies synonym nudge blending, and writes `.ovoc` files for SORKUVAI to consume.

**Algorithm (verified from `vector.h`):**
1. ASCII-lowercase the input word.
2. Extract all bigrams and trigrams from the lowercased form.
3. FNV-1a hash each n-gram → slot in `[0, dim)`.
4. Accumulate counts per slot.
5. L2-normalize to unit length.

This is **not** the same algorithm as SORKUVAI's Xavier embedding. SORPAYIR-produced vectors are n-gram frequency vectors; SORKUVAI's auto-generated vectors are Xavier-initialized with FNV-1a as a PRNG seed.

### Configuration

```c
typedef struct {
    uint16_t vector_dim;       // default 64
    float nudge_alpha;         // 0.0-1.0, default 0.2 (20% blend toward synonyms)
    int log_level;             // 0=ERROR 1=WARN 2=INFO 3=DEBUG
    const char *log_path;      // NULL → stderr
    const char *subjects_path; // optional subjects taxonomy file
} SorpayirConfig;
```

### Error codes

| Constant | Value |
|---|---|
| `SORPAYIR_OK` | 0 |
| `SORPAYIR_ERR_MEMORY` | -1 |
| `SORPAYIR_ERR_IO` | -2 |
| `SORPAYIR_ERR_FORMAT` | -3 |
| `SORPAYIR_ERR_CAPACITY` | -4 |
| `SORPAYIR_ERR_DUPLICATE` | -5 |
| `SORPAYIR_ERR_INVALID` | -6 |
| `SORPAYIR_ERR_NOT_FOUND` | -7 |

### Lifecycle

```c
SorpayirCtx *sorpayir_init(const SorpayirConfig *cfg);  // NULL on failure
void         sorpayir_shutdown(SorpayirCtx *ctx);        // safe with NULL
```

### Load existing vocabulary

```c
int sorpayir_load_ovoc(SorpayirCtx *ctx, const char *path, const char *ini_path);
int sorpayir_load_ovoc_logical(SorpayirCtx *ctx, const char *logical_name,
                                const char *ini_path);
```

### Ingestion

```c
int sorpayir_ingest_csv(SorpayirCtx *ctx, const char *csv_path);
```
Two-pass ingestion: first adds all words, then links relationships.  
Expected columns: `word` (required), `lang`/`language`, `subject`/`category`, `synonyms`, `antonyms`, `definition`.  
For new words: computes n-gram FNV-1a vector.  
For existing words with synonyms listed: nudges the vector `nudge_alpha` fraction toward the mean of synonym vectors.

```c
int sorpayir_ingest_word(SorpayirCtx *ctx, const char *word, const char *lang,
                          const char *subject, const char *synonyms,
                          const char *antonyms);
```
Programmatic single-word ingestion. `lang` defaults to `"en"`, `subject` defaults to `"General"`.

### Write vocabulary

```c
int sorpayir_write_ovoc(SorpayirCtx *ctx, const char *path);
int sorpayir_write_ovoc_logical(SorpayirCtx *ctx, const char *logical_name);
```
Token IDs in the output `.ovoc` equal 0-based array index.

### Query / diagnostics

```c
uint32_t    sorpayir_vocab_count(const SorpayirCtx *ctx);
int         sorpayir_stats(const SorpayirCtx *ctx, char *buf, size_t len);
const char *sorpayir_error_str(int code);
const char *sorpayir_version(void);   // "1.1.0"
```

### Internal vocabulary structures (vocab.h)

```c
#define VOCAB_WORD_MAX    128
#define VOCAB_LANG_MAX    8
#define VOCAB_SYNONYM_MAX 16
#define VOCAB_RELATED_MAX 16
#define VOCAB_VEC_DIM     64

typedef struct {
    uint32_t token_id;
    char     word[VOCAB_WORD_MAX];
    char     lang[VOCAB_LANG_MAX];
    uint16_t subject_id;            // 0-15 built-in, 64+ custom
    uint16_t domain_flags;          // SK_FLAG_* written to .ovoc
    uint8_t  flags;                 // VOC_FLAG_*
    uint8_t  synonym_count;
    uint8_t  related_count;
    uint8_t  _pad;
    uint32_t synonym_ids[VOCAB_SYNONYM_MAX];
    uint32_t related_ids[VOCAB_RELATED_MAX];
    float    vector[VOCAB_VEC_DIM];
} VocEntry;
```

Entry flags:

| Flag | Value | Meaning |
|---|---|---|
| `VOC_FLAG_ACTIVE` | 0x01 | Entry is live |
| `VOC_FLAG_LOCKED` | 0x02 | Cannot be modified |
| `VOC_FLAG_DEPRECATED` | 0x04 | Logically removed |
| `VOC_FLAG_MULTILANG` | 0x08 | Spans multiple languages |
| `VOC_FLAG_INDEXED` | 0x10 | Vector has been computed |

Hash table uses open addressing. Sentinels: `HT_EMPTY = 0xFFFFFFFF`, `HT_TOMB = 0xFFFFFFFE`.

---

## 9. KANNIPPU API Reference

**Header:** `Z:\._repos\KANNIPPU\src\include\kannippu.h`  
**DLL:** `kannippu.dll`  
**Prefix:** `kn_`  
**Version:** 1.0.0  
**C Standard:** C17

KANNIPPU provides text transformation (normalization, abbreviation expansion, segmentation, stemming) and sequence encoding. It is **optional** from Arivular's perspective. If `kannippu.dll` cannot be found at the path given in `ari_config_t.kanippu_path`, Arivular falls back to built-in lowercasing and whitespace collapse. `arivular_create` still succeeds.

KANNIPPU itself loads SORKUVAI and THARAVU at init time via its own copy of those DLL paths in its config.

### Configuration

```c
typedef struct {
    const char *ini_path;
    const char *tharavu_dll_path;
    const char *sorkuvai_dll_path;
    const char *vocab_logical_name;  // e.g. "porool.vocab"
} kn_config_t;
```

### Initialization

```c
int kn_init(const kn_config_t *cfg);
void kn_shutdown(void);
```

### Transform flags

```c
typedef enum {
    ARI_TRANSFORM_NONE      = 0,
    ARI_TRANSFORM_NORMALIZE = 1<<0,   // lowercase, trim, dedup whitespace
    ARI_TRANSFORM_EXPAND    = 1<<1,   // abbreviation expansion
    ARI_TRANSFORM_SEGMENT   = 1<<2,   // sentence segmentation
    ARI_TRANSFORM_STEM      = 1<<3,   // stemming/lemmatization
    ARI_TRANSFORM_DEFAULT   = ARI_TRANSFORM_NORMALIZE
} ari_transform_flags_t;
```

### Sequence encoding

```c
// Scratch arena acquisition for sequence operations:
kn_arena_t *kn_scratch_acquire(void);
void        kn_scratch_release(kn_arena_t *ar);

// Encode a sequence of token IDs:
int kn_seq_encode(const uint32_t *ids, int count,
                  kn_arena_t *arena, kn_seq_result_t *result);
```

### Runtime DLL loading (used internally by Arivular)

```c
void *kn_dll_open (const char *path);
void *kn_dll_sym  (void *handle, const char *symbol);
void  kn_dll_close(void *handle);
```

These wrap `LoadLibrary`/`dlopen` with unified error handling. Arivular's `transformation_coordinator.c` uses these to load `kannippu.dll` at runtime.

### Platform notes

- Windows: compiled with `/W4 /wd4100` (MSVC)
- POSIX: compiled with `-fvisibility=hidden -Wall -Wextra -Wpedantic -Wno-unused-parameter`
- Raspberry Pi: size-optimized with `-Os -ffunction-sections -fdata-sections` (set `$RASPI` env var)

---

## 10. ARIVULAR API Reference

**Header:** `Z:\._repos\Arivular\src\include\arivular.h`  
**DLL:** `arivular.dll`  
**Prefix:** `ari_` / `arivular_`  
**Version:** 0.1.0  
**C Standard:** C17

### Error codes

| Code | Value | Trigger |
|---|---|---|
| `ARI_OK` | 0 | Success |
| `ARI_ERR_INIT` | -1 | Engine or subsystem init failed |
| `ARI_ERR_INPUT` | -2 | NULL or empty input |
| `ARI_ERR_MEMORY` | -3 | Arena or heap allocation failed |
| `ARI_ERR_VOCAB` | -4 | SORKUVAI tokenization failure |
| `ARI_ERR_CONTEXT` | -5 | POROOL retrieval failure |
| `ARI_ERR_REASON` | -6 | Reasoning step failed |
| `ARI_ERR_GENERATE` | -7 | Response generation failed |
| `ARI_ERR_CAPACITY` | -8 | Output buffer too small |

### Configuration

```c
typedef struct {
    const char *sorpayir_voc_path;   // .voc to load or compile into (NULL → skip)
    const char *sorpayir_csv_path;   // CSV for vocab ingestion (NULL → skip)
    const char *vocab_logical_name;  // e.g. "general.english"
    const char *vocab_ini_path;      // path to tharavu.ini
    const char *context_ini_path;    // path to porool.ini
    const char *context_target;      // "ALL", "db", "db.table"; NULL → "ALL"
    const char *kanippu_path;        // path to kannippu.dll; NULL → skip
    int   ctx_top_k;                 // default 5
    float ctx_min_score;             // default 0.10
    int   max_output_chars;          // default 2048
    int   log_level;                 // 0=ERROR … 4=TRACE
    void (*log_callback)(int level, const char *module, const char *msg, void *ud);
    void *log_userdata;
} ari_config_t;

void ari_config_defaults(ari_config_t *cfg);  // fill with safe defaults
```

### Response metadata

```c
typedef struct {
    char  lang_code[8];         // detected ISO-639-1 language code
    char  script[24];           // detected Unicode script name
    float lang_confidence;
    char  intent[24];           // classified intent label
    char  strategy[24];         // strategy label
    float context_score;        // highest chunk cosine score
    int   context_chunks;       // number of retrieved chunks
    float response_confidence;
    int   response_chars;
    int   used_retrieval;       // 1 if context was injected into response
    long  total_us;             // end-to-end latency in microseconds
    long  step_us[7];           // per-step latency (steps 0-6)
} ari_response_meta_t;
```

Pipeline step indices for `step_us[]`:

| Index | Step |
|---|---|
| 0 | Language detection |
| 1 | Text transformation |
| 2 | Vocabulary processing |
| 3 | Context retrieval |
| 4 | Reasoning |
| 5 | Planning |
| 6 | Response generation |

### Lifecycle

```c
arivular_engine_t *arivular_create (const ari_config_t *config);  // NULL on fatal failure
void               arivular_destroy(arivular_engine_t *engine);
```

### Processing

```c
int arivular_process(arivular_engine_t *engine,
                     const char        *input_utf8,
                     char              *output_utf8,
                     int                output_capacity,
                     ari_response_meta_t *meta_out);    // may be NULL
```
Returns bytes written to `output_utf8` (≥ 0), or a negative `ARI_ERR_*` code.  
`output_capacity` must include space for the NUL terminator.

### Diagnostics

```c
const char *arivular_version(void);        // "0.1.0"
int         arivular_version_major(void);  // 0
int         arivular_version_minor(void);  // 1
const char *arivular_last_error(void);     // thread-UNSAFE global string

void arivular_get_stats(arivular_engine_t *engine,
                        long   *total_requests_out,
                        double *avg_latency_us_out);

int arivular_health_check(arivular_engine_t *engine,
                          char *report_buf, int report_cap);
```

`arivular_last_error()` is **not thread-safe** — it reads a global string. Do not call from multiple threads.

`arivular_health_check` runs `ari_obs_health_check` against all registered module descriptors. Returns `ARI_OK` if compatible, `ARI_ERR_INIT` if any incompatibility is found.

### Tool registration

```c
typedef int (*ari_tool_fn)(const char *input_utf8, char *output_utf8,
                            int output_cap, void *userdata);

int arivular_register_tool(arivular_engine_t *engine,
                            const char  *name,
                            ari_tool_fn  fn,
                            void        *userdata,
                            const char  *description);
```

Registers a tool invoked when the reasoning engine selects ESCALATE strategy. Matching is case-sensitive substring search of input text against `name`. Up to 16 tools per engine. Returns 0 on success, -1 if full or bad arguments.

Tool functions: return bytes written (> 0) on success, 0 or negative on failure. Dispatch scans in registration order and returns on first success.

### Contract / validation system

#### Module descriptor (ari_contract.h)

```c
#define ARI_CONTRACT_MAGIC   0x41524943u   // "ARIC" little-endian
#define ARI_CONTRACT_VERSION 0x0001u

typedef struct {
    uint32_t magic;                   // must equal ARI_CONTRACT_MAGIC
    uint16_t contract_version;        // ARI_CONTRACT_VERSION
    uint16_t file_format_version;     // OVOC/OVEC format version
    uint64_t vocab_generation_id;     // monotonic; bumped on reload
    uint32_t vector_dimension;        // embedding dim; 0 = not applicable
    char     embedding_model_id[32];  // e.g. "xavier-v1"
    char     tokenizer_profile[32];   // e.g. "delimiter-v1"
    char     normalization_profile[32]; // e.g. "nfc-lowercase"
    uint32_t compat_flags;            // ARI_COMPAT_* bitfield
    uint32_t capabilities;            // ARI_CAP_* bitfield
    uint64_t memory_epoch;            // bumped on arena reset
    uint32_t checksum;                // CRC32 of preceding content
    char     module_name[16];         // "THARAVU", "SORKUVAI", etc.
    char     module_version[16];      // semver string
    uint64_t _reserved[4];            // must be zero
} ari_module_descriptor_t;           // 128 bytes total
```

#### Compatibility flags

| Flag | Bit | Meaning |
|---|---|---|
| `ARI_COMPAT_VOCAB_IMMUTABLE` | 0 | Vocab never changes after load |
| `ARI_COMPAT_VECTORS_PRESENT` | 1 | Module carries embedding vectors |
| `ARI_COMPAT_HOT_RELOAD` | 2 | Supports live reload |
| `ARI_COMPAT_THREAD_SAFE` | 3 | Read ops are thread-safe |
| `ARI_COMPAT_NORMALIZED` | 4 | Vectors are L2-normalized |
| `ARI_COMPAT_GENERATION_AWARE` | 5 | Tracks generation IDs |
| `ARI_COMPAT_MMAP_BACKED` | 6 | Data is memory-mapped |
| `ARI_COMPAT_PERSISTENT` | 7 | Backed by durable storage |

#### Capability flags

| Flag | Bit |
|---|---|
| `ARI_CAP_TOKENIZE` | 0 |
| `ARI_CAP_EMBED` | 1 |
| `ARI_CAP_SEARCH_TOPK` | 2 |
| `ARI_CAP_CRUD` | 3 |
| `ARI_CAP_VECTOR_MATH` | 4 |
| `ARI_CAP_RERANK` | 5 |
| `ARI_CAP_NORMALIZE_TEXT` | 6 |
| `ARI_CAP_VOCAB_BUILD` | 7 |

#### Generation registry (ari_generation.h)

```c
#define ARI_GENERATION_INVALID  0    // sentinel; never assigned to live handles
#define ARI_GENERATION_INITIAL  1
#define ARI_MAX_TRACKED_MODULES 8

ari_gen_registry_t *ari_gen_registry_create(void);
void                ari_gen_registry_destroy(ari_gen_registry_t *reg);

int      ari_gen_register(ari_gen_registry_t *reg, const char *module_name,
                           uint64_t initial_gen);  // returns -1 if full (8 slots)
uint64_t ari_gen_current(ari_gen_registry_t *reg, const char *module_name);
uint64_t ari_gen_bump   (ari_gen_registry_t *reg, const char *module_name);

ari_tracked_handle_t ari_gen_acquire(ari_gen_registry_t *reg,
                                      const char *module_name, void *ptr);
int                  ari_gen_handle_valid(ari_gen_registry_t *reg,
                                          const ari_tracked_handle_t *handle);
```

#### Validation (ari_validation.h)

```c
typedef enum {
    ARI_VALID_OK                     = 0,
    ARI_VALID_ERR_NULL_DESCRIPTOR    = 1,
    ARI_VALID_ERR_MAGIC_CORRUPT      = 2,
    ARI_VALID_ERR_CONTRACT_VERSION   = 3,
    ARI_VALID_ERR_DIMENSION_MISMATCH = 4,
    ARI_VALID_ERR_VOCAB_INCOMPATIBLE = 5,
    ARI_VALID_ERR_GENERATION_STALE   = 6,
    ARI_VALID_ERR_TOKENIZER_MISMATCH = 7,
    ARI_VALID_ERR_NORM_MISMATCH      = 8,
    ARI_VALID_ERR_CAPABILITY_MISSING = 9,
    ARI_VALID_ERR_CHECKSUM_FAIL      = 10,
    ARI_VALID_ERR_MODEL_MISMATCH     = 11
} ari_valid_result_t;

ari_valid_result_t ari_validate_descriptor(const ari_module_descriptor_t *desc,
                                            ari_valid_report_t *report);
ari_valid_result_t ari_validate_compat    (const ari_module_descriptor_t *a,
                                            const ari_module_descriptor_t *b,
                                            ari_valid_report_t *report);
ari_valid_result_t ari_validate_capabilities(const ari_module_descriptor_t *desc,
                                              uint32_t required_caps,
                                              ari_valid_report_t *report);
ari_valid_result_t ari_validate_ecosystem (const ari_module_descriptor_t * const *descs,
                                            int count, ari_valid_report_t *report);
const char        *ari_valid_result_name  (ari_valid_result_t code);
```

#### Observability (ari_observability.h)

```c
typedef enum {
    ARI_EVT_MODULE_INIT        = 0,
    ARI_EVT_MODULE_RELOAD      = 1,
    ARI_EVT_MODULE_SHUTDOWN    = 2,
    ARI_EVT_GENERATION_BUMP    = 3,
    ARI_EVT_HANDLE_STALE       = 4,
    ARI_EVT_VALIDATION_FAIL    = 5,
    ARI_EVT_VALIDATION_OK      = 6,
    ARI_EVT_HEALTH_CHECK       = 7,
    ARI_EVT_PIPELINE_START     = 8,
    ARI_EVT_PIPELINE_STEP      = 9,
    ARI_EVT_PIPELINE_END       = 10,
    ARI_EVT_DIMENSION_MISMATCH = 11
} ari_event_type_t;

#define ARI_OBS_RING_SIZE  64     // power of 2; branchless wrap
#define ARI_OBS_MSG_LEN    256

typedef struct {
    ari_event_type_t type;
    char     module[16];
    uint64_t generation;
    uint64_t timestamp_us;        // microseconds since ari_obs_create()
    char     message[ARI_OBS_MSG_LEN];
} ari_lifecycle_event_t;

ari_obs_ctx_t *ari_obs_create(void);
void           ari_obs_destroy(ari_obs_ctx_t *ctx);
void           ari_obs_set_callback(ari_obs_ctx_t *ctx, ari_obs_callback_t cb, void *ud);
void           ari_obs_emit(ari_obs_ctx_t *ctx, ari_event_type_t type,
                             const char *module, uint64_t generation, const char *message);
int            ari_obs_get_recent(ari_obs_ctx_t *ctx, ari_lifecycle_event_t *out, int max_count);
ari_valid_result_t ari_obs_health_check(ari_obs_ctx_t *ctx,
                                         const ari_module_descriptor_t * const *descs,
                                         int count, char *report_buf, int report_cap);
```

`ari_obs_emit`: fires the callback synchronously, then writes to the ring. No heap allocation in the emit path. Ring uses `index & (ARI_OBS_RING_SIZE - 1)` for branchless wrap.

Timestamps computed as `(clock_delta * 1000000ULL) / CLOCKS_PER_SEC`.

### Internal memory constants

| Constant | Value | Scope |
|---|---|---|
| `ARI_SESSION_ARENA_SIZE` | 256 KB | Per-request; reset between calls |
| `ARI_PERSIST_ARENA_SIZE` | 64 KB | Engine lifetime; not reset |
| `ARI_DEFAULT_MAX_CHARS` | 2048 | Response size cap |
| `ARI_DEFAULT_CTX_TOPK` | 5 | Chunks to retrieve |
| `ARI_DEFAULT_CTX_MINSCORE` | 0.10f | Min chunk score threshold |
| `ARI_SESSION_HISTORY_DEPTH` | 8 | Session ring entries |
| `ARI_TOOL_MAX` | 16 | Max registered tools |
| `ARI_OBS_RING_SIZE` | 64 | Observability ring entries |
| `ARI_LOG_RING_SIZE` | 64 | Log ring entries |

---

## 11. File Format Specification

All three formats share a common 128-byte header with `#pragma pack(push, 1)` to guarantee exact layout on all platforms. All integers are native-endian (the system that writes the file determines endianness; no endian-swap logic is present).

### ODAT — Tabular row/column data

Magic: `"ODAT"` (bytes 0–3)

```
Offset  Size  Type      Field
0       4     char[4]   magic = "ODAT"
4       2     uint16    version_major = 1
6       2     uint16    version_minor = 0
8       4     uint32    row_count
12      2     uint16    col_count
14      2     uint16    flags
16      4     uint32    row_stride      (bytes per row)
20      4     uint32    hash_cap        (hash table capacity)
24      8     uint64    schema_offset   (byte offset to column schema)
32      8     uint64    data_offset     (byte offset to row data)
40      8     uint64    hash_offset     (byte offset to hash table)
48      8     uint64    file_size
56      8     uint64    created_at      (platform time)
64      8     uint64    modified_at
72      32    char[32]  name
104     24    char[24]  reserved        (must be zero)
Total: 128 bytes
```

Columns are defined in the schema section starting at `schema_offset`. Each column definition contains a name string (up to `MAX_COL_NAME = 64` bytes) and a type code.

Row data begins at `data_offset`. Each row is `row_stride` bytes. Cell layout within a row is defined by the schema.

The hash table at `hash_offset` provides O(1) lookup by any indexed column.

### OVOC — Vocabulary / token table

Magic: `"OVOC"` (bytes 0–3)

```
Offset  Size  Type      Field
0       4     char[4]   magic = "OVOC"
4       2     uint16    version_major = 1
6       2     uint16    version_minor = 0
8       4     uint32    vocab_count     (number of token entries)
12      4     uint32    dim             (embedding dimension; 0 if no vectors)
16      4     uint32    flags
20      4     uint32    hash_cap
24      8     uint64    hash_offset     (word→token_id hash table)
32      8     uint64    data_offset     (start of token record array)
40      8     uint64    file_size
48      8     uint64    created_at
56      8     uint64    modified_at
64      32    char[32]  name
96      8     uint64    reverse_offset  (token_id→word reverse index; 0 = absent)
104     24    char[24]  reserved
Total: 128 bytes
```

Token record layout (variable length, starting at `data_offset`):
```
uint32_t token_id
uint16_t key_len        (byte length of word string)
uint16_t flags          (domain flags: SK_FLAG_*)
float[dim] vector       (embedded float[dim]; absent when dim == 0)
char[key_len] word      (NUL-terminated word string)
```

Hash table at `hash_offset`: open-addressing, word+lang hash → entry index.  
Reverse index at `reverse_offset` (v1.1+): token_id → zero-copy pointer into data section.  
Files written before the reverse index field was added have `reverse_offset = 0`; `tde_vocab_reverse_lookup` returns NULL for these.

### OVEC — Dense float vector store

Magic: `"OVEC"` (bytes 0–3)

```
Offset  Size  Type      Field
0       4     char[4]   magic = "OVEC"
4       2     uint16    version_major = 1
6       2     uint16    version_minor = 0
8       4     uint32    dim             (floats per vector)
12      4     uint32    stride          (bytes per row = dim * sizeof(float))
16      4     uint32    row_count
20      4     uint32    flags
24      8     uint64    data_offset     (byte offset to vector data)
32      8     uint64    file_size
40      8     uint64    created_at
48      8     uint64    modified_at
56      32    char[32]  name
88      32    char[32]  source          (embedding model identifier string)
120     8     char[8]   reserved
Total: 128 bytes
```

Vector data begins at `data_offset`. Layout is row-major: `float[row_count * dim]`.  
Row `i` occupies bytes `[data_offset + i * stride, data_offset + i * stride + stride)`.  
`stride` must equal `dim * sizeof(float)` (4 bytes per float); validated on open.

OVEC files are memory-mapped. `tde_vector_get_ptr` returns a direct pointer into the mmap region — zero copy, valid until `tde_close`.

`tde_vector_search_topk` performs brute-force cosine similarity over all rows. There is no index structure (no HNSW, no IVF, no tree). Complexity is O(row_count × dim).

---

## 12. Configuration Reference

### tharavu.ini

Used by: THARAVU via `tde_config_load`, POROOL (passes path to THARAVU), SORKUVAI (passes path to THARAVU), KANNIPPU.

```ini
[paths]
data_dir = ./data       # root for logical name resolution; default "./data"

[engine]
dim      = 64           # embedding dimension; must match .ovoc/.ovec files
hash_cap = 131072       # hash table capacity; power of 2 recommended
```

**`data_dir`:** All logical names ("db.table") resolve to `{data_dir}/db/table.{ext}`. Changing this after files are written will make existing files unreachable.

**`dim`:** Must be identical across all DLLs sharing the same data files. Mismatching dims produce silent cosine similarity corruption (vectors from different spaces compared as if same-dimensional). The Arivular dimension safety gate catches SORKUVAI↔POROOL mismatches at runtime.

**`hash_cap`:** Controls the open-addressing hash table capacity for OVOC and ODAT files. Should be at least 2× the expected entry count to maintain acceptable load factors.

### porool.ini

Used by: POROOL via `porool_init`.

```ini
[porool]
tharavu_ini           = tharavu.ini      # path to tharavu.ini (relative to porool.ini dir)
data_dir              = ./data           # overrides tharavu.ini data_dir for POROOL
vocab_name            = porool.vocab     # logical name for SORKUVAI vocab
chunks_table          = porool.chunks    # logical name of ODAT chunk metadata table
vectors_table         = porool.chunks_vec # logical name of OVEC vector store
top_k_default         = 10              # retrieve this many chunks when top_k ≤ 0
max_context_chars     = 2000            # max context string length when max_chars ≤ 0
optimal_chunk_len     = 500.0           # chars; length score peaks here
length_penalty_sigma  = 200.0           # chars; Gaussian sigma for length penalty
default_source_weight = 1.0             # default per-source priority multiplier
vocabularies          = general         # comma-separated vocabulary group names

[general]
english = general/english.ovoc          # path to .ovoc (relative to data_dir)
french  = general/french.ovoc

[scoring]
w1 = 0.60    # cosine similarity weight
w2 = 0.20    # length score weight
w3 = 0.20    # source priority weight
w4 = 0.15    # definitional bonus (additive; 0 = disabled)
w5 = 0.15    # term-overlap bonus (additive; 0 = disabled)

[source_weights]
# Per-source priority multipliers, range [0.0, 2.0], clamped outside.
# Example: my_docs = 1.5
```

**Scoring formula:**  
`score = cosine*w1 + length_score*w2 + source_score*w3 [+ definition_signal*w4] [+ term_overlap*w5]`

`w1 + w2 + w3` should sum to 1.0 for normalized scoring. `w4` and `w5` are additive bonuses and can push the total above 1.0.

**Length score:** Gaussian centered on `optimal_chunk_len` with `length_penalty_sigma`. Chunks near 500 chars score highest; very short or very long chunks are penalized.

**`vectors_table`:** Arivular's `config/porool.ini` uses `porool.chunks_vec` (separate OVEC); the sample `porool.ini` uses `porool.chunks` (same name for both). These differ — ensure your config matches your actual file layout.

### Arivular internal limits (hardcoded)

| Constant | Value | Location |
|---|---|---|
| Session arena | 256 KB | `arivular_internal.h` |
| Persistent arena | 64 KB | `arivular_internal.h` |
| Default response cap | 2048 bytes | `arivular.h` |
| Default top-k | 5 | `context_coordinator.h` |
| Default min score | 0.10f | `context_coordinator.h` |
| Max chunks per query | 16 | `context_coordinator.h` |
| Max registered tools | 16 | `tool_coordinator.h` |
| Max vocab tokens | 1024 | `vocabulary_coordinator.h` |
| Max pipeline steps | 7 | `scheduler.h` |
| Observability ring | 64 entries | `ari_observability.h` |
| Log ring | 64 entries | `logger.h` |
| Max tracked modules | 8 | `ari_generation.h` |

### SORPAYIR configuration (SorpayirConfig)

| Field | Default | Valid range | Effect |
|---|---|---|---|
| `vector_dim` | 64 | 1–VOCAB_VEC_DIM (64) | Output vector dimension |
| `nudge_alpha` | 0.2f | 0.0–1.0 | Synonym blending: 0=no blend, 1=fully replace with synonym mean |
| `log_level` | INFO (2) | 0–3 | Verbosity |
| `log_path` | NULL | any path | NULL → stderr |
| `subjects_path` | NULL | any path | Optional subject taxonomy file |

---

## 13. Runtime Workflow Guide

### Workflow 1: Vocabulary preparation (offline)

```
[CSV glossary] ──→ sorpayir_init + sorpayir_ingest_csv ──→ sorpayir_write_ovoc ──→ [.ovoc file]
                                                                                         │
                                                                               ve_init reads this
                                                                               via THARAVU mmap
```

Sequence diagram:
```
ADMIN          SORPAYIR      THARAVU       FILESYSTEM
  │                │               │              │
  │──ingest_csv──→│               │              │
  │                │──tde_open──→│              │
  │                │             │──mmap .ovoc──│
  │                │←─handle─────│              │
  │                │ [compute n-gram FNV-1a vectors]
  │                │ [apply synonym nudge_alpha blend]
  │──write_ovoc──→│               │              │
  │                │──tde_build_vocab──→│         │
  │                │             │──atomic write──│
  │                │             │──rename────────│
  │◄──SORPAYIR_OK──│               │              │
```

### Workflow 2: Engine startup (arivular_create)

```
APP            ARIVULAR      SORPAYIR    SORKUVAI    POROOL    THARAVU
 │                │               │           │          │          │
 │─create(cfg)──→│               │           │          │          │
 │                │──init lang_detector──→ (internal)
 │                │──init transform_coord
 │                │    (dlopen kannippu.dll if path set)
 │                │──sorpayir_init──→│               │          │
 │                │                  │──load .ovoc──→│          │
 │                │←──ok─────────────│               │          │
 │                │──ve_init──────────────────→│          │
 │                │                             │──tde_config_load──→│
 │                │                             │←──handle───────────│
 │                │                             │──mmap vocab.ovoc───│
 │                │←──VE_OK───────────────────│          │
 │                │──porool_init──────────────────────────────→│
 │                │                                            │─init sorkuvai+tharavu
 │                │←──0────────────────────────────────────────│
 │                │──[register descriptors, bump generations]
 │                │──[ari_obs_health_check → ecosystem validation]
 │◄──engine*──────│
```

### Workflow 3: Query processing (arivular_process)

```
CALLER         ARIVULAR     SORKUVAI    POROOL      THARAVU
  │               │              │           │           │
  │─process(q)──→│              │           │           │
  │               │─lang_detect(q) [internal unicode range scan]
  │               │─transform(q)   [normalize; KANNIPPU if loaded]
  │               │─ve_process_text──────→│           │
  │               │                       │─tokenize/embed
  │               │                       │─tde_vocab_lookup_batch──→│
  │               │                       │←─token_ids───────────────│
  │               │                       │─[mean-pool token vectors]
  │               │←─token_ids+vector─────│           │
  │               │ [DIMENSION SAFETY GATE]
  │               │   if sk_dim ≠ porool_dim: discard sorkuvai vector
  │               │─porool_retrieve(vector, top_k)──→│
  │               │                                   │─tde_vector_search_topk──→│
  │               │                                   │─[brute-force cosine scan]
  │               │                                   │←─ids+scores──────────────│
  │               │                                   │─porool_rerank_query
  │               │                                   │─porool_build_context
  │               │←─ctx_result (chunks + text)───────│
  │               │─reasoning_analyze(input, lang, ctx)  [rule-based intent]
  │               │─planner_plan(reasoning, ctx, lang)   [mode + budget]
  │               │─generator_generate(plan, ctx, buf)   [template assembly]
  │◄──bytes/err───│
```

### Workflow 4: Hot reload

```
EXTERNAL PROCESS     SORPAYIR      SORKUVAI (via ARIVULAR)     ARIVULAR
        │                │                  │                       │
        │─write new CSV──│                  │                       │
        │─sorpayir_ingest_csv               │                       │
        │─sorpayir_write_ovoc ─────────────────────→ [.ovoc on disk]
        │                │                  │                       │
        │───────────────────────────────────────────→arivular_process (some request triggers reload)
        │                                   │       │─ve_reload_vocab──→│
        │                                   │       │  [acquires write lock]
        │                                   │       │  [re-reads .ovoc via tharavu mmap]
        │                                   │       │  [rebuilds hash index]
        │                                   │       │  [releases write lock]
        │                                   │       │─ari_gen_bump(SORKUVAI)
        │                                   │       │─ari_obs_emit(EVT_MODULE_RELOAD)
        │                                   │       │─porool_refresh()
        │                                   │       │─ari_obs_health_check (re-validate dims)
```

**Warning:** Calling `ve_reload_vocab()` discards all in-memory vocabulary additions not yet written to disk. Ensure all programmatic insertions via `ve_get_token_id` or `ve_process_text` have been flushed (by calling `ve_cleanup` first, or by having written no new words since last disk flush) before triggering a reload.

### Workflow 5: Document ingestion (offline pipeline)

```
[document file] ──→ porool_ingest_with_meta(path, db, table, &meta)
                            │
                            ├── Text extraction:
                            │     .txt  → direct read
                            │     .pdf  → pdftotext (external)
                            │     .jpg/.png → tesseract (external)
                            │     .docx → docx2txt (external)
                            │     .xlsx → xlsx2csv (external)
                            │
                            ├── Chunking (internal)
                            ├── ve_process_text per chunk (SORKUVAI embedding)
                            ├── tde_row_commit into porool.chunks ODAT
                            ├── tde_build_vectors to porool.chunks_vec OVEC
                            └── returns 0 (new), 1 (already present), <0 (error)
```

### Workflow 6: Shutdown

```
arivular_destroy
  ├── ari_obs_emit(EVT_MODULE_SHUTDOWN) for each module
  ├── porool_shutdown      ← must precede tharavu cleanup
  ├── ve_cleanup           ← flushes vocab, rebuilds+saves .ovec
  ├── sorpayir_shutdown
  ├── tde_close (all handles)  ← last; releases mmap regions
  ├── FreeLibrary(kannippu)    ← if loaded
  ├── ari_gen_registry_destroy
  ├── ari_obs_destroy
  └── arena_destroy + free(engine)
```

---

## 14. Integration Guide

### Prerequisites

Required DLLs (all must be in the same directory or on PATH):
- `tharavu.dll`
- `sorkuvai.dll`
- `porool.dll`
- `sorpayir.dll` (if vocabulary training is needed at startup)
- `arivular.dll`
- `kannippu.dll` (optional)

Required config files:
- `tharavu.ini` (or equivalent INI with `[paths] data_dir` and `[engine] dim`)
- `porool.ini` (with `[porool]`, `[vocabularies]`, `[scoring]` sections)

Required data files (created by SORPAYIR + POROOL ingestion):
- `{data_dir}/general/english.ovoc` (or whatever `vocab_name` resolves to)
- `{data_dir}/porool/chunks.odat` (chunk metadata)
- `{data_dir}/porool/chunks_vec.ovec` (chunk embeddings)

### Minimal C integration

```c
#include "arivular.h"
#include <stdio.h>
#include <string.h>

int main(void) {
    ari_config_t cfg;
    ari_config_defaults(&cfg);

    cfg.vocab_ini_path    = "tharavu.ini";
    cfg.context_ini_path  = "porool.ini";
    cfg.vocab_logical_name = "general.english";
    cfg.log_level         = 2;  // INFO

    arivular_engine_t *engine = arivular_create(&cfg);
    if (!engine) {
        fprintf(stderr, "Init failed: %s\n", arivular_last_error());
        return 1;
    }

    char output[4096];
    ari_response_meta_t meta;
    memset(&meta, 0, sizeof(meta));

    int n = arivular_process(engine, "What is photosynthesis?",
                             output, sizeof(output), &meta);
    if (n >= 0) {
        printf("%s\n", output);
        printf("[lang=%s intent=%s chunks=%d latency=%ldus]\n",
               meta.lang_code, meta.intent, meta.context_chunks, meta.total_us);
    } else {
        fprintf(stderr, "Process error: %d\n", n);
    }

    arivular_destroy(engine);
    return 0;
}
```

### C# P/Invoke integration

```csharp
using System;
using System.Runtime.InteropServices;

public static class Arivular
{
    const string DLL = "arivular.dll";

    [DllImport(DLL, CallingConvention = CallingConvention.Cdecl)]
    public static extern void ari_config_defaults(ref AriConfig cfg);

    [DllImport(DLL, CallingConvention = CallingConvention.Cdecl)]
    public static extern IntPtr arivular_create(ref AriConfig config);

    [DllImport(DLL, CallingConvention = CallingConvention.Cdecl)]
    public static extern void arivular_destroy(IntPtr engine);

    [DllImport(DLL, CallingConvention = CallingConvention.Cdecl)]
    public static extern int arivular_process(
        IntPtr engine,
        [MarshalAs(UnmanagedType.LPStr)] string input,
        [Out, MarshalAs(UnmanagedType.LPArray, SizeParamIndex = 3)] byte[] output,
        int output_capacity,
        IntPtr meta_out  // pass IntPtr.Zero if not needed
    );

    [DllImport(DLL, CallingConvention = CallingConvention.Cdecl)]
    [return: MarshalAs(UnmanagedType.LPStr)]
    public static extern string arivular_version();
}

[StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
public struct AriConfig
{
    public IntPtr sorpayir_voc_path;
    public IntPtr sorpayir_csv_path;
    [MarshalAs(UnmanagedType.LPStr)] public string vocab_logical_name;
    [MarshalAs(UnmanagedType.LPStr)] public string vocab_ini_path;
    [MarshalAs(UnmanagedType.LPStr)] public string context_ini_path;
    public IntPtr context_target;
    public IntPtr kanippu_path;
    public int    ctx_top_k;
    public float  ctx_min_score;
    public int    max_output_chars;
    public int    log_level;
    public IntPtr log_callback;
    public IntPtr log_userdata;
}
```

### THARAVU direct C# P/Invoke (for raw data access)

```csharp
const string THARAVU = "tharavu.dll";

[DllImport(THARAVU, CallingConvention = CallingConvention.Cdecl)]
static extern IntPtr tde_open([MarshalAs(UnmanagedType.LPStr)] string path);

[DllImport(THARAVU, CallingConvention = CallingConvention.Cdecl)]
static extern int tde_row_count(IntPtr handle);

[DllImport(THARAVU, CallingConvention = CallingConvention.Cdecl)]
static extern int tde_get_string(IntPtr handle, int row, int col,
                                  byte[] buf, int bufSize);

[DllImport(THARAVU, CallingConvention = CallingConvention.Cdecl)]
static extern void tde_close(IntPtr handle);

// Usage:
IntPtr h = tde_open("data/porool/chunks.odat");
int rows = tde_row_count(h);
for (int i = 0; i < rows; i++) {
    int needed = tde_get_string(h, i, 0, null, 0);
    byte[] buf = new byte[needed];
    tde_get_string(h, i, 0, buf, needed);
    Console.WriteLine(System.Text.Encoding.UTF8.GetString(buf, 0, needed - 1));
}
tde_close(h);
```

### Multi-threaded integration

ARIVULAR's `arivular_process` is **not** documented as thread-safe for a single engine instance. The safe pattern is one engine per thread, or external mutex per engine.

SORKUVAI's query APIs are thread-safe; lifecycle calls are not.  
POROOL's query APIs are thread-safe after `porool_init`; `porool_init`/`porool_shutdown` are not.

```c
// Safe multi-threaded pattern: one engine per thread
struct worker_state { arivular_engine_t *engine; };

void *worker_thread(void *arg) {
    ari_config_t cfg;
    ari_config_defaults(&cfg);
    cfg.vocab_ini_path   = "tharavu.ini";
    cfg.context_ini_path = "porool.ini";
    cfg.vocab_logical_name = "general.english";

    arivular_engine_t *engine = arivular_create(&cfg);
    // ... process queries ...
    arivular_destroy(engine);
    return NULL;
}
```

Note: each thread calling `ve_init` initializes a separate SORKUVAI instance. SORKUVAI global state (module-level statics) is NOT thread-isolated. Concurrent `ve_init` from multiple threads is unsafe. Initialize engines sequentially, then allow concurrent `arivular_process`.

### Tool registration example

```c
int calculator_tool(const char *input, char *output, int cap, void *ud) {
    // Only called when strategy == ESCALATE and "calculate" appears in input
    (void)ud;
    snprintf(output, cap, "Calculator: (not implemented)");
    return (int)strlen(output);
}

arivular_register_tool(engine, "calculate", calculator_tool, NULL,
                       "Perform arithmetic calculations");
```

### Health check integration

```c
char report[512];
int status = arivular_health_check(engine, report, sizeof(report));
if (status != ARI_OK) {
    fprintf(stderr, "Health check failed: %s\n", report);
    // handle incompatibility: reload, rebuild vocab, or abort
}
```

---

## 15. Risk and Gap Assessment

### CRITICAL risks

#### R1 — Dimension mismatch: silent vector space corruption
**Severity:** Critical  
**Affected:** All repos sharing ODAT/OVOC/OVEC files  
**Scenario:** SORPAYIR writes an `.ovoc` with `dim=64`. A developer changes `dim` in `tharavu.ini` to 128 and rebuilds OVEC files. SORKUVAI embeds queries in 64-dimensional space. POROOL retrieves from 128-dimensional OVEC. Before the Arivular dimension safety gate (added in the runtime contract hardening layer), this produced silently incorrect cosine scores.

**Mitigation (implemented):** Arivular's dimension safety gate in `arivular_process` checks `sk_get_dim() == porool_dim()` before passing the SORKUVAI vector to POROOL. If they differ, the Sorkuvai vector is discarded and POROOL re-embeds internally.

**Remaining risk:** The safety gate only catches the mismatch at Arivular's boundary. Direct POROOL consumers (`porool_retrieve` called independently of Arivular) receive no such check. Callers must manually verify `porool_dim() == sk_get_dim()` before passing a SORKUVAI-generated vector to POROOL.

**Fix:** Always call `porool_dim()` and compare to `sk_get_dim()` before cross-DLL vector operations. Keep `dim` in `tharavu.ini` identical for all INI files sharing the same data directory.

---

#### R2 — THARAVU auto-creates missing config/directories in production
**Severity:** High  
**Affected:** THARAVU (`tde_config_load`)  
**Scenario:** In production, `tde_config_load` is called with a path to a missing INI file. Instead of returning an error, it creates the INI file with defaults and creates the data directory. The operator may not notice that the engine is running against a newly-created empty data directory rather than the intended production data.

**Mitigation (documented in tharavu_dll.h):** The header explicitly warns: "This auto-creation is risky in production. In production environments where missing config should be an explicit error, manually validate that the INI exists and return an error if not."

**Fix:** Before calling `tde_config_load`, check that the INI file exists using OS APIs. Return an application-level error if absent.

---

#### R3 — SORKUVAI reload discards unflushed in-memory vocabulary
**Severity:** High  
**Affected:** SORKUVAI, ARIVULAR (via vocab coordinator)  
**Scenario:** Application calls `ve_get_token_id` for 50 new words. Before those words are flushed to disk (which happens at `ve_cleanup`), a reload is triggered (`ve_reload_vocab` or via Arivular). All 50 in-memory-only entries are silently lost. Subsequent lookups for those words auto-assign new token IDs, which differ from the IDs that any existing OVEC rows were built with.

**Fix:** Always call `ve_cleanup` (or equivalent flush) before triggering reload when new words have been added programmatically.

---

#### R4 — POROOL stale handle after external OVEC rebuild
**Severity:** High  
**Affected:** POROOL  
**Scenario:** An ingestion pipeline rebuilds the OVEC file on disk. POROOL holds an open `tde_handle_t` pointing to the old mmap region. Queries continue against stale vector data. `porool_refresh()` exists specifically to address this but must be called explicitly.

**Fix:** After any external process rebuilds POROOL's ODAT or OVEC files, call `porool_refresh()` before the next query.

---

### MODERATE risks

#### R5 — Brute-force ANN: O(n × dim) search complexity
**Severity:** Moderate (performance)  
**Affected:** THARAVU (`tde_vector_search_topk`), POROOL  
**Scenario:** Vector store grows to 100,000 chunks with dim=64. Each query scans all rows. At 64 floats × 4 bytes × 100K rows = 25.6 MB of memory reads per query, brute-force begins to dominate latency.

**No mitigation exists.** There is no approximate nearest-neighbor index (HNSW, IVF, etc.) in any repo.

**Fix (requires new code):** Add an HNSW or IVF index layer in THARAVU or POROOL. Until then, this system is suitable for corpus sizes up to low tens of thousands of chunks (latency depends on hardware).

---

#### R6 — arivular_last_error() is not thread-safe
**Severity:** Moderate  
**Affected:** ARIVULAR consumers  
**Scenario:** Two threads call `arivular_process` concurrently on separate engine instances. Both call `arivular_last_error()`. The function reads a global (not thread-local) string. One thread reads the other's error message.

**Fix:** Do not call `arivular_last_error()` from multiple threads. Use `meta_out` return code and `arivular_health_check` instead for diagnostics in multi-threaded contexts.

---

#### R7 — Concurrent ve_init from multiple threads
**Severity:** Moderate  
**Affected:** SORKUVAI  
**Scenario:** Two threads each call `arivular_create` simultaneously. Both call `ve_init` internally. SORKUVAI's module-level statics are initialized by both concurrently, causing a data race.

**Fix:** Serialize all `arivular_create` calls. A process-wide mutex guarding engine creation is sufficient.

---

#### R8 — POROOL source directory typo ("scr/" not "src/")
**Severity:** Low (build-time only)  
**Affected:** POROOL build system  
**Scenario:** Build scripts, documentation, or IDE tooling that assumes the canonical "src/" layout will fail to find POROOL source files.

**Fix:** The typo is baked into the repository. Any tooling targeting POROOL sources must use `scr/` as the source directory name. Do not rename without updating all references in CMakeLists.txt.

---

#### R9 — OVOC reverse_offset absent in pre-v1.1 files
**Severity:** Low  
**Affected:** THARAVU consumers using `tde_vocab_reverse_lookup`  
**Scenario:** An `.ovoc` file was written by an older version of THARAVU or SORPAYIR without populating `reverse_offset`. `tde_vocab_reverse_lookup` and `tde_vocab_reverse_lookup_ex` return NULL for all tokens.

**Detection:** `reverse_offset == 0` in the header.  
**Fix:** Rebuild the `.ovoc` file with a version of SORPAYIR/THARAVU that writes the reverse index.

---

#### R10 — Non-txt document extraction requires external binaries on PATH
**Severity:** Moderate  
**Affected:** POROOL ingestion  
**Scenario:** `porool_ingest` is called on a `.pdf` file without `pdftotext` on PATH. The extraction silently fails or returns empty text. The chunk is ingested with empty content.

**Fix:** Validate that required external tools are present before attempting ingestion of non-text files. Consider registering an OCR callback (`porool_register_ocr`) for image files.

---

#### R11 — ABI instability: ari_module_descriptor_t checksum field
**Severity:** Moderate  
**Affected:** ARIVULAR contract system  
**Scenario:** The 128-byte `ari_module_descriptor_t` includes a CRC32 `checksum` field. If the CRC implementation changes between builds, or if padding bytes are non-deterministic, the checksum will fail validation even for correctly configured modules.

**Fix:** Ensure `_reserved[4]` is always zeroed before computing checksum. The `ari_descriptor_init()` inline helper does this; never fill descriptors manually without calling it first.

---

### ABSENT implementations (features documented but not confirmed implemented)

| Feature | Declared In | Status |
|---|---|---|
| KANNIPPU `ARI_TRANSFORM_EXPAND` (abbreviation expansion) | `transformation_coordinator.h` | Coordinator present; KANNIPPU expansion internals not verified |
| KANNIPPU `ARI_TRANSFORM_STEM` (stemming) | `transformation_coordinator.h` | Same |
| POROOL OCR callback | `porool_extract.h` | Declared; requires external tesseract |
| Arivular session history (depth 8) | `arivular_internal.h` constant | Ring declared; per-call independence confirmed |
| SORPAYIR `subjects_path` taxonomy | `sorpayir.h` | Field present; loading logic not verified |

---

## 16. Practical Examples

### Example 1: Direct POROOL pipeline (C)

```c
#include "porool.h"
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    if (porool_init("porool.ini") != 0) {
        fprintf(stderr, "porool_init failed\n");
        return 1;
    }

    // All-in-one query
    char *context = porool_query_target("what is photosynthesis",
                                         "ALL", 5, 2000);
    if (context) {
        printf("Context:\n%s\n", context);
        porool_free(context);
    }

    // Manual pipeline with metadata
    float *embedding = NULL;
    int dim = 0;
    if (porool_embed_query("what is photosynthesis", &embedding, &dim) == 0) {
        int count = 0;
        SearchResult *results = porool_retrieve(embedding, 10, &count);
        porool_free(embedding);

        if (results) {
            porool_rerank_query(results, count, "what is photosynthesis");

            for (int i = 0; i < count; i++) {
                printf("[%.3f] %s\n", results[i].score, results[i].text);
            }

            char *ctx = porool_build_context(results, count, 2000);
            printf("\nAssembled context:\n%s\n", ctx);
            porool_free(ctx);

            porool_free_results(results, count);
        }
    }

    porool_shutdown();
    return 0;
}
```

### Example 2: SORPAYIR vocabulary build (C)

```c
#include "sorpayir.h"
#include <stdio.h>

int main(void) {
    SorpayirConfig cfg = {0};
    cfg.vector_dim  = 64;
    cfg.nudge_alpha = 0.2f;
    cfg.log_level   = 2;   // INFO

    SorpayirCtx *ctx = sorpayir_init(&cfg);
    if (!ctx) { fprintf(stderr, "init failed\n"); return 1; }

    // Ingest from CSV
    int r = sorpayir_ingest_csv(ctx, "glossary.csv");
    if (r != SORPAYIR_OK) {
        fprintf(stderr, "ingest failed: %s\n", sorpayir_error_str(r));
        sorpayir_shutdown(ctx);
        return 1;
    }

    // Add individual entries
    sorpayir_ingest_word(ctx, "nerf", "en", "Science",
                          "foam,projectile", NULL);

    printf("Vocabulary size: %u\n", sorpayir_vocab_count(ctx));

    // Write to disk (THARAVU atomic write-then-rename)
    r = sorpayir_write_ovoc(ctx, "data/general/english.ovoc");
    if (r != SORPAYIR_OK) {
        fprintf(stderr, "write failed: %s\n", sorpayir_error_str(r));
    }

    sorpayir_shutdown(ctx);
    return 0;
}
```

### Example 3: THARAVU direct access — build + query OVEC (C)

```c
#include "tharavu_dll.h"
#include <stdio.h>
#include <stdlib.h>

#define DIM 64
#define N   3

int main(void) {
    // Verify ABI
    if (tde_abi_version() != THARAVU_ABI_VERSION) {
        fprintf(stderr, "ABI mismatch\n");
        return 1;
    }

    tde_config_load("tharavu.ini");

    // Build a small OVEC
    float data[N * DIM] = {0};
    // ... fill data with embeddings ...
    tde_build_vectors("data/test/vecs.ovec", data, N, DIM);

    // Open and search
    tde_handle_t h = tde_open("data/test/vecs.ovec");
    if (!h) {
        fprintf(stderr, "open failed: %s\n", tde_strerror(tde_last_error()));
        return 1;
    }

    float query[DIM] = {0};
    // ... fill query ...

    uint32_t ids[5];
    float scores[5];
    int found = tde_vector_search_topk(h, query, DIM, 5, ids, scores);
    for (int i = 0; i < found; i++) {
        printf("rank %d: row=%u score=%.4f\n", i+1, ids[i], scores[i]);
    }

    tde_close(h);
    return 0;
}
```

### Example 4: SORKUVAI standalone embedding (C)

```c
#include "sorkuvai_dll.h"
#include <stdio.h>

int main(void) {
    if (ve_init("general.english", "tharavu.ini") != VE_OK) {
        fprintf(stderr, "sorkuvai init failed: %s\n",
                ve_strerror(ve_last_error()));
        return 1;
    }

    // Get or create token for a word
    int id = ve_get_token_id("photosynthesis");
    printf("Token ID: %d  Vocab size: %u\n", id, sk_vocab_size());

    // Get embedding
    float vec[64];
    ve_get_vector((uint32_t)id, vec, sk_get_dim());

    // Process a full sentence
    uint32_t *ids = NULL;
    int count = 0;
    ve_process_text("light energy carbon dioxide water", &ids, &count);
    printf("Tokens: %d\n", count);
    ve_free_ids(ids);

    ve_cleanup();
    return 0;
}
```

### Example 5: Observability callback (C)

```c
#include "ari_observability.h"
#include <stdio.h>

void my_observer(ari_event_type_t type, const char *module,
                 uint64_t generation, const char *message, void *ud) {
    (void)ud;
    printf("[EVENT %d] %s gen=%llu: %s\n",
           (int)type, module, (unsigned long long)generation, message);
}

// After arivular_create returns engine:
// (internal obs context is owned by engine; access via arivular_health_check)
// For standalone use:
ari_obs_ctx_t *obs = ari_obs_create();
ari_obs_set_callback(obs, my_observer, NULL);
ari_obs_emit(obs, ARI_EVT_MODULE_INIT, "MYMODULE", 1, "initialized");

ari_lifecycle_event_t buf[16];
int n = ari_obs_get_recent(obs, buf, 16);
printf("Recent events: %d\n", n);

ari_obs_destroy(obs);
```

### Example 6: Validate module compatibility (C)

```c
#include "ari_validation.h"
#include "ari_contract.h"

// Build a descriptor for a custom module
ari_module_descriptor_t desc;
ari_descriptor_init(&desc);   // zeros reserved fields, sets magic + version
strncpy(desc.module_name, "MYMODULE", 16);
strncpy(desc.module_version, "1.0.0", 16);
desc.vector_dimension = 64;
desc.compat_flags = ARI_COMPAT_VECTORS_PRESENT | ARI_COMPAT_NORMALIZED;
desc.capabilities = ARI_CAP_EMBED | ARI_CAP_SEARCH_TOPK;

ari_valid_report_t report;
ari_valid_result_t result = ari_validate_descriptor(&desc, &report);
if (result != ARI_VALID_OK) {
    fprintf(stderr, "Invalid descriptor: %s\n",
            ari_valid_result_name(result));
}
```

---

*End of ARIVULAR Ecosystem Technical Reference*  
*Generated from source analysis of all six repositories. All claims verified against headers, implementations, CMakeLists.txt, and config files. No speculation.*
