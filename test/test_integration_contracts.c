/*
 * test_integration_contracts.c — Integration tests for the Arivular runtime
 * contract system: generation tracking, cross-module validation, observability.
 *
 * Tests are self-contained — no external DLL dependencies.
 * Exit code 0 = all pass, 1 = at least one failure.
 */
#include "../src/include/ari_contract.h"
#include "../src/include/ari_generation.h"
#include "../src/include/ari_validation.h"
#include "../src/include/ari_observability.h"

#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* ── Minimal test framework ──────────────────────────────────────────────── */
static int s_pass = 0, s_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { s_pass++; printf("[PASS] %s\n", (msg)); } \
    else       { s_fail++; printf("[FAIL] %s  (line %d)\n", (msg), __LINE__); } \
} while (0)

/* ── Descriptor helper ───────────────────────────────────────────────────── */
static void make_vec_desc(ari_module_descriptor_t *d,
                            const char *name, uint32_t dim, const char *model) {
    ari_descriptor_init(d, name, "1.0.0");
    d->vector_dimension = dim;
    d->compat_flags     = ARI_COMPAT_VECTORS_PRESENT | ARI_COMPAT_GENERATION_AWARE;
    d->capabilities     = ARI_CAP_EMBED | ARI_CAP_SEARCH_TOPK;
    if (model)
        strncpy(d->embedding_model_id, model, sizeof(d->embedding_model_id) - 1);
}

/* ══════════════════════════════════════════════════════════════════════════ */
/* DESCRIPTOR VALIDATION                                                      */
/* ══════════════════════════════════════════════════════════════════════════ */

static void test_descriptor_valid(void) {
    ari_module_descriptor_t d;
    ari_valid_report_t r;
    make_vec_desc(&d, ARI_MODULE_SORKUVAI, 128, "xavier-v1");
    CHECK(ari_validate_descriptor(&d, &r) == ARI_VALID_OK,
          "valid descriptor: returns OK");
    CHECK(r.code == ARI_VALID_OK,
          "valid descriptor: report.code is OK");
}

static void test_descriptor_null_ptr(void) {
    ari_valid_report_t r;
    CHECK(ari_validate_descriptor(NULL, &r) == ARI_VALID_ERR_NULL_DESCRIPTOR,
          "NULL descriptor: returns NULL_DESCRIPTOR");
}

static void test_descriptor_null_report(void) {
    ari_module_descriptor_t d;
    make_vec_desc(&d, ARI_MODULE_THARAVU, 0, NULL);
    /* report may be NULL — must not crash. */
    CHECK(ari_validate_descriptor(&d, NULL) == ARI_VALID_OK,
          "valid descriptor with NULL report: no crash");
}

static void test_descriptor_bad_magic(void) {
    ari_module_descriptor_t d;
    ari_valid_report_t r;
    make_vec_desc(&d, ARI_MODULE_THARAVU, 0, NULL);
    d.magic = 0xDEADBEEFu;
    CHECK(ari_validate_descriptor(&d, &r) == ARI_VALID_ERR_MAGIC_CORRUPT,
          "bad magic: returns MAGIC_CORRUPT");
}

static void test_descriptor_bad_contract_version(void) {
    ari_module_descriptor_t d;
    ari_valid_report_t r;
    make_vec_desc(&d, ARI_MODULE_POROOL, 128, "xavier-v1");
    d.contract_version = 0xFFFFu;
    CHECK(ari_validate_descriptor(&d, &r) == ARI_VALID_ERR_CONTRACT_VERSION,
          "bad contract_version: returns CONTRACT_VERSION");
}

static void test_descriptor_nonzero_reserved(void) {
    ari_module_descriptor_t d;
    ari_valid_report_t r;
    make_vec_desc(&d, ARI_MODULE_ARIVULAR, 128, "xavier-v1");
    d._reserved[2] = 1u;
    CHECK(ari_validate_descriptor(&d, &r) == ARI_VALID_ERR_MAGIC_CORRUPT,
          "non-zero reserved field: returns MAGIC_CORRUPT (ABI version signal)");
}

/* ══════════════════════════════════════════════════════════════════════════ */
/* PAIRWISE COMPATIBILITY                                                     */
/* ══════════════════════════════════════════════════════════════════════════ */

