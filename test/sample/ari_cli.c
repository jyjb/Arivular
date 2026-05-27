/*
 * ari_cli.c — Interactive CLI for the Arivular cognitive engine.
 *
 * Usage:
 *   ari_cli [OPTIONS]
 *
 * Options:
 *   --log <0-4>          Log level: 0=ERROR 1=WARN 2=INFO 3=DEBUG 4=TRACE
 *   --vocab-ini <path>   Path to tharavu.ini for Sorkuvai vocabulary
 *   --ctx-ini   <path>   Path to porool.ini for context retrieval
 *   --kanippu   <path>   Path to KANIPPU.dll for text transformation
 *   --top-k     <n>      Context chunks to retrieve (default 5)
 *   --min-score <f>      Minimum chunk score threshold (default 0.10)
 *   --no-meta            Suppress per-query metadata
 *   --machine            Machine mode: no banner/prompt, meta as (ari:meta ...)
 *
 * REPL commands (prefix with colon):
 *   :help  :?            Show available commands
 *   :stats               Print cumulative stats
 *   :meta                Toggle metadata display
 *   :log <0-4>           Change log level at runtime
 *   :quit  :exit  :q     Exit
 */
#include "../../src/include/arivular.h"
#include "../../src/include/logger.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#  include <io.h>
#  include <windows.h>
#  define IS_TTY() (_isatty(_fileno(stdin)))
#else
#  include <unistd.h>
#  define IS_TTY() (isatty(fileno(stdin)))
#endif

/* ── Constants ───────────────────────────────────────────────────────────── */
#define OUT_BUF  4096
#define LINE_BUF 1024
#define PROMPT   "ari> "

/* ── CLI state ───────────────────────────────────────────────────────────── */
static int s_show_meta    = 1;
static int s_tty          = 0;
static int s_machine_mode = 0;  /* --machine: no banner/prompt, meta as S-expr */

/* ── Step name table (matches ARI_STEP_* order) ──────────────────────────── */
static const char *STEP_NAMES[7] = {
    "LangDet", "Transform", "Vocab", "CtxRet", "Reason", "Plan", "Generate"
};

/* ── Print per-query metadata (human-readable) ───────────────────────────── */
static void print_meta(const ari_response_meta_t *m) {
    printf("  lang     : %s / %s  (conf %.2f)\n",
           m->lang_code, m->script, m->lang_confidence);
    printf("  intent   : %-14s  strategy : %s\n",
           m->intent, m->strategy);
    printf("  context  : %d chunk(s)  top=%.3f  retrieval=%s\n",
           m->context_chunks, m->context_score,
           m->used_retrieval ? "yes" : "no");
    printf("  response : %d chars  conf=%.2f\n",
           m->response_chars, m->response_confidence);
    printf("  latency  : %ld μs total\n", m->total_us);
    printf("             ");
    for (int i = 0; i < 7; i++)
        printf("%s=%ldμs%s", STEP_NAMES[i], m->step_us[i],
               i < 6 ? "  " : "\n");
}

/* ── Print per-query metadata as S-expression (machine mode, R003/R001) ─── */
static void print_meta_sexp(const ari_response_meta_t *m) {
    printf("(ari:meta"
           " (lang %s) (script %s) (lang-conf %.2f)"
           " (intent %s) (strategy %s)"
           " (ctx-chunks %d) (ctx-top %.3f) (retrieval %s)"
           " (resp-chars %d) (resp-conf %.2f)"
           " (latency-us %ld)"
           " (steps",
           m->lang_code, m->script, m->lang_confidence,
           m->intent, m->strategy,
           m->context_chunks, m->context_score,
           m->used_retrieval ? "yes" : "no",
           m->response_chars, m->response_confidence,
           m->total_us);
    for (int i = 0; i < 7; i++)
        printf(" (%s %ld)", STEP_NAMES[i], m->step_us[i]);
    printf("))\n");
}

/* ── Print the help text ─────────────────────────────────────────────────── */
static void print_help(void) {
    printf("Arivular interactive CLI — type any UTF-8 text to query the engine.\n"
           "\n"
           "Commands:\n"
           "  :help  :?          This help\n"
           "  :stats             Cumulative request stats\n"
           "  :meta              Toggle metadata display (currently %s)\n"
           "  :log <0-4>         Change log level (0=ERROR … 4=TRACE)\n"
           "  :quit  :exit  :q   Exit\n"
           "\n"
           "Flags: --machine emits metadata as (ari:meta ...) S-expression\n"
           "\n",
           s_show_meta ? "ON" : "OFF");
}

/* ── Trim trailing newline / CR ──────────────────────────────────────────── */
static void trim_nl(char *s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n-1] == '\n' || s[n-1] == '\r'))
        s[--n] = '\0';
}

/* ── Strip UTF-8 BOM (EF BB BF) from the start of a line ────────────────── */
static char *strip_bom(char *s) {
    if ((unsigned char)s[0] == 0xEF &&
        (unsigned char)s[1] == 0xBB &&
        (unsigned char)s[2] == 0xBF)
        return s + 3;
    return s;
}

/* ── Parse a simple --flag value command line ────────────────────────────── */
static int parse_int_arg(int argc, char **argv, int i, const char *flag, int *out) {
    if (strcmp(argv[i], flag) == 0 && i + 1 < argc) {
        *out = atoi(argv[i + 1]);
        return 1;
    }
    return 0;
}
static int parse_float_arg(int argc, char **argv, int i, const char *flag, float *out) {
    if (strcmp(argv[i], flag) == 0 && i + 1 < argc) {
        *out = (float)atof(argv[i + 1]);
        return 1;
    }
    return 0;
}
static int parse_str_arg(int argc, char **argv, int i, const char *flag, const char **out) {
    if (strcmp(argv[i], flag) == 0 && i + 1 < argc) {
        *out = argv[i + 1];
        return 1;
    }
    return 0;
}

