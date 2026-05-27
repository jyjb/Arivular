/*
 * demo.c — Arivular cognitive engine demonstration.
 *
 * Shows:
 *   1. Basic lifecycle (create / process / destroy)
 *   2. Multilingual input (English, Tamil, French)
 *   3. Response metadata inspection
 *   4. Custom log callback
 *   5. Repeated query (arena reuse)
 *
 * Build & run:
 *   cmake -B build && cmake --build build
 *   ./build/arivular_demo
 */
#include "../../src/include/arivular.h"
#include "../../src/include/logger.h"
#include <stdio.h>
#include <string.h>

/* ── Custom log callback ─────────────────────────────────────────────────── */
static void demo_log(int level, const char *module,
                      const char *msg, void *ud) {
    (void)ud;
    static const char *lnames[] = { "ERROR", "WARN ", "INFO ", "DEBUG", "TRACE" };
    const char *lname = (level >= 0 && level <= 4) ? lnames[level] : "?????";
    printf("  [%s][%-12s] %s\n", lname, module ? module : "", msg);
}

/* ── Print a response and its metadata ──────────────────────────────────── */
static void print_result(const char *input,
                          const char *output,
                          const ari_response_meta_t *m,
                          int n) {
    printf("\n─────────────────────────────────────────────\n");
    printf("  Input    : %s\n", input);
    printf("  Output   : %s\n", (n > 0 && output[0]) ? output : "(no output)");
    if (n < 0) printf("  Error    : %s\n", arivular_last_error());
    if (m) {
        printf("  Language : %s (%s, conf=%.2f)\n",
               m->lang_code, m->script, m->lang_confidence);
        printf("  Intent   : %-12s Strategy: %s\n",
               m->intent, m->strategy);
        printf("  Context  : %d chunks, top score=%.3f\n",
               m->context_chunks, m->context_score);
        printf("  Response : %d chars, confidence=%.2f, retrieval=%s\n",
               m->response_chars, m->response_confidence,
               m->used_retrieval ? "yes" : "no");
        printf("  Latency  : %ld μs total\n", m->total_us);
        printf("             LangDet=%ldμs Transform=%ldμs Vocab=%ldμs\n",
               m->step_us[0], m->step_us[1], m->step_us[2]);
        printf("             CtxRet=%ldμs Reason=%ldμs Plan=%ldμs Gen=%ldμs\n",
               m->step_us[3], m->step_us[4], m->step_us[5], m->step_us[6]);
    }
}

/* ── Demo entry point ────────────────────────────────────────────────────── */
int main(void) {
    printf("╔══════════════════════════════════════════════╗\n");
    printf("║  Arivular %s — Cognitive Engine Demo       ║\n", arivular_version());
    printf("╚══════════════════════════════════════════════╝\n\n");

    /* ── 1. Configure the engine ──────────────────────────────────────── */
    ari_config_t cfg;
    ari_config_defaults(&cfg);
    cfg.log_level    = ARI_LOG_INFO;
    cfg.log_callback = demo_log;
    /*
     * To enable full functionality, set these paths:
     *   cfg.vocab_logical_name = "general.english";
     *   cfg.vocab_ini_path     = "path/to/tharavu.ini";
     *   cfg.context_ini_path   = "path/to/porool.ini";
     *   cfg.context_target     = "ALL";
     *   cfg.kanippu_path       = "kanippu.dll";
     *
     * In this demo we run in degraded mode (no external DLLs).
     */

    /* ── 2. Create engine ─────────────────────────────────────────────── */
    printf("Initializing engine...\n");
    arivular_engine_t *engine = arivular_create(&cfg);
    if (!engine) {
        fprintf(stderr, "Fatal: engine creation failed: %s\n",
                arivular_last_error());
        return 1;
    }
    printf("Engine created OK.\n");

    /* ── 3. Process queries ───────────────────────────────────────────── */
    char output[2048];
    ari_response_meta_t meta;

    /* English greeting */
    const char *q1 = "Hello! How are you?";
    int n1 = arivular_process(engine, q1, output, sizeof(output), &meta);
    print_result(q1, output, &meta, n1);

    /* Tamil greeting */
    const char *q2 = "வணக்கம்! உங்கள் பெயர் என்ன?";
    int n2 = arivular_process(engine, q2, output, sizeof(output), &meta);
    print_result(q2, output, &meta, n2);

    /* English question (will use retrieval in production) */
    const char *q3 = "What is machine learning and how does it work?";
    int n3 = arivular_process(engine, q3, output, sizeof(output), &meta);
    print_result(q3, output, &meta, n3);

    /* French greeting */
    const char *q4 = "Bonjour! Comment puis-je vous aider?";
    int n4 = arivular_process(engine, q4, output, sizeof(output), &meta);
    print_result(q4, output, &meta, n4);

    /* Command */
    const char *q5 = "Find all documents about neural networks";
    int n5 = arivular_process(engine, q5, output, sizeof(output), &meta);
    print_result(q5, output, &meta, n5);

    /* Confirmation */
    const char *q6 = "Yes, please proceed";
    int n6 = arivular_process(engine, q6, output, sizeof(output), &meta);
    print_result(q6, output, &meta, n6);

    /* Hindi (Devanagari) */
    const char *q7 = "नमस्ते! आप कैसे हैं?";
    int n7 = arivular_process(engine, q7, output, sizeof(output), &meta);
    print_result(q7, output, &meta, n7);

    /* Arabic */
    const char *q8 = "مرحباً! كيف حالك؟";
    int n8 = arivular_process(engine, q8, output, sizeof(output), &meta);
    print_result(q8, output, &meta, n8);

    /* ── Suppress "unused variable" warnings in degraded build ─── */
    (void)n1; (void)n2; (void)n3; (void)n4;
    (void)n5; (void)n6; (void)n7; (void)n8;

    /* ── 4. Show cumulative stats ─────────────────────────────────────── */
    long   total_req = 0;
    double avg_us    = 0.0;
    arivular_get_stats(engine, &total_req, &avg_us);
    printf("\n─────────────────────────────────────────────\n");
    printf("  Total requests   : %ld\n", total_req);
    printf("  Avg latency      : %.1f μs (%.3f ms)\n",
           avg_us, avg_us / 1000.0);
    printf("  Engine version   : %s\n", arivular_version());

    /* ── 5. Destroy engine ────────────────────────────────────────────── */
    arivular_destroy(engine);
    printf("\nEngine destroyed. Demo complete.\n");
    return 0;
}