static void test_compat_matching(void) {
    ari_module_descriptor_t a, b;
    ari_valid_report_t r;
    make_vec_desc(&a, ARI_MODULE_SORKUVAI, 128, "xavier-v1");
    make_vec_desc(&b, ARI_MODULE_POROOL,   128, "xavier-v1");
    CHECK(ari_validate_compat(&a, &b, &r) == ARI_VALID_OK,
          "matching dim + model: OK");
}

static void test_compat_dimension_mismatch(void) {
    ari_module_descriptor_t a, b;
    ari_valid_report_t r;
    make_vec_desc(&a, ARI_MODULE_SORKUVAI, 128, "xavier-v1");
    make_vec_desc(&b, ARI_MODULE_POROOL,   256, "xavier-v1");
    CHECK(ari_validate_compat(&a, &b, &r) == ARI_VALID_ERR_DIMENSION_MISMATCH,
          "dim 128 vs 256: DIMENSION_MISMATCH");
    CHECK(strstr(r.message, "128") != NULL,
          "dim mismatch report mentions 128");
    CHECK(strstr(r.message, "256") != NULL,
          "dim mismatch report mentions 256");
}

static void test_compat_model_mismatch(void) {
    ari_module_descriptor_t a, b;
    ari_valid_report_t r;
    make_vec_desc(&a, ARI_MODULE_SORKUVAI, 128, "xavier-v1");
    make_vec_desc(&b, ARI_MODULE_POROOL,   128, "ext-openai-ada");
    CHECK(ari_validate_compat(&a, &b, &r) == ARI_VALID_ERR_MODEL_MISMATCH,
          "model xavier-v1 vs ext-openai-ada: MODEL_MISMATCH");
}

static void test_compat_no_vec_skips_dim_check(void) {
    ari_module_descriptor_t a, b;
    ari_valid_report_t r;
    /* a has no vectors */
    ari_descriptor_init(&a, ARI_MODULE_ARIVULAR, "0.1.0");
    a.capabilities = ARI_CAP_NORMALIZE_TEXT;
    /* b has vectors */
    make_vec_desc(&b, ARI_MODULE_SORKUVAI, 128, "xavier-v1");
    CHECK(ari_validate_compat(&a, &b, &r) == ARI_VALID_OK,
          "module without vectors skips dimension check: OK");
}

static void test_compat_dim_zero_skips_check(void) {
    ari_module_descriptor_t a, b;
    ari_valid_report_t r;
    /* a has ARI_COMPAT_VECTORS_PRESENT but dim=0 (unknown at init time) */
    ari_descriptor_init(&a, ARI_MODULE_POROOL, "1.0.0");
    a.compat_flags = ARI_COMPAT_VECTORS_PRESENT;
    a.vector_dimension = 0;   /* unknown */
    make_vec_desc(&b, ARI_MODULE_SORKUVAI, 128, "xavier-v1");
    CHECK(ari_validate_compat(&a, &b, &r) == ARI_VALID_OK,
          "vector_dimension==0 treated as N/A: no dim check triggered");
}

static void test_compat_tokenizer_mismatch(void) {
    ari_module_descriptor_t a, b;
    ari_valid_report_t r;
    make_vec_desc(&a, ARI_MODULE_SORKUVAI, 128, "xavier-v1");
    a.capabilities |= ARI_CAP_TOKENIZE;
    strncpy(a.tokenizer_profile, "delimiter-v1",
            sizeof(a.tokenizer_profile) - 1);

    make_vec_desc(&b, ARI_MODULE_POROOL, 128, "xavier-v1");
    b.capabilities |= ARI_CAP_TOKENIZE;
    strncpy(b.tokenizer_profile, "bpe-v2",
            sizeof(b.tokenizer_profile) - 1);

    CHECK(ari_validate_compat(&a, &b, &r) == ARI_VALID_ERR_TOKENIZER_MISMATCH,
          "tokenizer delimiter-v1 vs bpe-v2: TOKENIZER_MISMATCH");
}

/* ══════════════════════════════════════════════════════════════════════════ */
/* CAPABILITY VALIDATION                                                      */
/* ══════════════════════════════════════════════════════════════════════════ */

static void test_capabilities_satisfied(void) {
    ari_module_descriptor_t d;
    ari_valid_report_t r;
    make_vec_desc(&d, ARI_MODULE_SORKUVAI, 128, "xavier-v1");
    d.capabilities = ARI_CAP_TOKENIZE | ARI_CAP_EMBED | ARI_CAP_SEARCH_TOPK;
    CHECK(ari_validate_capabilities(&d, ARI_CAP_TOKENIZE | ARI_CAP_EMBED, &r)
              == ARI_VALID_OK,
          "capabilities fully satisfied: OK");
}