/* ── Entry point ─────────────────────────────────────────────────────────── */
int main(int argc, char **argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif

    /* ── Default config ───────────────────────────────────────────────── */
    ari_config_t cfg;
    ari_config_defaults(&cfg);
    cfg.log_level         = ARI_LOG_WARN;   /* quiet by default */
    cfg.tharavu_ini_path    = "tharavu.ini";
    cfg.context_ini_path  = "porool.ini";

    /* ── Parse flags ──────────────────────────────────────────────────── */
    for (int i = 1; i < argc; i++) {
        int consumed = 0;
        int   iv = 0;
        float fv = 0.0f;
        const char *sv = NULL;

        if (parse_int_arg  (argc, argv, i, "--log",       &iv)) { cfg.log_level    = iv; consumed = 2; }
        if (parse_int_arg  (argc, argv, i, "--top-k",     &iv)) { cfg.ctx_top_k    = iv; consumed = 2; }
        if (parse_float_arg(argc, argv, i, "--min-score", &fv)) { cfg.ctx_min_score = fv; consumed = 2; }
        if (parse_str_arg  (argc, argv, i, "--vocab-ini", &sv)) { cfg.tharavu_ini_path    = sv; consumed = 2; }
        if (parse_str_arg  (argc, argv, i, "--ctx-ini",   &sv)) { cfg.context_ini_path  = sv; consumed = 2; }
        if (parse_str_arg  (argc, argv, i, "--kanippu",   &sv)) { cfg.kanippu_path      = sv; consumed = 2; }
        if (strcmp(argv[i], "--no-meta") == 0)                  { s_show_meta = 0;        consumed = 1; }
        if (strcmp(argv[i], "--machine") == 0)                  { s_machine_mode = 1;
                                                                   s_show_meta = 1;        consumed = 1; }

        if (consumed == 0) {
            fprintf(stderr, "Unknown option: %s\n"
                            "Run without arguments and type :help for usage.\n", argv[i]);
            return 1;
        }
        if (consumed == 2) i++;   /* skip the value token */
    }

    s_tty = IS_TTY();

    /* ── Banner ───────────────────────────────────────────────────────── */
    if (s_tty && !s_machine_mode) {
        printf("Arivular %s — interactive CLI\n", arivular_version());
        printf("Type :help for commands, :quit to exit.\n\n");
    }

    /* ── Create engine ────────────────────────────────────────────────── */
    arivular_engine_t *engine = arivular_create(&cfg);
    if (!engine) {
        fprintf(stderr, "Fatal: engine creation failed: %s\n",
                arivular_last_error());
        return 1;
    }

    /* ── REPL ─────────────────────────────────────────────────────────── */
    char line[LINE_BUF];
    char output[OUT_BUF];

    for (;;) {
        if (s_tty && !s_machine_mode) {
            printf(PROMPT);
            fflush(stdout);
        }

        if (!fgets(line, sizeof(line), stdin)) break;  /* EOF */
        trim_nl(line);
        char *input = strip_bom(line);

        /* skip blank lines */
        if (input[0] == '\0') continue;

        /* ── Commands ────────────────────────────────────────────────── */
        if (input[0] == ':') {
            const char *cmd = input + 1;

            if (strcmp(cmd, "quit") == 0 || strcmp(cmd, "exit") == 0 ||
                strcmp(cmd, "q")    == 0) {
                break;

            } else if (strcmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) {
                print_help();

            } else if (strcmp(cmd, "meta") == 0) {
                s_show_meta = !s_show_meta;
                printf("Metadata display: %s\n", s_show_meta ? "ON" : "OFF");

            } else if (strcmp(cmd, "stats") == 0) {
                long   total = 0;
                double avg   = 0.0;
                arivular_get_stats(engine, &total, &avg);
                printf("  requests : %ld\n", total);
                printf("  avg lat  : %.1f μs  (%.3f ms)\n", avg, avg / 1000.0);

            } else if (strncmp(cmd, "log ", 4) == 0) {
                int level = atoi(cmd + 4);
                if (level < 0 || level > 4) {
                    fprintf(stderr, "Log level must be 0-4.\n");
                } else {
                    cfg.log_level = level;
                    /* Re-create the engine so the new level takes effect.
                     * Stats are lost; this is a debug tool — acceptable. */
                    arivular_destroy(engine);
                    engine = arivular_create(&cfg);
                    if (!engine) {
                        fprintf(stderr, "Fatal: engine re-init failed: %s\n",
                                arivular_last_error());
                        return 1;
                    }
                    printf("Log level set to %d.\n", level);
                }

            } else {
                fprintf(stderr, "Unknown command: %s  (type :help)\n", input);
            }
            continue;
        }

        /* ── Query ───────────────────────────────────────────────────── */
        ari_response_meta_t meta;
        int n = arivular_process(engine, input, output, sizeof(output), &meta);

        if (n < 0) {
            fprintf(stderr, "Error (%d): %s\n", n, arivular_last_error());
        } else {
            printf("%s\n", output);
            if (s_show_meta) {
                if (s_machine_mode)
                    print_meta_sexp(&meta);
                else
                    print_meta(&meta);
            }
        }

        if (s_tty && s_show_meta && !s_machine_mode) printf("\n");
    }

    /* ── Teardown ─────────────────────────────────────────────────────── */
    arivular_destroy(engine);
    if (s_tty) printf("Bye.\n");
    return 0;
}
