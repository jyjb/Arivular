/*
 * test_crc32.c — Unit test for ari_crc32() and descriptor finalize/verify.
 *
 * Confirms the IEEE 802.3 (0xEDB88320) polynomial against the canonical
 * known-good test vector before any descriptor integrity code is exercised.
 *
 * Known-good vector: CRC32("123456789") == 0xCBF43926
 * Source: ITU-T V.42 / CRC-32/ISO-HDLC check value.
 */
#include "include/ari_crc32.h"
#include "include/arivular.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;

#define ASSERT(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s\n", msg); \
        failures++; \
    } else { \
        printf("  PASS: %s\n", msg); \
    } \
} while (0)

/* ── Helpers ─────────────────────────────────────────────────────────────── */

static ari_module_descriptor_t make_desc(const char *name) {
    ari_module_descriptor_t d;
    ari_descriptor_init(&d, name, "1.0.0");
    d.capabilities = 0x3;
    d.compat_flags = ARI_COMPAT_THREAD_SAFE | ARI_COMPAT_GENERATION_AWARE;
    return d;
}

/* ── Tests ───────────────────────────────────────────────────────────────── */

static void test_ieee803_vector(void) {
    /* Canonical CRC-32/ISO-HDLC check value for the ASCII string "123456789". */
    const char *msg = "123456789";
    uint32_t got = ari_crc32(msg, 9);
    printf("  ari_crc32(\"123456789\") = 0x%08X (expected 0xCBF43926)\n", got);
    ASSERT(got == 0xCBF43926u,
           "IEEE 802.3 polynomial: CRC32(\"123456789\") == 0xCBF43926");
}

static void test_empty_input(void) {
    /* Empty input must produce 0x00000000 with init XOR out = 0xFFFFFFFF ^ 0xFFFFFFFF. */
    uint32_t got = ari_crc32("", 0);
    ASSERT(got == 0x00000000u, "CRC32(empty) == 0x00000000");
}

static void test_single_byte(void) {
    /* Single 0x00 byte: CRC-32/ISO-HDLC gives 0xD202EF8D.
     * Derivation: init=0xFFFFFFFF, index=0xFF, table[0xFF]=0x2D02EF8D,
     *   crc = (0xFFFFFFFF>>8) ^ 0x2D02EF8D = 0x2DFD1072,
     *   final = 0x2DFD1072 ^ 0xFFFFFFFF = 0xD202EF8D. */
    unsigned char b = 0x00;
    uint32_t got = ari_crc32(&b, 1);
    printf("  ari_crc32(0x00) = 0x%08X (expected 0xD202EF8D)\n", got);
    ASSERT(got == 0xD202EF8Du, "CRC32(0x00) == 0xD202EF8D");
}

static void test_descriptor_finalize_verify_roundtrip(void) {
    ari_module_descriptor_t d = make_desc("ARIVULAR");
    ASSERT(d.checksum == 0, "checksum starts at zero before finalize");

    ari_descriptor_finalize(&d);
    ASSERT(d.checksum != 0, "checksum non-zero after finalize");
    ASSERT(d.compat_flags & ARI_COMPAT_CHECKSUM_ENABLED,
           "ARI_COMPAT_CHECKSUM_ENABLED set after finalize");

    int rc = ari_descriptor_verify(&d);
    ASSERT(rc == ARI_OK, "verify passes on freshly finalized descriptor");
}

static void test_descriptor_verify_tamper(void) {
    ari_module_descriptor_t d = make_desc("SORKUVAI");
    ari_descriptor_finalize(&d);

    /* Tamper with one field after finalization. */
    d.vector_dimension = 9999u;
    int rc = ari_descriptor_verify(&d);
    ASSERT(rc == ARI_ERR_DESCRIPTOR_CORRUPT,
           "verify returns CORRUPT after post-finalize field tamper");
}

static void test_descriptor_verify_unsigned(void) {
    ari_module_descriptor_t d = make_desc("POROOL");
    /* Set the enabled flag but leave checksum at 0 (never finalized). */
    d.compat_flags |= ARI_COMPAT_CHECKSUM_ENABLED;
    d.checksum = 0;
    int rc = ari_descriptor_verify(&d);
    ASSERT(rc == ARI_ERR_DESCRIPTOR_UNSIGNED,
           "verify returns UNSIGNED when checksum==0 and flag is set");
}

static void test_descriptor_verify_null(void) {
    int rc = ari_descriptor_verify(NULL);
    ASSERT(rc == ARI_ERR_INIT, "verify returns ERR_INIT for NULL descriptor");
}

static void test_determinism(void) {
    /* Same input must always produce the same output. */
    uint32_t a = ari_crc32("ARIVULAR", 8);
    uint32_t b = ari_crc32("ARIVULAR", 8);
    ASSERT(a == b && a != 0, "CRC32 is deterministic and non-zero for non-empty input");
}

static void test_distinct_descriptors_distinct_checksums(void) {
    ari_module_descriptor_t da = make_desc("THARAVU");
    ari_module_descriptor_t db = make_desc("MADHIPOROOL");
    ari_descriptor_finalize(&da);
    ari_descriptor_finalize(&db);
    ASSERT(da.checksum != db.checksum,
           "distinct descriptors produce distinct checksums");
}

/* ── Main ─────────────────────────────────────────────────────────────────── */

int main(void) {
    printf("=== test_crc32: IEEE 802.3 polynomial and descriptor integrity ===\n");

    /* The canonical known-good vector MUST pass before any descriptor test. */
    test_ieee803_vector();

    test_empty_input();
    test_single_byte();
    test_determinism();
    test_descriptor_finalize_verify_roundtrip();
    test_descriptor_verify_tamper();
    test_descriptor_verify_unsigned();
    test_descriptor_verify_null();
    test_distinct_descriptors_distinct_checksums();

    if (failures == 0) {
        printf("=== All CRC32 tests passed ===\n");
        return 0;
    }
    fprintf(stderr, "=== %d test(s) FAILED ===\n", failures);
    return 1;
}
