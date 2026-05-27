# Arivular (அறிவுலர்) — Architecture

## Overview

Arivular is a **lightweight cognitive orchestration engine** written in C17.
It performs reasoning by **coordinating external knowledge layers** rather than
embedding knowledge internally.  The design philosophy is:

> Reason by consulting — not by remembering.

Arivular operates deterministically, requires no GPU, and targets
resource-constrained environments (Raspberry Pi, 4–8 GB RAM, CPU-only).

---

## Layered Architecture

```
┌─────────────────────────────────────────────────────────────┐
│                        CONSUMER                             │
│              (application, CLI, service)                    │
└───────────────────────────┬─────────────────────────────────┘
                            │  arivular.h  (public API)
┌───────────────────────────▼─────────────────────────────────┐
│                      ARIVULAR.DLL                           │
│                  (cognitive engine)                         │
│                                                             │
│  ┌──────────────┐  ┌──────────────┐  ┌──────────────────┐  │
│  │  Language    │  │  Reasoning   │  │    Planning      │  │
│  │  Detector    │  │  Engine      │  │    Engine        │  │
│  └──────────────┘  └──────────────┘  └──────────────────┘  │
│  ┌──────────────┐  ┌──────────────┐  ┌──────────────────┐  │
│  │  Vocabulary  │  │  Context     │  │  Transformation  │  │
│  │  Coordinator │  │  Coordinator │  │  Coordinator     │  │
│  └──────┬───────┘  └──────┬───────┘  └───────┬──────────┘  │
│         │                 │                  │             │
│  ┌──────────────┐  ┌──────────────┐  ┌──────────────────┐  │
│  │  Scheduler   │  │   Memory     │  │  Response        │  │
│  │  (timing)    │  │   Manager    │  │  Generator       │  │
│  └──────────────┘  └──────────────┘  └──────────────────┘  │
└──────┬──────────────────────┬──────────────────────────────┘
       │                      │
       ▼                      ▼
SORKUVAI.DLL           POROOL.DLL               KANIPPU.DLL
(vocabulary /          (context retrieval /      (text transform /
 tokenization /         re-ranking /              optional)
 embeddings)            context assembly)
       │                      │
       └──────────┬───────────┘
                  ▼
           THARAVU.DLL
           (binary data /
            mmap storage)
```

---

## Cognitive Pipeline

Each call to `arivular_process()` executes 7 deterministic steps:

```
User Input (UTF-8)
      │
      ▼  Step 1 — Language Detection
      │  ari_lang_detect() → {lang_code, script, confidence}
      │  Pure Unicode block analysis, zero external dependencies.
      │
      ▼  Step 2 — Text Normalization  [TRANSFORMATION COORDINATOR → KANIPPU]
      │  Lowercase, whitespace collapse, control char strip.
      │  Falls back to built-in normalizer if KANIPPU.dll unavailable.
      │
      ▼  Step 3 — Vocabulary Processing  [VOCABULARY COORDINATOR → SORKUVAI]
      │  ve_process_text() → token_ids[]
      │  Mean-pool embeddings → query_vector[dim]
      │  Degraded mode: skip if Sorkuvai unavailable.
      │
      ▼  Step 4 — Context Retrieval  [CONTEXT COORDINATOR → POROOL]
      │  porool_embed_query() → query_vector
      │  porool_retrieve_target() → SearchResult[]
      │  porool_rerank_query() → sorted by composite score
      │  porool_build_context() → assembled context string
      │  Degraded mode: empty context if Porool unavailable.
      │
      ▼  Step 5 — Reasoning
      │  Intent classification (keyword + question-mark heuristic):
      │    QUESTION / COMMAND / STATEMENT / GREETING / CLARIFY / CONFIRM
      │  Strategy selection (decision table on intent × context quality):
      │    RETRIEVAL / DIRECT / HYBRID / ESCALATE
      │
      ▼  Step 6 — Planning
      │  Maps (strategy, intent, context) → ari_plan_t:
      │    Response mode: PARAGRAPH / QA / GREETING / ESCALATE
      │    Output budget (max_output_chars)
      │    Source citation flag
      │    Confidence note flag
      │
      ▼  Step 7 — Response Generation
         Deterministic assembly from plan + context + templates.
         Does NOT hallucinate — only returns what was retrieved.
```

---

## Module Descriptions

