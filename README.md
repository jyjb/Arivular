# Arivular

**அறிவுலர் (Arivular)** is a local, offline **cognitive operational engine** written in C17. It is not a model and it is not a wrapper around one — there are no weights, no network calls, and no per-token cost. Instead it exposes an LLM-shaped processing surface (structured prompts, tool / function-calling, retrieved context, sessions, confidence scoring) and drives it with a pipeline of **deterministic, auditable subsystems**.

Arivular stores no knowledge itself. It is the orchestration core: it coordinates nine specialised libraries — vocabulary, retrieval, transformation, cognition, validation, and a knowledge graph — into a single processing pass that turns natural-language input into a structured, scored response.

> **Not a RAG system.** Retrieval is one stage of a larger cognitive pipeline, not the whole act. Arivular classifies intent, tracks session state, detects contradictions, evaluates its own confidence, and can route to tools — retrieval feeds that, it does not define it.

---

## What it gives you

| Capability | How |
|---|---|
| **Two entry points** | `arivular_process()` for a flat query; `arivular_process_structured()` for an LLM-message-shaped call (system / user prompt, plan, history, RAG context, document, tools) |
| **Tool / function-calling** | Pass a tool catalog as an S-expression and the planner emits real tool names + best-effort arguments — analogous to an LLM's `tools` array |
| **Session continuity** | SORPOROOL tracks cognitive state across requests (UUID / hash / caller-supplied session IDs) |
| **Self-assessed confidence** | MADHIPOROOL scores each response; contradictions and policy violations apply calibrated penalties |
| **Domain knowledge graph** | ARIVUPOROOL enriches answers from a domain graph when configured |
| **Graceful degradation** | Every external library is optional; absent subsystems are logged and skipped — the engine always returns a response |
| **Tamper-evident wiring** | CRC32-signed module descriptors and a cross-module `arivular_health_check()` catch dimension / model / tokenizer mismatches at init |
| **Zero per-token cost** | Arena-backed, sized for full documents (64 KB flat input, 256 KB structured document data) — not API token budgets |

---

## Processing Pipeline

Every call to `arivular_process()` runs these stages in order. Each is timed individually (`meta.step_us[]`).

```
Input UTF-8
  │
  ▼  1. Language Detection     — ISO-639-1 code + Unicode script
  │
  ▼  2. Text Normalization     — KANNIPPU transformer (runtime) or built-in fallback
  │
  ▼  3. Vocabulary Processing  → SORKUVAI: tokenize + mean-pooled query embedding
  │
  ▼  4. Context Retrieval      → POROOL: ANN search + query-aware rerank + assemble
  │
  ▼  5. Reasoning              — classify intent, select response strategy
  │                              (DIRECT / RETRIEVAL / HYBRID / CLARIFY / ESCALATE)
  │
  ▼  6. Planning               — decide response structure and length
  │
  ▼  7. Response Generation    — compose UTF-8 output
  │
  ▼
Output UTF-8  +  ari_response_meta_t
```

Running alongside the linear pipeline:

- **SORPOROOL** consumes the same input to update session cognitive state (entities, relationships, workflow state, contradictions) and biases strategy selection.
- **MADHIPOROOL** evaluates the candidate response and writes `response_confidence`.
- **ARIVUPOROOL** injects domain-graph knowledge when a domain graph is configured.
- **Tool dispatch** fires on the `ESCALATE` strategy when retrieval cannot produce a confident answer.

---

## The Subsystems

Arivular is the thin orchestrator; the heavy lifting is delegated. Each library is optional at compile time (or, for KANNIPPU, at runtime). The matching coordinator in `src/` translates between Arivular's `ari_*` pipeline types and each library's native API and provides the degraded fallback.