static void test_capabilities_missing(void) {
    ari_module_descriptor_t d;
    ari_valid_report_t r;
    make_vec_desc(&d, ARI_MODULE_KANIPPU, 0, NULL);
    d.capabilities = ARI_CAP_VECTOR_MATH;
    CHECK(ari_validate_capabilities(&d, ARI_CAP_CRUD, &r)
              == ARI_VALID_ERR_CAPABILITY_MISSING,
          "missing CRUD on KANIPPU: CAPABILITY_MISSING");
}

/* ══════════════════════════════════════════════════════════════════════════ */
/* ECOSYSTEM VALIDATION                                                       */
/* ══════════════════════════════════════════════════════════════════════════ */

static void test_ecosystem_three_modules_ok(void) {
    ari_module_descriptor_t ari, sk, pr;
    ari_valid_report_t r;
    const ari_module_descriptor_t *descs[3] = { &ari, &sk, &pr };

    ari_descriptor_init(&ari, ARI_MODULE_ARIVULAR, "0.1.0");
    ari.capabilities = ARI_CAP_NORMALIZE_TEXT;
    make_vec_desc(&sk, ARI_MODULE_SORKUVAI, 128, "xavier-v1");
    make_vec_desc(&pr, ARI_MODULE_POROOL,   128, "xavier-v1");

    CHECK(ari_validate_ecosystem(descs, 3, &r) == ARI_VALID_OK,
          "ecosystem 3 modules: OK");
}

static void test_ecosystem_null_entries_skipped(void) {
    ari_module_descriptor_t sk, pr;
    ari_valid_report_t r;
    const ari_module_descriptor_t *descs[3] = { NULL, &sk, &pr };

    make_vec_desc(&sk, ARI_MODULE_SORKUVAI, 256, "xavier-v1");
    make_vec_desc(&pr, ARI_MODULE_POROOL,   256, "xavier-v1");

    CHECK(ari_validate_ecosystem(descs, 3, &r) == ARI_VALID_OK,
          "ecosystem with NULL entry skipped: OK");
}

static void test_ecosystem_dim_failure(void) {
    ari_module_descriptor_t sk, pr;
    ari_valid_report_t r;
    const ari_module_descriptor_t *descs[2] = { &sk, &pr };

    make_vec_desc(&sk, ARI_MODULE_SORKUVAI, 64,  "xavier-v1");
    make_vec_desc(&pr, ARI_MODULE_POROOL,   128, "xavier-v1");

    CHECK(ari_validate_ecosystem(descs, 2, &r) == ARI_VALID_ERR_DIMENSION_MISMATCH,
          "ecosystem dim mismatch: DIMENSION_MISMATCH");
}

/* ══════════════════════════════════════════════════════════════════════════ */
/* GENERATION REGISTRY                                                        */
/* ══════════════════════════════════════════════════════════════════════════ */

static void test_gen_register_and_current(void) {
    ari_gen_registry_t *reg = ari_gen_registry_create();
    CHECK(reg != NULL, "registry create: non-NULL");

    CHECK(ari_gen_register(reg, ARI_MODULE_SORKUVAI, 0) == 0,
          "register SORKUVAI: returns 0");
    CHECK(ari_gen_current(reg, ARI_MODULE_SORKUVAI) == ARI_GENERATION_INITIAL,
          "initial generation == ARI_GENERATION_INITIAL (1)");
    CHECK(ari_gen_current(reg, "NO_SUCH_MODULE") == ARI_GENERATION_INVALID,
          "unknown module: returns ARI_GENERATION_INVALID (0)");

    ari_gen_registry_destroy(reg);
}

static void test_gen_explicit_initial(void) {
    ari_gen_registry_t *reg = ari_gen_registry_create();
    ari_gen_register(reg, ARI_MODULE_POROOL, 42ULL);
    CHECK(ari_gen_current(reg, ARI_MODULE_POROOL) == 42ULL,
          "explicit initial generation preserved");
    ari_gen_registry_destroy(reg);
}

static void test_gen_bump_monotonic(void) {
    ari_gen_registry_t *reg = ari_gen_registry_create();
    ari_gen_register(reg, ARI_MODULE_POROOL, 0);

    uint64_t g1 = ari_gen_bump(reg, ARI_MODULE_POROOL);
    uint64_t g2 = ari_gen_bump(reg, ARI_MODULE_POROOL);
    uint64_t g3 = ari_gen_bump(reg, ARI_MODULE_POROOL);

    CHECK(g1 == 2ULL, "first bump: 1 → 2");
    CHECK(g2 == 3ULL, "second bump: 2 → 3");
    CHECK(g3 > g2,   "generation is monotonically increasing");

    ari_gen_registry_destroy(reg);
}

