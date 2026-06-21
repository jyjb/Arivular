/*
 * test_smoke.c — Minimal lifecycle smoke test (Work Order Tier 2.3).
 *
 * Proves the public API works end-to-end in degraded mode (no WITH_* subsystem
 * libraries linked):
 *
 *   ari_config_defaults() -> arivular_create() -> arivular_process()
 *     -> assert non-negative return + populated ari_response_meta_t
 *     -> arivular_destroy()
 *
 * Must pass with the plain `make`/CMake build (no sibling repos present).
 */
#include "include/arivular.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;

#define ASSERT(cond, msg) do {                       \
    if (!(cond)) {                                   \
        fprintf(stderr, "FAIL: %s\n", msg);          \
        failures++;                                  \
    } else {                                         \
        printf("  PASS: %s\n", msg);                 \
    }                                                \
} while (0)

int main(void) {
    printf("=== test_smoke: engine lifecycle (degraded mode) ===\n");

    ari_config_t cfg;
    ari_config_defaults(&cfg);
    cfg.log_level = 0;   /* errors only — keep test output clean */

    arivular_engine_t *engine = arivular_create(&cfg);
    ASSERT(engine != NULL, "arivular_create() returns a non-NULL engine");
    if (!engine) {
        fprintf(stderr, "  last_error: %s\n", arivular_last_error());
        fprintf(stderr, "=== smoke test FAILED (no engine) ===\n");
        return 1;
    }

    char                out[2048];
    ari_response_meta_t meta;
    memset(out, 0, sizeof(out));
    memset(&meta, 0, sizeof(meta));

    int rc = arivular_process(engine,
                              "Summarize the quarterly revenue report.",
                              out, (int)sizeof(out), &meta);

    printf("  rc=%d output=\"%.80s%s\"\n",
           rc, out, (rc > 80 ? "..." : ""));
    printf("  meta: lang=%s intent=%s strategy=%s conf=%.2f chars=%d\n",
           meta.lang_code, meta.intent, meta.strategy,
           meta.response_confidence, meta.response_chars);

    ASSERT(rc >= 0, "arivular_process() returns a non-negative byte count");
    ASSERT(rc == meta.response_chars, "return value equals meta.response_chars");
    ASSERT(out[0] != '\0', "output buffer is populated");
    ASSERT(meta.lang_code[0] != '\0', "meta.lang_code is populated");
    ASSERT(meta.intent[0]    != '\0', "meta.intent is populated");
    ASSERT(meta.strategy[0]  != '\0', "meta.strategy is populated");
    ASSERT(meta.response_chars > 0,   "meta.response_chars is positive");

    arivular_destroy(engine);
    printf("  engine destroyed\n");

    if (failures == 0) {
        printf("=== smoke test passed ===\n");
        return 0;
    }
    fprintf(stderr, "=== %d smoke assertion(s) FAILED ===\n", failures);
    return 1;
}