| Subsystem | Role | Coordinator | Build flag |
|---|---|---|---|
| **THARAVU** | Lowest-level binary data / storage layer. Initialised first, shut down last; SORKUVAI and POROOL build on it. | `tharavu_coordinator.c` | `ARIVULAR_WITH_THARAVU` |
| **SORPAYIR** | Setup-time vocabulary ingestion — assigns stable deterministic token IDs, compiles `.voc` files SORKUVAI consumes. | `sorpayir_coordinator.c` | `ARIVULAR_WITH_SORPAYIR` |
| **SORKUVAI** | Vocabulary engine — tokenization and mean-pooled, cosine-normalised query vectors. The vector is handed to POROOL to avoid re-embedding. | `vocabulary_coordinator.c` | `ARIVULAR_WITH_SORKUVAI` |
| **POROOL** | Retrieval engine — ANN search, query-aware rerank, budget-limited context assembly, quality scoring for the reasoner. | `context_coordinator.c` | `ARIVULAR_WITH_POROOL` |
| **KANNIPPU** | Text transformation / sequence encoder (attention-based). Loaded at **runtime** via `dlopen` / `LoadLibraryA`; built-in normaliser when absent. | `transformation_coordinator.c` | `ARIVULAR_WITH_KANIPPU` |
| **SORPOROOL** | Document semantic cognition — session state, entities, relationships, workflow & contradiction tracking. | `sorporool_coordinator.c` | `ARIVULAR_WITH_SORPOROOL` |
| **MADHIPOROOL** | Validation cortex — response confidence evaluation and cognitive-state penalty application. | `madhiporool_coordinator.c` | `ARIVULAR_WITH_MADHIPOROOL` |
| **ARIVUPOROOL** | Domain knowledge-graph enrichment. | `arivuporool_coordinator.c` | `ARIVULAR_WITH_ARIVUPOROOL` |
| **AARIVAALAN** | Semantic enrichment + vocabulary evolution, with a vocabulary integrity check. | `aarivaalan_coordinator.c` | `ARIVULAR_WITH_AARIVAALAN` |

### Degraded mode

| Missing library | Effect |
|---|---|
| THARAVU | Data layer unavailable; SORKUVAI and POROOL become non-functional |
| SORPAYIR | No setup-time vocabulary compilation (load a pre-built `.voc` instead) |
| SORKUVAI | No tokenisation / embeddings; retrieval falls back to text-only embedding via POROOL |
| POROOL | No retrieval; response generated without injected context |
| KANNIPPU | Built-in normaliser used; advanced transforms skipped |
| SORPOROOL | No cross-request memory; `meta.sorporool_active == 0` |
| MADHIPOROOL | Confidence from reasoning heuristics only |
| ARIVUPOROOL | No domain-graph enrichment |
| AARIVAALAN | No vocabulary integrity check / enrichment |

The engine always returns a response. Missing subsystems are logged at `WARN`.

---

## Build

> Subsystem libraries default **OFF** — a bare build compiles a fully working engine in degraded mode with no external dependencies.

### CMake (recommended)

```sh
# Minimal build (no external libraries — degraded mode)
cmake -B build
cmake --build build

# Full cognitive build
cmake -B build \
  -DARIVULAR_WITH_THARAVU=ON     -DTHARAVU_DIR=../Tharavu       \
  -DARIVULAR_WITH_SORPAYIR=ON    -DSORPAYIR_DIR=../SORPAYIR     \
  -DARIVULAR_WITH_SORKUVAI=ON    -DSORKUVAI_DIR=../Sorkuvai     \
  -DARIVULAR_WITH_POROOL=ON      -DPOROOL_DIR=../Porool         \
  -DARIVULAR_WITH_SORPOROOL=ON   -DSORPOROOL_DIR=../SORPOROOL   \
  -DARIVULAR_WITH_MADHIPOROOL=ON -DMADHIPOROOL_DIR=../MADHIPOROOL \
  -DARIVULAR_WITH_AARIVAALAN=ON  -DAARIVAALAN_DIR=../AARIVAALAN \
  -DARIVULAR_WITH_ARIVUPOROOL=ON
cmake --build build
```

**CMake options:**

| Option | Default | Description |
|---|---|---|
| `ARIVULAR_WITH_THARAVU` | OFF | Link THARAVU data layer |
| `ARIVULAR_WITH_SORPAYIR` | OFF | Link SORPAYIR vocabulary manager |
| `ARIVULAR_WITH_SORKUVAI` | OFF | Link SORKUVAI vocabulary engine |
| `ARIVULAR_WITH_POROOL` | OFF | Link POROOL retrieval engine |
| `ARIVULAR_WITH_KANIPPU` | OFF | Compile-time KANNIPPU (normally runtime `dlopen`) |
| `ARIVULAR_WITH_SORPOROOL` | OFF | Link SORPOROOL document cognition |
| `ARIVULAR_WITH_MADHIPOROOL` | OFF | Link MADHIPOROOL validation cortex |
| `ARIVULAR_WITH_AARIVAALAN` | OFF | Link AARIVAALAN semantic enrichment |
| `ARIVULAR_WITH_ARIVUPOROOL` | OFF | Enable ARIVUPOROOL domain-graph enrichment |
| `ARIVULAR_WITH_SLM` | OFF | Link SLispManager for `.ocfg` loading |
| `ARIVULAR_BUILD_SHARED` | ON | Build as a shared library |
| `ARIVULAR_BUILD_TESTS` | ON | Build test executables |
| `ARIVULAR_BUILD_DEMO` | OFF | Build demo + CLI executables |

