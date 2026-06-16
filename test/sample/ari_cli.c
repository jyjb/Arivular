/*
 * ari_cli.c — Interactive CLI for the Arivular cognitive engine.
 *
 * Usage:
 *   ari_cli [OPTIONS]
 *
 * Options:
 *   --log <0-4>          Log level: 0=ERROR 1=WARN 2=INFO 3=DEBUG 4=TRACE
 *   --kanippu   <path>   Path to KANIPPU.dll for text transformation
 *   --top-k     <n>      Context chunks to retrieve (default 5)
 *   --min-score <f>      Minimum chunk score threshold (default 0.10)
 *   --no-meta            Suppress per-query metadata
 *   --machine            Machine mode: no banner/prompt, meta as (ari:meta ...)
 *   --input <path>       Read structured (ari:input ...) S-expression from file
 *   --input -            Read structured (ari:input ...) S-expression from stdin
 *
 * REPL commands (prefix with colon):
 *   :help  :?            Show available commands
 *   :stats               Print cumulative stats
 *   :meta                Toggle metadata display
 *   :log <0-4>           Change log level at runtime
 *   :health              Cross-module health check + recent log entries
 *   :monitor [N]         Show last N log ring entries (default 20)
 *   :config              Show current engine configuration
 *   :new                 Destroy and recreate engine (reset session)
 *   :quit  :exit  :q     Exit
 */
#include "../../src/include/arivular.h"
#include "../../src/include/logger.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#ifdef _WIN32
#  include <io.h>
#  include <windows.h>
#  define IS_TTY() (_isatty(_fileno(stdin)))
#else
#  include <unistd.h>
#  include <sys/stat.h>
#  define IS_TTY() (isatty(fileno(stdin)))
#endif

/* THARAVU and SLispManager — available when linked via cmake (ARIVULAR_WITH_THARAVU/SLM) */
#ifdef ARIVULAR_WITH_THARAVU
#  include "tharavu_dll.h"
#endif
#ifdef ARIVULAR_WITH_SLM
#  include "slispmanager.h"
#endif
#ifdef ARIVULAR_WITH_SORPAYIR
#  include "sorpayir.h"
#endif
#ifdef ARIVULAR_WITH_POROOL
#  include "porool.h"
#endif

/* ── Constants ───────────────────────────────────────────────────────────── */
#define OUT_BUF  32768
#define LINE_BUF 65536
#define PROMPT   "ari> "

#define DEFAULT_OCFG_NAME    "arivular.ocfg"
#define DEFAULT_OCFG_CONTENT \
    "(arivular-config\n" \
    "  (knowledge\n" \
    "    (root      \"./knowledge\")\n" \
    "    (dim       64)\n" \
    "    (hash_cap  131072)\n" \
    "    (vocab     \"general\"))\n" \
    "  (retrieval\n" \
    "    (top_k     10)\n" \
    "    (min_score 0.10)\n" \
    "    (max_chars 8000)\n" \
    "    (target    \"ALL\"))\n" \
    "  (graphs\n" \
    "    (knowledge  \"general.english_knowledge\")\n" \
    "    (semantics  \"general.english_semantic\"))\n" \
    "  (kannippu\n" \
    "    (heads       4)\n" \
    "    (head_dim    16)\n" \
    "    (max_seq_len 512)\n" \
    "    (arena_mb    2))\n" \
    "  (pipeline\n" \
    "    (session_strategy  \"uuid\")\n" \
    "    (max_output_chars  16384)\n" \
    "    (log_level         1)))\n"

static void get_exe_dir(char *out, size_t cap) {
#ifdef _WIN32
    GetModuleFileNameA(NULL, out, (DWORD)cap);
    char *last = strrchr(out, '\\');
    if (last) *(last + 1) = '\0';
#else
    ssize_t n = readlink("/proc/self/exe", out, cap - 1);
    if (n > 0) { out[n] = '\0'; char *last = strrchr(out, '/');
                 if (last) *(last + 1) = '\0'; }
    else { strcpy(out, "./"); }
#endif
}

static void ensure_default_ocfg(const char *ocfg_path,
                                  const char *default_content) {
    FILE *f = fopen(ocfg_path, "r");
    if (f) { fclose(f); return; }
    f = fopen(ocfg_path, "w");
    if (!f) { fprintf(stderr, "warning: could not create %s\n", ocfg_path); return; }
    fputs(default_content, f);
    fclose(f);
    fprintf(stderr, "Created default config: %s\n", ocfg_path);
}

/*
 * Read arivular.ocfg, configure THARAVU (tde_set_base_path / tde_set_dim /
 * tde_set_hash_cap), and populate *cfg with explicit values.
 * Complies with DLL-values-only directive: DLLs never read config files.
 */
