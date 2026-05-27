# Arivular — Makefile
# Fallback for systems without CMake 3.16+ (Raspberry Pi, Alpine, minimal embedded).
# Supports Linux, macOS, and Windows (MinGW via Chocolatey make).
#
# Usage:
#   make                         # build shared library + demo + tests
#   make lib                     # shared library only
#   make static                  # static archive only
#   make test                    # build and run all tests; exits non-zero on any failure
#   make demo                    # build demo executables
#   make clean
#
# Optional flags:
#   WITH_SORPAYIR=1              SORPAYIR_DIR=../SORPAYIR
#   WITH_SORKUVAI=1              SORKUVAI_DIR=../Sorkuvai
#   WITH_POROOL=1                POROOL_DIR=../Porool
#   WITH_THARAVU=1               THARAVU_DIR=../Tharavu
#   CC=gcc / CC=clang
#   CFLAGS_EXTRA="-O3 -march=armv8-a"

# ── Toolchain ─────────────────────────────────────────────────────────────
CC      ?= gcc
AR      ?= ar
INSTALL ?= install

# ── Directories ───────────────────────────────────────────────────────────
SRCDIR   := src
INCDIR   := src/include
TESTDIR  := test
EXDIR    := docs/sample
BUILDDIR := build

SORPAYIR_DIR ?= ../SORPAYIR
SORKUVAI_DIR ?= ../Sorkuvai
POROOL_DIR   ?= ../Porool
THARAVU_DIR  ?= ../Tharavu

# ── Platform detection ────────────────────────────────────────────────────
ifeq ($(OS),Windows_NT)
    EXE        := .exe
    FPIC       :=
    LDLIBS     :=
    LIB_SHARED := $(BUILDDIR)/arivular.dll
    LIB_IMPLIB := $(BUILDDIR)/libarivular.dll.a
    DLL_LINK   := -Wl,--out-implib,$(BUILDDIR)/libarivular.dll.a
    MKDIR_B     = powershell -NoProfile -Command "if (-not (Test-Path '$@')) { New-Item -ItemType Directory -Force -Path '$@' | Out-Null }"
    RMDIR       = powershell -NoProfile -Command "Get-ChildItem -Path '$(BUILDDIR)' -Exclude 'knowledge','CMakeFiles' | Remove-Item -Recurse -Force"
else
    EXE        :=
    FPIC       := -fPIC
    LDLIBS     := -lm -ldl
    LIB_SHARED := $(BUILDDIR)/libarivular.so
    LIB_IMPLIB :=
    DLL_LINK   :=
    MKDIR_B     = mkdir -p $@
    RMDIR       = find $(BUILDDIR) -mindepth 1 -maxdepth 1 ! -name knowledge ! -name CMakeFiles -exec rm -rf {} +
endif

# ── Compiler flags ────────────────────────────────────────────────────────
CSTD := -std=c17
WARN := -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers
OPT  := -O2
DEFS := -DARIVULAR_BUILD_DLL

ifeq ($(WITH_SORPAYIR),1)
    DEFS    += -DARIVULAR_WITH_SORPAYIR
    INCS    += -I$(SORPAYIR_DIR)/include
    LDFLAGS += -L$(SORPAYIR_DIR)/bin -lsorpayir
endif

ifeq ($(WITH_THARAVU),1)
    DEFS    += -DARIVULAR_WITH_THARAVU
    INCS    += -I$(THARAVU_DIR)/include
    LDFLAGS += -L$(THARAVU_DIR)/lib -ltharavu_dll
endif

ifeq ($(WITH_SORKUVAI),1)
    DEFS    += -DARIVULAR_WITH_SORKUVAI
    INCS    += -I$(SORKUVAI_DIR)/include
    LDFLAGS += -L$(SORKUVAI_DIR)/bin -lsorkuvai
endif

ifeq ($(WITH_POROOL),1)
    DEFS    += -DARIVULAR_WITH_POROOL
    INCS    += -I$(POROOL_DIR)/include
    LDFLAGS += -L$(POROOL_DIR)/bin -lporool
endif

# -I$(INCDIR): src/include/ (public headers, for external visibility)
# -I$(SRCDIR): src/         (private arivular_internal.h)
INCS   += -I$(INCDIR) -I$(SRCDIR)
CFLAGS := $(CSTD) $(WARN) $(OPT) $(DEFS) $(INCS) $(CFLAGS_EXTRA)

# ── Library sources ────────────────────────────────────────────────────────
LIB_SRCS := \
    $(SRCDIR)/cognitive_core.c \
    $(SRCDIR)/language_detector.c \
    $(SRCDIR)/sorpayir_coordinator.c \
    $(SRCDIR)/tharavu_coordinator.c \
    $(SRCDIR)/context_coordinator.c \
    $(SRCDIR)/vocabulary_coordinator.c \
    $(SRCDIR)/transformation_coordinator.c \
    $(SRCDIR)/reasoning_engine.c \
    $(SRCDIR)/planning_engine.c \
    $(SRCDIR)/response_generator.c \
    $(SRCDIR)/memory_manager.c \
    $(SRCDIR)/scheduler.c \
    $(SRCDIR)/logger.c \
    $(SRCDIR)/ari_contract.c \
    $(SRCDIR)/ari_crc32.c