static void test_gen_handle_valid_and_stale(void) {
    ari_gen_registry_t *reg = ari_gen_registry_create();
    int dummy = 0;

    ari_gen_register(reg, ARI_MODULE_SORKUVAI, 0);
    ari_tracked_handle_t h = ari_gen_acquire(reg, ARI_MODULE_SORKUVAI, &dummy);

    CHECK(h.ptr == &dummy,                              "handle.ptr matches");
    CHECK(h.generation == ARI_GENERATION_INITIAL,       "handle.generation == 1");
    CHECK(ari_gen_handle_valid(reg, &h) == 1,           "handle valid before reload");

    ari_gen_bump(reg, ARI_MODULE_SORKUVAI);
    CHECK(ari_gen_handle_valid(reg, &h) == 0,           "handle stale after bump");

    ari_gen_registry_destroy(reg);
}

static void test_gen_handle_zero_init_always_stale(void) {
    ari_gen_registry_t *reg = ari_gen_registry_create();
    ari_tracked_handle_t h;
    unsigned char *p = (unsigned char *)&h;
    size_t i;
    for (i = 0; i < sizeof(h); i++) p[i] = 0;

    CHECK(ari_gen_handle_valid(reg, &h) == 0,
          "zero-init handle (generation=INVALID): always stale");
    ari_gen_registry_destroy(reg);
}

static void test_gen_registry_full(void) {
    ari_gen_registry_t *reg = ari_gen_registry_create();
    char name[16];
    int i, rc;

    for (i = 0; i < ARI_MAX_TRACKED_MODULES; i++) {
        snprintf(name, sizeof(name), "MOD%d", i);
        rc = ari_gen_register(reg, name, 0);
        CHECK(rc == 0, "fill registry slot: returns 0");
    }

    rc = ari_gen_register(reg, "OVERFLOW", 0);
    CHECK(rc == -1, "registry overflow: returns -1");

    ari_gen_registry_destroy(reg);
}

static void test_gen_re_register_updates(void) {
    ari_gen_registry_t *reg = ari_gen_registry_create();
    ari_gen_register(reg, ARI_MODULE_SORKUVAI, 5ULL);
    ari_gen_register(reg, ARI_MODULE_SORKUVAI, 99ULL);   /* update */
    CHECK(ari_gen_current(reg, ARI_MODULE_SORKUVAI) == 99ULL,
          "re-register updates generation in place");
    ari_gen_registry_destroy(reg);
}

/* ══════════════════════════════════════════════════════════════════════════ */
/* OBSERVABILITY                                                              */
/* ══════════════════════════════════════════════════════════════════════════ */

static int  s_cb_count = 0;
static ari_event_type_t s_cb_last_type = (ari_event_type_t)-1;
static char s_cb_last_module[16];

static void obs_cb(const ari_lifecycle_event_t *evt, void *ud) {
    (void)ud;
    s_cb_count++;
    s_cb_last_type = evt->type;
    strncpy(s_cb_last_module, evt->module, sizeof(s_cb_last_module) - 1);
}

static void test_obs_emit_callback(void) {
    ari_obs_ctx_t *ctx = ari_obs_create();
    CHECK(ctx != NULL, "obs_create: non-NULL");

    s_cb_count = 0;
    ari_obs_set_callback(ctx, obs_cb, NULL);

    ari_obs_emit(ctx, ARI_EVT_MODULE_INIT, ARI_MODULE_SORKUVAI, 1, "init");
    CHECK(s_cb_count == 1,                              "callback fires on first emit");
    CHECK(s_cb_last_type == ARI_EVT_MODULE_INIT,        "callback receives MODULE_INIT");
    CHECK(strcmp(s_cb_last_module, ARI_MODULE_SORKUVAI) == 0,
          "callback receives correct module name");

    ari_obs_emit(ctx, ARI_EVT_GENERATION_BUMP, ARI_MODULE_POROOL, 2, "reload");
    CHECK(s_cb_count == 2,                              "callback fires again");

    ari_obs_set_callback(ctx, NULL, NULL);
    ari_obs_emit(ctx, ARI_EVT_MODULE_SHUTDOWN, "X", 0, "bye");
    CHECK(s_cb_count == 2,                              "no callback after set to NULL");

    ari_obs_destroy(ctx);
}

