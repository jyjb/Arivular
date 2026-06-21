/*
 * test_cognitive_core.c — Unit tests for the Arivular engine lifecycle
 * and basic pipeline execution (standalone, no external DLL dependencies).
 */
#include "../src/include/arivular.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>

/* ── Test helpers ────────────────────────────────────────────────────────── */
static int s_pass = 0, s_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { s_pass++; printf("[PASS] %s\n", (msg)); } \
    else       { s_fail++; printf("[FAIL] %s  (line %d)\n", (msg), __LINE__); } \
} while (0)

/* ── Tests ───────────────────────────────────────────────────────────────── */

static void test_version(void) {
    CHECK(arivular_version() != NULL, "version string non-NULL");
    CHECK(arivular_version_major() == ARIVULAR_VERSION_MAJOR, "version major");
    CHECK(arivular_version_minor() == ARIVULAR_VERSION_MINOR, "version minor");
    CHECK(strstr(arivular_version(), ARIVULAR_VERSION) != NULL,
          "version string matches macro");
}

static void test_config_defaults(void) {
    ari_config_t cfg;
    ari_config_defaults(&cfg);
    CHECK(cfg.ctx_top_k        >  0, "default ctx_top_k > 0");
    CHECK(cfg.ctx_min_score    >= 0, "default ctx_min_score >= 0");
    CHECK(cfg.max_output_chars >  0, "default max_output_chars > 0");
    CHECK(cfg.log_level        >= 0, "default log_level >= 0");
}

static void test_create_destroy(void) {
    ari_config_t cfg;
    ari_config_defaults(&cfg);
    /* Build without external DLLs — expect degraded-mode engine (not NULL). */
    arivular_engine_t *e = arivular_create(&cfg);
    CHECK(e != NULL, "engine creation with defaults");
    if (e) {
        arivular_destroy(e);
        CHECK(1, "engine destroyed without crash");
    }
}

static void test_null_config_create(void) {
    arivular_engine_t *e = arivular_create(NULL);
    CHECK(e != NULL, "engine create with NULL config");
    if (e) arivular_destroy(e);
}

static void test_process_greeting(void) {
    ari_config_t cfg;
    ari_config_defaults(&cfg);
    arivular_engine_t *e = arivular_create(&cfg);
    if (!e) { printf("[SKIP] test_process_greeting: engine NULL\n"); return; }

    char out[512];
    ari_response_meta_t meta;
    int n = arivular_process(e, "hello", out, (int)sizeof(out), &meta);

    CHECK(n > 0,                    "greeting: n > 0");
    CHECK(out[0] != '\0',           "greeting: output non-empty");
    CHECK(meta.response_chars > 0,  "greeting: meta.response_chars > 0");
    CHECK(strcmp(meta.intent, "greeting") == 0 ||
          strcmp(meta.intent, "unknown")  == 0,
          "greeting: intent is greeting or unknown");
    printf("  greeting output: %s\n", out);

    arivular_destroy(e);
}

static void test_process_tamil_greeting(void) {
    ari_config_t cfg;
    ari_config_defaults(&cfg);
    arivular_engine_t *e = arivular_create(&cfg);
    if (!e) { printf("[SKIP] test_process_tamil_greeting\n"); return; }

    char out[512];
    ari_response_meta_t meta;
    int n = arivular_process(e, "vanakkam", out, (int)sizeof(out), &meta);

    CHECK(n > 0,  "tamil greeting: n > 0");
    CHECK(strcmp(meta.intent, "greeting") == 0, "tamil greeting: intent");
    printf("  Tamil greeting output: %s\n", out);

    arivular_destroy(e);
}

static void test_process_null_input(void) {
    ari_config_t cfg;
    ari_config_defaults(&cfg);
    arivular_engine_t *e = arivular_create(&cfg);
    if (!e) { printf("[SKIP] test_process_null_input\n"); return; }

    char out[64];
    int n = arivular_process(e, NULL, out, (int)sizeof(out), NULL);
    CHECK(n < 0, "null input returns error");

    int n2 = arivular_process(e, "", out, (int)sizeof(out), NULL);
    CHECK(n2 < 0, "empty input returns error");

    arivular_destroy(e);
}

