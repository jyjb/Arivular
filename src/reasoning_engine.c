/*
 * reasoning_engine.c — Intent classification and response-strategy selection.
 *
 * Uses a simple weighted keyword scan on the lowercased input.  No
 * external model is required — the engine is deterministic and zero-latency.
 * Strategy selection applies a decision table over (intent, ctx_quality).
 */
#include "include/reasoning_engine.h"
#include "include/arivular.h"
#include "include/logger.h"

#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ── Intent keyword table ────────────────────────────────────────────────── */
static const struct { const char *word; ari_intent_t intent; int w; }
s_kw[] = {
    /* Questions */
    { "what",      ARI_INTENT_QUESTION, 9 },
    { "how",       ARI_INTENT_QUESTION, 9 },
    { "why",       ARI_INTENT_QUESTION, 9 },
    { "when",      ARI_INTENT_QUESTION, 8 },
    { "who",       ARI_INTENT_QUESTION, 8 },
    { "where",     ARI_INTENT_QUESTION, 8 },
    { "which",     ARI_INTENT_QUESTION, 7 },
    { "is",        ARI_INTENT_QUESTION, 5 },
    { "are",       ARI_INTENT_QUESTION, 5 },
    { "does",      ARI_INTENT_QUESTION, 5 },
    { "did",       ARI_INTENT_QUESTION, 5 },
    { "can",       ARI_INTENT_QUESTION, 5 },
    { "could",     ARI_INTENT_QUESTION, 4 },
    { "would",     ARI_INTENT_QUESTION, 4 },
    { "should",    ARI_INTENT_QUESTION, 4 },
    /* Commands — universal verbs only; domain-specific commands load from THARAVU */
    { "find",      ARI_INTENT_COMMAND, 9 },
    { "list",      ARI_INTENT_COMMAND, 9 },
    { "show",      ARI_INTENT_COMMAND, 8 },
    { "create",    ARI_INTENT_COMMAND, 9 },
    { "generate",  ARI_INTENT_COMMAND, 9 },
    { "make",      ARI_INTENT_COMMAND, 8 },
    { "build",     ARI_INTENT_COMMAND, 8 },
    { "get",       ARI_INTENT_COMMAND, 7 },
    { "give",      ARI_INTENT_COMMAND, 7 },
    { "tell",      ARI_INTENT_COMMAND, 7 },
    { "search",    ARI_INTENT_COMMAND, 8 },
    { "lookup",    ARI_INTENT_COMMAND, 8 },
    /* Clarify */
    { "explain",   ARI_INTENT_CLARIFY, 9 },
    { "describe",  ARI_INTENT_CLARIFY, 8 },
    { "elaborate", ARI_INTENT_CLARIFY, 8 },
    { "clarify",   ARI_INTENT_CLARIFY, 9 },
    { "define",    ARI_INTENT_CLARIFY, 9 },
    { "meaning",   ARI_INTENT_CLARIFY, 7 },
    /* Greetings — multilingual */
    { "hello",     ARI_INTENT_GREETING, 10 },
    { "hi",        ARI_INTENT_GREETING, 10 },
    { "hey",       ARI_INTENT_GREETING,  9 },
    { "greetings", ARI_INTENT_GREETING,  9 },
    { "vanakkam",  ARI_INTENT_GREETING, 10 },  /* Tamil          */
    { "namaste",   ARI_INTENT_GREETING, 10 },  /* Hindi          */
    { "namaskar",  ARI_INTENT_GREETING, 10 },
    { "salut",     ARI_INTENT_GREETING, 10 },  /* French         */
    { "bonjour",   ARI_INTENT_GREETING, 10 },
    { "hola",      ARI_INTENT_GREETING, 10 },  /* Spanish        */
    { "ciao",      ARI_INTENT_GREETING, 10 },  /* Italian        */
    { "hallo",     ARI_INTENT_GREETING, 10 },  /* German         */
    { "guten",     ARI_INTENT_GREETING,  7 },  /* German partial */
    { "marhaba",   ARI_INTENT_GREETING, 10 },  /* Arabic (roman) */
    { "ahlan",     ARI_INTENT_GREETING, 10 },  /* Arabic (roman) */
    { "annyeong",  ARI_INTENT_GREETING, 10 },  /* Korean (roman) */
    { "nihao",     ARI_INTENT_GREETING, 10 },  /* Chinese (roman)*/
    /* Confirm */
    { "yes",       ARI_INTENT_CONFIRM, 9 },
    { "no",        ARI_INTENT_CONFIRM, 9 },
    { "ok",        ARI_INTENT_CONFIRM, 7 },
    { "sure",      ARI_INTENT_CONFIRM, 7 },
    { "agreed",    ARI_INTENT_CONFIRM, 7 },
    { NULL, 0, 0 }
};

