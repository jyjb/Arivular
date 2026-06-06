# ARIVULAR CLI — TRAIN MODE DIRECTIVE
## For Claude Code
## File: Z:\._repos\ARIVULAR\test\sample\ari_cli.c
## Grounded in: actual ari_cli.c source (read 2026-05-31)

---

## WHAT CHANGES

Add `train` subcommand to `ari_cli.c` with four modes:
- `vocabulary` — builds .ovoc via SORPAYIR
- `knowledge`  — builds _knowledge.ogph via SORPAYIR
- `semantic`   — builds _semantic.ogph via SORPAYIR
- `context`    — ingests .odat+.ovec via POROOL

The `-o db.table` logical base name drives the output path.
The train mode appends the correct suffix.
All paths resolve from `knowledge.root` in `arivular.ocfg`.

No new config files. No tharavu.sxp. No porool.ocfg.
`arivular.ocfg` is the single config — already read by
`configure_from_ocfg()` which calls `tde_set_base_path`.

---

## SUFFIX RULE

```
train vocabulary  -o db.table → knowledge/db/table.ovoc
train knowledge   -o db.table → knowledge/db/table_knowledge.ogph
train semantic    -o db.table → knowledge/db/table_semantic.ogph
train context     -f file     → knowledge/db/table.odat + .ovec
                  --db db
                  --table table
```

---

## INSPECT BEFORE CHANGING

```powershell
Get-Content Z:\._repos\ARIVULAR\test\sample\ari_cli.c |
  Select-String -Pattern "main|train|subcommand|argc|argv" |
  Select-Object -First 30
```

Read the existing `main()` structure. Confirm where to add the
`train` subcommand check alongside existing flags.

---

## STEP 1 — ADD SORPAYIR AND POROOL HEADERS

At the top of `ari_cli.c`, after existing includes, add:

```c
#ifdef ARIVULAR_WITH_SORPAYIR
#  include "sorpayir.h"
#endif
#ifdef ARIVULAR_WITH_POROOL
#  include "porool.h"
#endif
```

---

## STEP 2 — ADD cmd_train() FUNCTION

Add before `main()`:

```c
/* ── cmd_train ───────────────────────────────────────────────────────────
 * Unified training interface for knowledge/, semantic/, vocabulary/,
 * and context/ corpus operations.
 *
 * Usage:
 *   arivular train vocabulary -i <vocab.csv> -o <db.table>
 *   arivular train knowledge  -j <domain.json> -o <db.table>
 *   arivular train semantic   -j <domain.json> -o <db.table>
 *   arivular train context    -f <file> --db <db> --table <table>
 *                              [--concept <c>] [--tags <t>]
 *                              [--importance high|medium|low]
 *
 * All output paths resolve from knowledge.root in arivular.ocfg.
 * Suffix rule:
 *   vocabulary → db/table.ovoc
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
    const char *base = tde_get_base_path();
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
        uint32_t wc = sorpayir_word_count(stats_ctx);
        sorpayir_shutdown(stats_ctx);

        printf("vocabulary: wrote %s (%u words)\n", out_path, wc);
        return 0;
#else
        fprintf(stderr, "arivular train vocabulary: "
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
        "  modes: vocabulary | knowledge | semantic | context\n", mode);
    return 1;
}
```

---

## STEP 3 — ADD stats AND inspect COMMANDS

Add before `main()`:

```c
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

    const char *base = tde_get_base_path();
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
        printf("words:  %u\n", sorpayir_word_count(ctx));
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
```

---

## STEP 4 — WIRE INTO main()

In `main()`, before the existing flag parsing loop, add:

```c
/* Train / stats / inspect subcommands — checked before REPL */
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
```

---

## STEP 5 — UPDATE CMakeLists.txt

Add compile gates for SORPAYIR and POROOL in the CLI target:

```cmake
option(ARIVULAR_WITH_SORPAYIR "Enable SORPAYIR in CLI train mode" OFF)
option(ARIVULAR_WITH_POROOL   "Enable POROOL in CLI train mode"   OFF)

if(ARIVULAR_WITH_SORPAYIR)
    target_compile_definitions(arivular_cli PRIVATE ARIVULAR_WITH_SORPAYIR)
    target_link_libraries(arivular_cli PRIVATE sorpayir)
    target_include_directories(arivular_cli PRIVATE
        "${CMAKE_SOURCE_DIR}/../../SORPAYIR/src/include")
endif()

if(ARIVULAR_WITH_POROOL)
    target_compile_definitions(arivular_cli PRIVATE ARIVULAR_WITH_POROOL)
    target_link_libraries(arivular_cli PRIVATE porool)
    target_include_directories(arivular_cli PRIVATE
        "${CMAKE_SOURCE_DIR}/../../Porool/src/include")
endif()
```

Rebuild with both gates ON:
```batch
cmake -B build -DCMAKE_BUILD_TYPE=Release ^
  -DARIVULAR_WITH_SORPAYIR=ON ^
  -DARIVULAR_WITH_POROOL=ON ^
  [existing gates...]
cmake --build build --config Release
```

---

## VERIFICATION

```powershell
cd Z:\._repos\ARIVULAR\build

# Vocabulary
.\arivular.exe train vocabulary `
  -i Z:\._repos\Thiraviyan\data\training\rpa_vocabulary.csv `
  -o general.english -V

Test-Path "knowledge\general\english.ovoc"
# Must: True

.\arivular.exe stats -v general.english
# Must: words > 0

# Knowledge graph
.\arivular.exe train knowledge `
  -j Z:\._repos\Thiraviyan\data\training\knowledge_graph\rpa_domain_v2.json `
  -o general.english -V

Test-Path "knowledge\general\english_knowledge.ogph"
# Must: True

.\arivular.exe stats -g general.english
# Must: nodes > 0, edges > 0

# Semantic graph
.\arivular.exe train semantic `
  -j Z:\._repos\Thiraviyan\data\training\knowledge_graph\rpa_domain_v2.json `
  -o general.english -V

Test-Path "knowledge\general\english_semantic.ogph"
# Must: True

# Context ingest
.\arivular.exe train context `
  -f <AP_DOCX_PATH> `
  --db finance --table apinvoiceprocessing `
  --concept ap_invoice_processing `
  --tags "accounts-payable,invoice,vendor,payment" `
  --importance high

Test-Path "knowledge\finance\apinvoiceprocessing.odat"
Test-Path "knowledge\finance\apinvoiceprocessing.ovec"
# Both must: True
```

---

## MANDATORY COMPLETION

Append to CHANGELOG.log:
```
=====================================
DATE: <today>
DIRECTIVE: arivular_cli train mode
STATUS: COMPLETE
NEW COMMANDS:
  arivular train vocabulary -i <csv> -o <db.table>
  arivular train knowledge  -j <json> -o <db.table>
  arivular train semantic   -j <json> -o <db.table>
  arivular train context    -f <file> --db <db> --table <table>
  arivular stats -v <db.table>
  arivular stats -g <db.table>
SUFFIX RULE:
  vocabulary → db/table.ovoc
  knowledge  → db/table_knowledge.ogph
  semantic   → db/table_semantic.ogph
  context    → db/table.odat + .ovec
BASE PATH: from arivular.ocfg knowledge.root via configure_from_ocfg
GATES: ARIVULAR_WITH_SORPAYIR, ARIVULAR_WITH_POROOL added to CMakeLists
=====================================
```

Update ARIVULAR.sexp — add train subcommand to cli section.
