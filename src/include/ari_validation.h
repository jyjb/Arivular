/*
 * ari_validation.h — Cross-module compatibility validation.
 *
 * Validates that module descriptors are internally consistent and mutually
 * compatible before data (especially vectors) flows between them.
 *
 * Fail-loud principle: all functions return structured diagnostics.
 * Callers must check and log results — silent zeros are not acceptable.
 *
 * Compatibility rules enforced:
 *   - vector_dimension must match when BOTH sides set ARI_COMPAT_VECTORS_PRESENT
 *     and vector_dimension > 0.
 *   - embedding_model_id must match under the same conditions.
 *   - tokenizer_profile must match when BOTH sides set ARI_CAP_TOKENIZE and
 *     have non-empty tokenizer_profile strings.
 */
#ifndef ARI_VALIDATION_H
#define ARI_VALIDATION_H

#ifndef ARI_API
#  ifdef _WIN32
#    ifdef ARIVULAR_BUILD_DLL
#      define ARI_API __declspec(dllexport)
#    else
#      define ARI_API __declspec(dllimport)
#    endif
#  else
#    define ARI_API  __attribute__((visibility("default")))
#  endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

#include "ari_contract.h"

/* ── Result codes ────────────────────────────────────────────────────────── */
typedef enum {
    ARI_VALID_OK                     = 0,
    ARI_VALID_ERR_NULL_DESCRIPTOR    = 1,  /* descriptor pointer is NULL          */
    ARI_VALID_ERR_MAGIC_CORRUPT      = 2,  /* magic mismatch or reserved non-zero */
    ARI_VALID_ERR_CONTRACT_VERSION   = 3,  /* contract_version mismatch           */
    ARI_VALID_ERR_DIMENSION_MISMATCH = 4,  /* vector_dimension differs            */
    ARI_VALID_ERR_VOCAB_INCOMPATIBLE = 5,  /* vocab generation or profile clash   */
    ARI_VALID_ERR_GENERATION_STALE   = 6,  /* resource generation is outdated     */
    ARI_VALID_ERR_TOKENIZER_MISMATCH = 7,  /* tokenizer_profile differs           */
    ARI_VALID_ERR_NORM_MISMATCH      = 8,  /* normalization_profile differs       */
    ARI_VALID_ERR_CAPABILITY_MISSING = 9,  /* required ARI_CAP_* bit absent       */
    ARI_VALID_ERR_CHECKSUM_FAIL      = 10, /* CRC32 mismatch                      */
    ARI_VALID_ERR_MODEL_MISMATCH     = 11, /* embedding_model_id differs          */
} ari_valid_result_t;

/* ── Validation report ───────────────────────────────────────────────────── */
typedef struct {
    ari_valid_result_t code;
    char               message [256]; /* human-readable explanation          */
    char               module_a[16];  /* primary module involved             */
    char               module_b[16];  /* second module (pairwise checks)     */
} ari_valid_report_t;

/*
 * Validate internal consistency of a single descriptor.
 * Checks: magic, contract_version, reserved fields are zero, non-empty name.
 */
ARI_API ari_valid_result_t ari_validate_descriptor(const ari_module_descriptor_t *desc,
                                                    ari_valid_report_t            *report);

/*
 * Validate pairwise compatibility of two descriptors.
 * Both descriptors are first validated individually.
 * Then vector_dimension and embedding_model_id are compared when both modules
 * carry vectors.  tokenizer_profile is compared when both tokenize.
 *
 * A descriptor with vector_dimension==0 is treated as "not applicable" and
 * does not trigger dimension checks against the other side.
 */
ARI_API ari_valid_result_t ari_validate_compat(const ari_module_descriptor_t *a,
                                                const ari_module_descriptor_t *b,
                                                ari_valid_report_t            *report);

/*
 * Verify that desc exposes all bits in required_caps.
 * required_caps is an ARI_CAP_* bitfield.
 */
ARI_API ari_valid_result_t ari_validate_capabilities(const ari_module_descriptor_t *desc,
                                                      uint32_t                        required_caps,
                                                      ari_valid_report_t             *report);

/*
 * Full ecosystem check: validate every non-NULL descriptor in descs[]
 * individually, then validate every pair.
 *
 * descs  : array of descriptor pointers (NULL entries are skipped).
 * count  : length of the descs array.
 * report : receives the first failure found, or ARI_VALID_OK.
 *
 * Returns ARI_VALID_OK only when all individual and pairwise checks pass.
 */
ARI_API ari_valid_result_t ari_validate_ecosystem(const ari_module_descriptor_t * const *descs,
                                                   int                                    count,
                                                   ari_valid_report_t                    *report);

/* Human-readable name for a result code (never returns NULL). */
ARI_API const char *ari_valid_result_name(ari_valid_result_t code);

#ifdef __cplusplus
}
#endif

#endif /* ARI_VALIDATION_H */
