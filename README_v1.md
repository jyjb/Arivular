# Arivular (அறிவுலர்)

> Arivular is a lightweight cognitive engine designed to reason efficiently by
> coordinating transformation, vocabulary, and contextual retrieval layers
> rather than relying on monolithic embedded knowledge.

In practice that means the engine carries **no embedded model and no baked-in
knowledge**. Knowledge lives in swappable data files behind a data layer
(THARAVU); cognition is performed by deterministic C over those files. A single
call takes natural-language input through a fixed pipeline and returns a
structured response plus metadata — in microseconds, with no network call and
no probabilistic generation.

---

## Working Principles

Arivular sits within the NiraiNarai research program and is governed by two
principles. The first, **COTIE**, is fully embodied in this engine today. The
second, **SeBPIR**, is in development and realized by separate engines outside
this repository.

### COTIE — Cognitive Operational Task Intelligence

<!-- CONFIRM (Jeyaraj): verify this one-line assertion is the COTIE claim you want to publish. -->

**Operational tasks deserve deterministic intelligence, not a reasoning model.**
Classification, routing, retrieval, and structured response assembly are
*operational* work: high-volume, latency-sensitive, and accountable. COTIE holds
that this work should be handled by bounded, inspectable, deterministic cognition
— so every decision is reproducible and auditable — and that a heavyweight
language model is reserved only for the genuine reasoning frontier. Putting a
reasoning model in the operational path is the equivalent of assigning a rocket
scientist to manual data entry: expensive, slow, and impossible to audit.

Arivular embodies COTIE literally: there is no language model anywhere in its
core path (see *What Arivular is*).

### SeBPIR — Semantic Behavioral Pattern Identifier and Replicator

> **Status: in development — not yet in this repository.**

<!-- CONFIRM (Jeyaraj): verify the Identifier→Nadai / Replicator→Bhavanai split is correct. -->

Where COTIE governs how operational tasks are *executed*, SeBPIR governs how
behavioral competence is *acquired*: learn the recurring patterns of humans and
other agents through semantics, then replicate — and predict — them. SeBPIR is
being realized as two engines, which decompose the principle directly:

- **Nadai (நடை) — pattern engine** *(the "Semantic Pattern Identifier")*.
  Identifies recurring semantic patterns.
- **Bhavanai (பாவனை) — behaviour engine** *(the "Behavioral Replicator")*.
  Learns human and other behaviour through semantics, then replicates and/or
  predicts it.

Neither engine is published yet. They are described here to place Arivular within
the NiraiNarai research arc, not to imply present capability in this repository.

---

## What Arivular is — and what it isn't

| | |
|---|---|
| **Deterministic core, no LLM** | `reasoning_engine.c`: *"No external model is required — the engine is deterministic and zero-latency."* Reasoning is a decision table over (intent, context-quality). `response_generator.c`: *"Arivular does NOT generate text from a language model."* Output is composed from language-specific templates. |
| **"Lightweight" means runtime, not trivial** | Lightweight in cost — no model, microsecond latency, small per-request footprint. Architecturally it is substantial: it coordinates **nine** subsystems. |
| **Knowledge is externalized, not embedded** | No knowledge is baked into the binary. It lives in swappable THARAVU files (`.ovoc` / `.ovec` / `.odat` / `.ogph`) and a local `knowledge/` corpus, all replaceable without recompiling. |
| **Where a model *can* plug in** | Two seams, both optional: the `rag_context` parameter on the structured entry point (external chunks merged at retrieval), and the escalation → tool path. The model lives *outside* the engine and feeds it; it is never the engine's brain. |

This is the point worth stating plainly rather than hiding: **the absence of a
model in the core is the design, not a gap.** It is what makes every response
reproducible and auditable.

---

## Processing Pipeline

Every call to `arivular_process()` runs seven steps in order:

```
Input (UTF-8)
  │
  ▼ 1. Language Detection     — ISO-639-1 code + Unicode script
  ▼ 2. Text Normalization     — KANIPPU (if present) or built-in normalizer
  ▼ 3. Vocabulary Processing  — SORKUVAI: tokenize + build query embedding
  ▼ 4. Context Retrieval      — POROOL: vector search + rerank + assemble
  ▼ 5. Reasoning              — deterministic intent classify + strategy select
  ▼ 6. Planning               — response structure and length
  ▼ 7. Response Generation    — compose UTF-8 output from templates
  │
  ▼
Output (UTF-8) + ari_response_meta_t
```