static void test_obs_get_recent_ordering(void) {
    ari_obs_ctx_t *ctx = ari_obs_create();
    int i;
    for (i = 0; i < 5; i++)
        ari_obs_emit(ctx, ARI_EVT_PIPELINE_STEP, "TEST", (uint64_t)i, "step");

    ari_lifecycle_event_t out[8];
    int n = ari_obs_get_recent(ctx, out, 8);

    CHECK(n == 5, "get_recent returns 5 events");
    CHECK(out[0].generation == 0, "oldest event has generation 0");
    CHECK(out[4].generation == 4, "newest event has generation 4");

    int n2 = ari_obs_get_recent(ctx, out, 3);
    CHECK(n2 == 3,               "get_recent with max=3 returns 3");
    CHECK(out[2].generation == 4, "last of 3 is the newest event");

    ari_obs_destroy(ctx);
}

static void test_obs_ring_wrap(void) {
    ari_obs_ctx_t *ctx = ari_obs_create();
    int i;
    int total = ARI_OBS_RING_SIZE + 10;

    for (i = 0; i < total; i++)
        ari_obs_emit(ctx, ARI_EVT_PIPELINE_STEP, "WRAP",
                      (uint64_t)i, "overflow");

    ari_lifecycle_event_t out[ARI_OBS_RING_SIZE];
    int n = ari_obs_get_recent(ctx, out, ARI_OBS_RING_SIZE);

    CHECK(n == ARI_OBS_RING_SIZE,
          "ring holds exactly ARI_OBS_RING_SIZE events after overflow");
    CHECK(out[ARI_OBS_RING_SIZE - 1].generation == (uint64_t)(total - 1),
          "newest event generation correct after wraparound");

    ari_obs_destroy(ctx);
}

static void test_obs_health_ok(void) {
    ari_obs_ctx_t *ctx = ari_obs_create();
    ari_module_descriptor_t sk, pr;
    const ari_module_descriptor_t *descs[2] = { &sk, &pr };
    char report[256];

    make_vec_desc(&sk, ARI_MODULE_SORKUVAI, 128, "xavier-v1");
    make_vec_desc(&pr, ARI_MODULE_POROOL,   128, "xavier-v1");

    ari_valid_result_t rc =
        ari_obs_health_check(ctx, descs, 2, report, (int)sizeof(report));

    CHECK(rc == ARI_VALID_OK, "health check (compatible modules): OK");
    CHECK(report[0] != '\0', "health report is non-empty");
    printf("  health report: %s\n", report);

    ari_obs_destroy(ctx);
}

static void test_obs_health_fail(void) {
    ari_obs_ctx_t *ctx = ari_obs_create();
    ari_module_descriptor_t sk, pr;
    const ari_module_descriptor_t *descs[2] = { &sk, &pr };
    char report[256];

    make_vec_desc(&sk, ARI_MODULE_SORKUVAI, 128, "xavier-v1");
    make_vec_desc(&pr, ARI_MODULE_POROOL,   512, "xavier-v1");   /* wrong dim */

    ari_valid_result_t rc =
        ari_obs_health_check(ctx, descs, 2, report, (int)sizeof(report));

    CHECK(rc == ARI_VALID_ERR_DIMENSION_MISMATCH,
          "health check (dim mismatch): DIMENSION_MISMATCH");
    CHECK(strstr(report, "FAILED") != NULL ||
          strstr(report, "DIMENSION_MISMATCH") != NULL,
          "failure report references DIMENSION_MISMATCH or FAILED");
    printf("  failure report: %s\n", report);

    /* Verify the failure was emitted into the ring. */
    ari_lifecycle_event_t out[ARI_OBS_RING_SIZE];
    int n = ari_obs_get_recent(ctx, out, ARI_OBS_RING_SIZE);
    int found_fail = 0;
    int i;
    for (i = 0; i < n; i++)
        if (out[i].type == ARI_EVT_VALIDATION_FAIL) { found_fail = 1; break; }
    CHECK(found_fail, "VALIDATION_FAIL event emitted to ring on health failure");

    ari_obs_destroy(ctx);
}

/* ══════════════════════════════════════════════════════════════════════════ */
/* RESULT AND EVENT NAMES                                                     */
/* ══════════════════════════════════════════════════════════════════════════ */