static const char *const s_intent_names[ARI_INTENT_COUNT] = {
    "unknown", "question", "command", "statement", "greeting", "clarify", "confirm"
};
static const char *const s_strategy_names[ARI_STRATEGY_COUNT] = {
    "retrieval", "direct", "hybrid", "escalate", "clarify"
};

/* ── Engine struct ───────────────────────────────────────────────────────── */
#define ARI_KW_WORD_MAX 64
#define ARI_KW_DYN_CAP  512

typedef struct {
    char         word[ARI_KW_WORD_MAX];
    ari_intent_t intent;
    int          weight;
} ari_dyn_kw_t;

struct ari_reasoning {
    int                    initialized;
    ari_cognition_policy_t policy;
    int                    policy_set;
    ari_dyn_kw_t          *dyn_kw;    /* heap-allocated domain keywords from THARAVU */
    int                    dyn_kw_cnt;
    int                    dyn_kw_cap;
};

ari_reasoning_t *ari_reasoning_create(void) {
    return (ari_reasoning_t *)calloc(1, sizeof(ari_reasoning_t));
}
void ari_reasoning_destroy(ari_reasoning_t *r) {
    if (!r) return;
    free(r->dyn_kw);
    free(r);
}
int  ari_reasoning_init(ari_reasoning_t *r) {
    if (!r) return -1;
    r->initialized = 1;
    r->policy_set  = 0;
    r->dyn_kw      = NULL;
    r->dyn_kw_cnt  = 0;
    r->dyn_kw_cap  = 0;
    return 0;
}

void ari_reasoning_set_policy(ari_reasoning_t *r, const ari_cognition_policy_t *p) {
    if (!r || !p) return;
    r->policy     = *p;
    r->policy_set = 1;
}

int ari_reasoning_add_keyword(ari_reasoning_t *r,
                               const char      *word,
                               ari_intent_t     intent,
                               int              weight) {
    if (!r || !word || !*word) return -1;
    if (r->dyn_kw_cnt >= r->dyn_kw_cap) {
        int new_cap = r->dyn_kw_cap == 0 ? 64 : r->dyn_kw_cap * 2;
        if (new_cap > ARI_KW_DYN_CAP) new_cap = ARI_KW_DYN_CAP;
        if (r->dyn_kw_cnt >= new_cap) return -1; /* hard cap */
        ari_dyn_kw_t *p = (ari_dyn_kw_t *)realloc(r->dyn_kw,
                                                    (size_t)new_cap * sizeof(ari_dyn_kw_t));
        if (!p) return -1;
        r->dyn_kw     = p;
        r->dyn_kw_cap = new_cap;
    }
    ari_dyn_kw_t *kw = &r->dyn_kw[r->dyn_kw_cnt];
    int len = (int)strlen(word);
    if (len >= ARI_KW_WORD_MAX) len = ARI_KW_WORD_MAX - 1;
    for (int i = 0; i < len; i++) kw->word[i] = (char)tolower((unsigned char)word[i]);
    kw->word[len] = '\0';
    kw->intent    = intent;
    kw->weight    = weight;
    r->dyn_kw_cnt++;
    return 0;
}

/* ── Helpers ─────────────────────────────────────────────────────────────── */
static int is_word_sep(char c) {
    /* Non-ASCII bytes (0x80–0xFF) are part of multi-byte UTF-8 sequences.
     * Treat them as separators so a BOM or Unicode char before an ASCII
     * keyword never blocks the left-boundary check in count_word(). */
    if ((unsigned char)c >= 0x80) return 1;
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' ||
           c == ',' || c == '.' || c == ';'  || c == ':'  ||
           c == '!' || c == '?' || c == '"'  || c == '\'' ||
           c == '(' || c == ')' || c == '['  || c == ']'  ||
           c == '\0';
}

