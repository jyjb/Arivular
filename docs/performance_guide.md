# Arivular Performance Guide

Target platforms: Raspberry Pi 4/5, x86-64 Linux/Windows, CPU-only environments with 4-8 GB RAM.

---

## Latency Budget

Typical end-to-end latency per request in degraded mode (no external DLLs):

| Step | Typical (RPi 4) | Typical (x86-64) |
|---|---|---|
| Language Detection | < 50 µs | < 10 µs |
| Text Normalization | < 20 µs | < 5 µs |
| Vocab Processing | < 10 µs (degraded) | < 5 µs |
| Context Retrieval | < 10 µs (degraded) | < 5 µs |
| Reasoning | < 100 µs | < 20 µs |
| Planning | < 20 µs | < 5 µs |
| Response Generation | < 100 µs | < 20 µs |
| **Total (degraded)** | **< 400 µs** | **< 80 µs** |

With Sorkuvai + Porool active, the dominant cost is Porool's vector search, which scales with corpus size. Expect 1-20 ms for a 1 M-chunk corpus on Raspberry Pi 4.

---

## Memory Strategy

Arivular uses two arenas to eliminate per-request heap fragmentation:

| Arena | Size | Lifetime |
|---|---|---|
| Persistent (`persist_arena`) | 64 KB | Engine lifetime |
| Session (`session_arena`) | 256 KB | Reset O(1) each request |

**All request-scoped allocations** (normalized text, vocab results, context chunks, assembled strings, plan, gen buffer) go on the session arena. No `malloc`/`free` occurs during `arivular_process` unless Sorkuvai or Porool allocate internally (their memory is freed before returning).

**Tuning arena sizes**: If your queries are very long or you request many context chunks, increase `ARI_SESSION_ARENA_SIZE` in [src/arivular_internal.h](../src/arivular_internal.h). The 256 KB default supports 5 chunks of up to 3072 chars assembled context with headroom.

---

## Context Retrieval Tuning

`ari_config_t` fields that directly affect retrieval cost:

| Field | Effect |
|---|---|
| `ctx_top_k` | Fewer chunks = faster Porool search + smaller arena use. Default 5. |
| `ctx_min_score` | Higher threshold discards low-quality chunks early. Default 0.10. |
| `max_output_chars` | Caps assembled context string size — controls both arena use and final response byte count. |
| `context_target` | Scope retrieval to a specific table (`"db.table"`) instead of `"ALL"` to reduce search space. |

For Raspberry Pi: start with `ctx_top_k=3` and `ctx_min_score=0.20` to cut retrieval time roughly in half compared to defaults.

---

## Vocab Embedding Reuse

When Sorkuvai is enabled, the pre-computed mean-pooled query embedding from step 3 is passed directly to Porool in step 4, skipping a redundant embed call. This is automatic — no configuration required. The saving is proportional to your embedding dimension (typically 64-512 float multiplications per token).

---

## KANIPPU Overhead

KANIPPU is loaded at runtime on first `arivular_create`. Dynamic loading (`dlopen`/`LoadLibraryA`) adds ~1 ms on first engine creation only. After that, the function pointer is cached in the `ari_transform_coord_t` struct — subsequent calls have zero dynamic linking overhead.

The built-in normalizer (ASCII lowercase + whitespace collapse) runs in < 5 µs for typical inputs and is preferred on constrained targets where KANIPPU adds binary size.

---

## Raspberry Pi Tuning

Recommended build flags for Raspberry Pi 4 (ARMv8-A Cortex-A72):

```bash
# CMake
cmake -B build \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_FLAGS="-O2 -march=armv8-a -mtune=cortex-a72 -ffast-math"

# Makefile fallback
make CFLAGS_EXTRA="-O2 -march=armv8-a -mtune=cortex-a72 -ffast-math"
```

For Raspberry Pi 5 (Cortex-A76):
```bash
make CFLAGS_EXTRA="-O2 -march=armv8.2-a -mtune=cortex-a76 -ffast-math"
```

**Disable unused features** to reduce code size and link time:
```bash
cmake -B build \
    -DARIVULAR_BUILD_DEMO=OFF \
    -DARIVULAR_BUILD_TESTS=OFF \
    -DARIVULAR_BUILD_SHARED=OFF   # static archive for single-binary embed
```

---

## Profiling

Use `ari_response_meta_t.step_us[]` to identify the slowest pipeline step at runtime:

```c
ari_response_meta_t meta;
arivular_process(e, input, out, sizeof(out), &meta);

static const char *names[] = {
    "LangDetect","Transform","Vocab","Context","Reason","Plan","Generate"
};
for (int i = 0; i < 7; i++)
    printf("  %-12s %4ld µs\n", names[i], meta.step_us[i]);
printf("  Total        %4ld µs\n", meta.total_us);
```

The log ring buffer (64 entries, `ARI_LOG_RING_SIZE`) can be read with `ari_log_ring_read()` from [include/logger.h](../include/logger.h) for post-mortem diagnostics without requiring a live callback.

---

## Memory Footprint

| Component | Approx. binary size |
|---|---|
| Core engine (no external DLLs) | ~180 KB (shared) / ~220 KB (static) |
| Language detector | ~15 KB (Unicode table inline) |
| Reasoning engine | ~8 KB (keyword table) |
| Response generator (8 templates) | ~20 KB (UTF-8 template strings) |

The persistent arena (64 KB) and session arena (256 KB) are the largest runtime allocations. Total RSS in degraded mode: ~600 KB on a Raspberry Pi with default settings.