static void configure_from_ocfg(const char *ocfg_path, ari_config_t *cfg) {
#if defined(ARIVULAR_WITH_THARAVU) && defined(ARIVULAR_WITH_SLM)
    slm_node_t *ocfg = slm_load(ocfg_path);
    if (!ocfg) {
        fprintf(stderr, "warning: could not parse %s — using defaults\n", ocfg_path);
        tde_set_base_path("./knowledge");
        tde_set_dim(64);
        tde_set_hash_cap(131072);
        return;
    }

    /* Static buffers — cfg string pointers must outlive slm_free(ocfg). */
    static char s_base_path  [512];
    static char s_vocab_name [128];
    static char s_ctx_target [64];
    static char s_avp_graph  [256];

    /* Configure THARAVU from (knowledge ...) section */
    slm_node_t *know = slm_find(ocfg, "knowledge");
    if (know) {
        s_base_path[0] = '\0';
        slm_resolve_path(ocfg, slm_attr(know, "root"), s_base_path, sizeof(s_base_path));
        if (!s_base_path[0]) strncpy(s_base_path, "./knowledge", sizeof(s_base_path)-1);
        tde_set_base_path(s_base_path);
        tde_set_dim((uint32_t)slm_attr_i(know, "dim", 64));
        tde_set_hash_cap((uint32_t)slm_attr_i(know, "hash_cap", 131072));
        const char *vn = slm_attr(know, "vocab");
        if (vn) { strncpy(s_vocab_name, vn, sizeof(s_vocab_name)-1); cfg->vocab_logical_name = s_vocab_name; }
    } else {
        tde_set_base_path("./knowledge");
        tde_set_dim(64);
        tde_set_hash_cap(131072);
    }

    /* Retrieval settings */
    slm_node_t *ret = slm_find(ocfg, "retrieval");
    if (ret) {
        int tk = (int)slm_attr_i(ret, "top_k", 0);
        if (tk > 0) cfg->ctx_top_k = tk;
        float ms = (float)slm_attr_f(ret, "min_score", 0.0);
        if (ms > 0.0f) cfg->ctx_min_score = ms;
        int mc = (int)slm_attr_i(ret, "max_chars", 0);
        if (mc > 0) cfg->ctx_max_chars = mc;
        const char *tgt = slm_attr(ret, "target");
        if (tgt) { strncpy(s_ctx_target, tgt, sizeof(s_ctx_target)-1); cfg->context_target = s_ctx_target; }
    }

    /* ARIVUPOROOL domain graph */
    slm_node_t *graphs = slm_find(ocfg, "graphs");
    if (graphs) {
        const char *gr = slm_attr(graphs, "knowledge");
        if (gr && gr[0]) {
            strncpy(s_avp_graph, gr, sizeof(s_avp_graph) - 1);
            cfg->avp_domain_graph = s_avp_graph;
        }
    }

    /* Pipeline settings */
    slm_node_t *pipe = slm_find(ocfg, "pipeline");
    if (pipe) {
        int moc = (int)slm_attr_i(pipe, "max_output_chars", 0);
        if (moc > 0) cfg->max_output_chars = moc;
    }

    /* KANNIPPU transformer config */
    slm_node_t *kn = slm_find(ocfg, "kannippu");
    if (kn) {
        int h = (int)slm_attr_i(kn, "heads", 0);
        if (h > 0) cfg->kn_heads = h;
        int hd = (int)slm_attr_i(kn, "head_dim", 0);
        if (hd > 0) cfg->kn_head_dim = hd;
        int msl = (int)slm_attr_i(kn, "max_seq_len", 0);
        if (msl > 0) cfg->kn_max_seq_len = msl;
    }

    slm_free(ocfg);
    fprintf(stderr, "[ocfg] loaded: %s\n", ocfg_path);
#else
    (void)ocfg_path;
    (void)cfg;
#  ifdef ARIVULAR_WITH_THARAVU
    tde_set_base_path("./knowledge");
    tde_set_dim(64);
    tde_set_hash_cap(131072);
#  endif
#endif
}

/* ── CLI state ───────────────────────────────────────────────────────────── */
static int s_show_meta    = 1;
static int s_tty          = 0;
static int s_machine_mode = 0;

/* ── Step name table ─────────────────────────────────────────────────────── */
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

/* ── Print per-query metadata as S-expression (machine mode) ────────────── */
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
           "  :health            Cross-module health check + recent log entries\n"
           "  :monitor [N]       Show last N log ring entries (default 20)\n"
           "  :config            Show current engine configuration\n"
           "  :new               Destroy and recreate engine (reset session)\n"
           "  :quit  :exit  :q   Exit\n"
           "\n"
           "Flags: --machine emits metadata as (ari:meta ...) S-expression\n"
           "       --input <path|-> one-shot structured (ari:input ...) mode\n"
           "\n",
           s_show_meta ? "ON" : "OFF");
}

