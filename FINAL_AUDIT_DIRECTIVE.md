# ARIVULAR ECOSYSTEM — FINAL AUDIT DIRECTIVE
## For Claude Code — Post KANNIPPU Transformer + Parallel Pipeline
## Grounded in: All prior directives and verification reports

---

## PURPOSE

This is a full ecosystem audit following the completion of:

- R12, R31, R37 small fixes
- v1.0.0 cut
- KANNIPPU transformer evolution (attention, multi-head, kn_encode)
- Parallel pipeline wiring (KANNIPPU lane + POROOL lane → SORPOROOL)
- AD-W01 resolution (AARIVAALAN per-request normalization)

The audit must confirm the ecosystem has advanced from v1.0.0 baseline
to the parallel cognitive pipeline architecture and is ready for a
version bump declaration.

---

## RULES

- Read and run. Do not fix anything. Report all findings.
- Classify every finding using the table at the end.
- Confirm resolved items from the previous audit are still resolved.
- Surface any new findings introduced by the recent changes.
- The final verdict must be one of the four defined options.

---

## SECTION 1 — RESOLVED FINDINGS REGRESSION CHECK

Confirm every previously resolved finding is still holding.
Any regression here is an immediate CRITICAL finding.

| Finding | Resolution | Re-test |
|---------|-----------|---------|
| R21 | SORPAYIR uses Xavier LCG matching SORKUVAI | Confirm `sorpayir stats` shows `algo=xavier-v1` |
| R35 | Single SORKUVAI init via KANNIPPU flush-reload | Confirm `ve_init` appears exactly once in init log |
| R16 | Input length enforced at `cognitive_core.c` entry | Confirm `ARI_ERR_INPUT_TOO_LONG` on > 16384 chars |
| R25 | Vector dimension consistency | Confirm `arivular_health_check()` reports no dim mismatch |
| R18 | Max retries gate enforced | Confirm correction loop respects budget ceiling |
| R19 | Confirm fix still present | Confirm no regression |
| R29 | Confirm fix still present | Confirm no regression |
| F-02 | Mixed-provenance flagging in SORPOROOL Stage 2 | Confirm `confidence_gate=LOW_CONFIDENCE` on mixed vectors |
| SORPOROOL wiring | `ari_sp_process_session()` on main pipeline | Confirm `meta.sorporool_active == 1` |
| sp_mp_evidence_t | Connected in madhiporool_coordinator.c | Confirm MADHIPOROOL receives SORPOROOL evidence |

---

## SECTION 2 — SMALL FIXES VERIFICATION

### R12 — Case-insensitive tool dispatch
```
Register tool: "invoice"
Input: "Process this Invoice for vendor AXION"
```
- [ ] Tool fires — `meta.via_tool_dispatch == 1`
- [ ] Input "INVOICE vendor AXION" also fires
- [ ] Input "not an invoice topic" does not fire (whole-word preserved)

### R31 — POROOL context filtered by ctx_min_score
```
Set ctx_min_score = 0.4
Ingest chunks of known scores including some below 0.4
Query and inspect assembled context
```
- [ ] Chunks scoring below 0.4 are absent from assembled context
- [ ] `ctx_min_score = 0.0` passes all chunks through (zero threshold)

### R37 — desc_porool.embedding_model_id set
- [ ] `arivular_health_check()` reports no R37 warning
- [ ] POROOL module descriptor shows `embedding_model_id = "xavier-lcg-v1"`
- [ ] Health check confirms POROOL and SORKUVAI model IDs match

---

## SECTION 3 — KANNIPPU TRANSFORMER VERIFICATION

### 3A — Initialization
```c
cfg.kanippu_path = "kannippu.dll";
engine = arivular_create(&cfg);
```
- [ ] Init log confirms: `"KANNIPPU transformer active — heads=4 head_dim=16 dim=64"`
- [ ] `kn_dim()` returns 64
- [ ] `ve_init` appears exactly once in init log (R35 still holding)
- [ ] `arivular_health_check()` 9/9 modules pass

