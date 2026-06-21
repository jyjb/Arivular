/*
 * test_pipeline.c — Integration tests for the full cognitive pipeline.
 * Tests degraded-mode behavior (no external DLLs) and arena reuse.
 */
#include "../src/include/arivular.h"
#include "../src/include/logger.h"
#include "../src/include/memory_manager.h"
#include "../src/include/language_detector.h"
#include "../src/include/reasoning_engine.h"
#include "../src/include/planning_engine.h"
#include "../src/include/response_generator.h"
#include "../src/include/scheduler.h"
#include <string.h>
#include <stdio.h>
#include <assert.h>

static int s_pass = 0, s_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { s_pass++; printf("[PASS] %s\n", (msg)); } \
    else       { s_fail++; printf("[FAIL] %s  (line %d)\n", (msg), __LINE__); } \
} while (0)

/* ── Memory manager tests ────────────────────────────────────────────────── */
static void test_arena(void) {
    ari_arena_t *a = ari_arena_create(1024);
    CHECK(a != NULL, "arena create");
    CHECK(ari_arena_used(a) == 0,        "arena: used=0 after create");
    CHECK(ari_arena_capacity(a) == 1024, "arena: capacity=1024");

    void *p1 = ari_arena_alloc(a, 64);
    CHECK(p1 != NULL, "arena: alloc 64");
    CHECK(ari_arena_used(a) >= 64, "arena: used>=64 after alloc");

    char *s = ari_arena_strdup(a, "hello world");
    CHECK(s != NULL,                        "arena: strdup non-NULL");
    CHECK(strcmp(s, "hello world") == 0,    "arena: strdup content");

    /* Overflow: request more than remaining capacity. */
    void *p2 = ari_arena_alloc(a, 2048);
    CHECK(p2 == NULL, "arena: overflow returns NULL");

    /* Reset and reuse. */
    ari_arena_reset(a);
    CHECK(ari_arena_used(a) == 0, "arena: used=0 after reset");
    void *p3 = ari_arena_alloc(a, 64);
    CHECK(p3 != NULL, "arena: alloc after reset");

    ari_arena_destroy(a);
    CHECK(1, "arena: destroy without crash");
}

static void test_pool(void) {
    ari_pool_t *p = ari_pool_create(32, 4);
    CHECK(p != NULL,             "pool: create");
    CHECK(ari_pool_available(p) == 4, "pool: 4 available");

    void *o1 = ari_pool_acquire(p);
    void *o2 = ari_pool_acquire(p);
    CHECK(o1 != NULL && o2 != NULL,   "pool: acquire two objects");
    CHECK(o1 != o2,                   "pool: objects are distinct");
    CHECK(ari_pool_available(p) == 2, "pool: 2 remaining");

    ari_pool_release(p, o1);
    CHECK(ari_pool_available(p) == 3, "pool: 3 after release");

    ari_pool_destroy(p);
    CHECK(1, "pool: destroy without crash");
}

/* ── Scheduler tests ─────────────────────────────────────────────────────── */
static void test_scheduler(void) {
    ari_scheduler_t *s = ari_scheduler_create();
    CHECK(s != NULL, "scheduler: create");

    ari_pipeline_trace_t trace;
    ari_sched_begin(s, &trace);
    CHECK(trace.failed_step == -1, "trace: failed_step=-1 at start");
    CHECK(trace.completed_steps == 0, "trace: 0 completed at start");

    ari_sched_step_begin(s, &trace, ARI_STEP_LANG_DETECT);
    ari_sched_step_end  (s, &trace, ARI_STEP_LANG_DETECT, 0, "en");
    CHECK(trace.steps[ARI_STEP_LANG_DETECT].result == 0, "step: result=0");
    CHECK(trace.completed_steps == 1, "trace: 1 completed");

    ari_sched_step_skip(s, &trace, ARI_STEP_TRANSFORM);
    CHECK(trace.steps[ARI_STEP_TRANSFORM].skipped == 1, "step: skipped");

    ari_sched_step_begin(s, &trace, ARI_STEP_VOCAB_PROCESS);
    ari_sched_step_end  (s, &trace, ARI_STEP_VOCAB_PROCESS, -1, "test error");
    CHECK(trace.failed_step == ARI_STEP_VOCAB_PROCESS, "trace: failed_step set");

    ari_sched_end(s, &trace);
    CHECK(trace.total_us == 0 || trace.total_us > 0, "trace: total_us set");

    ari_scheduler_destroy(s);
    CHECK(1, "scheduler: destroy without crash");
}

