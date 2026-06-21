/*
 * test_reasoning.c — Unit tests for intent classification and strategy
 * selection.  No external DLL dependencies required.
 */
#include "../src/include/reasoning_engine.h"
#include "../src/include/context_coordinator.h"
#include <string.h>
#include <stdio.h>

static int s_pass = 0, s_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { s_pass++; printf("[PASS] %s\n", (msg)); } \
    else       { s_fail++; printf("[FAIL] %s  (line %d)\n", (msg), __LINE__); } \
} while (0)

/* ── Helpers ─────────────────────────────────────────────────────────────── */
static ari_reasoning_t *make_engine(void) {
    ari_reasoning_t *r = ari_reasoning_create();
    ari_reasoning_init(r);
    return r;
}

static ari_intent_t classify(ari_reasoning_t *r, const char *text) {
    float conf;
    return ari_reasoning_classify_intent(r, text, "en", &conf);
}

/* ── Intent tests ────────────────────────────────────────────────────────── */
static void test_question_words(void) {
    ari_reasoning_t *r = make_engine();
    CHECK(classify(r, "what is machine learning?") == ARI_INTENT_QUESTION,
          "what → question");
    CHECK(classify(r, "how does it work?")          == ARI_INTENT_QUESTION,
          "how → question");
    CHECK(classify(r, "why is the sky blue?")        == ARI_INTENT_QUESTION,
          "why → question");
    CHECK(classify(r, "when was it built?")          == ARI_INTENT_QUESTION,
          "when → question");
    CHECK(classify(r, "who invented the telephone?") == ARI_INTENT_QUESTION,
          "who → question");
    CHECK(classify(r, "where is Paris?")             == ARI_INTENT_QUESTION,
          "where → question");
    ari_reasoning_destroy(r);
}

static void test_trailing_question_mark(void) {
    ari_reasoning_t *r = make_engine();
    CHECK(classify(r, "Is this correct?") == ARI_INTENT_QUESTION,
          "trailing ? → question");
    ari_reasoning_destroy(r);
}

static void test_commands(void) {
    ari_reasoning_t *r = make_engine();
    CHECK(classify(r, "find me a recipe")       == ARI_INTENT_COMMAND, "find → command");
    CHECK(classify(r, "list all categories")    == ARI_INTENT_COMMAND, "list → command");
    CHECK(classify(r, "create a new document")  == ARI_INTENT_COMMAND, "create → command");
    CHECK(classify(r, "generate a summary")     == ARI_INTENT_COMMAND, "generate → command");
    ari_reasoning_destroy(r);
}

static void test_greetings(void) {
    ari_reasoning_t *r = make_engine();
    CHECK(classify(r, "hello")      == ARI_INTENT_GREETING, "hello → greeting");
    CHECK(classify(r, "hi there")   == ARI_INTENT_GREETING, "hi → greeting");
    CHECK(classify(r, "hey!")       == ARI_INTENT_GREETING, "hey → greeting");
    CHECK(classify(r, "vanakkam")   == ARI_INTENT_GREETING, "vanakkam → greeting");
    CHECK(classify(r, "namaste")    == ARI_INTENT_GREETING, "namaste → greeting");
    CHECK(classify(r, "bonjour")    == ARI_INTENT_GREETING, "bonjour → greeting");
    CHECK(classify(r, "hola amigo") == ARI_INTENT_GREETING, "hola → greeting");
    ari_reasoning_destroy(r);
}

static void test_confirm(void) {
    ari_reasoning_t *r = make_engine();
    CHECK(classify(r, "yes please")  == ARI_INTENT_CONFIRM, "yes → confirm");
    CHECK(classify(r, "no thank you")== ARI_INTENT_CONFIRM, "no → confirm");
    ari_reasoning_destroy(r);
}

static void test_clarify(void) {
    ari_reasoning_t *r = make_engine();
    CHECK(classify(r, "please explain this concept") == ARI_INTENT_CLARIFY,
          "explain → clarify");
    CHECK(classify(r, "define neural network")       == ARI_INTENT_CLARIFY,
          "define → clarify");
    ari_reasoning_destroy(r);
}