### Make (fallback — Raspberry Pi / Alpine / minimal systems)

```sh
make                                   # minimal

make WITH_THARAVU=1 WITH_SORKUVAI=1 WITH_POROOL=1 \
     THARAVU_DIR=../Tharavu SORKUVAI_DIR=../Sorkuvai POROOL_DIR=../Porool

make run-tests
```

---

## Quick Start

```c
#include "arivular.h"
#include <stdio.h>

int main(void) {
    ari_config_t cfg;
    ari_config_defaults(&cfg);                 // safe defaults; override as needed

    cfg.vocab_logical_name = "general.english";
    // cfg.avp_domain_graph = "arivuporool.domain";   // enable domain enrichment
    // cfg.kanippu_path     = "kanippu.dll";           // runtime transform library

    arivular_engine_t *engine = arivular_create(&cfg);
    if (!engine) {
        fprintf(stderr, "create failed: %s\n", arivular_last_error());
        return 1;
    }

    char output[2048];
    ari_response_meta_t meta;

    int n = arivular_process(engine, "What is machine learning?",
                             output, sizeof(output), &meta);
    if (n >= 0) {
        printf("%s\n", output);
        printf("[intent=%s strategy=%s conf=%.2f chunks=%d %ldus]\n",
               meta.intent, meta.strategy, meta.response_confidence,
               meta.context_chunks, meta.total_us);
    }

    arivular_destroy(engine);
    return 0;
}
```

Compile against `arivular.dll` / `libarivular.so` with `-I src/include`.

> **One engine per process.** SORKUVAI and KANNIPPU are process-global singletons; `arivular_create()` returns `NULL` if an engine already exists. Destroy the existing one first.

### Structured / agentic call

For agent and tool-using workloads, `arivular_process_structured()` accepts an LLM-message-shaped input — system prompt, user prompt, current plan, previous steps, process context, RAG context, a document, and a tool catalog — and returns an `(ari:plan ...)` S-expression. Only `user_prompt` is required; every other field may be `NULL`.

```c
int n = arivular_process_structured(
    engine,
    /* system_prompt   */ "You process accounts-payable documents.",
    /* user_prompt     */ "Extract the invoice total and due date.",
    /* plan            */ NULL,
    /* previous_steps  */ NULL,
    /* process_context */ NULL,
    /* rag_context     */ NULL,        // NULL → use internal POROOL retrieval
    /* document_data   */ invoice_text,
    /* document_len    */ 0,           // 0 → strlen
    /* tools           */ tool_catalog_sexpr,  // NULL → concept-keyword tagging
    output, sizeof(output), &meta);
```

---

## Configuration Reference

`ari_config_defaults()` fills every field with calibrated defaults; override only what a deployment needs.

```c
typedef struct {
    /* Subsystem paths — NULL → built-in defaults / PATH search */
    const char *sorpayir_voc_path;    // .voc to load or compile into
    const char *sorpayir_csv_path;    // CSV for vocabulary ingestion
    const char *vocab_logical_name;   // e.g. "general.english", "general.tamil"
    const char *context_target;       // "ALL", "db", "db.table"; NULL → "ALL"
    const char *kanippu_path;         // KANNIPPU.dll, or NULL → runtime search
    const char *aarivaalan_voc_path;  // AARIVAALAN vocab file; NULL → none

    /* Retrieval tuning */
    int   ctx_top_k;          // chunks to retrieve            (default 5)
    float ctx_min_score;      // discard chunks below this     (default 0.10)
    int   ctx_max_chars;      // context char budget           (default 2000)
    int   max_output_chars;   // response size cap in bytes    (default 2048)

    /* Domain enrichment — "<db>.<logical>"; NULL → ARIVUPOROOL disabled */
    const char *avp_domain_graph;

    /* KANNIPPU transformer tuning — 0 → built-in defaults */
    int kn_heads, kn_head_dim, kn_max_seq_len;   // default 4 / 16 / 512

    /* Cognition policy — thresholds for intent, strategy, confidence.
     * Zero-filled fields fall back to calibrated defaults. */
    ari_cognition_policy_t policy;

    /* Logging */
    int   log_level;          // 0=ERROR 1=WARN 2=INFO 3=DEBUG 4=TRACE
    void  (*log_callback)(int level, const char *module, const char *msg, void *ud);
    void *log_userdata;

    /* SORPOROOL session management */
    char session_id[64];               // caller-supplied; "" → generated
    int  session_id_strategy;          // ARI_SESSION_UUID / _HASH / _CALLER
    char sorporool_state_root[256];    // default "./arivular_log/sorporool"
    char porool_phrasing_root[256];    // default "./arivular_log/porool"
} ari_config_t;
```

