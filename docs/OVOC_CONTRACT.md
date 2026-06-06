# OVOC Runtime Contract

## What is OVOC?

`.ovoc` is the binary vocabulary file format for the Arivular ecosystem. It is a **live, runtime-writable store** — not a static build artifact.

Each entry contains:
- `token_id` (u32)
- `key_len` (u16)
- `flags` (u64) — domain + intent bitmask
- `dense vector` — embedding

---

## Who writes OVOC and when

### SORPAYIR — adds and updates

SORPAYIR writes to `.ovoc` at runtime when ingesting new content.

- **New words**: adds entry with token_id, flags, and vector
- **Existing words**: modifies the vector AND the flags of the existing entry

SORPAYIR is the primary vocabulary builder. It owns the semantic quality of the entry (the embedding and the domain/intent classification).

### SORKUVAI — gets token, adds if missing

SORKUVAI resolves tokens during processing.

- **Existing word**: returns the token_id from `.ovoc`
- **Unknown word (not in vocab)**: adds a new entry with:
  - a new token_id (assigned by SORKUVAI)
  - `flags = general` (no domain, no intent — unclassified)
  - dense vector (initialized, not semantically trained)

SORKUVAI entries are provisional. They ensure processing never stalls on an unknown token. SORPAYIR may later update these entries with proper vectors and flags during the next ingest pass.

---

## What OVOC is NOT

- It is **not** built once at ingest and then read-only
- It is **not** equivalent to a static embedding table
- Modifying a flag or vector on an existing word **does not require re-ingesting from source**

---

## Implications for intent classification

The `SK_FLAG_INTENT_COMMAND / QUESTION / CLARIFY` flags (bits 32–34) are set by SORPAYIR at ingest time. Words added by SORKUVAI during runtime get `flags = general` — they have no intent classification until SORPAYIR processes them.

This means:
- Do **not** assume all words in `.ovoc` have intent flags set
- Intent flags for domain keywords (e.g. browser/RPA command verbs) are set by
  running `ari_cli train vocabulary -i docs/training_Samples/Glosary.csv -o general.languages`
- The CSV uses the `flags` column with named tokens (`intent_command`, etc.) which
  SORPAYIR maps directly to `SK_FLAG_INTENT_*` bits at ingest time
- Words added by SORKUVAI at runtime get `flags = general` until SORPAYIR re-ingests them