/* ── Strategy tests ──────────────────────────────────────────────────────── */
static void test_strategy_direct_greeting(void) {
    ari_reasoning_t *r = make_engine();
    ari_strategy_t s = ari_reasoning_select_strategy(
        r, ARI_INTENT_GREETING, 0.9f, 0.0f, 0.0f);
    CHECK(s == ARI_STRATEGY_DIRECT, "greeting → direct strategy");
    ari_reasoning_destroy(r);
}

static void test_strategy_retrieval(void) {
    ari_reasoning_t *r = make_engine();
    ari_strategy_t s = ari_reasoning_select_strategy(
        r, ARI_INTENT_QUESTION, 0.85f, 0.70f, 0.60f);
    CHECK(s == ARI_STRATEGY_RETRIEVAL, "good context → retrieval");
    ari_reasoning_destroy(r);
}

static void test_strategy_hybrid(void) {
    ari_reasoning_t *r = make_engine();
    ari_strategy_t s = ari_reasoning_select_strategy(
        r, ARI_INTENT_QUESTION, 0.70f, 0.35f, 0.25f);
    CHECK(s == ARI_STRATEGY_HYBRID, "medium context → hybrid");
    ari_reasoning_destroy(r);
}

static void test_strategy_escalate(void) {
    ari_reasoning_t *r = make_engine();
    ari_strategy_t s = ari_reasoning_select_strategy(
        r, ARI_INTENT_QUESTION, 0.80f, 0.0f, 0.0f);
    CHECK(s == ARI_STRATEGY_ESCALATE, "no context + question → escalate");
    ari_reasoning_destroy(r);
}

/* ── Full analyze test ───────────────────────────────────────────────────── */
static void test_analyze(void) {
    ari_reasoning_t *r = make_engine();

    /* Null context (no retrieval). */
    ari_reasoning_result_t result;
    int rc = ari_reasoning_analyze(r, "hello", "en", NULL, &result);
    CHECK(rc == 0,                              "analyze: rc==0");
    CHECK(result.intent == ARI_INTENT_GREETING, "analyze: intent=greeting");
    CHECK(result.strategy == ARI_STRATEGY_DIRECT, "analyze: strategy=direct");
    CHECK(result.intent_label[0] != '\0',       "analyze: intent_label set");
    CHECK(result.strategy_label[0] != '\0',     "analyze: strategy_label set");

    ari_reasoning_destroy(r);
}

/* ── Name functions ──────────────────────────────────────────────────────── */
static void test_name_functions(void) {
    CHECK(strcmp(ari_intent_name(ARI_INTENT_UNKNOWN),   "unknown")   == 0, "name unknown");
    CHECK(strcmp(ari_intent_name(ARI_INTENT_QUESTION),  "question")  == 0, "name question");
    CHECK(strcmp(ari_intent_name(ARI_INTENT_GREETING),  "greeting")  == 0, "name greeting");
    CHECK(strcmp(ari_strategy_name(ARI_STRATEGY_RETRIEVAL), "retrieval") == 0, "strat retrieval");
    CHECK(strcmp(ari_strategy_name(ARI_STRATEGY_DIRECT),    "direct")    == 0, "strat direct");
    CHECK(strcmp(ari_strategy_name(ARI_STRATEGY_ESCALATE),  "escalate")  == 0, "strat escalate");
}

/* ── Entry point ─────────────────────────────────────────────────────────── */
int main(void) {
    printf("=== test_reasoning ===\n");

    test_question_words();
    test_trailing_question_mark();
    test_commands();
    test_greetings();
    test_confirm();
    test_clarify();
    test_strategy_direct_greeting();
    test_strategy_retrieval();
    test_strategy_hybrid();
    test_strategy_escalate();
    test_analyze();
    test_name_functions();

    printf("\nResults: %d passed, %d failed\n", s_pass, s_fail);
    return (s_fail > 0) ? 1 : 0;
}