### 3B — Attention mechanism correctness
```c
uint32_t tokens[] = { id_vendor, id_invoice, id_blocked, id_hold };
float attended[4 * 64];
float sequence[64];
kn_encode(ctx, tokens, 4, attended, sequence);
```
- [ ] `sequence` vector is L2-normalized (magnitude within [0.99, 1.01])
- [ ] `attended` vectors differ from raw SORKUVAI embeddings
- [ ] Calling twice with same input produces identical output (deterministic)

### 3C — Semantic attention is meaningful
```c
float sim_related   = kn_token_similarity(ctx, id_vendor, id_invoice);
float sim_unrelated = kn_token_similarity(ctx, id_vendor, id_random_token);
```
- [ ] `sim_related > sim_unrelated` for semantically related pairs

### 3D — Multi-head operation
- [ ] 4 heads confirmed active in init log or runtime introspection
- [ ] `heads * head_dim == dim` validation confirmed (4 × 16 = 64)
- [ ] Config override: `kn_heads=2, kn_head_dim=32` produces valid output
      without crash (alternate valid configuration)

### 3E — Memory budget
- [ ] Peak arena allocation for 512-token sequence measured and < 10MB
- [ ] No malloc/free in hot path (arena-only confirmed in allocator trace)

### 3F — kn_context_embed upgrade (no regression)
```c
float embed[64];
kn_context_embed(ctx, "Process this invoice for vendor AXION", embed, 64);
```
- [ ] Returns valid 64-dim vector
- [ ] `meta.used_kanippu == 1` in ARIVULAR pipeline

### 3G — Degraded path (KANNIPPU unavailable)
```c
cfg.kanippu_path = NULL;
engine = arivular_create(&cfg);
arivular_process(engine, "test input", output, sizeof(output), &meta);
```
- [ ] `meta.used_kanippu == 0`
- [ ] Pipeline completes without crash
- [ ] Plan output produced (built-in fallback active)

### 3H — New API surface
- [ ] `kn_encode()` exported and callable
- [ ] `kn_token_similarity()` exported and callable
- [ ] `kn_token_attention()` exported and callable
- [ ] `kn_sequence_similarity()` exported and callable
- [ ] `kn_dot_product()` exported and callable

---

## SECTION 4 — PARALLEL PIPELINE VERIFICATION

### 4A — POROOL receives attention-weighted query vector
- [ ] Confirm `context_coordinator.c` passes `attended_sequence_vector`
      to POROOL retrieval (not mean-pooled vector)
- [ ] `meta.context_chunks > 0` with KANNIPPU active
- [ ] `meta.context_score` is plausible (> 0.0)

### 4B — Both lanes feed SORPOROOL
- [ ] `ari_sp_process_session()` signature accepts `kn_attended_result_t *`
- [ ] `meta.sorporool_active == 1` with both lanes active
- [ ] THARAVU `sorporool.entities` table contains `attention_salience` scores
      after a query with KANNIPPU active

### 4C — Entity salience from attention
```c
arivular_process(engine,
    "The vendor AXION DYNAMICS submitted invoice INV-2026-001",
    output, sizeof(output), &meta);
```
- [ ] Entities in `sorporool.entities` have non-zero `attention_salience`
- [ ] "AXION_DYNAMICS" and "INV-2026-001" have higher salience than
      stopword tokens (the, for, is)

### 4D — Relationship weights from attention
- [ ] `sorporool.relationships` rows show `weight` values derived from
      `kn_token_similarity` between entity token pairs
- [ ] Weights are non-uniform (not all the same default value)

### 4E — Cognitive state S-expression enriched
```
Expected (ari:plan ...) output to contain:
(cognitive_state
    (session "...")
    (entities (vendor AXION_DYNAMICS (salience 0.xx)) ...)
    (contradictions ...)
    (workflow_state ...)
    (temporal ...))
```
- [ ] `(cognitive_state ...)` node present in plan output
- [ ] Entity salience scores present in cognitive state
- [ ] `step_sequence` increments across calls with same session_id

### 4F — Parallel pipeline degraded modes

**KANNIPPU lane degraded, POROOL lane active:**
- [ ] `kn_result.ok == 0` → POROOL falls back to mean-pooled vector
- [ ] SORPOROOL operates without attention weights (keyword-based fallback)
- [ ] Plan produced, cognitive state present

