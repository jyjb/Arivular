/*
 * tool_registry.c — Self-contained parser + resolver for the caller-supplied
 * tool catalog (see tool_registry.h).  No SLispManager dependency.
 */
#include "include/tool_registry.h"

#include <string.h>
#include <ctype.h>
#include <stdio.h>

/* Read a quoted "…" or bareword value starting at *pp (leading spaces skipped).
 * Quoted values may contain parens; \\x escapes take the next byte literally.
 * Writes a NUL-terminated value into out[cap], advances *pp past the value. */
static int read_value(const char **pp, char *out, int cap) {
    const char *p = *pp;
    int n = 0;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (*p == '"') {
        p++;
        while (*p && *p != '"' && n < cap - 1) {
            if (*p == '\\' && p[1]) p++;   /* unescape: take next char literally */
            out[n++] = *p++;
        }
        if (*p == '"') p++;
    } else {
        while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r' &&
               *p != ')' && *p != '(' && n < cap - 1)
            out[n++] = *p++;
    }
    out[n] = '\0';
    *pp = p;
    return n;
}

static int read_keyword(const char *p, char *kw, int cap) {
    int n = 0;
    while ((isalpha((unsigned char)*p) || *p == '_' || *p == '-') && n < cap - 1)
        kw[n++] = *p++;
    kw[n] = '\0';
    return n;
}

int ari_toolcat_parse(const char *s, ari_toolcat_t *out) {
    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    if (!s || !*s) return 0;

    int                  depth = 0;
    ari_toolcat_tool_t  *cur   = NULL;   /* current tool def  */
    ari_toolcat_param_t *curp  = NULL;   /* current param     */
    const char          *p     = s;

    while (*p) {
        char c = *p;

        if (c == '"') {                       /* stray quoted region — skip whole */
            p++;
            while (*p && *p != '"') { if (*p == '\\' && p[1]) p++; p++; }
            if (*p == '"') p++;
            continue;
        }
        if (c == ')') { if (depth > 0) depth--; p++; continue; }
        if (c != '(') { p++; continue; }

        /* opening paren: read the keyword that follows */
        depth++;
        p++;
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
        char kw[24];
        int  kwl = read_keyword(p, kw, (int)sizeof(kw));
        if (kwl == 0) continue;
        p += kwl;

        if (strcmp(kw, "tool") == 0 && depth == 2) {
            cur  = (out->count < ARI_TOOLCAT_MAX) ? &out->tools[out->count++] : NULL;
            curp = NULL;
        } else if (strcmp(kw, "param") == 0 && depth == 4 && cur) {
            curp = (cur->param_count < ARI_TOOLCAT_MAX_PARAMS)
                   ? &cur->params[cur->param_count++] : NULL;
        } else if (strcmp(kw, "name") == 0) {
            if (depth == 5 && curp)      read_value(&p, curp->name, ARI_TOOLCAT_PARAM_LEN);
            else if (depth == 3 && cur)  read_value(&p, cur->name,  ARI_TOOLCAT_NAME_LEN);
        } else if (strcmp(kw, "description") == 0 && depth == 3 && cur) {
            read_value(&p, cur->description, ARI_TOOLCAT_DESC_LEN);
        } else if (strcmp(kw, "type") == 0 && depth == 5 && curp) {
            read_value(&p, curp->type, ARI_TOOLCAT_TYPE_LEN);
        } else if (strcmp(kw, "required") == 0 && depth == 5 && curp) {
            char b[8];
            read_value(&p, b, (int)sizeof(b));
            curp->required = (b[0] == 't' || b[0] == 'T' || b[0] == '1') ? 1 : 0;
        }
        /* value's closing ')' is consumed by the main loop → depth-- */
    }
    return out->count;
}

const ari_toolcat_tool_t *ari_toolcat_find(const ari_toolcat_t *cat, const char *name) {
    if (!cat || !name) return NULL;
    for (int i = 0; i < cat->count; i++)
        if (strcmp(cat->tools[i].name, name) == 0) return &cat->tools[i];
    return NULL;
}

/* Count >=3-char lowercased alnum tokens of `text` found in `hay_lower`. */
static int tok_score(const char *text, const char *hay_lower) {
    int   score = 0;
    const char *p = text;
    char  tok[64];
    while (*p) {
        while (*p && !isalnum((unsigned char)*p)) p++;
        int n = 0;
        while (*p && isalnum((unsigned char)*p) && n < (int)sizeof(tok) - 1)
            tok[n++] = (char)tolower((unsigned char)*p++);
        tok[n] = '\0';
        if (n >= 3 && strstr(hay_lower, tok)) score++;
    }
    return score;
}

const char *ari_toolcat_resolve(const ari_toolcat_t *cat, const char *text) {
    if (!cat || cat->count == 0 || !text) return NULL;
    int best = -1, best_score = 0;
    char hay[ARI_TOOLCAT_NAME_LEN + ARI_TOOLCAT_DESC_LEN + 2];
    for (int i = 0; i < cat->count; i++) {
        int k = 0;
        for (const char *q = cat->tools[i].name; *q && k < (int)sizeof(hay) - 1; q++)
            hay[k++] = (char)tolower((unsigned char)*q);
        if (k < (int)sizeof(hay) - 1) hay[k++] = ' ';
        for (const char *q = cat->tools[i].description; *q && k < (int)sizeof(hay) - 1; q++)
            hay[k++] = (char)tolower((unsigned char)*q);
        hay[k] = '\0';
        int sc = tok_score(text, hay);
        if (sc > best_score) { best_score = sc; best = i; }
    }
    return (best >= 0 && best_score > 0) ? cat->tools[best].name : NULL;
}