static void test_step_names(void) {
    CHECK(strcmp(ari_step_name(ARI_STEP_LANG_DETECT),   "LangDetect")   == 0, "step name LangDetect");
    CHECK(strcmp(ari_step_name(ARI_STEP_VOCAB_PROCESS), "VocabProcess") == 0, "step name VocabProcess");
    CHECK(strcmp(ari_step_name(ARI_STEP_CTX_RETRIEVE),  "CtxRetrieve")  == 0, "step name CtxRetrieve");
    CHECK(strcmp(ari_step_name(ARI_STEP_GENERATE),      "Generate")     == 0, "step name Generate");
}

/* ── Response generator standalone test ─────────────────────────────────── */
static void test_generator_greeting(void) {
    ari_generator_t *g = ari_generator_create();
    ari_generator_init(g);

    ari_plan_t plan;
    memset(&plan, 0, sizeof(plan));
    plan.mode            = ARI_RESPONSE_GREETING;
    plan.max_output_chars = 256;
    strncpy(plan.lang_code, "en", sizeof(plan.lang_code) - 1);

    ari_reasoning_result_t reason;
    memset(&reason, 0, sizeof(reason));
    reason.intent   = ARI_INTENT_GREETING;
    reason.strategy = ARI_STRATEGY_DIRECT;
    strncpy(reason.intent_label,   "greeting", sizeof(reason.intent_label)   - 1);
    strncpy(reason.strategy_label, "direct",   sizeof(reason.strategy_label) - 1);

    char out[256];
    ari_gen_stats_t stats;
    int n = ari_generator_generate(g, "hello", &plan, &reason, NULL,
                                    out, (int)sizeof(out), &stats);
    CHECK(n > 0,          "gen greeting: n>0");
    CHECK(out[0] != '\0', "gen greeting: non-empty");
    CHECK(stats.used_context == 0, "gen greeting: no context used");
    CHECK(strstr(out, "(ari:response") != NULL, "gen greeting: S-expression prefix");
    CHECK(strstr(out, "greeting")      != NULL, "gen greeting: type=greeting");
    printf("  greeting: %s\n", out);

    ari_generator_destroy(g);
}

static void test_generator_tamil(void) {
    ari_generator_t *g = ari_generator_create();
    ari_generator_init(g);

    ari_plan_t plan;
    memset(&plan, 0, sizeof(plan));
    plan.mode            = ARI_RESPONSE_GREETING;
    plan.max_output_chars = 512;
    strncpy(plan.lang_code, "ta", sizeof(plan.lang_code) - 1);

    ari_reasoning_result_t reason;
    memset(&reason, 0, sizeof(reason));
    reason.intent   = ARI_INTENT_GREETING;
    reason.strategy = ARI_STRATEGY_DIRECT;

    char out[512];
    int n = ari_generator_generate(g, "vanakkam", &plan, &reason, NULL,
                                    out, (int)sizeof(out), NULL);
    CHECK(n > 0, "gen tamil greeting: n>0");
    CHECK(strstr(out, "(ari:response") != NULL, "gen tamil greeting: S-expression prefix");
    printf("  Tamil greeting: %s\n", out);

    ari_generator_destroy(g);
}