/* ── Print log ring entries ──────────────────────────────────────────────── */
static void print_log_ring(int max_entries) {
    ari_log_entry_t entries[64];
    int n = ari_log_ring_read(entries, max_entries < 64 ? max_entries : 64);
    if (n == 0) { printf("  (log ring empty)\n"); return; }
    for (int i = 0; i < n; i++) {
        const char *lvl = ari_log_level_str(entries[i].level);
        printf("  [%5s][%-12s] %s\n", lvl, entries[i].module, entries[i].message);
    }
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

/* ── slm_attr_or_str: extract string content from a (tag value) section node ─
 * Skips the tag-name head element to get the actual value.                    */
#ifdef ARIVULAR_WITH_SLM
static const char *slm_attr_or_str(slm_node_t *section_node) {
    if (!section_node) return NULL;
    slm_node_t *head  = slm_first_child(section_node); /* tag name — skip */
    if (!head) return NULL;
    slm_node_t *child = slm_next(head);                /* actual value    */
    if (!child) return NULL;
    if (slm_type(child) == SLM_STRING || slm_type(child) == SLM_SYMBOL ||
        slm_type(child) == SLM_NUMBER)
        return slm_value(child);
    return slm_to_string(child); /* nested S-expression; caller must free */
}

static char *read_file_str(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    if (size <= 0) { fclose(f); return NULL; }
    char *buf = (char *)malloc((size_t)(size + 1));
    if (!buf) { fclose(f); return NULL; }
    size_t rd = fread(buf, 1, (size_t)size, f);
    fclose(f);
    buf[rd] = '\0';
    return buf;
}

static char *read_stdin_str(void) {
    size_t cap = 4096, len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) return NULL;
    int c;
    while ((c = fgetc(stdin)) != EOF) {
        if (len + 1 >= cap) {
            cap *= 2;
            char *nb = (char *)realloc(buf, cap);
            if (!nb) { free(buf); return NULL; }
            buf = nb;
        }
        buf[len++] = (char)c;
    }
    buf[len] = '\0';
    return buf;
}
#endif /* ARIVULAR_WITH_SLM */

/* ── cmd_train ───────────────────────────────────────────────────────────
 * Unified training interface for knowledge/, semantic/, vocabulary/,
 * and context/ corpus operations.
 *
 * Usage:
 *   arivular train vocabulary -i <vocab.csv> -o <db.table>
 *   arivular train graphs     -j <domain.json> -o <db.table>
 *   arivular train knowledge  -j <domain.json> -o <db.table>
 *   arivular train semantic   -j <domain.json> -o <db.table>
 *   arivular train context    -f <file> --db <db> --table <table>
 *                              [--concept <c>] [--tags <t>]
 *                              [--importance high|medium|low]
 *
 * All output paths resolve from knowledge.root in arivular.ocfg.
 * Suffix rule:
 *   vocabulary → db/table.ovoc
 *   graphs     → db/table_knowledge.ogph + db/table_semantic.ogph (single pass)
 *   knowledge  → db/table_knowledge.ogph
 *   semantic   → db/table_semantic.ogph
 *   context    → db/table.odat + db/table.ovec
 * ─────────────────────────────────────────────────────────────────────── */
static int cmd_train(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr,
            "Usage:\n"
            "  arivular train vocabulary -i <vocab.csv> -o <db.table>\n"
            "  arivular train graphs     -j <domain.json> -o <db.table>\n"
            "  arivular train knowledge  -j <domain.json> -o <db.table>\n"
            "  arivular train semantic   -j <domain.json> -o <db.table>\n"
            "  arivular train context    -f <file> --db <db> --table <table>\n"
            "                            [--concept <c>] [--tags <t>]\n"
            "                            [--importance high|medium|low]\n"
            "                            [--related <r>] [--section <s>]\n"
            "                            [--type <t>]\n");
        return 1;
    }

    const char *mode = argv[2];  /* vocabulary | knowledge | semantic | context */

    /* ── Parse common flags ─────────────────────────────────────────── */
    const char *input_csv  = NULL;  /* -i */
    const char *input_json = NULL;  /* -j */
    const char *input_file = NULL;  /* -f */
    const char *output     = NULL;  /* -o db.table */
    const char *db         = NULL;  /* --db */
    const char *table      = NULL;  /* --table */
    const char *concept    = NULL;
    const char *section    = NULL;
    const char *type       = NULL;
    const char *tags       = NULL;
    const char *importance = "medium";
    const char *related    = NULL;
    int         dim        = 64;
    int         verbose    = 0;

    for (int i = 3; i < argc; i++) {
        if      (!strcmp(argv[i], "-i")           && i+1<argc) input_csv  = argv[++i];
        else if (!strcmp(argv[i], "-j")           && i+1<argc) input_json = argv[++i];
        else if (!strcmp(argv[i], "-f")           && i+1<argc) input_file = argv[++i];
        else if (!strcmp(argv[i], "-o")           && i+1<argc) output     = argv[++i];
        else if (!strcmp(argv[i], "--db")         && i+1<argc) db         = argv[++i];
        else if (!strcmp(argv[i], "--table")      && i+1<argc) table      = argv[++i];
        else if (!strcmp(argv[i], "--concept")    && i+1<argc) concept    = argv[++i];
        else if (!strcmp(argv[i], "--section")    && i+1<argc) section    = argv[++i];
        else if (!strcmp(argv[i], "--type")       && i+1<argc) type       = argv[++i];
        else if (!strcmp(argv[i], "--tags")       && i+1<argc) tags       = argv[++i];
        else if (!strcmp(argv[i], "--importance") && i+1<argc) importance = argv[++i];
        else if (!strcmp(argv[i], "--related")    && i+1<argc) related    = argv[++i];
        else if (!strcmp(argv[i], "-d")           && i+1<argc) dim        = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-V"))                       verbose    = 1;
        else {
            fprintf(stderr, "arivular train: unknown option '%s'\n", argv[i]);
            return 1;
        }
    }

    /* ── Resolve output path from base_path + logical name ─────────── */
    /* tde_set_base_path() already called by configure_from_ocfg()      */