/* Match whole words only, case-insensitive. */
static int count_word(const char *haystack, int hlen,
                       const char *needle,  int nlen) {
    int count = 0;
    for (int i = 0; i <= hlen - nlen; i++) {
        /* Check for left boundary. */
        if (i > 0 && !is_word_sep(haystack[i - 1])) continue;
        /* Compare needle (already lowercase). */
        int j;
        for (j = 0; j < nlen; j++) {
            if (tolower((unsigned char)haystack[i + j]) != needle[j]) break;
        }
        if (j == nlen && is_word_sep(haystack[i + nlen])) count++;
    }
    return count;
}

/* ── Intent classification ───────────────────────────────────────────────── */
ari_intent_t ari_reasoning_classify_intent(ari_reasoning_t *r,
                                            const char      *input,
                                            const char      *lang_code,
                                            float           *conf_out) {
    (void)lang_code;

    if (!input) {
        if (conf_out) *conf_out = 0.0f;
        return ARI_INTENT_UNKNOWN;
    }

    int hlen = (int)strlen(input);
    int scores[ARI_INTENT_COUNT];
    memset(scores, 0, sizeof(scores));

    /* Trailing '?' → boost question. */
    {
        int last = hlen - 1;
        while (last > 0 && (input[last] == ' ' || input[last] == '\t')) last--;
        if (last >= 0 && input[last] == '?') scores[ARI_INTENT_QUESTION] += 6;
    }

    /* Built-in keyword scan (universal core). */
    for (int k = 0; s_kw[k].word; k++) {
        int nlen = (int)strlen(s_kw[k].word);
        int cnt  = count_word(input, hlen, s_kw[k].word, nlen);
        if (cnt > 0) scores[s_kw[k].intent] += s_kw[k].w * cnt;
    }

    /* Domain keyword scan — loaded from THARAVU at startup. */
    if (r && r->dyn_kw_cnt > 0) {
        for (int k = 0; k < r->dyn_kw_cnt; k++) {
            int nlen = (int)strlen(r->dyn_kw[k].word);
            int cnt  = count_word(input, hlen, r->dyn_kw[k].word, nlen);
            if (cnt > 0) scores[r->dyn_kw[k].intent] += r->dyn_kw[k].weight * cnt;
        }
    }

    /* Find max. */
    int max_score = 1, best = ARI_INTENT_UNKNOWN;
    for (int i = 1; i < ARI_INTENT_COUNT; i++) {
        if (scores[i] > max_score) { max_score = scores[i]; best = i; }
    }

    /* Default very short inputs (<=3 words) to statement. */
    if (best == ARI_INTENT_UNKNOWN) {
        int word_count = 0;
        int in_word    = 0;
        for (int i = 0; i <= hlen; i++) {
            if (!is_word_sep(input[i])) { if (!in_word) { word_count++; in_word=1; } }
            else                       { in_word = 0; }
        }
        best = (word_count <= 3) ? ARI_INTENT_STATEMENT : ARI_INTENT_UNKNOWN;
    }

    if (conf_out) {
        int   sh = (r && r->policy_set) ? r->policy.score_tier_high : 9;
        int   sm = (r && r->policy_set) ? r->policy.score_tier_med  : 6;
        int   sl = (r && r->policy_set) ? r->policy.score_tier_low  : 3;
        float ch = (r && r->policy_set) ? r->policy.conf_tier_high  : 0.90f;
        float cm = (r && r->policy_set) ? r->policy.conf_tier_med   : 0.75f;
        float cl = (r && r->policy_set) ? r->policy.conf_tier_low   : 0.60f;
        float cn = (r && r->policy_set) ? r->policy.conf_tier_none  : 0.40f;
        *conf_out = (max_score >= sh) ? ch :
                    (max_score >= sm) ? cm :
                    (max_score >= sl) ? cl : cn;
    }
    return (ari_intent_t)best;
}

/* ── Strategy selection ──────────────────────────────────────────────────── */

