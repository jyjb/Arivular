# Arivular

**அறிவுலர் (Arivular)** is a lightweight cognitive orchestration engine written in C17. It does not store knowledge internally. Instead it coordinates a set of external subsystem libraries — **THARAVU**, **Sorkuvai**, **Porool**, and **KANIPPU** — to process natural-language input through a seven-step pipeline and produce a structured response.

---

## Processing Pipeline

Every call to `arivular_process()` runs these steps in order:

```
Input UTF-8
  │
  ▼  1. Language Detection     — detect ISO-639-1 lang code + Unicode script
  │
  ▼  2. Text Normalization     — KANIPPU (if present) or built-in normalizer
  │
  ▼  3. Vocabulary Processing  → Sorkuvai: tokenize + build query embedding
  │
  ▼  4. Context Retrieval      → Porool: vector search + rerank + assemble
  │
  ▼  5. Reasoning              — classify intent and select response strategy
  │
  ▼  6. Planning               — decide response structure and length
  │
  ▼  7. Response Generation    — compose UTF-8 output
  │
  ▼
Output UTF-8  +  ari_response_meta_t
```

---

## Supporting DLLs — Why and How

Arivular is a thin orchestrator. The heavy lifting for data storage, tokenization, retrieval, and transformation is delegated to four external libraries. Each one is optional at compile time; the engine degrades gracefully when a library is absent.

### THARAVU (`tharavu.dll` / `libtharavu.so`)

**Why:** THARAVU is the binary data layer. Sorkuvai and Porool both require access to persistent embedding databases and vocabulary files. Rather than each managing its own I/O, they share THARAVU as a common foundation — keeping data storage logic in one place.

**How:** THARAVU is initialised first (`ari_tharavu_init`) and shut down last (`ari_tharavu_cleanup`). This ordering is mandatory; Sorkuvai and Porool must not outlive it. In `cognitive_core.c`:

```c
// Init: THARAVU first, then Sorkuvai / Porool
ari_tharavu_init(e->tharavu, NULL, cfg.vocab_ini_path);
ari_vocab_init(e->vocab, vocab_name, cfg.vocab_ini_path);   // Sorkuvai
ari_ctx_init(e->context, cfg.context_ini_path);             // Porool

// Destroy: Sorkuvai + Porool first, THARAVU last
ari_vocab_cleanup(e->vocab);
ari_ctx_cleanup(e->context);
ari_tharavu_cleanup(e->tharavu);   // last
```

Configured via `vocab_ini_path` in `ari_config_t`, which points to `tharavu.ini`.

Enable at build time with `-DARIVULAR_WITH_THARAVU=ON`.

---

### Sorkuvai (`sorkuvai.dll` / `libsorkuvai.so`)

**Why:** Arivular needs to turn raw text into a numerical query vector for similarity search. Sorkuvai provides the vocabulary engine — tokenisation and per-token embeddings — so that natural-language queries can be compared against stored knowledge by vector distance rather than keyword matching.

**How:** `vocabulary_coordinator.c` wraps the Sorkuvai C API:

| Sorkuvai call | Purpose |
|---|---|
| `ve_init(vocab_name, ini_path)` | Load the named vocabulary database |
| `sk_get_dim()` | Retrieve embedding dimensionality |
| `sk_vocab_size()` | Number of tokens in the vocabulary |
| `ve_process_text(text, &ids, &count)` | Tokenise a UTF-8 string → token ID array |
| `ve_get_vector(id, buf, dim)` | Look up the embedding for one token |
| `ve_free_ids(ids)` | Release the token ID array |
| `ve_cleanup()` | Shut down the vocabulary engine |

After tokenisation, `ari_vocab_process` mean-pools all per-token embeddings into a single query vector (cosine-normalised). This vector is handed directly to Porool at Step 4, saving Porool from re-embedding the same text.

Configure with `vocab_logical_name` (e.g. `"general.english"`) and `vocab_ini_path` in `ari_config_t`.