#ifdef ARIVULAR_WITH_THARAVU
    const char *base = tde_get_base_path();
#else
    const char *base = NULL;
#endif
    if (!base || !base[0]) base = "./knowledge";

    /* Parse db.table from -o argument */
    char out_db[128]    = "";
    char out_table[128] = "";

    if (output) {
        const char *dot = strchr(output, '.');
        if (!dot || dot == output) {
            fprintf(stderr, "arivular train: -o must be db.table format\n");
            return 1;
        }
        int dlen = (int)(dot - output);
        if (dlen >= (int)sizeof(out_db)) {
            fprintf(stderr, "arivular train: db name too long\n");
            return 1;
        }
        memcpy(out_db, output, (size_t)dlen);
        out_db[dlen] = '\0';
        strncpy(out_table, dot + 1, sizeof(out_table) - 1);
    }

    /* Build output file path: base/db/table[_suffix].ext */
    char out_path[1024];

    /* ── VOCABULARY mode ──────────────────────────────────────────── */
    if (!strcmp(mode, "vocabulary")) {
        if (!input_csv || !output) {
            fprintf(stderr,
                "arivular train vocabulary: -i <vocab.csv> -o <db.table> required\n");
            return 1;
        }
#ifdef ARIVULAR_WITH_SORPAYIR
        /* Output: base/db/table.ovoc */
        snprintf(out_path, sizeof(out_path),
                 "%s/%s/%s.ovoc", base, out_db, out_table);

        /* Ensure output directory exists */
        char dir[1024];
        snprintf(dir, sizeof(dir), "%s/%s", base, out_db);
        /* platform mkdir — create if not exists */
#ifdef _WIN32
        CreateDirectoryA(dir, NULL);
#else
        mkdir(dir, 0755);
#endif

        SorpayirConfig scfg = {0};
        scfg.vector_dim = (uint16_t)dim;
        scfg.nudge_alpha = 0.2f;
        scfg.log_level = verbose ? 3 : 1;

        SorpayirCtx *ctx = sorpayir_init(&scfg);
        if (!ctx) {
            fprintf(stderr, "arivular train vocabulary: sorpayir init failed\n");
            return 1;
        }

        /* Load existing if present */
        sorpayir_load_ovoc(ctx, out_path, NULL);

        int rc = sorpayir_ingest_csv(ctx, input_csv);
        if (rc < 0) {
            fprintf(stderr, "arivular train vocabulary: ingest failed (%d)\n", rc);
            sorpayir_shutdown(ctx);
            return 1;
        }

        rc = sorpayir_write_ovoc(ctx, out_path);
        sorpayir_shutdown(ctx);

        if (rc < 0) {
            fprintf(stderr, "arivular train vocabulary: write failed (%d)\n", rc);
            return 1;
        }

        /* Stats */
        SorpayirCtx *stats_ctx = sorpayir_init(&scfg);
        sorpayir_load_ovoc(stats_ctx, out_path, NULL);
        uint32_t wc = sorpayir_vocab_count(stats_ctx);
        sorpayir_shutdown(stats_ctx);

        printf("vocabulary: wrote %s (%u words)\n", out_path, wc);
        return 0;
#else
        fprintf(stderr, "arivular train vocabulary: "
                "ARIVULAR_WITH_SORPAYIR not enabled\n");
        return 1;
#endif
    }

    /* ── GRAPHS mode (single-pass: writes both _knowledge and _semantic) ── */
    if (!strcmp(mode, "graphs")) {
        if (!input_json || !output) {
            fprintf(stderr,
                "arivular train graphs: -j <domain.json> -o <db.table> required\n");
            return 1;
        }
#ifdef ARIVULAR_WITH_SORPAYIR
        char dir[1024];
        snprintf(dir, sizeof(dir), "%s/%s", base, out_db);
#ifdef _WIN32
        CreateDirectoryA(dir, NULL);
#else
        mkdir(dir, 0755);
#endif

        SorpayirConfig scfg = {0};
        scfg.vector_dim  = (uint16_t)dim;
        scfg.nudge_alpha = 0.2f;
        scfg.log_level   = verbose ? 3 : 1;

        SorpayirCtx *ctx = sorpayir_init(&scfg);
        if (!ctx) {
            fprintf(stderr, "arivular train graphs: sorpayir init failed\n");
            return 1;
        }

        int rc = sorpayir_ingest_concepts_json(ctx, input_json);
        if (rc < 0) {
            fprintf(stderr, "arivular train graphs: json ingest failed (%d)\n", rc);
            sorpayir_shutdown(ctx);
            return 1;
        }

        char kpath[1024], spath[1024];
        snprintf(kpath, sizeof(kpath),
                 "%s/%s/%s_knowledge.ogph", base, out_db, out_table);
        snprintf(spath, sizeof(spath),
                 "%s/%s/%s_semantic.ogph",  base, out_db, out_table);

        rc = sorpayir_write_ogph(ctx, kpath);
        if (rc < 0) {
            fprintf(stderr, "arivular train graphs: knowledge write failed (%d)\n", rc);
            sorpayir_shutdown(ctx);
            return 1;
        }

        rc = sorpayir_write_ogph(ctx, spath);
        sorpayir_shutdown(ctx);
        if (rc < 0) {
            fprintf(stderr, "arivular train graphs: semantic write failed (%d)\n", rc);
            return 1;
        }

        printf("graphs: wrote %s\n"
               "        wrote %s\n", kpath, spath);
        return 0;
#else
        fprintf(stderr, "arivular train graphs: "
                "ARIVULAR_WITH_SORPAYIR not enabled\n");
        return 1;
#endif
    }

    /* ── KNOWLEDGE mode ───────────────────────────────────────────── */
    if (!strcmp(mode, "knowledge")) {
        if (!input_json || !output) {
            fprintf(stderr,
                "arivular train knowledge: -j <domain.json> -o <db.table> required\n");
            return 1;
        }
#ifdef ARIVULAR_WITH_SORPAYIR
        /* Output: base/db/table_knowledge.ogph */
        snprintf(out_path, sizeof(out_path),
                 "%s/%s/%s_knowledge.ogph", base, out_db, out_table);

        char dir[1024];
        snprintf(dir, sizeof(dir), "%s/%s", base, out_db);
#ifdef _WIN32
        CreateDirectoryA(dir, NULL);
#else
        mkdir(dir, 0755);
#endif

        SorpayirConfig scfg = {0};
        scfg.vector_dim  = (uint16_t)dim;
        scfg.nudge_alpha = 0.2f;
        scfg.log_level   = verbose ? 3 : 1;

        SorpayirCtx *ctx = sorpayir_init(&scfg);
        if (!ctx) {
            fprintf(stderr, "arivular train knowledge: sorpayir init failed\n");
            return 1;
        }

        int rc = sorpayir_ingest_concepts_json(ctx, input_json);
        if (rc < 0) {
            fprintf(stderr, "arivular train knowledge: json ingest failed (%d)\n", rc);
            sorpayir_shutdown(ctx);
            return 1;
        }

        rc = sorpayir_write_ogph(ctx, out_path);
        sorpayir_shutdown(ctx);

        if (rc < 0) {
            fprintf(stderr, "arivular train knowledge: write failed (%d)\n", rc);
            return 1;
        }

        printf("knowledge: wrote %s\n", out_path);
        return 0;
#else
        fprintf(stderr, "arivular train knowledge: "
                "ARIVULAR_WITH_SORPAYIR not enabled\n");
        return 1;
#endif
    }

    /* ── SEMANTIC mode ────────────────────────────────────────────── */
    if (!strcmp(mode, "semantic")) {
        if (!input_json || !output) {
            fprintf(stderr,
                "arivular train semantic: -j <domain.json> -o <db.table> required\n");
            return 1;
        }
#ifdef ARIVULAR_WITH_SORPAYIR
        /* Output: base/db/table_semantic.ogph */
        snprintf(out_path, sizeof(out_path),
                 "%s/%s/%s_semantic.ogph", base, out_db, out_table);

        char dir[1024];
        snprintf(dir, sizeof(dir), "%s/%s", base, out_db);
#ifdef _WIN32
        CreateDirectoryA(dir, NULL);
#else
        mkdir(dir, 0755);
#endif

        SorpayirConfig scfg = {0};
        scfg.vector_dim  = (uint16_t)dim;
        scfg.nudge_alpha = 0.2f;
        scfg.log_level   = verbose ? 3 : 1;

        SorpayirCtx *ctx = sorpayir_init(&scfg);
        if (!ctx) {
            fprintf(stderr, "arivular train semantic: sorpayir init failed\n");
            return 1;
        }

        int rc = sorpayir_ingest_concepts_json(ctx, input_json);
        if (rc < 0) {
            fprintf(stderr, "arivular train semantic: json ingest failed (%d)\n", rc);
            sorpayir_shutdown(ctx);
            return 1;
        }

        rc = sorpayir_write_ogph(ctx, out_path);
        sorpayir_shutdown(ctx);

        if (rc < 0) {
            fprintf(stderr, "arivular train semantic: write failed (%d)\n", rc);
            return 1;
        }

        printf("semantic: wrote %s\n", out_path);
        return 0;
#else
        fprintf(stderr, "arivular train semantic: "
                "ARIVULAR_WITH_SORPAYIR not enabled\n");
        return 1;
#endif
    }

    /* ── CONTEXT mode ─────────────────────────────────────────────── */
    if (!strcmp(mode, "context")) {
        if (!input_file || !db || !table) {
            fprintf(stderr,
                "arivular train context: "
                "-f <file> --db <db> --table <table> required\n");
            return 1;
        }
#ifdef ARIVULAR_WITH_POROOL
        /* SORKUVAI must be initialised before porool_create so chunk embeddings
         * are computed with the correct vocabulary vectors.
         * "general.english" matches POROOL's hardcoded vocab_name default. */
        arivular_init_embedding("general.english");

        porool_config_t pcfg;
        porool_config_defaults(&pcfg);
        porool_t *p = porool_create(&pcfg);
        if (!p) {
            fprintf(stderr, "arivular train context: porool init failed\n");
            return 1;
        }

        ChunkMeta meta = {0};
        meta.concept    = concept;
        meta.section    = section    ? section    : "domain_knowledge";
        meta.type       = type       ? type       : "domain_knowledge";
        meta.tags       = tags;
        meta.importance = importance ? importance : "medium";
        meta.related_concepts = related;

        int rc = porool_ingest_with_meta(p, input_file, db, table, &meta);
        porool_destroy(p);

        if (rc < 0) {
            fprintf(stderr, "arivular train context: ingest failed (%d)\n", rc);
            return 1;
        }
        if (rc == 1) {
            printf("context: %s already ingested into %s.%s — skipped\n",
                   input_file, db, table);
            return 0;
        }

        printf("context: ingested %s into %s.%s\n", input_file, db, table);
        return 0;
#else
        fprintf(stderr, "arivular train context: "
                "ARIVULAR_WITH_POROOL not enabled\n");
        return 1;
#endif
    }

    fprintf(stderr,
        "arivular train: unknown mode '%s'\n"
        "  modes: vocabulary | graphs | knowledge | semantic | context\n", mode);
    return 1;
}

