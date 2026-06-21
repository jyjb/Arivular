# Arivular — Engineering Audit & Claude Code Work Order

This document has two parts:

- **Part 1 — Audit.** What is sound, what is broken, and why. Reference material.
- **Part 2 — Claude Code Work Order.** Precise, scoped change instructions. Hand
  the whole file to Claude Code, or paste only Part 2.

All findings come from a static review plus a degraded-mode build on Linux
(gcc 13 / glibc). The reviewer compiled **20 of 21 core sources clean**; the
findings below are the gaps between that and a clean `git clone && build` for a
third party.

---

# PART 1 — AUDIT

## What is sound (do not "fix" these)

- **C17, as claimed.** Both `CMAKE_C_STANDARD 17` and the Makefile `-std=c17`.
- **Seven-step pipeline is real and correctly ordered.** `cognitive_core.c`
  enumerates `ARI_STEP_*` and runs language-detect → normalize → vocabulary →
  context-retrieval → reasoning → planning → generation, each timed.
- **Deterministic, model-free core.** `reasoning_engine.c` selects strategy from
  a decision table over (intent, context-quality); `response_generator.c` composes
  output from language templates. No language model in the core path. This is the
  design, not a gap — preserve it.
- **The output contract is a plan, not prose.** `arivular_process` and
  `arivular_process_structured` emit an `(ari:plan ...)` S-expression; with an
  optional `tools` catalog (the header calls it *analogous to the tools array an
  LLM receives for function-calling*), plan steps carry tool names + params. This
  is the "propose, don't dispose" channel — Arivular plans, an external layer
  governs and executes.
- **MADHIPOROOL is a cognitive QA cortex, not action governance.** Its call sites
  do semantic-consistency validation, context-quality validation, retry-budget
  bounds, recovery validation, and confidence scoring. Epistemic gating, not
  policy gating. Leave it in the engine.

## What is broken (build & packaging — third party cannot clone-build)

1. **POSIX clock not visible under strict C17** (`scheduler.c`). The non-Windows
   branch uses `clock_gettime` / `CLOCK_MONOTONIC`, which `-std=c17` hides unless
   a POSIX feature-test macro is defined. Symptom: `make` dies with
   `CLOCK_MONOTONIC undeclared`. Only bites off-Windows — the `_WIN32` branch
   masks it on the primary dev machine.

2. **Makefile library source list is incomplete.** It omits six sources that
   `cognitive_core.c` depends on: `tool_registry.c`, `tool_coordinator.c`,
   `madhiporool_coordinator.c`, `aarivaalan_coordinator.c`,
   `sorporool_coordinator.c`, `arivuporool_coordinator.c`. The shared library
   links anyway (shared objects tolerate undefined symbols) but **no executable
   can link against it** — `ari_mp_*`, `ari_avp_*`, `ari_aav_*`, `ari_sp_*`,
   `ari_toolcat_*` come up undefined. `CMakeLists.txt` lists them correctly, so
   this is Makefile/CMake drift.

3. **Makefile demo/CLI/test targets point at the wrong directory.** They
   reference `docs/sample/` and glob `test/*.c`, but the sample sources live in
   `test/sample/`. Result: demo, CLI, and tests do not build via `make`, and the
   `ctest` glob matches nothing.

4. **Unguarded external include breaks the minimal build**
   (`arivuporool_coordinator.c`). `#include "tharavu_dll.h"` sits *above* the
   file's own `#ifdef ARIVULAR_WITH_ARIVUPOROOL` guard, so the degraded build
   cannot compile it even though the function bodies are guarded. **This is the
   only coordinator with the problem** — the other 20 sources compiled clean in
   degraded mode, so their external includes are correctly guarded.

## What is missing (tests)

- **No runnable tests.** Determinism is the engine's headline property and it is
  currently unproven by any test. This is the highest-value gap after the build.

## Architectural decision (NOT a defect — a choice to make)

- **Inline tool-dispatch is a governance side door.** Separate from the plan
  contract, Arivular has an optional inline path (ESCALATE → `ari_tool_dispatch`
  → `t->fn()`). If a registry is wired into Arivular with an *effectful* tool,
  the action runs in-engine and never reaches the orchestration/governance layer
  (VALAIORP). Nothing enforces tool purity. The boundary "all effectful actions
  clear VALAIORP" therefore holds by discipline, not by construction. See Part 2,
  Tier 3 — **requires your decision before any change.**

---

# PART 2 — CLAUDE CODE WORK ORDER

## Global rules (read first)

- Work on a new branch: `fix/build-portability`.
- Make **surgical** diffs. Do not refactor, reformat, or rename anything outside
  the changes below.
- **Do not break the CMake / Windows build.** Code-level fixes must be guarded so
  they have zero effect on `_WIN32`.
- After changes, **build to verify** (see Validation). Degraded mode is fine if
  the sibling subsystem repos (`../Tharavu`, `../Sorkuvai`, `../Porool`, etc.) are
  absent — the goal is that the build *succeeds*, not that every subsystem links.