### Language Detector (`language_detector.c`)
- Walks UTF-8 codepoints using a minimal decoder (no libc wchar).
- Maps each codepoint to a Unicode block (script bucket).
- Identifies dominant script by frequency.
- For Latin-script text, applies diacritic scoring to distinguish
  English / French / German / Spanish / Portuguese / Italian.
- Returns ISO 639-1 language code, script name, confidence, mixed flag.
- **No external dependencies.**

### Memory Manager (`memory_manager.c`)
- **Arena allocator**: linear bump allocation from a pre-allocated buffer.
  - `ari_arena_reset()` resets the write pointer without freeing — O(1)
    per-request cleanup with zero heap fragmentation.
  - Session arena is 256 KB; persistent arena is 64 KB.
  - 8-byte aligned allocations.
- **Pool allocator**: fixed-size free-list for uniform objects.
- Global allocation stats for diagnostics.

### Vocabulary Coordinator (`vocabulary_coordinator.c`)
- Wraps the Sorkuvai global singleton (`ve_init` / `ve_cleanup`).
- `ari_vocab_process()`: tokenizes via `ve_process_text()`, then
  mean-pools per-token embeddings into a query vector.
- DLL-allocated token arrays freed inside the function;
  result arrays go on the session arena.
- Degraded mode when Sorkuvai unavailable: returns `valid=0`,
  pipeline continues without vocabulary features.

### Context Coordinator (`context_coordinator.c`)
- Wraps the Porool global singleton (`porool_init` / `porool_shutdown`).
- Lower-level pipeline: embed → retrieve → rerank → build_context,
  giving access to per-chunk scores for quality assessment.
- All Porool heap memory freed before returning; strings copied to arena.
- Quality score: `top_score × 0.7 + chunk_density × 0.3`.
- Degraded mode when Porool unavailable: returns `valid=0`.

### Transformation Coordinator (`transformation_coordinator.c`)
- Tries to load `KANIPPU.dll` / `libkanippu.so` at runtime via
  `LoadLibrary` (Windows) or `dlopen` (POSIX).
- If found, delegates to `kanippu_normalize()`.
- Built-in fallback: lowercase ASCII, whitespace collapse, trim.
- Always succeeds; `used_kanippu` flag tells callers which path ran.

### Reasoning Engine (`reasoning_engine.c`)
- Intent classification: whole-word keyword scan with per-keyword weights.
  Trailing `?` adds 6 points to QUESTION.  Multilingual greeting keywords
  include English, Tamil, Hindi, French, Spanish, Italian.
- Strategy decision table:
  ```
  GREETING / CONFIRM          → DIRECT
  ctx_top ≥ 0.45 && q ≥ 0.55 → RETRIEVAL
  ctx_top ≥ 0.20 && q ≥ 0.25 → HYBRID
  QUESTION with no context    → ESCALATE
  otherwise                   → HYBRID or ESCALATE
  ```

### Planning Engine (`planning_engine.c`)
- Maps strategy to response mode and step list.
- Controls source citation (only for RETRIEVAL with chunks).
- Controls confidence note (for HYBRID and low-confidence plans).
- Output budget defaults to `max_output_chars` from config.

### Response Generator (`response_generator.c`)
- Language-aware template table for 7 languages:
  English, Tamil, French, German, Spanish, Hindi, Arabic.
- GREETING → language-appropriate greeting template.
- ESCALATE → honest "insufficient information" template.
- RETRIEVAL/HYBRID → inject assembled context string, optionally with
  source citations and confidence note.
- QA → echo question, then inject context as answer.
- All output is bounded by `plan->max_output_chars`.
- **Never generates text not grounded in retrieved context or templates.**

### Scheduler (`scheduler.c`)
- Platform-abstracted monotonic clock:
  `QueryPerformanceCounter` (Windows), `CLOCK_MONOTONIC` (POSIX).
- Per-step `start_us` / `end_us` / `duration_us` in microseconds.
- `ari_pipeline_trace_t` captures the full execution timeline per request.
- Lightweight — no threads, no locks, no heap allocation.

### Logger (`logger.c`)
- Global log level filter and optional callback.
- Default output to `stdout` (INFO/DEBUG/TRACE) or `stderr` (ERROR).
- 64-entry ring buffer for last-N-entries diagnostic dump.
- Log callback mirrors Sorkuvai's `sk_log_fn` pattern.

---

## Memory Strategy