> Libraries read **values, not files**. The caller (CLI or host app) reads any `.ocfg`, calls the THARAVU setup functions (`tde_set_base_path` etc.), and populates this struct explicitly. The DLLs never read config files themselves.

The `ari_cognition_policy_t` sub-struct exposes intent-classification gates, strategy-routing thresholds, keyword-score → confidence tiers, and SORPOROOL contradiction/policy penalties — see [`src/include/arivular.h`](src/include/arivular.h) for the full annotated list.

---

## Response Metadata

`ari_response_meta_t` (optional out-param) reports what happened:

| Field | Meaning |
|---|---|
| `lang_code`, `script`, `lang_confidence` | Detected language / script |
| `intent`, `strategy` | Classified intent + selected response strategy |
| `context_score`, `context_chunks`, `used_retrieval` | Retrieval outcome |
| `response_confidence`, `response_chars` | Generation outcome (confidence from MADHIPOROOL) |
| `total_us`, `step_us[7]` | End-to-end and per-stage latency (µs) |
| `tool_invoked`, `via_tool_dispatch` | Tool-dispatch path, if taken |
| `ambiguity_class` | Populated when `strategy == CLARIFY` |
| `session_id`, `sorporool_active` | SORPOROOL session + whether full cognition ran |

---

## Error Codes

| Code | Value | Meaning |
|---|---|---|
| `ARI_OK` | 0 | Success |
| `ARI_ERR_INIT` | -1 | Engine / subsystem init failed |
| `ARI_ERR_INPUT` | -2 | NULL or empty input |
| `ARI_ERR_MEMORY` | -3 | Arena or heap allocation failed |
| `ARI_ERR_VOCAB` | -4 | SORKUVAI tokenisation failure |
| `ARI_ERR_CONTEXT` | -5 | POROOL retrieval failure |
| `ARI_ERR_REASON` | -6 | Reasoning step failed |
| `ARI_ERR_GENERATE` | -7 | Response generation failed |
| `ARI_ERR_CAPACITY` | -8 | Output buffer too small |
| `ARI_ERR_INPUT_TOO_LONG` | -9 | Input exceeds `ARI_MAX_INPUT_LEN` (64 KB) |
| `ARI_ERR_BUF_TOO_SMALL` | -10 | `output_cap` below minimum viable |
| `ARI_ERR_INVALID_TEMPLATE` | -11 | Template override failed policy |
| `ARI_ERR_DESCRIPTOR_CORRUPT` | -12 | CRC32 mismatch on a module descriptor |
| `ARI_ERR_DESCRIPTOR_UNSIGNED` | -13 | Descriptor checksum field is zero |
| `ARI_ERR_VOCAB_INTEGRITY_FAIL` | -14 | AARIVAALAN vocabulary integrity check failed |
| `ARI_ERR_AAV_NOT_READY` | -15 | AARIVAALAN not initialised / vocab not loaded |
| `ARI_ERR_NO_USER_PROMPT` | -16 | `user_prompt` was NULL in the structured call |

Call `arivular_last_error()` immediately after a negative return for a human-readable description.

---

## Diagnostics

```c
arivular_version();        // "1.0.0"
arivular_health_check(engine, report, sizeof(report));   // cross-module compatibility
arivular_get_stats(engine, &total_requests, &avg_latency_us);
```

`arivular_health_check()` validates that all loaded module descriptors are internally consistent and mutually compatible — matching vector dimensions, embedding models, and tokenizer profiles — and returns `ARI_ERR_INIT` on any mismatch.

---

## Tests

```sh
cmake --build build && ctest --test-dir build --output-on-failure
# or
make run-tests
```

Test sources are in [test/](test/); runnable samples (`demo.c`, `ari_cli.c`) are in [test/sample/](test/sample/).

---

## Version

**API 1.0.0** — see [`src/include/arivular.h`](src/include/arivular.h).
License: see [LICENSE](LICENSE).
