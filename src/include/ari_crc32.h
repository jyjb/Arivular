/*
 * ari_crc32.h — Table-driven CRC32 (IEEE 802.3 polynomial) and descriptor
 *               integrity helpers.
 *
 * Polynomial: 0xEDB88320 (bit-reversed form of 0x04C11DB7).
 * Init/XorOut: 0xFFFFFFFF.  Matches CRC-32/ISO-HDLC (ETH, ZIP, PNG).
 *
 * Known-good test vector: ari_crc32("123456789", 9) == 0xCBF43926.
 * This vector is asserted at build time in test/test_crc32.c.
 */
#ifndef ARI_CRC32_H
#define ARI_CRC32_H

#ifndef ARI_API
#  ifdef _WIN32
#    ifdef ARIVULAR_BUILD_DLL
#      define ARI_API __declspec(dllexport)
#    else
#      define ARI_API __declspec(dllimport)
#    endif
#  else
#    define ARI_API __attribute__((visibility("default")))
#  endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stddef.h>
#include "ari_contract.h"

/* ── Raw CRC32 ───────────────────────────────────────────────────────────── */

/*
 * Compute CRC32 over len bytes starting at data.
 * Uses the IEEE 802.3 reflected polynomial (0xEDB88320).
 * Thread-safe after the table is initialised on the first call.
 */
ARI_API uint32_t ari_crc32(const void *data, size_t len);

/* ── Descriptor integrity ────────────────────────────────────────────────── */

/*
 * Compute CRC32 over *desc (excluding desc->checksum), write result into
 * desc->checksum.  Also sets ARI_COMPAT_CHECKSUM_ENABLED in compat_flags.
 * Call once at the end of every descriptor population site.
 */
ARI_API void ari_descriptor_finalize(ari_module_descriptor_t *desc);

/*
 * Verify the CRC32 stored in desc->checksum.
 *
 * Returns:
 *   ARI_OK                     — checksum matches; descriptor intact.
 *   ARI_ERR_DESCRIPTOR_UNSIGNED — checksum==0 and ARI_COMPAT_CHECKSUM_ENABLED
 *                                 is set (descriptor was never finalized).
 *   ARI_ERR_DESCRIPTOR_CORRUPT  — checksum is non-zero but does not match.
 *   ARI_ERR_INIT                — desc is NULL.
 */
ARI_API int ari_descriptor_verify(const ari_module_descriptor_t *desc);

#ifdef __cplusplus
}
#endif

#endif /* ARI_CRC32_H */