```
Engine lifetime (persistent arena, 64 KB)
  └── arivular_engine_t struct
  └── config strings (if arena-duplicated)

Per-request (session arena, 256 KB) — reset each call
  └── ari_lang_detection_t
  └── ari_transform_result_t.text   (normalized input)
  └── ari_vocab_result_t.token_ids  (uint32_t array)
  └── ari_vocab_result_t.query_vector (float array)
  └── ari_ctx_result_t.chunks[].text / source / concept / section
  └── ari_ctx_result_t.assembled    (assembled context string)
  └── all intermediate strings

Subsystem objects (heap, engine lifetime)
  └── ari_vocab_coord_t, ari_ctx_coord_t, ari_transform_coord_t
  └── ari_reasoning_t, ari_planner_t, ari_generator_t, ari_scheduler_t

External DLL memory (Sorkuvai / Porool heap)
  └── Freed within coordinator functions before returning to caller
  └── ve_free_ids() for token arrays
  └── porool_free_results() for SearchResult arrays
  └── porool_free() for context strings
```

**Key property**: no per-request heap allocation from the OS after engine
creation.  All request state lives on the session arena, which is reset
(`used = 0`) between requests in O(1) time.

---

## Dependency Graph

```
ARIVULAR
  ├── SORKUVAI (optional, compile-time flag ARIVULAR_WITH_SORKUVAI)
  │     └── THARAVU (transitive)
  ├── POROOL (optional, compile-time flag ARIVULAR_WITH_POROOL)
  │     ├── SORKUVAI (transitive)
  │     └── THARAVU (transitive)
  └── KANIPPU (optional, runtime dynamic load — no compile-time dep)
```

Arivular builds and runs without any of these DLLs (degraded mode).

---

## Build Modes

| Mode | SORKUVAI | POROOL | Capability |
|------|----------|--------|------------|
| Standalone | OFF | OFF | Language detection, intent, greetings, escalation |
| +Vocab | ON  | OFF | + Tokenization, embeddings |
| +Context | OFF | ON  | + Context retrieval, ranking |
| Full | ON  | ON  | + Retrieval-augmented responses |
| Full+KANIPPU | ON  | ON  | + Advanced text normalization |

```bash
# Standalone (no external DLLs)
cmake -B build

# Full mode
cmake -B build \
  -DARIVULAR_WITH_SORKUVAI=ON \
  -DARIVULAR_WITH_POROOL=ON \
  -DSORKUVAI_DIR=../Sorkuvai \
  -DPOROOL_DIR=../Porool

cmake --build build
ctest --test-dir build
```

---

## Threading Model

- **Lifecycle calls** (`arivular_create`, `arivular_destroy`) — single thread.
- **Process calls** (`arivular_process`) — **not thread-safe on the same engine**
  due to shared session arena.  Use one engine per thread, or serialize calls
  with an external mutex.
- Sorkuvai's `ve_process_text` and `ve_get_vector` are internally thread-safe,
  so multiple engines sharing the same Sorkuvai global state is supported.

---

## Extension Points

| Feature | How to extend |
|---------|---------------|
| New language detection | Add codepoint ranges to `cp_to_script()` |
| New language templates | Add to `s_templates[]` in `response_generator.c` |
| New intent keywords | Add to `s_kw[]` in `reasoning_engine.c` |
| Custom tokenizer | Register via `ve_set_tokenizer()` |
| KANIPPU integration | Implement `kanippu_normalize(in, in_len, out, cap, lang)` |
| Custom log output | Set `ari_log_set_callback()` before engine creation |
| Additional languages | Register vocabulary DBs via `ve_init()` per language |

---

## Performance Guidance

- **Session arena size** (256 KB default) controls maximum context size per
  request.  Increase for large retrieved contexts; decrease for
  memory-constrained targets.
- **`ctx_top_k`** (default 5) controls retrieval depth.  Lower = faster.
- **`ctx_min_score`** (default 0.10) filters low-relevance chunks before
  assembly, reducing noise and improving response quality.
- **KANIPPU** normalization adds latency only if the DLL is present.
- On Raspberry Pi, disable Sorkuvai embedding mean-pooling for queries
  with >100 tokens by reducing `ARI_VOCAB_MAX_TOKENS` at compile time.
- Pipeline latency is dominated by Porool retrieval (I/O bound).
  All other steps are microsecond-range CPU work.
