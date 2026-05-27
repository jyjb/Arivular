/*
 * intent_keywords_init.c — Bootstrap and management tool for the reasoning
 *                           intent keyword table stored in THARAVU.
 *
 * The runtime table is reasoning/intent_keywords.odat (a THARAVU .odat file).
 * ARIVULAR reads it at startup via tde_open_odat("reasoning.intent_keywords").
 * No CSV or flat file is ever read at runtime — THARAVU is the canonical store.
 *
 * Schema: keyword (string) | intent (string) | weight (int32)
 * Valid intent values: command | question | clarify
 * Weight range: 1–10
 *
 * Usage:
 *   intent_keywords_init --ini <tharavu.ini>
 *       Rebuild the entire table from the built-in browser/RPA seed set.
 *       Overwrites any existing reasoning/intent_keywords.odat.
 *
 *   intent_keywords_init --ini <tharavu.ini> --add <word> <intent> <weight>
 *       Append a single keyword to the existing THARAVU table without
 *       rebuilding it.  Use this to extend the table for new deployment
 *       domains without modifying source code or running a full rebuild.
 *
 *   intent_keywords_init --ini <tharavu.ini> --list
 *       Print all keywords currently stored in the THARAVU table.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tharavu_dll.h"

typedef struct { const char *word; const char *intent; int weight; } kw_row_t;

/* ── Built-in seed table (browser / RPA) ────────────────────────────────── */
static const kw_row_t kw_table[] = {
    /* Browser / Web Automation */
    { "navigate",    "command", 9 },
    { "click",       "command", 9 },
    { "scroll",      "command", 8 },
    { "type",        "command", 7 },
    { "select",      "command", 8 },
    { "extract",     "command", 9 },
    { "read",        "command", 7 },
    { "open",        "command", 7 },
    { "launch",      "command", 8 },
    { "wait",        "command", 6 },
    { "check",       "command", 7 },
    { "interact",    "command", 8 },
    { "inspect",     "command", 7 },
    { "switch",      "command", 7 },
    { "dismiss",     "command", 7 },
    /* RPA / Form Automation */
    { "populate",    "command", 9 },
    { "fill",        "command", 8 },
    { "submit",      "command", 9 },
    { "complete",    "command", 8 },
    { "map",         "command", 7 },
    { "match",       "command", 7 },
    { "automate",    "command", 9 },
    { "execute",     "command", 9 },
    { "perform",     "command", 8 },
    { "run",         "command", 7 },
    { "start",       "command", 7 },
    { "process",     "command", 7 },
    { "identify",    "command", 7 },
    /* Validation / Quality */
    { "verify",      "command", 8 },
    { "validate",    "command", 8 },
    { "confirm",     "command", 7 },
    /* Error Recovery */
    { "recover",     "command", 8 },
    { "retry",       "command", 9 },
    { "handle",      "command", 8 },
    { NULL, NULL, 0 }
};

/* ── Modes ───────────────────────────────────────────────────────────────── */

static int do_rebuild(void) {
    const char *cols[] = { "keyword", "intent", "weight" };
    tde_handle_t tbl = tde_create(cols, 3);
    if (!tbl) { fprintf(stderr, "intent_keywords_init: tde_create failed\n"); return 1; }

    int count = 0;
    for (const kw_row_t *r = kw_table; r->word; r++) {
        tde_handle_t row = tde_row_begin(tbl);
        if (!row) continue;
        tde_row_set_string(row, 0, r->word);
        tde_row_set_string(row, 1, r->intent);
        tde_row_set_int32 (row, 2, (int32_t)r->weight);
        if (tde_row_commit(row) == TDE_OK) count++;
    }

    if (tde_save_logical(tbl, "reasoning.intent_keywords") != TDE_OK) {
        fprintf(stderr, "intent_keywords_init: failed to save reasoning.intent_keywords\n");
        tde_close(tbl); return 1;
    }
    tde_close(tbl);
    printf("intent_keywords_init: wrote %d keywords → reasoning/intent_keywords.odat\n", count);
    return 0;
}

static int do_add(const char *word, const char *intent, int weight) {
    tde_handle_t tbl = tde_open_odat("reasoning.intent_keywords");
    if (!tbl) {
        fprintf(stderr, "intent_keywords_init: reasoning.intent_keywords not found — "
                        "run without --add first to create the table\n");
        return 1;
    }

    if (weight < 1)  weight = 1;
    if (weight > 10) weight = 10;

    tde_handle_t row = tde_row_begin(tbl);
    if (!row) { fprintf(stderr, "intent_keywords_init: tde_row_begin failed\n"); tde_close(tbl); return 1; }
    tde_row_set_string(row, 0, word);
    tde_row_set_string(row, 1, intent);
    tde_row_set_int32 (row, 2, (int32_t)weight);
    if (tde_row_commit(row) != TDE_OK) {
        fprintf(stderr, "intent_keywords_init: tde_row_commit failed\n");
        tde_close(tbl); return 1;
    }

    if (tde_save_logical(tbl, "reasoning.intent_keywords") != TDE_OK) {
        fprintf(stderr, "intent_keywords_init: failed to save after --add\n");
        tde_close(tbl); return 1;
    }
    tde_close(tbl);
    printf("intent_keywords_init: added '%s' (intent=%s weight=%d) → reasoning/intent_keywords.odat\n",
           word, intent, weight);
    return 0;
}

static int do_list(void) {
    tde_handle_t tbl = tde_open_odat("reasoning.intent_keywords");
    if (!tbl) { fprintf(stderr, "intent_keywords_init: reasoning.intent_keywords not found\n"); return 1; }

    int rows = tde_row_count(tbl);
    char word_buf[64], intent_buf[32]; int32_t weight;
    printf("%-24s %-12s %s\n", "keyword", "intent", "weight");
    printf("%-24s %-12s %s\n", "--------", "------", "------");
    for (int i = 0; i < rows; i++) {
        if (tde_get_string(tbl, i, 0, word_buf,   sizeof word_buf)   < 0) continue;
        if (tde_get_string(tbl, i, 1, intent_buf, sizeof intent_buf) < 0) continue;
        if (tde_get_int32 (tbl, i, 2, &weight) != TDE_OK) weight = 0;
        printf("%-24s %-12s %d\n", word_buf, intent_buf, (int)weight);
    }
    tde_close(tbl);
    printf("(%d rows)\n", rows);
    return 0;
}

/* ── Entry point ─────────────────────────────────────────────────────────── */

int main(int argc, char **argv) {
    const char *ini        = "config/tharavu.ini";
    const char *add_word   = NULL;
    const char *add_intent = NULL;
    int         add_weight = 0;
    int         mode_list  = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--ini")  == 0 && i + 1 < argc) { ini = argv[++i]; }
        else if (strcmp(argv[i], "--list") == 0)             { mode_list = 1; }
        else if (strcmp(argv[i], "--add")  == 0 && i + 3 < argc) {
            add_word   = argv[++i];
            add_intent = argv[++i];
            add_weight = atoi(argv[++i]);
        }
    }

    if (tde_config_load(ini) != TDE_OK) {
        fprintf(stderr, "intent_keywords_init: failed to load %s\n", ini);
        return 1;
    }

    if (mode_list)                   return do_list();
    if (add_word && add_intent)      return do_add(add_word, add_intent, add_weight);
    return do_rebuild();
}