Two control-flow branches sit inside this spine and are part of the real
behaviour:

- **Escalation → tool dispatch.** When Step 5 selects the `ESCALATE` strategy
  and a tool registry is wired, the engine attempts a registered tool before
  falling back. (See *Status* for the current governance boundary on this path.)
- **Structured entry (`_ex`).** A second entry point accepts a `system_prompt`
  for intent governance and a `rag_context` of externally supplied chunks, which
  are merged with the engine's own retrieval before reasoning.

---

## Subsystems

Arivular is a coordinator. The work of storage, tokenization, retrieval,
transformation, validation, and enrichment is delegated to subsystem libraries.
Each is optional at build time; the engine degrades when one is absent and always
returns a response.

### Data layer

#### THARAVU (தரவு) — data engine

The binary data foundation. SORKUVAI and POROOL both read their persistent data
through it, so storage logic lives in one place. THARAVU is initialised **first**
and shut down **last**; the vocabulary and context layers must not outlive it.

| Format | Contents |
|---|---|
| `.ovoc` | Vocabulary data |
| `.ovec` | Vector (embedding) data |
| `.odat` | Tabular data |
| `.ogph` | Graph data — semantic and knowledge graphs |

### RAG core

| Subsystem | Role | Loaded | Without it |
|---|---|---|---|
| **SORKUVAI** | Vocabulary engine — tokenization + per-token embeddings; mean-pools to one cosine-normalised query vector | link-time | No embeddings; retrieval falls back to text-only |
| **POROOL** | Retrieval engine — ANN search, query-aware rerank, context assembly | link-time | Response generated without injected context |
| **KANIPPU** | Advanced normalization — abbreviation expansion, segmentation, stemming | **runtime** (`dlopen` / `LoadLibraryA`) | Built-in ASCII normalizer; advanced transforms skipped |

### Cognition & governance layer

| Subsystem | Role |
|---|---|
| **SORPAYIR** | Vocabulary training / management — sits between THARAVU and SORKUVAI |
| **MADHIPOROOL** | Validation cortex — confidence scoring, bounds enforcement, plan validation |
| **AARIVAALAN** | Semantic enrichment / vocabulary evolution |
| **SORPOROOL** | Document cognition — parsing + S-expression representation |
| **ARIVUPOROOL** | Domain knowledge graph — concept + relation graph; injects a domain-knowledge S-expression into the retrieval query |

> **Maturity note.** The RAG core and cognition layer are wired and compiled, but
> several subsystems are exercised in degraded/stub form unless their external
> counterpart is present. ARIVUPOROOL currently has a build-portability issue in
> the minimal configuration (see *Build*).

---

## Determinism & Auditability

Because no step calls a model, the engine has properties a model-fronted pipeline
cannot guarantee:

- **Reproducible** — identical input + identical data files → identical output.
- **Inspectable** — intent, strategy, retrieval scores, and per-step timings are
  returned in `ari_response_meta_t` on every call.
- **Bounded** — output size, retrieval depth, and minimum relevance score are
  hard configuration limits, not model preferences.

---

## Build

> **Primary tested target: Windows / MinGW.** The minimal Linux/POSIX build
> currently needs the small fixes below; they are being folded into the build
> scripts.

### Linux / POSIX (minimal, degraded mode)

The core compiles cleanly on a stock Linux toolchain (gcc 13 / glibc) with one
feature-test macro:

```sh
make CFLAGS_EXTRA="-D_GNU_SOURCE"
```

Known fixes in progress for a clean `git clone && make` on Linux:

1. Define `_POSIX_C_SOURCE=199309L` (or `_GNU_SOURCE`) so `clock_gettime` /
   `CLOCK_MONOTONIC` are visible under `-std=c17` (`scheduler.c`).