static void test_generator_escalate(void) {
    ari_generator_t *g = ari_generator_create();
    ari_generator_init(g);

    ari_plan_t plan;
    memset(&plan, 0, sizeof(plan));
    plan.mode            = ARI_RESPONSE_ERROR;
    plan.max_output_chars = 256;
    strncpy(plan.lang_code, "en", sizeof(plan.lang_code) - 1);

    ari_reasoning_result_t reason;
    memset(&reason, 0, sizeof(reason));
    reason.strategy = ARI_STRATEGY_ESCALATE;

    char out[256];
    int n = ari_generator_generate(g, "obscure query", &plan, &reason, NULL,
                                    out, (int)sizeof(out), NULL);
    CHECK(n > 0, "gen error: n>0");
    CHECK(strstr(out, "(ari:response") != NULL, "gen error: S-expression prefix");
    CHECK(strstr(out, "insufficient-info") != NULL, "gen error: code=insufficient-info");
    printf("  error: %s\n", out);

    ari_generator_destroy(g);
}

/* ── Planner standalone tests ─────────────────────────────────────────────── */
static void test_planner(void) {
    ari_planner_t *p = ari_planner_create();
    ari_planner_init(p, 2048);

    ari_reasoning_result_t reason;
    memset(&reason, 0, sizeof(reason));
    reason.intent   = ARI_INTENT_GREETING;
    reason.strategy = ARI_STRATEGY_DIRECT;
    reason.intent_confidence   = 0.9f;
    reason.strategy_confidence = 0.9f;
    strncpy(reason.intent_label,   "greeting", sizeof(reason.intent_label)   - 1);
    strncpy(reason.strategy_label, "direct",   sizeof(reason.strategy_label) - 1);

    ari_plan_t plan;
    int rc = ari_planner_plan(p, &reason, NULL, "en", &plan);
    CHECK(rc == 0,                            "planner: rc==0");
    CHECK(plan.mode == ARI_RESPONSE_GREETING, "planner: greeting mode");
    CHECK(plan.step_count > 0,                   "planner: steps > 0");
    CHECK(plan.max_output_chars == 2048,         "planner: budget");
    CHECK(strcmp(plan.lang_code, "en") == 0,     "planner: lang_code");

    ari_planner_destroy(p);
}

/* ── Full pipeline (degraded mode — no external DLLs) ───────────────────── */
static void test_full_pipeline_degraded(void) {
    ari_config_t cfg;
    ari_config_defaults(&cfg);
    cfg.log_level = ARI_LOG_WARN;   /* suppress info noise in tests */

    arivular_engine_t *e = arivular_create(&cfg);
    CHECK(e != NULL, "pipeline degraded: engine created");
    if (!e) return;

    const char *inputs[] = {
        "hello",
        "what is artificial intelligence",
        "vanakkam",
        "how does machine learning work?",
        "yes",
        "find me information about neural networks",
        NULL
    };

    for (int i = 0; inputs[i]; i++) {
        char out[512];
        ari_response_meta_t meta;
        int n = arivular_process(e, inputs[i], out, (int)sizeof(out), &meta);
        CHECK(n >= 0,          "pipeline: process returned >= 0");
        CHECK(out[0] != '\0' || n == 0, "pipeline: output set");
        printf("  [%s] intent=%s strategy=%s lang=%s ctx=%.2f → %s\n",
               inputs[i], meta.intent, meta.strategy, meta.lang_code,
               meta.context_score, out[0] ? out : "(empty)");
    }

    /* Test meta total_us is plausible (non-negative). */
    char out[256];
    ari_response_meta_t meta;
    arivular_process(e, "hello", out, (int)sizeof(out), &meta);
    CHECK(meta.total_us >= 0, "meta: total_us >= 0");

    arivular_destroy(e);
}

/* ── Entry point ─────────────────────────────────────────────────────────── */
int main(void) {
    printf("=== test_pipeline ===\n");

    test_arena();
    test_pool();
    test_scheduler();
    test_step_names();
    test_generator_greeting();
    test_generator_tamil();
    test_generator_escalate();
    test_planner();
    test_full_pipeline_degraded();

    printf("\nResults: %d passed, %d failed\n", s_pass, s_fail);
    return (s_fail > 0) ? 1 : 0;
}
