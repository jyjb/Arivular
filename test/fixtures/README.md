# Test fixtures

Tiny, fixed data used by the determinism test (`test/test_determinism.c`).

- `tiny_vocab.csv` — a 6-word vocabulary in the SORPAYIR ingestion format
  (`word,lang,subject,flags[,synonyms,definition]`).
- `tiny_knowledge.txt` — a short, stable knowledge note.

These fixtures are **inert in degraded mode** (no `WITH_*` subsystems linked):
the vocabulary/retrieval subsystems that would consume them are stubbed out, so
the determinism test exercises only the model-free core. Determinism is proven
regardless — the same input yields byte-identical output every run.

When Arivular is built with the subsystems linked
(`WITH_SORPAYIR` + `WITH_POROOL` + `WITH_THARAVU`), the determinism test wires
`tiny_vocab.csv` into the config so the same fixtures drive deterministic
*retrieval*, not just the core.

> The full **golden-set** test (curated domain data with known-correct answers)
> needs data only the maintainer has — see the TODO in `test_determinism.c`.