- **Do not touch Tier 3** unless explicitly told which option to implement.
- When done, report: a summary of each change, the full diff, the build/test
  output, and anything you could not complete.

---

## TIER 1 — Mechanical build fixes (safe; execute now)

### 1.1 Make `scheduler.c` POSIX-clean
Add a POSIX feature-test macro as the **first lines** of `scheduler.c`, before any
`#include`, guarded so it never affects Windows:

```c
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 199309L   /* clock_gettime / CLOCK_MONOTONIC */
#endif
```

Use `199309L` (POSIX.1b realtime), not `_GNU_SOURCE`, so it also works on
musl/Alpine.
**Acceptance:** `scheduler.c` compiles under `-std=c17` on Linux with no extra
flags.

### 1.2 Complete the Makefile library source list
Add the six omitted sources to the variable that lists the library's `.c` files
(the same set `CMakeLists.txt` compiles): `tool_registry.c`, `tool_coordinator.c`,
`madhiporool_coordinator.c`, `aarivaalan_coordinator.c`, `sorporool_coordinator.c`,
`arivuporool_coordinator.c`. Cross-check against the CMake source list so the two
build systems compile the same set.
**Acceptance:** a program can link against the Makefile-built library with no
undefined `ari_mp_*` / `ari_avp_*` / `ari_aav_*` / `ari_sp_*` / `ari_toolcat_*`.

### 1.3 Fix the demo/CLI/test paths in the Makefile
Repoint the demo, CLI, and test targets from `docs/sample/` to the real location
`test/sample/`, and fix the test glob so it discovers the sources actually present
(currently it globs `test/*.c` but files live in `test/sample/`).
**Acceptance:** `make` builds the demo and CLI executables; the test target finds
real sources.

### 1.4 Guard the external include in `arivuporool_coordinator.c`
Move `#include "tharavu_dll.h"` (and any other external-subsystem header included
unconditionally) inside the file's `#ifdef ARIVULAR_WITH_ARIVUPOROOL` block. While
here, sanity-check the other `*_coordinator.c` files for the same pattern (the
other 20 sources are believed clean, but confirm).
**Acceptance:** the degraded build (no `ARIVULAR_WITH_*` flags) compiles
`arivuporool_coordinator.c`.

---

## TIER 2 — Test scaffolding (additive; execute now)

### 2.1 Make the test target actually run
Wire a working test target/`ctest` registration that discovers and builds the
tests in `test/` (or `test/sample/`), runnable in degraded mode.

### 2.2 Determinism test (the headline property)
Add a test that proves the core is deterministic: with a fixed tiny vocabulary +
knowledge fixture committed under the test tree, run the same input through
`arivular_process` **twice** and assert the output bytes **and** the key
`ari_response_meta_t` fields (`intent`, `strategy`, `context_score`,
`response_confidence`) are identical across runs.

### 2.3 Smoke test
Add a minimal lifecycle test: `arivular_create` (defaults) → `arivular_process`
on one query → assert non-negative return and a populated `ari_response_meta_t`
→ `arivular_destroy`. Must pass in degraded mode.

> The full **golden-set** test (curated domain data with known-correct answers)
> depends on data only the maintainer has; leave a clearly-marked stub/TODO for
> it rather than fabricating data.

**Acceptance:** `make test` (or `ctest`) builds and runs; 2.2 and 2.3 pass green.

---

## TIER 3 — Governance boundary (DECISION REQUIRED — do not execute yet)

The inline tool-dispatch path lets an effectful tool run inside Arivular,
bypassing the VALAIORP governance boundary. Pick **one** before implementing:

- **Option A — Remove the inline path.** Arivular only emits the `(ari:plan ...)`
  proposal; all execution happens in the orchestration layer. Delete/disable
  `ari_tool_dispatch` invocation from the ESCALATE branch and the in-engine tool
  registry. Cleanest; the side door stops existing and the boundary becomes
  structural. The plan contract is unaffected.
- **Option B — Constrain to pure tools by construction.** Keep the inline path but
  add a purity contract: tool registration must declare a tool side-effect-free,
  and registration of anything not so declared is refused. Use the inline path
  only for compute/format tools that need no governance.

A behavior test should accompany whichever option is chosen (e.g., register a tool
whose `fn` flips a side-effect flag; assert the flag's state matches the chosen
policy).

---

## Validation (run after Tier 1 + Tier 2)

```sh
# From a clean checkout, degraded mode, Linux:
make clean
make                      # should now succeed with NO extra CFLAGS (1.1 fixes the clock)
make demo                 # builds demo + CLI from test/sample/
make test                 # builds + runs tests; 2.2 and 2.3 green

# Confirm the library is linkable (no undefined symbols) by building the demo,
# which links against it. Then run the demo on a sample query and confirm it
# returns an (ari:plan ...) response.

# Finally, confirm CMake is unaffected:
cmake -B build && cmake --build build
```

Report the output of each step.