static int cmd_stats(int argc, char **argv)
{
    /* arivular stats -v db.table   → vocab stats
       arivular stats -g db.table   → graph stats  */
    const char *vocab_name = NULL;
    const char *graph_name = NULL;

    for (int i = 2; i < argc; i++) {
        if      (!strcmp(argv[i], "-v") && i+1<argc) vocab_name = argv[++i];
        else if (!strcmp(argv[i], "-g") && i+1<argc) graph_name = argv[++i];
    }

#ifdef ARIVULAR_WITH_THARAVU
    const char *base = tde_get_base_path();
#else
    const char *base = NULL;
#endif
    if (!base || !base[0]) base = "./knowledge";

    if (vocab_name) {
        /* Parse db.table → base/db/table.ovoc */
        char path[1024];
        const char *dot = strchr(vocab_name, '.');
        if (!dot) { fprintf(stderr, "stats: -v must be db.table\n"); return 1; }
        char db[128], tbl[128];
        int dlen = (int)(dot - vocab_name);
        memcpy(db, vocab_name, dlen); db[dlen] = '\0';
        strncpy(tbl, dot+1, sizeof(tbl)-1);
        snprintf(path, sizeof(path), "%s/%s/%s.ovoc", base, db, tbl);

#ifdef ARIVULAR_WITH_SORPAYIR
        SorpayirConfig scfg = {0}; scfg.vector_dim = 64;
        SorpayirCtx *ctx = sorpayir_init(&scfg);
        sorpayir_load_ovoc(ctx, path, NULL);
        printf("vocab:  %s\n", path);
        printf("words:  %u\n", sorpayir_vocab_count(ctx));
        sorpayir_shutdown(ctx);
#endif
        return 0;
    }

    if (graph_name) {
        /* Parse db.table → inspect suffix variants */
        const char *dot = strchr(graph_name, '.');
        if (!dot) { fprintf(stderr, "stats: -g must be db.table\n"); return 1; }
        char db[128], tbl[128];
        int dlen = (int)(dot - graph_name);
        memcpy(db, graph_name, dlen); db[dlen] = '\0';
        strncpy(tbl, dot+1, sizeof(tbl)-1);

        /* Try _knowledge then _semantic then bare */
        const char *suffixes[] = { "_knowledge", "_semantic", "" };
        for (int s = 0; s < 3; s++) {
            char path[1024];
            snprintf(path, sizeof(path),
                     "%s/%s/%s%s.ogph", base, db, tbl, suffixes[s]);
#ifdef ARIVULAR_WITH_SORPAYIR
            SorpayirConfig scfg = {0}; scfg.vector_dim = 64;
            SorpayirCtx *ctx = sorpayir_init(&scfg);
            uint32_t nc = 0, ec = 0;
            if (sorpayir_load_ogph(ctx, path, NULL) == 0) {
                nc = sorpayir_graph_node_count(ctx);
                ec = sorpayir_graph_edge_count(ctx);
                printf("graph:  %s\n", path);
                printf("nodes:  %u\n", nc);
                printf("edges:  %u\n", ec);
            }
            sorpayir_shutdown(ctx);
#endif
        }
        return 0;
    }

    fprintf(stderr, "arivular stats: -v db.table | -g db.table\n");
    return 1;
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
    cfg.log_level         = ARI_LOG_WARN;

    /* ── Resolve exe directory and default ocfg path ─────────────────── */
    char exe_dir[512];
    get_exe_dir(exe_dir, sizeof(exe_dir));
    char default_ocfg_path[512];
    snprintf(default_ocfg_path, sizeof(default_ocfg_path),
             "%s%s", exe_dir, DEFAULT_OCFG_NAME);
    const char *ocfg_path  = default_ocfg_path;
    const char *input_path = NULL;   /* --input path.sexp or "-" */

    /* Train / stats subcommands — checked before REPL */
    if (argc >= 2) {
        if (!strcmp(argv[1], "train")) {
            /* configure_from_ocfg must run first to set tde_set_base_path */
            ensure_default_ocfg(default_ocfg_path, DEFAULT_OCFG_CONTENT);
            configure_from_ocfg(default_ocfg_path, &cfg);
            return cmd_train(argc, argv);
        }
        if (!strcmp(argv[1], "stats")) {
            ensure_default_ocfg(default_ocfg_path, DEFAULT_OCFG_CONTENT);
            configure_from_ocfg(default_ocfg_path, &cfg);
            return cmd_stats(argc, argv);
        }
    }

    /* ── Parse flags ──────────────────────────────────────────────────── */
    for (int i = 1; i < argc; i++) {
        int consumed = 0;
        int   iv = 0;
        float fv = 0.0f;
        const char *sv = NULL;

        if (parse_int_arg  (argc, argv, i, "--log",       &iv)) { cfg.log_level     = iv; consumed = 2; }
        if (parse_int_arg  (argc, argv, i, "--top-k",     &iv)) { cfg.ctx_top_k     = iv; consumed = 2; }
        if (parse_float_arg(argc, argv, i, "--min-score", &fv)) { cfg.ctx_min_score  = fv; consumed = 2; }
        if (parse_str_arg  (argc, argv, i, "--ocfg",      &sv)) { ocfg_path          = sv; consumed = 2; }
        if (parse_str_arg  (argc, argv, i, "--kanippu",   &sv)) { cfg.kanippu_path   = sv; consumed = 2; }
        if (parse_str_arg  (argc, argv, i, "--input",     &sv)) { input_path         = sv; consumed = 2; }
        if (strcmp(argv[i], "--no-meta") == 0)                  { s_show_meta = 0;         consumed = 1; }
        if (strcmp(argv[i], "--machine") == 0)                  { s_machine_mode = 1;
                                                                   s_show_meta = 1;         consumed = 1; }

        if (consumed == 0) {
            fprintf(stderr, "Unknown option: %s\n"
                            "Run without arguments and type :help for usage.\n", argv[i]);
            return 1;
        }
        if (consumed == 2) i++;
    }

    s_tty = IS_TTY();

    /* ── Create default ocfg if missing, then configure THARAVU + engine ── */
    ensure_default_ocfg(ocfg_path, DEFAULT_OCFG_CONTENT);
    configure_from_ocfg(ocfg_path, &cfg);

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

    /* ── --input: structured (ari:input ...) one-shot mode ───────────── */
#if defined(ARIVULAR_WITH_SLM)
    if (input_path) {
        char *raw_sexp = (strcmp(input_path, "-") == 0)
                         ? read_stdin_str()
                         : read_file_str(input_path);
        if (!raw_sexp) {
            fprintf(stderr, "error: failed to read input: %s\n", input_path);
            arivular_destroy(engine);
            return 1;
        }

        slm_node_t *inp = slm_parse(raw_sexp);
        free(raw_sexp);
        if (!inp) {
            fprintf(stderr, "error: failed to parse (ari:input ...) S-expression\n");
            arivular_destroy(engine);
            return 1;
        }

        slm_node_t *sys_node  = slm_find(inp, "system-prompt");
        slm_node_t *usr_node  = slm_find(inp, "user-prompt");
        slm_node_t *plan_node = slm_find(inp, "plan");
        slm_node_t *prev_node = slm_find(inp, "previous-steps");
        slm_node_t *pctx_node = slm_find(inp, "process-context");
        slm_node_t *rctx_node = slm_find(inp, "rag-context");
        slm_node_t *doc_node  = slm_find(inp, "document-data");

        const char *sys_str  = slm_attr_or_str(sys_node);
        const char *usr_str  = slm_attr_or_str(usr_node);
        const char *plan_str = slm_attr_or_str(plan_node);
        const char *prev_str = slm_attr_or_str(prev_node);
        const char *pctx_str = slm_attr_or_str(pctx_node);
        const char *rctx_str = slm_attr_or_str(rctx_node);
        const char *doc_str  = slm_attr_or_str(doc_node);

        char out_buf[OUT_BUF];
        ari_response_meta_t meta;
        int rc = arivular_process_structured(engine,
            sys_str, usr_str, plan_str, prev_str, pctx_str,
            rctx_str, doc_str, doc_str ? (int)strlen(doc_str) : 0,
            NULL, /* tools — ari_cli supplies no tool catalog */
            out_buf, (int)sizeof(out_buf), &meta);

        slm_free(inp);

        if (rc < 0) {
            fprintf(stderr, "Error (%d): %s\n", rc, arivular_last_error());
            arivular_destroy(engine);
            return 1;
        }

        printf("%s\n", out_buf);
        if (s_show_meta) {
            if (s_machine_mode) print_meta_sexp(&meta);
            else                print_meta(&meta);
        }

        arivular_destroy(engine);
        return 0;
    }
#else
    if (input_path) {
        fprintf(stderr, "error: --input requires ARIVULAR_WITH_SLM\n");
        arivular_destroy(engine);
        return 1;
    }
#endif /* ARIVULAR_WITH_SLM */

    /* ── REPL ─────────────────────────────────────────────────────────── */
    char line[LINE_BUF];
    char output[OUT_BUF];

    for (;;) {
        if (s_tty && !s_machine_mode) {
            printf(PROMPT);
            fflush(stdout);
        }

        if (!fgets(line, sizeof(line), stdin)) break;
        trim_nl(line);
        char *input = strip_bom(line);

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
                    arivular_destroy(engine);
                    engine = arivular_create(&cfg);
                    if (!engine) {
                        fprintf(stderr, "Fatal: engine re-init failed: %s\n",
                                arivular_last_error());
                        return 1;
                    }
                    printf("Log level set to %d.\n", level);
                }

            } else if (strcmp(cmd, "health") == 0) {
                char report[512];
                int hrc = arivular_health_check(engine, report, sizeof(report));
                printf("  health : %s\n", hrc == 0 ? "OK" : "DEGRADED");
                printf("  report : %s\n", report[0] ? report : "(none)");
                printf("  --- recent log ---\n");
                print_log_ring(10);

            } else if (strncmp(cmd, "monitor", 7) == 0) {
                int n = 20;
                if (cmd[7] == ' ' && cmd[8] != '\0') n = atoi(cmd + 8);
                if (n < 1 || n > 64) n = 20;
                printf("  --- last %d log entries ---\n", n);
                print_log_ring(n);

            } else if (strcmp(cmd, "config") == 0) {
                printf("  tharavu  : %s\n",
#ifdef ARIVULAR_WITH_THARAVU
                       tde_get_base_path() ? tde_get_base_path() : "(not set)"
#else
                       "(not linked)"
#endif
                );
                printf("  log      : %d\n", cfg.log_level);
                printf("  vocab    : %s\n", cfg.vocab_logical_name ? cfg.vocab_logical_name : "(default)");
                printf("  kanippu  : %s\n", cfg.kanippu_path ? cfg.kanippu_path : "(auto)");
                printf("  top-k    : %d\n", cfg.ctx_top_k);
                printf("  min-score: %.2f\n", cfg.ctx_min_score);
                printf("  machine  : %s\n", s_machine_mode ? "yes" : "no");

            } else if (strcmp(cmd, "new") == 0) {
                arivular_destroy(engine);
                ari_log_ring_clear();
                engine = arivular_create(&cfg);
                if (!engine) {
                    fprintf(stderr, "Fatal: engine re-init failed: %s\n",
                            arivular_last_error());
                    return 1;
                }
                printf("Engine reset — new session started.\n");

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