Enable with `-DARIVULAR_WITH_SORKUVAI=ON`.

---

### Porool (`porool.dll` / `libporool.so`)

**Why:** Arivular implements Retrieval-Augmented Generation. Before the reasoning step it needs to find the most relevant stored knowledge chunks for the current query. Porool is the retrieval engine — it holds the vector index, performs approximate nearest-neighbour search, applies query-aware re-ranking, and assembles a context string.

**How:** `context_coordinator.c` drives Porool through a four-stage flow per request:

```
1. porool_embed_query()         — embed query text (skipped if Sorkuvai already
                                   produced a vector; the pre-computed embedding
                                   is passed directly to avoid duplicate work)
2. porool_retrieve_target()     — ANN search over the named target ("ALL", "db",
                                   "db.table"), returns up to ctx_top_k chunks
3. porool_rerank_query()        — re-score and re-order results using the full
                                   query text for better precision
4. porool_build_context()       — assemble the top chunks into a single context
                                   string with configurable length cap
```

Retrieved chunks with `score < ctx_min_score` are discarded before the context string is assembled. All Porool-allocated memory is freed before the function returns; results are copied into Arivular's per-request session arena.

Configure with `context_ini_path` (path to `porool.ini`), `context_target`, `ctx_top_k`, and `ctx_min_score` in `ari_config_t`.

Enable with `-DARIVULAR_WITH_POROOL=ON`.

---

### KANIPPU (`kanippu.dll` / `libkanippu.so`)

**Why:** Text normalisation requirements differ across languages and scripts. KANIPPU provides advanced transforms — abbreviation expansion, word segmentation for agglutinative languages, stemming — that the built-in normaliser cannot perform. It is optional; when absent the engine continues with a basic ASCII normaliser (lowercase, whitespace collapse, control-character strip).

**How:** Unlike the other three libraries, KANIPPU is loaded at **runtime** using `LoadLibraryA` (Windows) or `dlopen` (POSIX). This means KANIPPU does not need to be present at compile or link time. The lookup order is:

1. The explicit path from `cfg.kanippu_path`
2. `kanippu.dll` / `libkanippu.so` on the system library search path

```c
// transformation_coordinator.c
dl_handle_t h = DL_OPEN(path);
kanippu_normalize_fn fn = DL_SYM(h, "kanippu_normalize");
```

KANIPPU is called for transforms beyond plain normalisation (expand, segment, stem). For plain `ARI_TRANSFORM_NORMALIZE`, the built-in fallback is used regardless of whether KANIPPU is loaded. If KANIPPU fails, the built-in normaliser silently takes over — the pipeline never stalls.

Configure with `kanippu_path` in `ari_config_t`, or ensure `kanippu.dll` is on `PATH` / `LD_LIBRARY_PATH`.

---

## Degraded Mode

All four external libraries are optional. When any one is absent:

| Missing library | Effect |
|---|---|
| THARAVU | Data layer unavailable; Sorkuvai and Porool will also be non-functional |
| Sorkuvai | No tokenisation or embeddings; context retrieval falls back to text-only embedding via Porool |
| Porool | No retrieval; response generated without injected context |
| KANIPPU | Built-in normaliser used; advanced transforms skipped |

The engine always returns a response. Missing subsystems are logged at `WARN` level.

---

## Build

### CMake (recommended)

```sh
# Minimal build (no external DLLs — degraded mode)
cmake -B build
cmake --build build

# Full build
cmake -B build \
  -DARIVULAR_WITH_THARAVU=ON  -DTHARAVU_DIR=../Tharavu  \
  -DARIVULAR_WITH_SORKUVAI=ON -DSORKUVAI_DIR=../Sorkuvai \
  -DARIVULAR_WITH_POROOL=ON   -DPOROOL_DIR=../Porool
cmake --build build
```

**CMake options:**