2. Add the six sources the Makefile omits to `LIB_SRCS`: `tool_registry.c`,
   `tool_coordinator.c`, `madhiporool_coordinator.c`, `aarivaalan_coordinator.c`,
   `sorporool_coordinator.c`, `arivuporool_coordinator.c`.
3. Point the demo/CLI/test targets at `test/sample/` (currently `docs/sample/`
   and a `test/*.c` glob that matches nothing).
4. Move `#include "tharavu_dll.h"` inside the `ARIVULAR_WITH_ARIVUPOROOL` guard
   in `arivuporool_coordinator.c` so the minimal build can compile it.

### CMake (full build, with external subsystems)

```sh
cmake -B build \
  -DARIVULAR_WITH_THARAVU=ON  -DTHARAVU_DIR=../Tharavu  \
  -DARIVULAR_WITH_SORKUVAI=ON -DSORKUVAI_DIR=../Sorkuvai \
  -DARIVULAR_WITH_POROOL=ON   -DPOROOL_DIR=../Porool
cmake --build build
```

| Option | Default | Description |
|---|---|---|
| `ARIVULAR_WITH_THARAVU` | OFF | Link THARAVU data layer |
| `ARIVULAR_WITH_SORKUVAI` | OFF | Link SORKUVAI vocabulary engine |
| `ARIVULAR_WITH_POROOL` | OFF | Link POROOL retrieval engine |
| `ARIVULAR_WITH_KANIPPU` | OFF | Compile-time KANIPPU (normally runtime `dlopen`) |
| `ARIVULAR_BUILD_SHARED` | ON | Build as shared library |
| `ARIVULAR_BUILD_TESTS` | ON | Build test executables |

---

## Quick Start

```c
#include "arivular.h"

int main(void) {
    ari_config_t cfg;
    ari_config_defaults(&cfg);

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
    const char *vocab_logical_name;  // SORKUVAI vocabulary, e.g. "general.english"
    const char *vocab_ini_path;      // path to tharavu.ini  (NULL → PATH search)
    const char *context_ini_path;    // path to porool.ini   (NULL → defaults)
    const char *context_target;      // "ALL", "db", "db.table" (NULL → "ALL")
    const char *kanippu_path;        // path to KANIPPU lib  (NULL → runtime search)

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
| `ARI_ERR_VOCAB` | -4 | SORKUVAI tokenisation failure |
| `ARI_ERR_CONTEXT` | -5 | POROOL retrieval failure |
| `ARI_ERR_REASON` | -6 | Reasoning step failed |
| `ARI_ERR_GENERATE` | -7 | Response generation failed |
| `ARI_ERR_CAPACITY` | -8 | Output buffer too small |

Call `arivular_last_error()` immediately after a negative return.

---

## Status & Roadmap

**Version 0.1.0.** Early but real.

- **Core verified to compile** on Linux (gcc 13 / glibc, degraded mode) with
  `-D_GNU_SOURCE`; primary development target is Windows / MinGW.
- **Governance is delegated by design.** Arivular is governance-agnostic on
  purpose. Action governance belongs to the orchestration layer (VALAIORP); the
  primary contract is the `(ari:plan ...)` proposal Arivular emits for that layer
  to validate and execute — *propose, don't dispose*. The one exception is the
  optional inline tool-dispatch path: if a registry is wired into Arivular with an
  effectful tool, that action runs in-engine and bypasses the orchestration
  boundary. Roadmap: remove the inline path, or constrain it by construction to
  side-effect-free tools, so the boundary holds structurally rather than by
  convention.
- **Tests.** Test wiring is being added; the current `ctest` glob resolves to no
  sources.
- **Build portability.** The four Linux fixes above are being folded into the
  Makefile and CMake configuration.

---

## NiraiNarai Ecosystem

Arivular is one engine in the broader NiraiNarai program. The following are
**not part of this engine** and are listed for context:

- **Nadai (நடை)** — pattern engine; the *Identifier* half of SeBPIR.
  *In development.*
- **Bhavanai (பாவனை)** — behaviour engine; the *Replicator/predictor* half of
  SeBPIR. *In development.*
- **Nookku (நோக்கு)** — OSR (Optical Symbol Recogniser) & OOR (Optical Object
  Recogniser). *Concept stage.*

---

## License

See [LICENSE](LICENSE).
