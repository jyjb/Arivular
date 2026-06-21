# Ecosystem Repository Structure — Standard

Canonical layout, naming, and build conventions for **every** repository in the
Thiraviyan/Arivular ecosystem. This is the single source of truth; individual
repos conform to it rather than inventing their own layout.

The ecosystem is **polyglot**:
- **Native (C) engines** — `Tharavu`, `Sorkuvai`, `SORPAYIR`, `Porool`,
  `KANNIPPU`, `MADHIPOROOL`, `AARIVAALAN`, `SORPOROOL`, `ARIVUPOROOL`,
  `ARIVULAR`. These follow the four-folder layout below (§2–§9).
- **.NET orchestration** — `Thiraviyan` (C#, `net10.0`; P/Invokes the native
  DLLs) and any future app/UI/governance layer. These keep their idiomatic .NET
  layout and conform only at the `release/` interface — see [§10](#10-net--polyglot-repos).

A **machine-readable twin** of this document lives at
[`docs/structure.json`](structure.json) — the four buckets plus per-language
profiles (C/C++, C#, F#, Python, Rust, web) that a scaffolder/validator can read.
Keep the two in sync.

Status: **draft for review.** Migration has not started; this document is
written before any directory is moved.

---

## 1. Principle

Four top-level folders for native (C) repos, keyed to **lifecycle stage**:

| Stage | Folder | Git | Lifetime |
|-------|--------|-----|----------|
| Develop | `src/` | committed | permanent (source) |
| Build & test | `build_test/` | mixed — sources/data committed, output ignored | workspace |
| Ship | `release/<version>/` | **ignored**, published | rebuilt on release |
| Document | `docs/` | committed | permanent |

`build_test/` is **one folder** where the library is compiled and the tests are
built and run — including the **data the tests run against**. The
committed-vs-generated split lives *inside* it: test sources, fixtures, and
reference data are committed; all generated artifacts go in `build_test/out/`,
which is the only part gitignored.

The two rules that matter most:

1. **Test code and test data are committed source.** They live in `build_test/`
   next to the build output; the split is enforced by `.gitignore` (only
   `build_test/out/` is ignored), not by separate folders. A test must build and
   run in degraded mode (no sibling repos present).
2. **Downstream repos link a *published* dependency, never a peer's build
   output.** Consumers resolve `../<Dep>/release/<version>/`, not
   `../<Dep>/build_test/out/`. This is the rule that ends the stale-DLL /
   split-brain class of bug, and it applies to .NET consumers too (§10).

---

## 2. Canonical layout (native / C repos)

```
<repo>/
├── src/                     # the workbench — source only, no build output
│   ├── *.c                  #   internal sources
│   ├── *.h                  #   internal (private) headers
│   └── include/             #   PUBLIC API headers — the only ones consumers include
│       └── <repo>.h
├── build_test/              # ONE folder: build the lib + build & run the tests
│   ├── test_*.c             #   committed test sources
│   ├── data/                #   committed test / reference data (the tests run against this)
│   ├── sample/              #   committed demo / CLI example programs
│   └── out/                 #   GITIGNORED — objects, library, generated tables, test/demo exes
├── release/                 # GITIGNORED — produced by `make release`, never committed
│   └── <MAJOR.MINOR.PATCH>/
│       ├── bin/             #   <repo>.dll / lib<repo>.so
│       ├── lib/             #   import libs (lib<repo>.dll.a)
│       ├── include/         #   snapshot of src/include/ shipped with this version
│       └── data/            #   shipped reference data, if the binary needs it at runtime
├── docs/                    # all project documentation (incl. this file)
├── VERSION                  # single source of truth for the version string
├── README.md
├── LICENSE
├── Makefile
├── CMakeLists.txt
├── codegraph.sxp            # code graph (fixed name — was e.g. Arivular_CodeGraph.sxp)
└── <repo>.sexp              # build/wiring manifest (NOT config)
```

`build_test/out/` and `release/` are the only generated trees. Everything else
is committed.

---

## 3. Per-directory rules

### `src/`
- Implementation `.c` and **private** headers at `src/` root; **public API**
  headers in `src/include/` (the only ones consumers include). Snapshotted into
  `release/<ver>/include/` at release time. No build output ever lands here.

### `build_test/`  — the one build-and-test folder
- **Committed:** `test_*.c` (test sources), `data/` (test/reference data the
  tests exercise), `sample/` (demo + CLI example programs).
- **Generated → `build_test/out/` (gitignored):** object files, the compiled
  library, generated data tables, and the test/demo executables. Safe to delete.
- Tests are discovered by glob (`build_test/test_*.c`) — adding a file is enough.
- Tests must build and run in **degraded mode**; a test needing the full stack
  goes behind a `WITH_*` guard or is named an integration test.

### `build_test/data/`  — see also §9
- Committed **source/reference** data: CSV vocab/training inputs, small fixed
  fixtures, fixed knowledge inputs the tests assert against.
- **Generated** tables built from that source (e.g. `.ovoc` / `.ovec` / `.ogph`
  produced by training) are build output → `build_test/out/`, gitignored,
  regenerated. Do not commit generated tables.

### `release/<version>/`
- Gitignored; **produced, not committed.** `make release` builds optimized
  artifacts and stages `bin/`, `lib/`, `include/` (and `data/` if shipped) under
  the version from `VERSION`. A dependency must be **published locally before** a
  consumer builds against it (§6).

### `docs/`
- Everything explanatory. This standard lives at `docs/STRUCTURE.md`.

---

## 4. Root files & naming

| File | Rule |
|------|------|
| `VERSION` | Single line `MAJOR.MINOR.PATCH`. **Source of truth** for the release folder name; the public header's `*_VERSION_*` macros must match it (CI/check asserts equality). |
| `codegraph.sxp` | Fixed filename across all repos (rename per-repo variants like `Arivular_CodeGraph.sxp`). |
| `<repo>.sexp` | The build/wiring manifest. A manifest, **not** runtime config. |
| `Makefile` / `CMakeLists.txt` | Both present in every native repo; both honor §5 variables. (.NET repos use `.csproj` — §10.) |

---

## 5. Build-system variable convention (native repos)

Every `Makefile` uses these names so recipes are identical across repos:

```make
SRCDIR     := src
INCDIR     := src/include
BTDIR      := build_test          # build + test workspace
OUTDIR     := build_test/out      # all generated artifacts (gitignored)
DATADIR    := build_test/data     # committed test/reference data
RELEASEDIR := release
VERSION    := $(shell cat VERSION)
RELDIR     := $(RELEASEDIR)/$(VERSION)

TEST_SRCS  := $(wildcard $(BTDIR)/test_*.c)
```

Standard targets (same in every repo):

```make
make            # = lib + test (build only; does not fail on a known-degraded test)
make lib        # shared library into build_test/out/
make test       # build + run build_test/test_*.c against build_test/data/
make release    # optimized build, staged into release/<VERSION>/{bin,lib,include,data}
make clean      # wipe build_test/out/ (and release/ optionally)
```

`make release` contract (`<repo>` = this repo's name):

```make
release: lib
	@mkdir -p $(RELDIR)/bin $(RELDIR)/lib $(RELDIR)/include
	cp $(OUTDIR)/<repo>.dll        $(RELDIR)/bin/      # or lib<repo>.so on POSIX
	cp $(OUTDIR)/lib<repo>.dll.a   $(RELDIR)/lib/      # import lib (Windows)
	cp $(INCDIR)/*.h               $(RELDIR)/include/
	# if the binary needs reference data at runtime:
	# cp -r $(DATADIR)/<shipped>   $(RELDIR)/data/
```

CMake mirrors this: build into `build_test/out/`, plus a release/install step.

---

## 6. Cross-repo dependency rule (the important one)

**Before (today):** consumers link a peer's build directory directly —

```cmake
set(_TH_IMPLIB "${THARAVU_DIR}/build/libtharavu_dll.a")
set(_TH_DLL    "${THARAVU_DIR}/build/tharavu.dll")
```

Whatever is there (debug, stale, half-rebuilt) gets linked. This is how the
stale-`sorporool.dll` / `libporool.dll`-alias split-brain happened.

**After (this standard):** consumers link a peer's **published** release —

```cmake
set(THARAVU_VERSION "1.0.0" CACHE STRING "Pinned Tharavu release to link")
set(_TH_ROOT   "${THARAVU_DIR}/release/${THARAVU_VERSION}")
set(_TH_IMPLIB "${_TH_ROOT}/lib/libtharavu_dll.a")
set(_TH_DLL    "${_TH_ROOT}/bin/tharavu.dll")
set(_TH_INC    "${_TH_ROOT}/include")
```

`release/` is gitignored, so **dependencies must be published before consumers
build.** Build in dependency order, running the publish step in each. The .NET
layer (Thiraviyan) sits at the top and consumes the native repos' `release/`.

```
Tharavu                         (leaf: data layer)
  └─ Sorkuvai, SORPAYIR, Porool, MADHIPOROOL, AARIVAALAN, ARIVUPOROOL, KANNIPPU
       └─ SORPOROOL
            └─ ARIVULAR         (native coordinator: links all the above)
                 └─ Thiraviyan  (.NET orchestration: P/Invokes ARIVULAR + Porool)
```

Orchestrator handles both toolchains:

```sh
# build-all.sh — publish each repo in dependency order
for r in Tharavu Sorkuvai SORPAYIR Porool MADHIPOROOL AARIVAALAN \
         ARIVUPOROOL KANNIPPU SORPOROOL ARIVULAR; do
    make -C ../$r release || exit 1            # native: make release
done
dotnet publish ../Thiraviyan -c Release -o ../Thiraviyan/release/1.0.0 || exit 1
```

---

## 7. Canonical `.gitignore`

Identical in every repo (covers both C and .NET output). Only `build_test/out/`,
`release/`, and .NET `bin/`/`obj/` are generated; test sources and `data/` are
committed. The explicit un-ignore of test sources fixes the old `test_*` rule
that silently swallowed every `test_*.c` (why a fresh clone had no tests).

```gitignore
# Generated trees — never committed
build_test/out/
release/
build/              # legacy build dir name
obj/
lib/

# .NET output (idiomatic; gitignored — publish targets release/ instead)
[Bb]in/
[Oo]bj/
*.user

# Compiled artifacts
*.o *.a *.so *.so.* *.dll *.dylib *.lib *.exp *.pdb

# Bare-name executables — but NEVER their sources or fixtures
arivular_demo
ari_cli
test_*
!test_*.c
!test_*.h

# Runtime-generated data
*_log/
*.lock

# CMake / IDE metadata
CMakeCache.txt
CMakeFiles/
cmake_install.cmake
CTestTestfile.cmake
.vscode/
.idea/
```

---

## 8. Per-repo migration checklist (native repos)

One repo at a time, in dependency order (§6), verifying after each.

1. `git mv` into the layout: implementation → `src/`, public headers →
   `src/include/`, test sources → `build_test/`, test/reference data →
   `build_test/data/`, demo/CLI → `build_test/sample/`, docs → `docs/`.
2. Add `VERSION` (matching the public header macros).
3. Update `Makefile` to §5 variables (`BTDIR`, `OUTDIR`, `DATADIR`) + `release`
   target; point all output at `build_test/out/`.
4. Update `CMakeLists.txt`: `build_test/test_*.c` glob, output to
   `build_test/out/`, add the release/install step, switch dependency lookups to
   `../<Dep>/release/<ver>/` (§6).
5. Rename the code graph to `codegraph.sxp`.
6. Replace `.gitignore` with the §7 canon; `git add` any test sources/data that
   were previously ignored.
7. **Verify:** `make clean && make && make test`, then
   `cmake -B build_test/out && cmake --build build_test/out && ctest`, then
   `make release` and confirm `release/<ver>/` is populated.
8. Commit on a `chore/restructure` branch; merge only once the consumer one tier
   up still builds against the new `release/`.

---

## 9. Data placement (resolved)

Data lives in the test area — `build_test/data/` — because that is where it is
exercised.

- **Committed (source/reference):** CSV vocab/training inputs, small fixtures,
  fixed knowledge inputs → `build_test/data/`.
- **Generated:** tables built from that source (`.ovoc`/`.ovec`/`.ogph` from
  training) are build output → `build_test/out/`, gitignored, regenerated.
- **Shipped:** reference data the deployed binary needs at runtime → copied into
  `release/<ver>/data/` by `make release`.
- **Runtime-generated:** `*_log/`, `*.lock`, scratch → gitignored.

So ARIVULAR's `knowledge/`: the CSV/source inputs move to `build_test/data/`
(committed); the built `.ovoc`/etc. become regenerated build output; the corpus
that production loads is shipped via `release/<ver>/data/`.

---

## 10. .NET / polyglot repos

The orchestration layer (`Thiraviyan`, C# `net10.0`, which P/Invokes the native
DLLs) is .NET. **Do not fight the .NET SDK's layout.** A .NET repo keeps its
idiomatic structure and conforms to this standard at exactly one interface point:
it **publishes to `release/<version>/`** like every other repo.

Concept mapping:

| Native standard | .NET equivalent |
|---|---|
| `src/` | the project sources (`*.cs`) |
| `build_test/out/` | `bin/{Debug,Release}/<tfm>/` + `obj/` (SDK-managed, gitignored) |
| `build_test/` tests + `data/` | the `*.Tests` project (test code + its `TestData/`) |
| `release/<version>/` | `dotnet publish -c Release -o release/<version>` |
| `make release` | `dotnet publish -c Release -o release/<version>` |

Rules for .NET repos:
- Keep native `bin/` and `obj/`; gitignore them (§7).
- **Publish to the shared interface:** `dotnet publish -c Release -o
  release/<version>/` so every repo — C or .NET — exposes the same
  `release/<version>/` folder, keeping the §6 cross-repo rule uniform.
- A .NET consumer of a **native** dependency references that dependency's
  `release/<version>/bin/*.dll` (copy into output / set the interop probe path),
  never the native repo's `build_test/out/`.
- **Test data lives where you test:** in the `*.Tests` project, mirroring §9.
- *Optional:* a repo-level `Directory.Build.props` can redirect `bin`/`obj`
  physically under `build_test/` if you want the folder names to match exactly —
  but the SDK default is fine as long as it is gitignored and publish targets
  `release/`. Don't redirect just for cosmetics.

---

## 11. All languages — uniform buckets, mapped per toolchain

Same four buckets everywhere. Each toolchain's mandated dirs map onto them; we
redirect or accept rather than fight. Full detail (detect markers, configure
keys, gitignore) is in [`docs/structure.json`](structure.json).

| Language | `src/` (develop) | build + test | publish → `release/{ver}/` | toolchain dirs (gitignored) |
|----------|------------------|--------------|----------------------------|------------------------------|
| **C / C++** | `src/` + `src/include/` | `build_test/` (`test_*.c`, `data/`); out → `build_test/out/` | `make release` | `build_test/out/`, `*.o/.a/.so/.dll` |
| **C# / .NET** | `src/` (`*.cs`) | `build_test/{repo}.Tests` + `TestData/` | `dotnet publish -c Release -o release/{ver}` | `bin/`, `obj/` |
| **F# / .NET** | `src/` (`*.fs`) | `build_test/{repo}.Tests` | `dotnet publish -c Release -o release/{ver}` | `bin/`, `obj/` |
| **Python** | `src/{package}/` | `build_test/tests`, `build_test/data` | `python -m build -o release/{ver}` | `__pycache__/`, `.venv/`, `dist/`, `build/` |
| **Rust** | `src/` | `tests/` (Cargo-fixed), `build_test/data`; `target-dir → build_test/out` | `cargo build --release` → stage to `release/{ver}/` | `build_test/out/` (`target/`) |
| **Web (html/js/css)** | `src/` | `build_test/tests`, `build_test/data` | `npm run build` (`outDir = release/{ver}`) | `node_modules/`, `dist/` |

The invariants that hold across **all** of them: committed `src/`, committed
tests + test data, a gitignored `release/{version}/` publish interface, and
`docs/`. Where a toolchain forbids full conformance (Rust's `tests/`, .NET's
`bin`/`obj`), the deviation is recorded in the JSON `deviations` field rather
than worked around.
```