ari_strategy_t ari_reasoning_select_strategy(ari_reasoning_t *r,
                                              ari_intent_t     intent,
                                              float            intent_conf,
                                              float            ctx_quality,
                                              float            ctx_top_score) {
    /* Read policy; fall back to calibrated defaults when policy not set. */
    float clarify_thr  = (r && r->policy_set) ? r->policy.clarify_intent_threshold     : 0.45f;
    float strong_thr   = (r && r->policy_set) ? r->policy.strong_signal_threshold      : 0.90f;
    float stmt_direct  = (r && r->policy_set) ? r->policy.statement_direct_max_quality : 0.25f;
    float ret_top      = (r && r->policy_set) ? r->policy.retrieval_min_top_score      : 0.45f;
    float ret_qual     = (r && r->policy_set) ? r->policy.retrieval_min_quality        : 0.55f;
    float hyb_top      = (r && r->policy_set) ? r->policy.hybrid_min_top_score         : 0.20f;
    float hyb_qual     = (r && r->policy_set) ? r->policy.hybrid_min_quality           : 0.25f;

    /* Social intents need no retrieval and are never ambiguous. */
    if (intent == ARI_INTENT_GREETING || intent == ARI_INTENT_CONFIRM)
        return ARI_STRATEGY_DIRECT;

    /* R46: CLARIFY — ambiguous input.  Triggered when both conditions hold:
     *   1. intent_conf < clarify_thr: confidence too low to route reliably.
     *   2. intent_conf < strong_thr: no high-weight keyword dominated.
     * Both checks are explicit so either threshold can be tuned independently. */
    if (intent_conf < clarify_thr && intent_conf < strong_thr)
        return ARI_STRATEGY_CLARIFY;

    /* Statement with no context → direct. */
    if (intent == ARI_INTENT_STATEMENT && ctx_quality < stmt_direct)
        return ARI_STRATEGY_DIRECT;

    /* High-confidence retrieval. */
    if (ctx_top_score >= ret_top && ctx_quality >= ret_qual)
        return ARI_STRATEGY_RETRIEVAL;

    /* Medium quality → hybrid framing. */
    if (ctx_top_score >= hyb_top && ctx_quality >= hyb_qual)
        return ARI_STRATEGY_HYBRID;

    /* Low / no context for questions → escalate. */
    if (intent == ARI_INTENT_QUESTION || intent == ARI_INTENT_CLARIFY)
        return ARI_STRATEGY_ESCALATE;

    /* Default: try retrieval anyway. */
    if (ctx_quality > 0.0f) return ARI_STRATEGY_HYBRID;
    return ARI_STRATEGY_ESCALATE;
}

/* ── Full analysis ───────────────────────────────────────────────────────── */
int ari_reasoning_analyze(ari_reasoning_t        *r,
                           const char             *input,
                           const char             *lang_code,
                           const ari_ctx_result_t *ctx,
                           ari_reasoning_result_t *out) {
    if (!r || !input || !out) return -1;
    memset(out, 0, sizeof(*out));

    float intent_conf = 0.5f;
    out->intent           = ari_reasoning_classify_intent(r, input,
                                                           lang_code, &intent_conf);
    out->intent_confidence = intent_conf;

    float ctx_quality   = ctx ? ari_ctx_quality_score(ctx) : 0.0f;
    float ctx_top_score = ctx ? ctx->top_score : 0.0f;
    out->context_relevance = ctx_quality;
    out->evidence_count    = ctx ? ctx->chunk_count : 0;

    out->strategy           = ari_reasoning_select_strategy(r, out->intent,
                                                              intent_conf,
                                                              ctx_quality,
                                                              ctx_top_score);
    out->strategy_confidence = (ctx_quality * 0.5f + intent_conf * 0.5f);

    strncpy(out->intent_label,   ari_intent_name(out->intent),
            sizeof(out->intent_label)   - 1);
    strncpy(out->strategy_label, ari_strategy_name(out->strategy),
            sizeof(out->strategy_label) - 1);

    ARI_LOG_D("reason", "intent=%s(%.2f) strategy=%s ctx_q=%.2f top=%.3f",
              out->intent_label,   intent_conf,
              out->strategy_label, ctx_quality, ctx_top_score);
    return 0;
}

const char *ari_intent_name  (ari_intent_t   i) {
    if (i < 0 || i >= ARI_INTENT_COUNT)   return "unknown";
    return s_intent_names[i];
}
const char *ari_strategy_name(ari_strategy_t s) {
    if (s < 0 || s >= ARI_STRATEGY_COUNT) return "unknown";
    return s_strategy_names[s];
}