| Option | Default | Description |
|---|---|---|
| `ARIVULAR_WITH_THARAVU` | OFF | Link THARAVU data layer |
| `ARIVULAR_WITH_SORKUVAI` | OFF | Link Sorkuvai vocabulary engine |
| `ARIVULAR_WITH_POROOL` | OFF | Link Porool retrieval engine |
| `ARIVULAR_WITH_KANIPPU` | OFF | Compile-time KANIPPU (normally runtime `dlopen`) |
| `ARIVULAR_BUILD_SHARED` | ON | Build as shared library |
| `ARIVULAR_BUILD_TESTS` | ON | Build test executables |
| `ARIVULAR_BUILD_DEMO` | ON | Build demo and CLI executables |

### Make (fallback — Raspberry Pi / Alpine / minimal systems)

```sh
# Minimal
make

# With all subsystems
make WITH_THARAVU=1 WITH_SORKUVAI=1 WITH_POROOL=1 \
     THARAVU_DIR=../Tharavu SORKUVAI_DIR=../Sorkuvai POROOL_DIR=../Porool

make run-tests
```

---

## Quick Start

```c
#include "arivular.h"

int main(void) {
    ari_config_t cfg;
    ari_config_defaults(&cfg);

    // Optional: point to external subsystems
    // cfg.vocab_logical_name = "general.english";
    // cfg.vocab_ini_path     = "tharavu.ini";
    // cfg.context_ini_path   = "porool.ini";
    // cfg.kanippu_path       = "kanippu.dll";

    arivular_engine_t *engine = arivular_create(&cfg);
    if (!engine) { /* check arivular_last_error() */ return 1; }

    char output[2048];
    ari_response_meta_t meta;

    int n = arivular_process(engine,
                             "What is machine learning?",
                             output, sizeof(output), &meta);
    if (n > 0)
        printf("%s\n", output);

    arivular_destroy(engine);
    return 0;
}
```

Compile against `arivular.dll` / `libarivular.so` with `-I include`.

---

## Configuration Reference

```c
typedef struct {
    const char *vocab_logical_name;  // Sorkuvai: vocabulary name, e.g. "general.english"
    const char *vocab_ini_path;      // path to tharavu.ini (NULL → PATH search)
    const char *context_ini_path;    // path to porool.ini  (NULL → defaults)
    const char *context_target;      // "ALL", "db", "db.table" (NULL → "ALL")
    const char *kanippu_path;        // path to KANIPPU.dll (NULL → runtime search)

    int   ctx_top_k;         // max retrieval chunks per request (default 5)
    float ctx_min_score;     // discard chunks below this score  (default 0.10)
    int   max_output_chars;  // response size cap in bytes        (default 2048)

    int   log_level;         // 0=ERROR 1=WARN 2=INFO 3=DEBUG 4=TRACE
    void  (*log_callback)(int level, const char *module, const char *msg, void *ud);
    void *log_userdata;
} ari_config_t;
```

---

## Error Codes

| Code | Value | Meaning |
|---|---|---|
| `ARI_OK` | 0 | Success |
| `ARI_ERR_INIT` | -1 | Engine or subsystem initialisation failed |
| `ARI_ERR_INPUT` | -2 | NULL or empty input |
| `ARI_ERR_MEMORY` | -3 | Arena or heap allocation failed |
| `ARI_ERR_VOCAB` | -4 | Sorkuvai tokenisation failure |
| `ARI_ERR_CONTEXT` | -5 | Porool retrieval failure |
| `ARI_ERR_REASON` | -6 | Reasoning step failed |
| `ARI_ERR_GENERATE` | -7 | Response generation failed |
| `ARI_ERR_CAPACITY` | -8 | Output buffer too small |

Call `arivular_last_error()` immediately after a negative return to get a human-readable description.

---

## Tests

```sh
cmake --build build && ctest --test-dir build --output-on-failure
# or
make run-tests
```

Test sources are in [tests/](tests/).

---

## Version

**0.1.0**  
License: see [LICENSE](LICENSE)