**POROOL lane degraded, KANNIPPU lane active:**
- [ ] `ctx_result` NULL → SORPOROOL Stage 1 uses internal POROOL fallback
- [ ] `meta.context_chunks == 0` but pipeline completes
- [ ] Plan produced

**Both lanes degraded:**
- [ ] Pipeline completes using input_text alone in SORPOROOL
- [ ] Plan produced, `meta.sorporool_active` reflects degraded state

---

## SECTION 5 — AD-W01 RESOLUTION VERIFICATION

```c
arivular_process(engine,
    "The vendor AXION DYNAMICS submitted invoice INV-2026-001 "
    "for project FALCON totalling $48,200 against purchase order "
    "PO-2026-0042 which is currently under compliance review "
    "and requires approval from the procurement committee.",
    output, sizeof(output), &meta);
```
- [ ] No error, no truncation, no crash
- [ ] Entities extracted: AXION_DYNAMICS, FALCON, INV-2026-001, PO-2026-0042
- [ ] `(cognitive_state ...)` node present with all entities
- [ ] AD-W01 confirmed resolved in documentation / open issues table

---

## SECTION 6 — FULL PIPELINE INTEGRATION TESTS

### E2E-1 — Full knowledge pipeline
1. Train vocabulary with SORPAYIR
2. Ingest domain document with POROOL
3. Call `porool_refresh()`
4. Query using ARIVULAR
- [ ] KANNIPPU transformer active (`meta.used_kanippu == 1`)
- [ ] Context retrieved (`meta.context_chunks > 0`)
- [ ] Cognitive state present in plan
- [ ] Confidence > 0.5

### E2E-2 — Session continuity
```c
cfg.session_id_strategy = SESSION_CALLER;
strncpy(cfg.session_id, "audit-session-001", 64);
/* Call 1 */
arivular_process(engine, "The vendor is AXION DYNAMICS", ...);
/* Call 2 */
arivular_process(engine, "What do we know about the vendor?", ...);
```
- [ ] Call 2 cognitive state contains AXION_DYNAMICS from Call 1
- [ ] `step_sequence` is higher in Call 2 than Call 1

### E2E-3 — Contradiction detection in plan
- [ ] Policy HOLD condition established
- [ ] Contradicting action sent
- [ ] `(contradictions ...)` in cognitive state shows POLICY_VIOLATION
- [ ] Strategy routes to ESCALATE or CLARIFY

### E2E-4 — AARIVAALAN → SORPAYIR → SORKUVAI chain
- [ ] `av_acquire_file()` acquires terms
- [ ] Export → `sorpayir_ingest_csv()` → `sorpayir_write_ovoc()`
- [ ] `ve_reload_vocab()` picks up new terms
- [ ] New term recognized in ARIVULAR query

### E2E-5 — Tool dispatch (case-insensitive, post R12)
- [ ] Tool fires on mixed-case keyword match
- [ ] `meta.via_tool_dispatch == 1`

### E2E-6 — Degradation detection
- [ ] SORPOROOL Stage 2 disabled → logged warning, not silent
- [ ] `meta.sorporool_active` reflects degraded state

---

## SECTION 7 — VERSION AND DOCUMENTATION AUDIT

- [ ] `arivular_version()` returns `"1.0.0"` (or version bump if declared)
- [ ] All subsystem DLLs still report v1.x or higher
- [ ] KANNIPPU version bumped to reflect transformer evolution
- [ ] Open issues table in documentation updated:
  - R12 marked RESOLVED
  - R31 marked RESOLVED
  - R37 marked RESOLVED
  - AD-W01 marked RESOLVED
  - R20 marked RESOLVED (from prior directive)
  - R7 marked RESOLVED (from prior directive)
- [ ] Remaining documented open items: R13 (LOW/accepted), R33 (LOW/accepted)
- [ ] No undocumented open items present

---

## SECTION 8 — OPEN FINDINGS STATUS TABLE

Report current status of all findings:

```
R7   [RESOLVED | STILL OPEN]
R12  [RESOLVED | STILL OPEN]
R13  [ACCEPTED LOW | RESOLVED]
R20  [RESOLVED | STILL OPEN]
R21  [RESOLVED — confirm no regression]
R25  [RESOLVED — confirm no regression]
R31  [RESOLVED | STILL OPEN]
R33  [ACCEPTED LOW | RESOLVED]
R35  [RESOLVED — confirm no regression]
R37  [RESOLVED | STILL OPEN]
F-02 [HANDLED IN SORPOROOL — confirm still active]
F-07 [ROOT UNRESOLVED — confirm no crash observed]
AD-W01 [RESOLVED | STILL OPEN]
AARIVAALAN-API-GAP [ACCEPTED OPEN_GAP]
```

---

## FINDINGS CLASSIFICATION

| Class | Definition |
|-------|-----------|
| CRITICAL | Crash, wrong output type, silent degradation, cross-session leakage, regression of previously resolved finding |
| HIGH | Contract violated, attention mechanism incorrect, KANNIPPU not active when configured, SORPOROOL not on main pipeline |
| MEDIUM | Output correct but via wrong internal path, stage bypassed without detection, attention weights all identical |
| LOW | Logging gap, minor behavioral quirk, non-harmful |
| OPEN_GAP | Documented future capability, not a regression |

---

## REPORTING FORMAT

```
SECTION 1 — REGRESSION CHECK
  Each resolved finding: [HOLDING | REGRESSED]

SECTION 2 — SMALL FIXES
  R12  [PASS | FAIL]
  R31  [PASS | FAIL]
  R37  [PASS | FAIL]

SECTION 3 — KANNIPPU TRANSFORMER
  3A Init          [PASS | FAIL | PARTIAL]
  3B Attention     [PASS | FAIL | PARTIAL]
  3C Semantics     [PASS | FAIL | PARTIAL]
  3D Multi-head    [PASS | FAIL | PARTIAL]
  3E Memory        [PASS | FAIL]
  3F kn_context    [PASS | FAIL]
  3G Degraded      [PASS | FAIL]
  3H API surface   [PASS | FAIL | PARTIAL]

SECTION 4 — PARALLEL PIPELINE
  4A POROOL query  [PASS | FAIL | PARTIAL]
  4B Dual feed     [PASS | FAIL | PARTIAL]
  4C Salience      [PASS | FAIL | PARTIAL]
  4D Rel weights   [PASS | FAIL | PARTIAL]
  4E Cog state     [PASS | FAIL | PARTIAL]
  4F Degraded      [PASS | FAIL | PARTIAL]

SECTION 5 — AD-W01   [PASS | FAIL]

SECTION 6 — E2E
  E2E-1 through E2E-6  [PASS | FAIL | PARTIAL]

SECTION 7 — VERSION   [PASS | FAIL | PARTIAL]

SECTION 8 — OPEN FINDINGS STATUS TABLE

CLASSIFIED FINDINGS
  CRITICAL — list
  HIGH     — list
  MEDIUM   — list
  LOW      — list
  OPEN_GAP — list

ECOSYSTEM VERDICT
  [OPERATIONAL AS COGNITIVE TASK INTELLIGENCE — PARALLEL PIPELINE |
   OPERATIONAL AS COGNITIVE TASK INTELLIGENCE — SINGLE LANE (KANNIPPU degraded) |
   PARTIALLY OPERATIONAL — see findings |
   NOT OPERATIONAL]
```

---

## VERDICT CONDITIONS

**OPERATIONAL AS COGNITIVE TASK INTELLIGENCE — PARALLEL PIPELINE**
requires ALL of:
- [ ] `meta.used_kanippu == 1` confirmed at runtime
- [ ] POROOL receiving attended sequence vector (not mean-pooled)
- [ ] SORPOROOL receiving both KANNIPPU and POROOL results
- [ ] Entity salience scores present in cognitive state
- [ ] `(cognitive_state ...)` node in `(ari:plan ...)` output
- [ ] Session continuity confirmed (E2E-2)
- [ ] AD-W01 resolved
- [ ] No CRITICAL or HIGH findings
- [ ] All previously resolved findings still holding
