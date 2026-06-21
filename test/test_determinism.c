/*
 * test_determinism.c — Proves the Arivular core is deterministic (Tier 2.2).
 *
 * Determinism is the engine's headline property: it is model-free, so the same
 * input under the same config MUST yield byte-identical output and identical
 * decision metadata on every run.
 *
 * This test asserts that, for each fixed input:
 *   (a) two calls on the SAME engine produce identical output bytes, and
 *   (b) a call on a FRESH engine (create -> process -> destroy -> create again)
 *       reproduces the very first run,
 * comparing the full output buffer AND the key ari_response_meta_t decision
 * fields (intent, strategy, context_score, response_confidence).
 *
 * Fixtures: test/fixtures/tiny_vocab.csv + tiny_knowledge.txt are committed
 * under the test tree. They are inert in degraded mode (the subsystems that
 * read them are stubbed) and are wired into the config only when the relevant
 * WITH_* subsystems are linked — see fixture wiring below.
 *
 * TODO (golden set): a curated domain corpus with known-correct answers needs
 * data only the maintainer has. Add it as a separate test that ingests
 * test/fixtures/ and asserts specific answers once that data exists.
 */
#include "include/arivular.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;

#define CHECK(cond, msg) do {                        \
    if (!(cond)) {                                   \
        fprintf(stderr, "FAIL: %s\n", msg);          \
        failures++;                                  \
    } else {                                         \
        printf("  PASS: %s\n", msg);                 \
    }                                                \
} while (0)

/* One captured run: return code, output bytes, decision metadata. */
typedef struct {
    int                 rc;
    char                out[4096];
    ari_response_meta_t meta;
} run_t;

static const char *INPUTS[] = {
    "Summarize the quarterly revenue report.",
    "Hello! How are you?",
    "List the steps to process an invoice.",
};
#define N_INPUTS ((int)(sizeof(INPUTS) / sizeof(INPUTS[0])))

/* Deterministic config: fixed session id removes the only request-scoped
 * source of variation (the default UUID session strategy). */
static void make_config(ari_config_t *cfg) {
    ari_config_defaults(cfg);
    cfg->log_level           = 0;                 /* errors only */
    cfg->session_id_strategy = ARI_SESSION_CALLER;
    strncpy(cfg->session_id, "determinism-fixture", sizeof(cfg->session_id) - 1);

    /* Fixture wiring: only meaningful when the ingestion/retrieval subsystems
     * are linked. In degraded mode these paths are ignored by the stubs, so the
     * test still runs and still proves core determinism. */
#if defined(ARIVULAR_WITH_SORPAYIR)
    cfg->sorpayir_csv_path  = "test/fixtures/tiny_vocab.csv";
    cfg->vocab_logical_name = "general.english";
#endif
}

static int run_once(arivular_engine_t *engine, const char *input, run_t *r) {
    memset(r, 0, sizeof(*r));
    r->rc = arivular_process(engine, input, r->out, (int)sizeof(r->out), &r->meta);
    return r->rc;
}

/* Compare two runs: output bytes + the four key decision fields. */
static void compare_runs(const run_t *a, const run_t *b, const char *label) {
    char msg[256];

    snprintf(msg, sizeof(msg), "[%s] return codes match (%d == %d)",
             label, a->rc, b->rc);
    CHECK(a->rc == b->rc, msg);

    snprintf(msg, sizeof(msg), "[%s] output bytes are identical", label);
    if (a->rc >= 0 && a->rc == b->rc) {
        CHECK(memcmp(a->out, b->out, (size_t)a->rc + 1) == 0, msg);
    } else {
        CHECK(0, msg);
    }

    snprintf(msg, sizeof(msg), "[%s] intent matches (%s == %s)",
             label, a->meta.intent, b->meta.intent);
    CHECK(strcmp(a->meta.intent, b->meta.intent) == 0, msg);

    snprintf(msg, sizeof(msg), "[%s] strategy matches (%s == %s)",
             label, a->meta.strategy, b->meta.strategy);
    CHECK(strcmp(a->meta.strategy, b->meta.strategy) == 0, msg);

    snprintf(msg, sizeof(msg), "[%s] context_score matches (%.6f == %.6f)",
             label, a->meta.context_score, b->meta.context_score);
    CHECK(a->meta.context_score == b->meta.context_score, msg);

    snprintf(msg, sizeof(msg), "[%s] response_confidence matches (%.6f == %.6f)",
             label, a->meta.response_confidence, b->meta.response_confidence);
    CHECK(a->meta.response_confidence == b->meta.response_confidence, msg);
}

int main(void) {
    printf("=== test_determinism: model-free core is reproducible ===\n");

    ari_config_t cfg;
    make_config(&cfg);

    /* ── Pass 1: same engine, two calls per input ──────────────────────────── */
    arivular_engine_t *engine = arivular_create(&cfg);
    if (!engine) {
        fprintf(stderr, "FAIL: arivular_create() returned NULL: %s\n",
                arivular_last_error());
        return 1;
    }

    run_t first[N_INPUTS];   /* keep run-1 results for the cross-engine check */
    for (int i = 0; i < N_INPUTS; i++) {
        run_t a, b;
        printf("--- input %d: \"%s\"\n", i, INPUTS[i]);
        run_once(engine, INPUTS[i], &a);
        run_once(engine, INPUTS[i], &b);
        compare_runs(&a, &b, "same-engine");
        first[i] = a;
    }
    arivular_destroy(engine);

    /* ── Pass 2: fresh engine reproduces the first run exactly ─────────────── */
    /* (one-engine-per-process constraint: the first engine is destroyed above) */
    engine = arivular_create(&cfg);
    if (!engine) {
        fprintf(stderr, "FAIL: re-create returned NULL: %s\n",
                arivular_last_error());
        return 1;
    }
    for (int i = 0; i < N_INPUTS; i++) {
        run_t c;
        run_once(engine, INPUTS[i], &c);
        compare_runs(&first[i], &c, "cross-engine");
    }
    arivular_destroy(engine);

    if (failures == 0) {
        printf("=== determinism test passed ===\n");
        return 0;
    }
    fprintf(stderr, "=== %d determinism assertion(s) FAILED ===\n", failures);
    return 1;
}