static void test_result_names(void) {
    CHECK(strcmp(ari_valid_result_name(ARI_VALID_OK), "OK") == 0,
          "result name: OK");
    CHECK(strcmp(ari_valid_result_name(ARI_VALID_ERR_DIMENSION_MISMATCH),
                 "DIMENSION_MISMATCH") == 0,
          "result name: DIMENSION_MISMATCH");
    CHECK(strcmp(ari_valid_result_name(ARI_VALID_ERR_MODEL_MISMATCH),
                 "MODEL_MISMATCH") == 0,
          "result name: MODEL_MISMATCH");
    CHECK(ari_valid_result_name((ari_valid_result_t)9999) != NULL,
          "unknown result code: non-NULL name");

    CHECK(strcmp(ari_obs_event_name(ARI_EVT_MODULE_INIT), "MODULE_INIT") == 0,
          "event name: MODULE_INIT");
    CHECK(strcmp(ari_obs_event_name(ARI_EVT_DIMENSION_MISMATCH),
                 "DIMENSION_MISMATCH") == 0,
          "event name: DIMENSION_MISMATCH");
    CHECK(strcmp(ari_obs_event_name(ARI_EVT_VALIDATION_FAIL),
                 "VALIDATION_FAIL") == 0,
          "event name: VALIDATION_FAIL");
    CHECK(ari_obs_event_name((ari_event_type_t)9999) != NULL,
          "unknown event type: non-NULL name");
}

/* ── Descriptor init inline helper ──────────────────────────────────────── */
static void test_descriptor_init_helper(void) {
    ari_module_descriptor_t d;
    /* Poison the memory first. */
    unsigned char *p = (unsigned char *)&d;
    size_t i;
    for (i = 0; i < sizeof(d); i++) p[i] = 0xAB;

    ari_descriptor_init(&d, ARI_MODULE_THARAVU, "2.1.0");

    CHECK(d.magic == ARI_CONTRACT_MAGIC,        "descriptor_init sets magic");
    CHECK(d.contract_version == ARI_CONTRACT_VERSION,
          "descriptor_init sets contract_version");
    CHECK(strcmp(d.module_name, ARI_MODULE_THARAVU) == 0,
          "descriptor_init copies module_name");
    CHECK(strcmp(d.module_version, "2.1.0") == 0,
          "descriptor_init copies module_version");
    CHECK(d.vector_dimension == 0,              "descriptor_init zeros vector_dimension");
    CHECK(d.compat_flags     == 0,              "descriptor_init zeros compat_flags");
    CHECK(d._reserved[0] == 0 && d._reserved[3] == 0,
          "descriptor_init zeros reserved fields");
}

/* ══════════════════════════════════════════════════════════════════════════ */
/* ENTRY POINT                                                                */
/* ══════════════════════════════════════════════════════════════════════════ */

int main(void) {
    printf("=== test_integration_contracts ===\n\n");

    printf("-- descriptor validation --\n");
    test_descriptor_init_helper();
    test_descriptor_valid();
    test_descriptor_null_ptr();
    test_descriptor_null_report();
    test_descriptor_bad_magic();
    test_descriptor_bad_contract_version();
    test_descriptor_nonzero_reserved();

    printf("\n-- pairwise compatibility --\n");
    test_compat_matching();
    test_compat_dimension_mismatch();
    test_compat_model_mismatch();
    test_compat_no_vec_skips_dim_check();
    test_compat_dim_zero_skips_check();
    test_compat_tokenizer_mismatch();

    printf("\n-- capability validation --\n");
    test_capabilities_satisfied();
    test_capabilities_missing();

    printf("\n-- ecosystem validation --\n");
    test_ecosystem_three_modules_ok();
    test_ecosystem_null_entries_skipped();
    test_ecosystem_dim_failure();

    printf("\n-- generation tracking --\n");
    test_gen_register_and_current();
    test_gen_explicit_initial();
    test_gen_bump_monotonic();
    test_gen_handle_valid_and_stale();
    test_gen_handle_zero_init_always_stale();
    test_gen_registry_full();
    test_gen_re_register_updates();

    printf("\n-- observability --\n");
    test_obs_emit_callback();
    test_obs_get_recent_ordering();
    test_obs_ring_wrap();
    test_obs_health_ok();
    test_obs_health_fail();

    printf("\n-- names --\n");
    test_result_names();

    printf("\nResults: %d passed, %d failed\n", s_pass, s_fail);
    return (s_fail > 0) ? 1 : 0;
}