LIB_OBJS := $(patsubst $(SRCDIR)/%.c,$(BUILDDIR)/obj/%.o,$(LIB_SRCS))

# ── Targets ───────────────────────────────────────────────────────────────
LIB_STATIC := $(BUILDDIR)/arivular.a
DEMO_BIN   := $(BUILDDIR)/arivular_demo$(EXE)
CLI_BIN    := $(BUILDDIR)/arivular$(EXE)

TEST_SRCS := $(wildcard $(TESTDIR)/*.c)
TEST_BINS := $(patsubst $(TESTDIR)/%.c,$(BUILDDIR)/%$(EXE),$(TEST_SRCS))

.PHONY: all lib static demo test clean install

all: lib demo test

lib: $(LIB_SHARED)

static: $(LIB_STATIC)

# ── Shared library ────────────────────────────────────────────────────────
$(LIB_SHARED): $(LIB_OBJS) | $(BUILDDIR)
	$(CC) -shared $(FPIC) -o $@ $^ $(DLL_LINK) $(LDFLAGS) $(LDLIBS)

# ── Static archive ────────────────────────────────────────────────────────
$(LIB_STATIC): $(LIB_OBJS) | $(BUILDDIR)
	$(AR) rcs $@ $^

# ── Compile objects → build/obj/ ─────────────────────────────────────────
$(BUILDDIR)/obj/%.o: $(SRCDIR)/%.c | $(BUILDDIR)/obj
	$(CC) $(CFLAGS) $(FPIC) -c -o $@ $<

# ── Demo executables ──────────────────────────────────────────────────────
demo: $(DEMO_BIN) $(CLI_BIN)

$(DEMO_BIN): $(EXDIR)/demo.c $(LIB_SHARED) | $(BUILDDIR)
	$(CC) $(CFLAGS) -o $@ $< -L$(BUILDDIR) -larivular $(LDLIBS)

$(CLI_BIN): $(EXDIR)/ari_cli.c $(LIB_SHARED) | $(BUILDDIR)
	$(CC) $(CFLAGS) -o $@ $< -L$(BUILDDIR) -larivular $(LDLIBS)

# ── Tests — dynamic: each test/*.c compiles to build/<name>[.exe] ─────────
$(BUILDDIR)/%$(EXE): $(TESTDIR)/%.c $(LIB_SHARED) | $(BUILDDIR)
	$(CC) $(CFLAGS) -o $@ $< -L$(BUILDDIR) -larivular $(LDLIBS)

ifeq ($(OS),Windows_NT)
test: $(TEST_BINS)
	@echo === Running Arivular test suite ===
	@powershell -NoProfile -Command "$$ec = 0; foreach ($$t in '$(TEST_BINS)' -split '\s+') { if (!$$t) { continue }; Write-Host ('--- ' + $$t + ' ---'); & $$t; if ($$LASTEXITCODE -eq 0) { Write-Host ('  PASS ' + $$t) } else { Write-Host ('  FAIL ' + $$t + ' (exit ' + $$LASTEXITCODE + ')'); $$ec = 1 } }; if ($$ec -eq 0) { Write-Host '=== All tests passed ===' } else { Write-Host '=== FAILURES detected ===' }; exit $$ec"
else
test: $(TEST_BINS)
	@echo "=== Running Arivular test suite ==="
	@exit_code=0; \
	for t in $(TEST_BINS); do \
	    echo "--- $$t ---"; \
	    LD_LIBRARY_PATH=$(BUILDDIR) $$t; rc=$$?; \
	    if [ $$rc -eq 0 ]; then echo "  PASS $$t"; \
	    else echo "  FAIL $$t (exit $$rc)"; exit_code=1; fi; \
	done; \
	if [ $$exit_code -eq 0 ]; then echo "=== All tests passed ==="; \
	else echo "=== FAILURES detected — see above ==="; fi; \
	exit $$exit_code
endif

# ── Build directories ─────────────────────────────────────────────────────
$(BUILDDIR):
	$(MKDIR_B)

$(BUILDDIR)/obj:
	$(MKDIR_B)

# ── Clean ─────────────────────────────────────────────────────────────────
clean:
	$(RMDIR)

# ── Install ───────────────────────────────────────────────────────────────
PREFIX ?= /usr/local

ifeq ($(OS),Windows_NT)
install:
	@echo Install not supported on Windows. Use: cmake --install build
else
install: $(LIB_SHARED)
	$(INSTALL) -d $(PREFIX)/lib $(PREFIX)/include
	$(INSTALL) -m 755 $(LIB_SHARED) $(PREFIX)/lib/
	$(INSTALL) -m 644 $(INCDIR)/arivular.h $(PREFIX)/include/
	ldconfig $(PREFIX)/lib 2>/dev/null || true
endif
