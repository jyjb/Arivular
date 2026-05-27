# Arivular API Reference

Version 0.1.0 — Public C API (`include/arivular.h`)

---

## Lifecycle

### `ari_config_defaults`
```c
void ari_config_defaults(ari_config_t *cfg);
```
Fill `cfg` with safe defaults. Always call this before customising any field.

| Field | Default |
|---|---|
| `ctx_top_k` | 5 |
| `ctx_min_score` | 0.10 |
| `max_output_chars` | 2048 |
| `log_level` | `ARI_LOG_INFO` |
| all paths | NULL (auto-locate) |

---

### `arivular_create`
```c
arivular_engine_t *arivular_create(const ari_config_t *config);
```
Allocate and initialise the engine. Returns `NULL` on fatal failure; call `arivular_last_error()` for details. Pass `NULL` for all defaults.

External layers (THARAVU → Sorkuvai → Porool) are initialised in dependency order. KANIPPU is located at runtime via `dlopen`/`LoadLibraryA`. All layers degrade gracefully if absent.

---

### `arivular_destroy`
```c
void arivular_destroy(arivular_engine_t *engine);
```
Shut down all subsystems and free all memory. Shutdown order is the inverse of init: Sorkuvai → Porool → THARAVU. Safe to call with `NULL`.

---

## Processing

### `arivular_process`
```c
int arivular_process(arivular_engine_t   *engine,
                     const char          *input_utf8,
                     char                *output_utf8,
                     int                  output_capacity,
                     ari_response_meta_t *meta_out);
```
Run the 7-step cognitive pipeline on a single UTF-8 input.

**Returns** the number of bytes written to `output_utf8` on success, or a negative `ARI_ERR_*` code on failure.

| Parameter | Notes |
|---|---|
| `input_utf8` | NUL-terminated UTF-8 query. Must be non-empty. |
| `output_utf8` | Caller-provided buffer. Must be at least 2 bytes. |
| `output_capacity` | Total size of `output_utf8` in bytes including NUL. |
| `meta_out` | Optional. Receives per-request metadata. May be `NULL`. |

**Pipeline steps** (all latencies captured in `meta_out->step_us[]`):

| Step | Index | Description |
|---|---|---|
| Language Detection | 0 | Unicode block scan → ISO 639-1 code + confidence |
| Text Normalization | 1 | KANIPPU or built-in lowercase/trim |
| Vocabulary Processing | 2 | Sorkuvai tokenization + mean-pooled embedding |
| Context Retrieval | 3 | Porool embed (or reuse Sorkuvai vector) → top-k chunks |
| Reasoning | 4 | Keyword intent classification + strategy decision table |
| Planning | 5 | Map (intent, strategy, ctx) to response mode + budget |
| Response Generation | 6 | Template + context assembly → bounded output |

---

## Response Metadata

```c
typedef struct {
    char  lang_code[8];        // ISO 639-1, e.g. "ta", "en"
    char  script[24];          // Unicode script, e.g. "Tamil", "Latin"
    float lang_confidence;     // 0.0-1.0
    char  intent[24];          // "question" | "command" | "statement" |
                               // "greeting" | "clarify" | "confirm" | "unknown"
    char  strategy[24];        // "retrieval" | "direct" | "hybrid" |
                               // "escalate" | "clarify"
    float context_score;       // top chunk cosine similarity
    int   context_chunks;      // chunks retrieved (0 in degraded mode)
    float response_confidence; // 0.0-1.0 (derived from context quality)
    int   response_chars;      // bytes written to output
    int   used_retrieval;      // 1 if context chunks injected into response
    long  total_us;            // end-to-end latency in microseconds
    long  step_us[7];          // per-step latency (indexed by pipeline step)
} ari_response_meta_t;
```

---

## Error Codes

| Code | Value | Meaning |
|---|---|---|
| `ARI_OK` | 0 | Success |
| `ARI_ERR_INIT` | -1 | Engine not initialised |
| `ARI_ERR_INPUT` | -2 | NULL or empty input |
| `ARI_ERR_MEMORY` | -3 | Arena or heap allocation failed |
| `ARI_ERR_VOCAB` | -4 | Sorkuvai tokenization failure |
| `ARI_ERR_CONTEXT` | -5 | Porool retrieval failure |
| `ARI_ERR_REASON` | -6 | Reasoning or planning step failed |
| `ARI_ERR_GENERATE` | -7 | Response generation failed |
| `ARI_ERR_CAPACITY` | -8 | Output buffer too small (< 2 bytes) |

```c
const char *arivular_last_error(void);
```
Returns the human-readable message for the most recent failure. Global static — read immediately after a failing call.

---

## Diagnostics

```c
const char *arivular_version(void);        // "0.1.0"
int         arivular_version_major(void);  // 0
int         arivular_version_minor(void);  // 1

void arivular_get_stats(arivular_engine_t *engine,
                        long   *total_requests_out,
                        double *avg_latency_us_out);
```

---

## Configuration Fields

```c
typedef struct {
    const char *vocab_logical_name;  // Sorkuvai vocab name, e.g. "general.english"
    const char *vocab_ini_path;      // Path to tharavu.ini (also used by THARAVU init)
    const char *context_ini_path;    // Path to porool.ini
    const char *context_target;      // Retrieval scope: "ALL", "db", or "db.table"
    const char *kanippu_path;        // Explicit KANIPPU.dll path; NULL = PATH search

    int   ctx_top_k;                 // Chunks to retrieve (default 5)
    float ctx_min_score;             // Min chunk score to keep (default 0.10)
    int   max_output_chars;          // Response byte cap (default 2048)

    int   log_level;                 // 0=ERROR 1=WARN 2=INFO 3=DEBUG 4=TRACE
    void  (*log_callback)(int level, const char *module,
                          const char *msg, void *ud);
    void *log_userdata;
} ari_config_t;
```

---

## Response Modes

Set by the planning engine; determines how the response generator assembles output.

| Mode | Trigger | Output shape |
|---|---|---|
| `GREETING` | `intent=greeting` + `strategy=direct` | Language-specific template string |
| `ESCALATE` | No usable context for question/clarify | Language-specific "insufficient info" string |
| `QA` | `strategy=retrieval` + question/clarify intent | `Q: <input>\n\nA: <context>` |
| `PARAGRAPH` | `strategy=retrieval` or `hybrid`, non-question | Context injected as prose, optional sources |
| `SUMMARY` | `strategy=retrieval` + command intent | `Key points:\n- <first sentence per chunk>` |

---

## Thread Safety

Arivular is designed for **single-threaded use per engine instance**. Multiple independent `arivular_engine_t` handles may coexist in the same process, but they share global singletons for logging and (when Sorkuvai is enabled) vocabulary state. Do not call `arivular_process` concurrently on the same engine handle.