static void test_process_small_buffer(void) {
    ari_config_t cfg;
    ari_config_defaults(&cfg);
    arivular_engine_t *e = arivular_create(&cfg);
    if (!e) { printf("[SKIP] test_process_small_buffer\n"); return; }

    char out[1];
    int n = arivular_process(e, "hello", out, 1, NULL);
    CHECK(n < 0, "1-byte buffer returns error");

    arivular_destroy(e);
}

static void test_stats(void) {
    ari_config_t cfg;
    ari_config_defaults(&cfg);
    arivular_engine_t *e = arivular_create(&cfg);
    if (!e) { printf("[SKIP] test_stats\n"); return; }

    char out[512];
    arivular_process(e, "hello", out, (int)sizeof(out), NULL);
    arivular_process(e, "hi",    out, (int)sizeof(out), NULL);

    long  total = 0;
    double avg  = 0.0;
    arivular_get_stats(e, &total, &avg);
    CHECK(total == 2,  "stats: 2 requests counted");
    CHECK(avg   >= 0,  "stats: avg latency >= 0");

    arivular_destroy(e);
}

/* AR-04 FIX VERIFICATION — CLARIFY path must populate full meta */
static void test_clarify_meta(void) {
    ari_config_t cfg;
    ari_config_defaults(&cfg);
    /* Force CLARIFY by setting threshold above any realistic confidence value */
    cfg.policy.clarify_intent_threshold = 0.99f;
    arivular_engine_t *e = arivular_create(&cfg);
    if (!e) { printf("[SKIP] test_clarify_meta: engine NULL\n"); return; }

    char out[512];
    ari_response_meta_t meta;
    int n = arivular_process(e, "do the thing", out, (int)sizeof(out), &meta);

    CHECK(n >= 0,                           "clarify meta: no error");
    CHECK(strcmp(meta.strategy, "clarify") == 0,
          "clarify meta: strategy == clarify");
    CHECK(meta.lang_code[0] != '\0',        "clarify meta: lang_code populated");
    CHECK(meta.response_confidence >= 0.0f, "clarify meta: response_confidence >= 0");
    CHECK(meta.total_us >= 0,               "clarify meta: total_us populated");
    /* sorporool_active: 0 in degraded mode is correct — field must be set (not garbage) */
    CHECK(meta.sorporool_active == 0 || meta.sorporool_active == 1,
          "clarify meta: sorporool_active is valid (0 or 1)");
    printf("  clarify strategy=%s lang=%s conf=%.3f sorporool=%d session=%s\n",
           meta.strategy, meta.lang_code, meta.response_confidence,
           meta.sorporool_active, meta.session_id[0] ? meta.session_id : "(none)");

    arivular_destroy(e);
}

static void test_repeated_process(void) {
    ari_config_t cfg;
    ari_config_defaults(&cfg);
    arivular_engine_t *e = arivular_create(&cfg);
    if (!e) { printf("[SKIP] test_repeated_process\n"); return; }

    /* Verify session arena reuse doesn't corrupt results. */
    char out[512];
    for (int i = 0; i < 10; i++) {
        int n = arivular_process(e, "what is machine learning", out,
                                  (int)sizeof(out), NULL);
        CHECK(n >= 0, "repeated process: no crash");
    }

    arivular_destroy(e);
}

/* ── Entry point ─────────────────────────────────────────────────────────── */
int main(void) {
    printf("=== test_cognitive_core ===\n");

    test_version();
    test_config_defaults();
    test_create_destroy();
    test_null_config_create();
    test_process_greeting();
    test_process_tamil_greeting();
    test_process_null_input();
    test_process_small_buffer();
    test_stats();
    test_repeated_process();
    test_clarify_meta();

    printf("\nResults: %d passed, %d failed\n", s_pass, s_fail);
    return (s_fail > 0) ? 1 : 0;
}
