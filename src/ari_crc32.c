/*
 * ari_crc32.c — Table-driven CRC32 (IEEE 802.3 / 0xEDB88320) and descriptor
 *               integrity functions (ari_descriptor_finalize / _verify).
 *
 * The table is initialised lazily on the first call to ari_crc32().
 * For the single-threaded ARIVULAR model this is safe.  The table is
 * idempotent (same result regardless of which call builds it first) so
 * even a theoretical double-init race produces a correct table.
 */
#include "include/ari_crc32.h"
#include "include/arivular.h"

#include <string.h>

/* ── CRC32 table ─────────────────────────────────────────────────────────── */

static uint32_t s_crc32_table[256];
static int      s_crc32_table_ready = 0;

static void crc32_init_table(void) {
    uint32_t i, j, crc;
    for (i = 0; i < 256u; i++) {
        crc = i;
        for (j = 0; j < 8u; j++) {
            if (crc & 1u)
                crc = (crc >> 1) ^ 0xEDB88320u;
            else
                crc >>= 1;
        }
        s_crc32_table[i] = crc;
    }
    s_crc32_table_ready = 1;
}

uint32_t ari_crc32(const void *data, size_t len) {
    const unsigned char *p = (const unsigned char *)data;
    uint32_t crc;
    size_t i;

    if (!s_crc32_table_ready) crc32_init_table();

    crc = 0xFFFFFFFFu;
    for (i = 0; i < len; i++)
        crc = (crc >> 8) ^ s_crc32_table[(crc ^ p[i]) & 0xFFu];
    return crc ^ 0xFFFFFFFFu;
}

/* ── Descriptor helpers ──────────────────────────────────────────────────── */

void ari_descriptor_finalize(ari_module_descriptor_t *desc) {
    ari_module_descriptor_t tmp;
    if (!desc) return;
    /* Mark descriptor as checksum-enabled before computing so the flag is
     * included in the CRC input — any post-finalize flag clear will invalidate. */
    desc->compat_flags |= ARI_COMPAT_CHECKSUM_ENABLED;
    /* Zero the checksum field in a local copy to exclude it from the CRC input. */
    tmp          = *desc;
    tmp.checksum = 0;
    desc->checksum = ari_crc32(&tmp, sizeof(tmp));
}

int ari_descriptor_verify(const ari_module_descriptor_t *desc) {
    ari_module_descriptor_t tmp;
    uint32_t computed;

    if (!desc) return ARI_ERR_INIT;

    if (desc->checksum == 0 &&
        (desc->compat_flags & ARI_COMPAT_CHECKSUM_ENABLED))
        return ARI_ERR_DESCRIPTOR_UNSIGNED;

    tmp          = *desc;
    tmp.checksum = 0;
    computed     = ari_crc32(&tmp, sizeof(tmp));

    if (computed != desc->checksum)
        return ARI_ERR_DESCRIPTOR_CORRUPT;

    return ARI_OK;
}
