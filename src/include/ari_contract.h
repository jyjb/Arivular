/*
 * ari_contract.h — Runtime ABI contract for all Arivular ecosystem modules.
 *
 * Every active module (THARAVU, SORKUVAI, POROOL, KANIPPU, ARIVULAR) must
 * populate an ari_module_descriptor_t so the orchestrator can verify
 * cross-module compatibility before data flows between them.
 *
 * Enforcement points:
 *   1. At engine init — all active descriptors pass ari_validate_ecosystem().
 *   2. After any reload — bump the generation and re-validate.
 *   3. Before cross-module vector ops — dimensions must match at runtime.
 */
#ifndef ARI_CONTRACT_H
#define ARI_CONTRACT_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stddef.h>

/* ── Contract identity ───────────────────────────────────────────────────── */
#define ARI_CONTRACT_MAGIC    0x41524943u   /* "ARIC" in little-endian       */
#define ARI_CONTRACT_VERSION  0x0001u

/* ── Module name constants ───────────────────────────────────────────────── */
#define ARI_MODULE_ARIVULAR  "ARIVULAR"
#define ARI_MODULE_THARAVU   "THARAVU"
#define ARI_MODULE_SORKUVAI  "SORKUVAI"
#define ARI_MODULE_POROOL    "POROOL"
#define ARI_MODULE_KANIPPU   "KANIPPU"
#define ARI_MODULE_SORPAYIR  "SORPAYIR"

/* ── Semantic compatibility flags (ari_module_descriptor_t.compat_flags) ── */
/* Set these bits only when the property is actually guaranteed by the module. */
#define ARI_COMPAT_VOCAB_IMMUTABLE   (1u << 0)  /* vocab never changes once loaded   */
#define ARI_COMPAT_VECTORS_PRESENT   (1u << 1)  /* module carries embedding vectors  */
#define ARI_COMPAT_HOT_RELOAD        (1u << 2)  /* supports live reload              */
#define ARI_COMPAT_THREAD_SAFE       (1u << 3)  /* read operations are thread-safe   */
#define ARI_COMPAT_NORMALIZED        (1u << 4)  /* vectors are L2-normalized         */
#define ARI_COMPAT_GENERATION_AWARE  (1u << 5)  /* tracks generation IDs             */
#define ARI_COMPAT_MMAP_BACKED       (1u << 6)  /* data is memory-mapped (zero-copy) */
#define ARI_COMPAT_PERSISTENT        (1u << 7)  /* backed by durable storage         */
#define ARI_COMPAT_CHECKSUM_ENABLED  (1u << 8)  /* descriptor CRC32 computed (R11)   */

/* ── Runtime capability flags (ari_module_descriptor_t.capabilities) ────── */
#define ARI_CAP_TOKENIZE       (1u << 0)  /* can tokenize UTF-8 text           */
#define ARI_CAP_EMBED          (1u << 1)  /* can produce float embeddings      */
#define ARI_CAP_SEARCH_TOPK    (1u << 2)  /* can execute top-k vector search   */
#define ARI_CAP_CRUD           (1u << 3)  /* supports typed row read/write     */
#define ARI_CAP_VECTOR_MATH    (1u << 4)  /* SIMD/cosine operations            */
#define ARI_CAP_RERANK         (1u << 5)  /* can rerank retrieval results      */
#define ARI_CAP_NORMALIZE_TEXT (1u << 6)  /* can normalize UTF-8 text          */
#define ARI_CAP_VOCAB_BUILD    (1u << 7)  /* can compile vocabulary files      */

/* ── Module descriptor ───────────────────────────────────────────────────── */
/*
 * One descriptor per module.  Callers must call ari_descriptor_init() before
 * setting any fields.  The _reserved array must remain all-zeros; non-zero
 * reserved bytes are treated as an ABI version mismatch by the validator.
 */
typedef struct {
    uint32_t magic;                      /* must equal ARI_CONTRACT_MAGIC       */
    uint16_t contract_version;           /* ARI_CONTRACT_VERSION                */
    uint16_t file_format_version;        /* binary format version (e.g. OVOC)   */

    uint64_t vocab_generation_id;        /* monotonic; bumped on every reload   */
    uint32_t vector_dimension;           /* embedding dimension; 0 = N/A        */

    char     embedding_model_id  [32];   /* e.g. "xavier-v1", "ext-openai-ada"  */
    char     tokenizer_profile   [32];   /* e.g. "delimiter-v1", "bpe-v1"       */
    char     normalization_profile[32];  /* e.g. "nfc-lowercase", "none"        */

    uint32_t compat_flags;               /* ARI_COMPAT_* bitfield               */
    uint32_t capabilities;               /* ARI_CAP_* bitfield                  */

    uint64_t memory_epoch;               /* bumped on arena/cache reset         */
    uint32_t checksum;                   /* CRC32 of content; 0 = not computed  */

    char     module_name   [16];         /* "THARAVU", "SORKUVAI", etc.         */
    char     module_version[16];         /* semver string, e.g. "1.0.0"         */

    uint64_t _reserved[4];              /* must be zero; guards ABI extensions  */
} ari_module_descriptor_t;

/*
 * Initialise a descriptor to safe defaults.
 * Zeros all fields, then sets magic, contract_version, module_name, version.
 * Always call this before setting any individual fields.
 */
static
#ifdef __cplusplus
inline
#endif
void ari_descriptor_init(ari_module_descriptor_t *d,
                          const char              *module_name,
                          const char              *module_version) {
    unsigned char *p;
    size_t i;
    if (!d) return;
    p = (unsigned char *)d;
    for (i = 0; i < sizeof(*d); i++) p[i] = 0;
    d->magic            = ARI_CONTRACT_MAGIC;
    d->contract_version = ARI_CONTRACT_VERSION;
    if (module_name) {
        for (i = 0; module_name[i] && i < sizeof(d->module_name) - 1; i++)
            d->module_name[i] = module_name[i];
    }
    if (module_version) {
        for (i = 0; module_version[i] && i < sizeof(d->module_version) - 1; i++)
            d->module_version[i] = module_version[i];
    }
}

#ifdef __cplusplus
}
#endif

#endif /* ARI_CONTRACT_H */
