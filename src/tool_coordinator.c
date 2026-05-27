/*
 * tool_coordinator.c — Tool registry and dispatch.
 *
 * R12: Tool names are matched as whole-word tokens, not substrings.
 *      strstr() was replaced by name_in_input() which requires word
 *      boundaries on both sides of the name match.
 *
 * R13: ari_tool_dispatch() rejects output_cap < ARI_TOOL_MIN_OUTPUT_CAP
 *      with ARI_ERR_BUF_TOO_SMALL instead of silently truncating.
 *
 * R42/R16: Inputs longer than ARI_MAX_TOOL_INPUT_LEN are rejected so
 *           raw pre-normalization text cannot overflow tool functions or
 *           exhaust session arena budget.
 */
#include "include/tool_coordinator.h"
#include "include/arivular.h"
#include "include/logger.h"

#include <string.h>
#include <ctype.h>

int ari_tool_register(ari_tool_registry_t *reg,
                      const char          *name,
                      ari_tool_fn          fn,
                      void                *userdata,
                      const char          *description)
{
    ari_tool_descriptor_t *slot;

    if (!reg || !name || !name[0] || !fn) return -1;
    if (reg->count >= ARI_TOOL_MAX) {
        ARI_LOG_W("tools", "registry full — cannot register '%s'", name);
        return -1;
    }

    slot = &reg->tools[reg->count];
    strncpy(slot->name,        name,        ARI_TOOL_NAME_MAX - 1);
    strncpy(slot->description, description ? description : "",
            sizeof(slot->description) - 1);
    slot->name       [ARI_TOOL_NAME_MAX - 1]       = '\0';
    slot->description[sizeof(slot->description) - 1] = '\0';
    slot->fn       = fn;
    slot->userdata = userdata;
    reg->count++;

    ARI_LOG_I("tools", "registered tool '%s'", name);
    return 0;
}

/* ── Whole-word match helper (R12) ───────────────────────────────────────── *
 * Returns 1 if needle appears in haystack delimited by non-word characters  *
 * on both sides.  A word character is [A-Za-z0-9_] — the same boundary used *
 * by the keyword scanner in reasoning_engine.c.  Input side is lowercased   *
 * before comparison so matching is case-insensitive on the input side;       *
 * registered tool names must be supplied in lowercase.                       */
static int name_in_input(const char *haystack, const char *needle) {
    int hlen, nlen, i, j;
    char right;

    if (!haystack || !needle || !needle[0]) return 0;
    hlen = (int)strlen(haystack);
    nlen = (int)strlen(needle);
    if (nlen > hlen) return 0;

    for (i = 0; i <= hlen - nlen; i++) {
        /* Left boundary: start of string or a non-word character. */
        if (i > 0) {
            char left = haystack[i - 1];
            if (isalnum((unsigned char)left) || left == '_') continue;
        }
        /* Case-insensitive comparison: lowercase input side, needle is canonical. */
        for (j = 0; j < nlen; j++) {
            if (tolower((unsigned char)haystack[i + j]) != (unsigned char)needle[j])
                break;
        }
        if (j != nlen) continue;
        /* Right boundary: end of string or a non-word character. */
        right = haystack[i + nlen];
        if (right != '\0' && (isalnum((unsigned char)right) || right == '_'))
            continue;
        return 1;
    }
    return 0;
}

int ari_tool_dispatch(ari_tool_registry_t *reg,
                      const char          *input_utf8,
                      char                *output_utf8,
                      int                  output_cap)
{
    int i, n;

    if (!reg || !input_utf8 || !output_utf8 || output_cap <= 0) return 0;

    /* R13: reject calls where the output buffer cannot hold a minimal response. */
    if (output_cap < ARI_TOOL_MIN_OUTPUT_CAP)
        return ARI_ERR_BUF_TOO_SMALL;

    /* R16/R42: reject inputs that exceed the safety length ceiling. */
    {
        int ilen = (int)strlen(input_utf8);
        if (ilen > ARI_MAX_TOOL_INPUT_LEN) {
            ARI_LOG_W("tools", "input length %d exceeds ARI_MAX_TOOL_INPUT_LEN "
                      "— dispatch rejected", ilen);
            return 0;
        }
    }

    for (i = 0; i < reg->count; i++) {
        const ari_tool_descriptor_t *t = &reg->tools[i];
        if (!t->fn || !t->name[0]) continue;
        /* R12: whole-word match — tool name must appear as a delimited token. */
        if (!name_in_input(input_utf8, t->name)) continue;

        ARI_LOG_D("tools", "dispatching tool '%s'", t->name);
        n = t->fn(input_utf8, output_utf8, output_cap, t->userdata);
        if (n > 0) {
            ARI_LOG_D("tools", "tool '%s' produced %d bytes", t->name, n);
            return n;
        }
        ARI_LOG_D("tools", "tool '%s' returned %d — continuing", t->name, n);
    }

    return 0;
}
