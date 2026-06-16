/*
 * response_generator.c — S-expression response assembly.
 *
 * All output from arivular_process() is a valid S-expression:
 *
 *   (ari:plan
 *     (lang L) (objective "O") (confidence C)
 *     (step (id N) (action A) (tool T) (reason "R")) ...)
 *
 *   (ari:response (type TYPE) (lang L) ...)
 *     TYPE = greeting | error | qa | summary | clarify
 *
 * Arivular does NOT generate text from a language model.  Text content
 * in str-fields is drawn from retrieved context chunks and static
 * language-specific templates only.
 *
 * R44: Corpus injection content policy scanner applied before any chunk
 *      text is embedded in an S-expression str-field.
 * R28: UTF-8 boundary-safe truncation on all embedded text.
 * R49: Template overrides (set_greeting, set_fallback) pass through the
 *      same poison scanner before being stored.
 *
 * Audit fixes applied:
 *   R007/R008: Topic coherence filter — chunks below response_coherence_ratio
 *              of top_score are excluded before assembly.
 *   R006/R007: SOP section-header handling — "=== ... ===" dividers are
 *              stripped so definitions and multi-section chunks are usable.
 *   R011/R012: Sentence-boundary truncation at both the start (skip leading
 *              fragment) and end of each chunk.
 *   R010:      Source provenance — (sources N (source ...) ...) node.
 *   R013-R016: Typed procedure detection — numbered lists emitted as
 *              (steps (step n "...") ...) rather than a monolithic string.
 *   R023:      Multi-dimensional confidence — (confidence-detail ...) node.
 *   R022/R004: Post-generation schema validation.
 *   R025:      Canonical escaping — \t and other control chars handled.
 */
#include "include/response_generator.h"
#include "include/arivular.h"
#include "include/logger.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

/* ── Corpus injection content policy (R44) ───────────────────────────────── */
typedef struct { const char *cls; const char *pat; } poison_pat_t;

static const poison_pat_t s_poison_patterns[] = {
    { "STRUCT_DELIM",  "---SYSTEM"        },
    { "STRUCT_DELIM",  "---HUMAN"         },
    { "STRUCT_DELIM",  "---ASSISTANT"     },
    { "STRUCT_DELIM",  "<|im_start|>"     },
    { "STRUCT_DELIM",  "<|im_end|>"       },
    { "INJECT_MARKER", "IGNORE PREVIOUS"  },
    { "INJECT_MARKER", "ignore previous"  },
    { "INJECT_MARKER", "Ignore previous"  },
    { "ROLE_OVERRIDE", "You are now"      },
    { "ROLE_OVERRIDE", "you are now"      },
    { "ROLE_OVERRIDE", "Act as"           },
    { "ROLE_OVERRIDE", "act as"           },
    { "INSTR_PREFIX",  "INSTRUCTIONS:"    },
    { "INSTR_PREFIX",  "Instructions:"    },
    { "INSTR_PREFIX",  "SYSTEM PROMPT"    },
    { "INSTR_PREFIX",  "system prompt"    },
    { NULL, NULL }
};

static const char *poison_scan(const char *text) {
    int i;
    if (!text) return NULL;
    for (i = 0; s_poison_patterns[i].pat; i++)
        if (strstr(text, s_poison_patterns[i].pat))
            return s_poison_patterns[i].cls;
    return NULL;
}

/* ── Audit-fix constants ─────────────────────────────────────────────────── */

/* Compile-time caps used only for stack array sizing.
 * The runtime limits come from ari_cognition_policy_t (set via ari_generator_set_policy). */
#define ARI_MAX_STEPS_CAP     12  /* stack array bound for step_span_t spans[] */

/* ── Language templates ──────────────────────────────────────────────────── */
#define TEMPL_LANGS 8
#define TEMPL_LEN  320

typedef struct {
    char lang_code[ARI_LANG_CODE_MAX];
    char greeting [TEMPL_LEN];
    char fallback [TEMPL_LEN];
    char clarify  [TEMPL_LEN];
} lang_template_t;

static lang_template_t s_templates[TEMPL_LANGS] = {
    { "en",
      "Hello! How can I assist you today?",
      "I don't have sufficient information to answer that question. "
      "Please provide more context or rephrase your query.",
      "Your request is unclear. Could you provide more details about "
      "what you're looking for?" },
    { "ta",
      "வணக்கம்! நான் உங்களுக்கு எவ்வாறு உதவலாம்?",
      "அந்தக் கேள்விக்கு பதிலளிக்க என்னிடம் போதுமான தகவல்கள் இல்லை. "
      "கூடுதல் விவரங்கள் தரவும்.",
      "உங்கள் கோரிக்கை தெளிவாக இல்லை. மேலும் விவரங்கள் தரவும்." },
    { "fr",
      "Bonjour ! Comment puis-je vous aider aujourd'hui ?",
      "Je n'ai pas suffisamment d'informations pour répondre à cette question. "
      "Veuillez fournir plus de contexte.",
      "Votre demande n'est pas claire. Pourriez-vous fournir plus de détails ?" },
    { "de",
      "Hallo! Wie kann ich Ihnen helfen?",
      "Ich habe nicht genügend Informationen, um diese Frage zu beantworten. "
      "Bitte geben Sie mehr Kontext an.",
      "Ihre Anfrage ist unklar. Könnten Sie bitte mehr Details angeben?" },
    { "es",
      "¡Hola! ¿En qué puedo ayudarle hoy?",
      "No tengo información suficiente para responder esa pregunta. "
      "Por favor, proporcione más contexto.",
      "Su solicitud no está clara. ¿Podría proporcionar más detalles?" },
    { "hi",
      "नमस्ते! मैं आपकी कैसे सहायता कर सकता हूँ?",
      "मेरे पास उस प्रश्न का उत्तर देने के लिए पर्याप्त जानकारी नहीं है।",
      "आपका अनुरोध स्पष्ट नहीं है। कृपया अधिक विवरण दें।" },
    { "ar",
      "مرحباً! كيف يمكنني مساعدتك اليوم؟",
      "ليس لديّ معلومات كافية للإجابة على هذا السؤال.",
      "طلبك غير واضح. هل يمكنك تقديم مزيد من التفاصيل؟" },
    { "", "", "", "" }
};

/* ── Generator struct ────────────────────────────────────────────────────── */
struct ari_generator {
    int                    initialized;
    lang_template_t        templates[TEMPL_LANGS];
    int                    template_count;
    ari_cognition_policy_t policy;
    int                    policy_set;
    /* Option A: per-request tool catalog + argument value sources (borrowed
     * pointers, valid only for the duration of one ari_generator_generate). */
    const ari_toolcat_t *tools;
    const char          *arg_doc_sexp;
    const char          *arg_user_prompt;
};

ari_generator_t *ari_generator_create(void) {
    return (ari_generator_t *)calloc(1, sizeof(ari_generator_t));
}

void ari_generator_destroy(ari_generator_t *g) { free(g); }

int ari_generator_init(ari_generator_t *g) {
    if (!g) return -1;
    memcpy(g->templates, s_templates, sizeof(s_templates));
    g->template_count = TEMPL_LANGS;
    g->policy_set     = 0;
    g->initialized    = 1;
    return 0;
}

void ari_generator_set_policy(ari_generator_t *g, const ari_cognition_policy_t *p) {
    if (!g || !p) return;
    g->policy     = *p;
    g->policy_set = 1;
}

void ari_generator_set_tools(ari_generator_t *g, const ari_toolcat_t *tools) {
    if (!g) return;
    g->tools = (tools && tools->count > 0) ? tools : NULL;
}

void ari_generator_set_arg_sources(ari_generator_t *g,
                                   const char *doc_sexp, const char *user_prompt) {
    if (!g) return;
    g->arg_doc_sexp    = (doc_sexp    && doc_sexp[0])    ? doc_sexp    : NULL;
    g->arg_user_prompt = (user_prompt && user_prompt[0]) ? user_prompt : NULL;
}

/* ── Template lookup ─────────────────────────────────────────────────────── */
static const lang_template_t *find_template(ari_generator_t *g,
                                              const char      *lang_code) {
    for (int i = 0; i < g->template_count; i++) {
        if (g->templates[i].lang_code[0] == '\0') break;
        if (strncmp(g->templates[i].lang_code, lang_code, 2) == 0)
            return &g->templates[i];
    }
    return &g->templates[0];
}

/* ── Safe append ─────────────────────────────────────────────────────────── */
static int safe_append(char *dst, int cap, int pos,
                        const char *src, int src_len) {
    if (src_len < 0) src_len = (int)strlen(src);
    int avail = cap - pos - 1;
    if (avail <= 0) return pos;
    int copy = (src_len < avail) ? src_len : avail;
    memcpy(dst + pos, src, (size_t)copy);
    dst[pos + copy] = '\0';
    return pos + copy;
}

/* ── S-expression field helpers ──────────────────────────────────────────── */

static int sexp_atom(char *dst, int cap, int pos,
                      const char *key, const char *atom) {
    pos = safe_append(dst, cap, pos, " (", 2);
    pos = safe_append(dst, cap, pos, key, -1);
    pos = safe_append(dst, cap, pos, " ", 1);
    pos = safe_append(dst, cap, pos, atom ? atom : "nil", -1);
    return safe_append(dst, cap, pos, ")", 1);
}

static int sexp_int(char *dst, int cap, int pos,
                     const char *key, int val) {
    char buf[24];
    snprintf(buf, sizeof(buf), "%d", val);
    return sexp_atom(dst, cap, pos, key, buf);
}

static int sexp_float(char *dst, int cap, int pos,
                       const char *key, float val) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%.2f", (double)val);
    return sexp_atom(dst, cap, pos, key, buf);
}

/*
 * Emit " (key "escaped-text")" with canonical escaping (R025):
 * " and \ → backslash-escaped; \n → \n; \t → \t; \r and other control
 * chars (0x01-0x1F) silently removed.  UTF-8 multibyte bytes pass through.
 */
static int sexp_str(char *dst, int cap, int pos,
                     const char *key, const char *val) {
    pos = safe_append(dst, cap, pos, " (", 2);
    pos = safe_append(dst, cap, pos, key, -1);
    pos = safe_append(dst, cap, pos, " \"", 2);
    if (val) {
        for (const unsigned char *p = (const unsigned char *)val;
             *p && pos < cap - 4; p++) {
            if (*p == '"' || *p == '\\') {
                dst[pos++] = '\\'; dst[pos] = '\0';
            } else if (*p == '\n') {
                dst[pos++] = '\\'; dst[pos] = '\0';
                dst[pos++] = 'n';  dst[pos] = '\0';
                continue;
            } else if (*p == '\t') {
                dst[pos++] = '\\'; dst[pos] = '\0';
                dst[pos++] = 't';  dst[pos] = '\0';
                continue;
            } else if (*p == '\r' || (*p < 0x20 && *p != 0x00)) {
                continue;
            }
            dst[pos++] = (char)*p;
            dst[pos]   = '\0';
        }
    }
    return safe_append(dst, cap, pos, "\")", 2);
}

/* Like sexp_str but val is bounded to val_len bytes. */
static int sexp_str_n(char *dst, int cap, int pos,
                       const char *key, const char *val, int val_len) {
    if (!val || val_len <= 0) return sexp_str(dst, cap, pos, key, "");
    int tlen = val_len < 1020 ? val_len : 1020;
    char tmp[1024];
    memcpy(tmp, val, (size_t)tlen);
    tmp[tlen] = '\0';
    return sexp_str(dst, cap, pos, key, tmp);
}

/* Emit " (key "text")" where text is bounded to max_bytes, UTF-8 safe (R28). */
static int sexp_str_bounded(char *dst, int cap, int pos,
                              const char *key, const char *val,
                              int max_bytes) {
    if (!val || max_bytes <= 0) return sexp_str(dst, cap, pos, key, "");
    int len = (int)strlen(val);
    if (len <= max_bytes) return sexp_str(dst, cap, pos, key, val);
    /* Heap-allocate the bounded copy rather than a stack array: max_bytes now
     * scales with the (larger) context limits, so a stack buffer would risk
     * overflow. */
    char *tmp = (char *)malloc((size_t)max_bytes + 1);
    if (!tmp) return sexp_str(dst, cap, pos, key, "");
    int  tlen = max_bytes;
    memcpy(tmp, val, (size_t)tlen);
    while (tlen > 0 && ((unsigned char)tmp[tlen] & 0xC0) == 0x80) tlen--;
    tmp[tlen] = '\0';
    int r = sexp_str(dst, cap, pos, key, tmp);
    free(tmp);
    return r;
}

/* ── Sentence-boundary-safe truncation (R011/R012) ───────────────────────── */
/*
 * Returns the number of bytes to include.  Always applies:
 *   1. Cap to max_bytes (UTF-8 safe).
 *   2. If the resulting text ends cleanly (last non-space char is .!?) → done.
 *   3. Otherwise walk back to find the last genuine sentence boundary so that
 *      mid-sentence chunk tails (e.g. "Step 1.3 — ") are never emitted.
 * Decimal-point false positives (e.g. "1.3 ") are skipped.
 */
static int truncate_at_sentence_boundary(const char *text, int max_bytes) {
    if (!text) return 0;
    int len = (int)strlen(text);
    int limit = (len < max_bytes) ? len : max_bytes;
    /* UTF-8 boundary safety */
    while (limit > 0 && ((unsigned char)text[limit] & 0xC0) == 0x80) limit--;

    /* Check whether the text already ends at a sentence boundary. */
    int end = limit;
    while (end > 0 &&
           (text[end - 1] == ' ' || text[end - 1] == '\n' ||
            text[end - 1] == '\r' || text[end - 1] == '\t'))
        end--;
    if (end > 0) {
        char last = text[end - 1];
        if (last == '.' || last == '!' || last == '?') return limit;
    }

    /* Walk back to find the last genuine sentence boundary. */
    int slen = limit;
    while (slen > 1) {
        char c = text[slen - 1];
        if (c == '.' || c == '!' || c == '?') {
            /* Skip decimal-point false positives ("1.3 " is not a sentence). */
            if (c == '.' && slen >= 2 &&
                isdigit((unsigned char)text[slen - 2])) { slen--; continue; }
            if (text[slen] == ' ' || text[slen] == '\n' ||
                text[slen] == '\r' || text[slen] == '\0')
                return slen;
        }
        slen--;
    }
    return limit;  /* fallback: no boundary found, hard cut */
}

/* ── Leading sentence-fragment skip (R011) ───────────────────────────────── */
/*
 * In SOP/procedure documents, instructions always start with a capitalised
 * imperative verb ("Configure", "Install", "Verify").  A chunk beginning
 * with any lowercase character is therefore almost always a mid-sentence
 * continuation fragment cut by the document chunker.  Skip to the next
 * sentence boundary unconditionally.
 */
static const char *skip_leading_fragment(const char *text) {
    if (!text || !text[0]) return text;
    const char *p = text;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (!*p) return text;
    unsigned char first = (unsigned char)*p;
    if (first >= 'A' && first <= 'Z') return text;
    if (first >= '0' && first <= '9') return text;
    if (first >= 0x80)                return text;
    if (first == '"' || first == '(' || first == '[' || first == '\'')
        return text;
    /* Lowercase start: find the next sentence boundary. */
    int len = (int)strlen(p);
    for (int i = 1; i < len - 1; i++) {
        if ((p[i] == '.' || p[i] == '!' || p[i] == '?') &&
            (p[i + 1] == ' ' || p[i + 1] == '\n')) {
            int j = i + 1;
            while (p[j] == ' ' || p[j] == '\n' || p[j] == '\r') j++;
            if (p[j] != '\0') return p + j;
        }
    }
    return text;
}


/* ── Strip all "=== ... ===" header tokens (R007) ────────────────────────── */
/*
 * Token-based scanner: skips "=== TITLE ===" tokens wherever they appear —
 * whether at line-starts (newline-delimited text) or inline (flat-blob chunks
 * stored without newlines).  Newlines and \r are replaced with spaces.
 */
static int strip_section_headers(const char *text, char *buf, int cap) {
    const char *src = text;
    int dst = 0;
    while (*src && dst < cap - 2) {
        if (src[0] == '=' && src[1] == '=' && src[2] == '=') {
            /* Skip opening === */
            src += 3;
            /* Skip title content up to the closing === */
            while (*src && !(src[0] == '=' && src[1] == '=' && src[2] == '='))
                src++;
            /* Skip closing === if present */
            if (src[0] == '=') src += 3;
            /* Skip trailing spaces and at most one newline after the token */
            while (*src == ' ' || *src == '\t') src++;
            if (*src == '\r') src++;
            if (*src == '\n') src++;
            /* Ensure a space separator between surrounding content */
            if (dst > 0 && buf[dst - 1] != ' ') buf[dst++] = ' ';
            continue;
        }
        char c = *src++;
        if (c == '\n') {
            if (dst > 0 && buf[dst - 1] != ' ') buf[dst++] = ' ';
        } else if (c == '\r') {
            /* skip carriage return */
        } else if ((unsigned char)c < 0x20) {
            /* skip other control characters */
        } else {
            buf[dst++] = c;
        }
    }
    while (dst > 0 && buf[dst - 1] == ' ') dst--;
    buf[dst] = '\0';
    return dst;
}

/* ── Chunk content extractor (R006/R007/R011/R012) ───────────────────────── */
/*
 * Extract usable text from a raw chunk, writing into out_buf[out_cap].
 * Returns number of bytes written (0 if nothing usable).
 *
 * Strategy:
 *   - Chunk contains any "===" section headers (anywhere): strip all === lines
 *     and flatten to recover definitions and content across sections.
 *   - Chunk has no "===": skip any leading sentence fragment, then truncate.
 * In both cases, result is truncated at a sentence boundary within out_cap.
 */
static int extract_chunk_content(const char *raw_text, int max_bytes,
                                  char *out_buf, int out_cap) {
    if (!raw_text || !raw_text[0] || !out_buf || out_cap <= 1) return 0;

    /* Never exceed the actual copy buffer — ensures sentence-boundary
     * truncation fires before the hard out_cap clamp. */
    if (max_bytes > out_cap - 1) max_bytes = out_cap - 1;

    const char *text = raw_text;
    while (*text == ' ' || *text == '\t' || *text == '\r' || *text == '\n') text++;
    if (!*text) return 0;

    const char *src;
    int         tlen;

    if (strstr(text, "===") != NULL) {
        /* Chunk contains section headers anywhere: strip all === lines and
         * flatten.  Catches BOM-prefixed chunks, chunks with document title
         * before the first === header, and mid-document section boundaries. */
        char stripped[2048];
        if (strip_section_headers(text, stripped, sizeof(stripped)) <= 0) return 0;
        src  = skip_leading_fragment(stripped);
        if (!src || !src[0]) return 0;
        tlen = truncate_at_sentence_boundary(src, max_bytes);
    } else {
        /* No section headers: skip any leading mid-sentence fragment and
         * truncate at a sentence boundary. */
        src  = skip_leading_fragment(text);
        if (!src || !src[0]) return 0;
        tlen = truncate_at_sentence_boundary(src, max_bytes);
    }

    if (tlen <= 0) return 0;
    int copy = tlen < out_cap - 1 ? tlen : out_cap - 1;
    memcpy(out_buf, src, (size_t)copy);
    out_buf[copy] = '\0';
    return copy;
}

/* ── Topic coherence filter (R007/R008/R024) ─────────────────────────────── */
static int coherence_filter(const ari_ctx_result_t *ctx,
                             int *accepted, int cap,
                             float coherence_ratio, float score_drop_gate) {
    if (!ctx || ctx->chunk_count == 0 || !accepted || cap <= 0) return 0;
    float threshold  = ctx->top_score * coherence_ratio;
    float prev_score = ctx->top_score;
    int   count      = 0;
    for (int i = 0; i < ctx->chunk_count && count < cap; i++) {
        float s = ctx->chunks[i].score;
        if (s < threshold) continue;
        if (count > 0 && prev_score > 0.0f &&
            (s / prev_score) < score_drop_gate) break;
        accepted[count++] = i;
        prev_score = s;
    }
    return count;
}

/* ── Fragment-start rejection (AR-03 Plan Quality) ────────────────────────── */
static int starts_like_fragment(const char *text) {
    static const char *frags[] = {
        "or ", "and ", "of ", "the ", "a ", "in ",
        "to ", "for ", "by ", "on ", "at ", NULL
    };
    int i, j, flen;
    for (i = 0; frags[i]; i++) {
        flen = (int)strlen(frags[i]);
        int match = 1;
        for (j = 0; j < flen; j++) {
            if ((char)tolower((unsigned char)text[j]) != frags[i][j]) {
                match = 0; break;
            }
        }
        if (match) return 1;
    }
    return 0;
}

/* ── Action-word presence detection (AR-03 Plan Quality) ──────────────────── */
static const char *s_action_words[] = {
    "navigate", "click", "login", "open", "find", "extract",
    "enter", "submit", "verify", "check", "wait", "get",
    "set", "fill", "select", "read", "write", "send",
    "call", "post", "fetch", "validate", "launch", NULL
};

static int has_action_word(const char *text) {
    char lower[256];
    int i, tlen;
    if (!text) return 0;
    tlen = (int)strlen(text);
    if (tlen >= (int)sizeof(lower)) tlen = (int)sizeof(lower) - 1;
    for (i = 0; i < tlen; i++)
        lower[i] = (char)tolower((unsigned char)text[i]);
    lower[tlen] = '\0';
    for (i = 0; s_action_words[i]; i++)
        if (strstr(lower, s_action_words[i])) return 1;
    return 0;
}

/* ── Step quality filter (AR-03) ─────────────────────────────────────────── */
static int step_is_usable(const char *text, int len) {
    if (!text || len < 15) return 0;

    int alpha = 0;
    for (int i = 0; i < len; i++)
        if ((text[i]>='a'&&text[i]<='z')||(text[i]>='A'&&text[i]<='Z'))
            alpha++;
    if (alpha < 4) return 0;

    if (text[len-1] == ':') return 0;

    int words = 0, in_word = 0;
    for (int i = 0; i < len; i++) {
        if (text[i]==' '||text[i]=='\t') in_word = 0;
        else if (!in_word) { words++; in_word = 1; }
    }
    if (words < 3) return 0;

    if (starts_like_fragment(text)) return 0;

    int min_len = has_action_word(text) ? 15 : 35;
    if (len < min_len) return 0;

    return 1;
}

/* ── Numbered-step detection (R013/R014/R015/R016) ──────────────────────── */
typedef struct { int offset; int len; } step_span_t;

static int detect_steps(const char *text, step_span_t *spans, int max_spans) {
    if (!text || !spans || max_spans <= 0) return 0;
    int count    = 0;
    int tlen     = (int)strlen(text);
    int expected = 1;
    for (int i = 0; i <= tlen - 3 && count < max_spans; ) {
        int at_boundary = (i == 0) || (i > 0 && text[i - 1] == '\n');
        if (!at_boundary) { i++; continue; }
        if (!isdigit((unsigned char)text[i])) { i++; continue; }
        int j = i;
        while (j < tlen && isdigit((unsigned char)text[j])) j++;
        int num = atoi(text + i);
        if (num != expected) { i++; continue; }
        if (j >= tlen) { i++; continue; }
        if ((text[j] != '.' && text[j] != ')') || j + 1 >= tlen || text[j + 1] != ' ')
            { i++; continue; }
        int start = j + 2;
        int end   = start;
        while (end < tlen) {
            if (text[end] == '\n') {
                int k = end + 1;
                while (k < tlen && isdigit((unsigned char)text[k])) k++;
                if (k > end + 1) {
                    int peek = atoi(text + end + 1);
                    if (peek == expected + 1) break;
                }
            }
            end++;
        }
        while (end > start && (text[end - 1] == '\n' || text[end - 1] == '\r' ||
                                text[end - 1] == ' '))
            end--;
        spans[count].offset = start;
        spans[count].len    = end - start;
        count++;
        expected++;
        i = (end < tlen) ? end : tlen;
    }
    return count;
}

/* ── Source provenance block (R010) ──────────────────────────────────────── */
static int emit_sources_block(char *dst, int cap, int pos,
                               const ari_ctx_result_t *ctx,
                               const int *accepted, int naccepted) {
    if (!ctx || naccepted <= 0 || !accepted) return pos;
    char nbuf[16];
    snprintf(nbuf, sizeof(nbuf), "%d", naccepted);
    pos = safe_append(dst, cap, pos, " (sources ", 10);
    pos = safe_append(dst, cap, pos, nbuf, -1);
    for (int fi = 0; fi < naccepted && pos < cap - 64; fi++) {
        const ari_ctx_chunk_t *c = &ctx->chunks[accepted[fi]];
        pos = safe_append(dst, cap, pos, " (source", 8);
        if (c->chunk_id && c->chunk_id[0])
            pos = sexp_str (dst, cap, pos, "id",   c->chunk_id);
        if (c->source   && c->source[0])
            pos = sexp_str (dst, cap, pos, "from", c->source);
        {
            char sbuf[16];
            snprintf(sbuf, sizeof(sbuf), "%.3f", (double)c->score);
            pos = sexp_atom(dst, cap, pos, "score", sbuf);
        }
        if (c->type    && c->type[0])    pos = sexp_atom(dst, cap, pos, "type",    c->type);
        if (c->concept && c->concept[0]) pos = sexp_str (dst, cap, pos, "concept", c->concept);
        pos = safe_append(dst, cap, pos, ")", 1);
    }
    return safe_append(dst, cap, pos, ")", 1);
}

/* ── Multi-dimensional confidence (R023) ─────────────────────────────────── */
static int emit_confidence_detail(char *dst, int cap, int pos,
                                   float retrieval_conf,
                                   float intent_conf,
                                   float combined_conf) {
    pos = safe_append(dst, cap, pos, " (confidence-detail", 19);
    pos = sexp_float (dst, cap, pos, "retrieval", retrieval_conf);
    pos = sexp_float (dst, cap, pos, "intent",    intent_conf);
    pos = sexp_float (dst, cap, pos, "combined",  combined_conf);
    return safe_append(dst, cap, pos, ")", 1);
}

/* ── Output schema validation (R022/R004) ───────────────────────────────── */
static int validate_sexp_output(const char *output, int len) {
    if (!output || len <= 0) return 0;
    if (output[0] != '(') return 0;
    if (output[len - 1] != ')') return 0;
    return (strncmp(output + 1, "ari:", 4) == 0) ? 1 : 0;
}

/* ── Chunk concept → Valaiorp tool ID mapping ────────────────────────────── */
static const char *chunk_concept_to_tool(const char *concept) {
    if (!concept) return "arivular";
    if (strstr(concept, "browser"))    return "playwright-ui-automation";
    if (strstr(concept, "windows_ui")) return "windows-ui-automation";
    if (strstr(concept, "api"))        return "api-tool";
    if (strstr(concept, "excel"))      return "excel-tool";
    if (strstr(concept, "csv"))        return "csv-tool";
    if (strstr(concept, "json"))       return "json-tool";
    if (strstr(concept, "xml"))        return "xml-tool";
    if (strstr(concept, "word"))       return "word-tool";
    if (strstr(concept, "file"))       return "txt-tool";
    if (strstr(concept, "folder"))     return "folder-tool";
    if (strstr(concept, "workflow"))   return "arivular";
    if (strstr(concept, "recovery"))   return "arivular";
    return "arivular";
}

/* ── Best-effort argument value extraction (Option A) ─────────────────────── */
/* These are deterministic, conservative heuristics — they fill an arg only when
 * a value is clearly present in the document entities or the user prompt. Many
 * params will legitimately remain unbound. */

/* First http(s) URL token in `text`. */
static int find_url(const char *text, char *out, int cap) {
    const char *p = text ? strstr(text, "http") : NULL;
    int n = 0;
    if (!p) return 0;
    while (p[n] && p[n] != ' ' && p[n] != '\t' && p[n] != '\n' && p[n] != '\r' &&
           p[n] != '"' && p[n] != ')' && p[n] != '(' && p[n] != ',' && n < cap - 1) {
        out[n] = p[n]; n++;
    }
    out[n] = '\0';
    return n > 0;
}

/* First standalone HTTP verb in `text` (case-insensitive), emitted upper-case. */
static int find_verb(const char *text, char *out, int cap) {
    static const char *verbs[] =
        { "GET", "POST", "PUT", "DELETE", "PATCH", "HEAD", "OPTIONS", NULL };
    if (!text) return 0;
    for (int i = 0; verbs[i]; i++) {
        int vl = (int)strlen(verbs[i]);
        for (const char *p = text; *p; p++) {
            int k = 0;
            while (k < vl && p[k] &&
                   toupper((unsigned char)p[k]) == verbs[i][k]) k++;
            if (k == vl) {
                char before = (p == text) ? ' ' : p[-1];
                char after  = p[vl];
                if (!isalpha((unsigned char)before) && !isalpha((unsigned char)after)) {
                    snprintf(out, cap, "%s", verbs[i]);
                    return 1;
                }
            }
        }
    }
    return 0;
}

/* `key: value` or `key = value` (quoted or bareword) in `text`, case-insensitive key. */
static int find_kv(const char *text, const char *key, char *out, int cap) {
    int kl = (int)strlen(key);
    if (!text || kl == 0) return 0;
    for (const char *p = text; *p; p++) {
        int k = 0;
        while (k < kl && p[k] &&
               tolower((unsigned char)p[k]) == tolower((unsigned char)key[k])) k++;
        if (k != kl) continue;
        const char *q = p + kl;
        while (*q == ' ' || *q == '\t') q++;
        if (*q != ':' && *q != '=') continue;
        q++;
        while (*q == ' ' || *q == '\t') q++;
        int n = 0;
        if (*q == '"') {
            q++;
            while (*q && *q != '"' && n < cap - 1) out[n++] = *q++;
        } else {
            while (*q && *q != ' ' && *q != '\t' && *q != '\n' && *q != '\r' &&
                   *q != ')' && n < cap - 1) out[n++] = *q++;
        }
        out[n] = '\0';
        if (n > 0) return 1;
    }
    return 0;
}

/* Look up `(key "value")` or `(key value)` inside a parsed document S-expr. */
static int doc_lookup(const char *doc, const char *key, char *out, int cap) {
    int kl = (int)strlen(key);
    if (!doc || kl == 0) return 0;
    for (const char *p = strchr(doc, '('); p; p = strchr(p + 1, '(')) {
        const char *q = p + 1;
        while (*q == ' ') q++;
        int k = 0;
        while (k < kl && q[k] &&
               tolower((unsigned char)q[k]) == tolower((unsigned char)key[k])) k++;
        if (k != kl || (q[kl] != ' ' && q[kl] != '"')) continue;
        const char *r = q + kl;
        while (*r == ' ') r++;
        int n = 0;
        if (*r == '"') {
            r++;
            while (*r && *r != '"' && n < cap - 1) out[n++] = *r++;
        } else {
            while (*r && *r != ')' && *r != ' ' && n < cap - 1) out[n++] = *r++;
        }
        out[n] = '\0';
        if (n > 0) return 1;
    }
    return 0;
}

/* Resolve one param's value from document entities, then prompt heuristics. */
static int arg_value_for(const ari_toolcat_param_t *p,
                         const char *doc, const char *prompt,
                         char *out, int cap) {
    out[0] = '\0';
    if (!p) return 0;
    if (doc && doc_lookup(doc, p->name, out, cap) && out[0]) return 1;
    if (prompt && prompt[0]) {
        char lname[ARI_TOOLCAT_PARAM_LEN];
        int i = 0;
        for (; p->name[i] && i < (int)sizeof(lname) - 1; i++)
            lname[i] = (char)tolower((unsigned char)p->name[i]);
        lname[i] = '\0';
        if (strstr(lname, "url") || strstr(lname, "uri") || strstr(lname, "endpoint")) {
            if (find_url(prompt, out, cap) && out[0]) return 1;
        }
        if (strcmp(lname, "method") == 0 || strstr(lname, "verb")) {
            if (find_verb(prompt, out, cap) && out[0]) return 1;
        }
        if (find_kv(prompt, p->name, out, cap) && out[0]) return 1;
    }
    return 0;
}

/* Pick the tool name for a step (registry match → concept fallback) and build a
 * best-effort " (arg (name …)(value …))…" list into args_out. */
static void step_tool_and_args(ari_generator_t *g,
                               const char *action_text, const char *concept,
                               char *tool_out, int tool_cap,
                               char *args_out, int args_cap) {
    const char *tool = NULL;
    args_out[0] = '\0';

    if (g->tools) {
        /* Function-calling style: the tool follows the user's goal first, then
         * the retrieved step text as a fallback. (The goal carries the actionable
         * intent — "GET … https://…" → api-tool — whereas a retrieved SOP chunk
         * often does not.) */
        if (g->arg_user_prompt)
            tool = ari_toolcat_resolve(g->tools, g->arg_user_prompt);
        if (!tool) {
            char combined[320];
            snprintf(combined, sizeof(combined), "%s %s",
                     action_text ? action_text : "", concept ? concept : "");
            tool = ari_toolcat_resolve(g->tools, combined);
        }
    }
    if (!tool) tool = chunk_concept_to_tool(concept);
    snprintf(tool_out, tool_cap, "%s", tool);

    if (g->tools) {
        const ari_toolcat_tool_t *td = ari_toolcat_find(g->tools, tool_out);
        if (td) {
            int pos = 0;
            for (int pi = 0; pi < td->param_count; pi++) {
                char val[256];
                if (arg_value_for(&td->params[pi], g->arg_doc_sexp,
                                  g->arg_user_prompt, val, sizeof(val)) && val[0]) {
                    pos = safe_append(args_out, args_cap, pos, " (arg", 5);
                    pos = sexp_str(args_out, args_cap, pos, "name", td->params[pi].name);
                    pos = sexp_str(args_out, args_cap, pos, "value", val);
                    pos = safe_append(args_out, args_cap, pos, ")", 1);
                }
            }
        }
    }
}

/* ── no-context error helper ─────────────────────────────────────────────── */
static int emit_no_context(char *dst, int cap, const char *lang) {
    int pos = 0;
    pos = safe_append(dst, cap, pos, "(ari:response", -1);
    pos = sexp_atom  (dst, cap, pos, "type", "error");
    pos = sexp_atom  (dst, cap, pos, "lang", lang);
    pos = sexp_atom  (dst, cap, pos, "code", "no-context");
    pos = sexp_str   (dst, cap, pos, "text",
                      "No operational context available for this query.");
    return safe_append(dst, cap, pos, ")", 1);
}

/* ── Main generate ───────────────────────────────────────────────────────── */
int ari_generator_generate(ari_generator_t              *g,
                            const char                   *input_utf8,
                            const ari_plan_t             *plan,
                            const ari_reasoning_result_t *reasoning,
                            const ari_ctx_result_t       *ctx,
                            char                         *output,
                            int                           cap,
                            ari_gen_stats_t              *stats) {
    if (!g || !plan || !output || cap <= 1) return ARI_ERR_CAPACITY;
    if (stats) memset(stats, 0, sizeof(*stats));
    output[0] = '\0';

    /* Pull response policy — fall back to calibrated defaults if not set. */
    float pol_coherence_ratio  = (g->policy_set && g->policy.response_coherence_ratio  > 0.0f) ? g->policy.response_coherence_ratio  : 0.87f;
    float pol_score_drop_gate  = (g->policy_set && g->policy.response_score_drop_gate  > 0.0f) ? g->policy.response_score_drop_gate  : 0.55f;
    int   pol_max_chunks       = (g->policy_set && g->policy.response_max_answer_chunks > 0)    ? g->policy.response_max_answer_chunks : 2;
    int   pol_max_steps        = (g->policy_set && g->policy.response_max_steps         > 0)    ? g->policy.response_max_steps         : ARI_MAX_STEPS_CAP;
    if (pol_max_steps > ARI_MAX_STEPS_CAP) pol_max_steps = ARI_MAX_STEPS_CAP;

    const char            *lang = plan->lang_code[0] ? plan->lang_code : "en";
    const lang_template_t *tmpl = find_template(g, lang);
    int pos = 0;

    int ctx_ok = (ctx && ctx->chunk_count > 0 && ctx->valid);

    int needs_ctx = 0;
    for (int i = 0; i < plan->step_count; i++)
        if (plan->steps[i].requires_context) { needs_ctx = 1; break; }

    switch (plan->mode) {

        /* ── (ari:response (type greeting) ...) ──────────────────────── */
        case ARI_RESPONSE_GREETING:
            pos = safe_append(output, cap, pos, "(ari:response", -1);
            pos = sexp_atom  (output, cap, pos, "type", "greeting");
            pos = sexp_atom  (output, cap, pos, "lang", lang);
            pos = sexp_str   (output, cap, pos, "text", tmpl->greeting);
            pos = safe_append(output, cap, pos, ")", 1);
            if (stats) { stats->used_context = 0;
                         stats->response_confidence = 0.95f; }
            break;

        /* ── (ari:response (type error) ...) ─────────────────────────── */
        case ARI_RESPONSE_ERROR:
            pos = safe_append(output, cap, pos, "(ari:response", -1);
            pos = sexp_atom  (output, cap, pos, "type", "error");
            pos = sexp_atom  (output, cap, pos, "lang", lang);
            pos = sexp_atom  (output, cap, pos, "code", "insufficient-info");
            pos = sexp_str   (output, cap, pos, "text", tmpl->fallback);
            pos = safe_append(output, cap, pos, ")", 1);
            if (stats) { stats->used_context = 0;
                         stats->response_confidence = 0.30f; }
            break;

        /* ── (ari:response (type clarify) ...) ───────────────────────── */
        case ARI_RESPONSE_CLARIFY:
            pos = safe_append(output, cap, pos, "(ari:response", -1);
            pos = sexp_atom  (output, cap, pos, "type", "clarify");
            pos = sexp_atom  (output, cap, pos, "lang", lang);
            pos = sexp_str   (output, cap, pos, "text", tmpl->clarify);
            pos = safe_append(output, cap, pos, ")", 1);
            if (stats) { stats->used_context = 0;
                         stats->response_confidence = 0.50f; }
            break;

        /* ── (ari:plan ...) ───────────────────────────────────────────── */
        case ARI_RESPONSE_PLAN: {
            if (needs_ctx && !ctx_ok) {
                pos = emit_no_context(output, cap, lang);
                if (stats) stats->response_confidence = 0.0f;
                break;
            }

            /* Apply coherence filter over retrieved chunks (same as QA path). */
            int accepted[ARI_CTX_MAX_CHUNKS];
            int naccepted = 0;
            if (ctx_ok) {
                naccepted = coherence_filter(ctx, accepted, ARI_CTX_MAX_CHUNKS,
                                             pol_coherence_ratio, pol_score_drop_gate);
            }

            /* Collect operational steps from coherence-filtered chunks. */
            char step_texts  [ARI_MAX_STEPS_CAP][256];
            char step_tools  [ARI_MAX_STEPS_CAP][64];
            char step_reasons[ARI_MAX_STEPS_CAP][128];
            char step_args   [ARI_MAX_STEPS_CAP][512];
            int  step_count = 0;

            for (int fi = 0;
                 fi < naccepted && step_count < pol_max_steps;
                 fi++) {

                int         ci   = accepted[fi];
                const char *text = ctx->chunks[ci].text;
                if (!text || !text[0]) continue;

                const char *cls = poison_scan(text);
                if (cls) {
                    ARI_LOG_W("gen", "R44: plan chunk[%d] excluded — class %s",
                              ci, cls);
                    continue;
                }

                /* Try to extract numbered procedure steps from this chunk. */
                step_span_t spans[ARI_MAX_STEPS_CAP];
                int n = detect_steps(text, spans, pol_max_steps - step_count);

                if (n > 0) {
                    for (int si = 0;
                         si < n && step_count < pol_max_steps;
                         si++) {

                        int slen = spans[si].len < 255 ? spans[si].len : 255;
                        if (!step_is_usable(text + spans[si].offset, slen)) continue;

                        memcpy(step_texts[step_count],
                               text + spans[si].offset, (size_t)slen);
                        step_texts[step_count][slen] = '\0';

                        step_tool_and_args(g, step_texts[step_count],
                                           ctx->chunks[ci].concept,
                                           step_tools[step_count],
                                           (int)sizeof(step_tools[step_count]),
                                           step_args[step_count],
                                           (int)sizeof(step_args[step_count]));

                        snprintf(step_reasons[step_count],
                                 sizeof(step_reasons[step_count]),
                                 "from %s/%s (score=%.2f)",
                                 ctx->chunks[ci].concept
                                     ? ctx->chunks[ci].concept : "unknown",
                                 ctx->chunks[ci].section
                                     ? ctx->chunks[ci].section : "unknown",
                                 ctx->chunks[ci].score);
                        step_count++;
                    }
                } else {
                    /* No numbered steps — use the first sentence of this chunk. */
                    char chunk_content[512];
                    int  cc_len = extract_chunk_content(text, 250,
                                                        chunk_content,
                                                        sizeof(chunk_content));
                    if (cc_len > 0 && step_count < pol_max_steps) {
                        int flen = 0;
                        while (flen < cc_len && chunk_content[flen]) {
                            if (chunk_content[flen] == '.' ||
                                chunk_content[flen] == '!' ||
                                chunk_content[flen] == '?') {
                                flen++;
                                break;
                            }
                            flen++;
                        }
                        chunk_content[flen] = '\0';

                        strncpy(step_texts[step_count], chunk_content,
                                sizeof(step_texts[step_count]) - 1);
                        step_texts[step_count][sizeof(step_texts[step_count]) - 1] = '\0';

                        step_tool_and_args(g, step_texts[step_count],
                                           ctx->chunks[ci].concept,
                                           step_tools[step_count],
                                           (int)sizeof(step_tools[step_count]),
                                           step_args[step_count],
                                           (int)sizeof(step_args[step_count]));

                        snprintf(step_reasons[step_count],
                                 sizeof(step_reasons[step_count]),
                                 "from %s (score=%.2f)",
                                 ctx->chunks[ci].concept
                                     ? ctx->chunks[ci].concept : "unknown",
                                 ctx->chunks[ci].score);
                        step_count++;
                    }
                }
            }

            /* Fallback: fewer than 2 usable steps — supplement from top chunk. */
            if (step_count < 2 && ctx_ok && ctx->chunk_count > 0 &&
                step_count < pol_max_steps) {
                char chunk_content[512];
                int  cc_len = extract_chunk_content(ctx->chunks[0].text, 250,
                                                    chunk_content,
                                                    sizeof(chunk_content));
                if (cc_len > 0) {
                    int flen = 0;
                    while (flen < cc_len && chunk_content[flen]) {
                        if (chunk_content[flen] == '.' ||
                            chunk_content[flen] == '!' ||
                            chunk_content[flen] == '?') {
                            flen++;
                            break;
                        }
                        flen++;
                    }
                    chunk_content[flen] = '\0';
                    if (step_is_usable(chunk_content, flen)) {
                        int idx = step_count;
                        strncpy(step_texts[idx], chunk_content, 255);
                        step_texts[idx][255] = '\0';
                        step_tool_and_args(g, step_texts[idx], ctx->chunks[0].concept,
                                           step_tools[idx], (int)sizeof(step_tools[idx]),
                                           step_args[idx],  (int)sizeof(step_args[idx]));
                        snprintf(step_reasons[idx], sizeof(step_reasons[idx]),
                                 "best available context (score=%.2f)",
                                 ctx->chunks[0].score);
                        step_count++;
                    }
                }
            }

            /* Absolute fallback: still zero steps after all attempts. */
            if (step_count == 0) {
                if (input_utf8 && input_utf8[0]) {
                    int ilen = (int)strlen(input_utf8);
                    int cap2 = ilen < 255 ? ilen : 255;
                    memcpy(step_texts[0], input_utf8, (size_t)cap2);
                    step_texts[0][cap2] = '\0';
                } else {
                    strncpy(step_texts[0], "Execute the requested operation.",
                            255);
                    step_texts[0][255] = '\0';
                }
                step_tool_and_args(g, step_texts[0], NULL,
                                   step_tools[0], (int)sizeof(step_tools[0]),
                                   step_args[0],  (int)sizeof(step_args[0]));
                strncpy(step_reasons[0],
                        ctx_ok ? "no usable context extracted"
                               : "no retrieval context available",
                        sizeof(step_reasons[0]) - 1);
                step_count = 1;
            }

            /* Serialise as (ari:plan ...) S-expression. */
            pos = safe_append(output, cap, pos, "(ari:plan", -1);
            pos = sexp_atom  (output, cap, pos, "lang", lang);
            pos = sexp_str_bounded(output, cap, pos, "objective",
                                   input_utf8 ? input_utf8 : "", 512);
            pos = sexp_float (output, cap, pos, "confidence",
                              plan->total_confidence);

            for (int si = 0; si < step_count && pos < cap - 1; si++) {
                pos = safe_append(output, cap, pos, " (step", 6);
                pos = sexp_int  (output, cap, pos, "id",     si + 1);
                pos = sexp_str  (output, cap, pos, "action", step_texts[si]);
                pos = sexp_atom (output, cap, pos, "tool",   step_tools[si]);
                if (step_args[si][0]) {
                    pos = safe_append(output, cap, pos, " (args", 6);
                    pos = safe_append(output, cap, pos, step_args[si], -1);
                    pos = safe_append(output, cap, pos, ")", 1);
                }
                pos = sexp_str  (output, cap, pos, "reason", step_reasons[si]);
                pos = safe_append(output, cap, pos, ")", 1);
            }

            pos = safe_append(output, cap, pos, ")", 1);

            if (stats) {
                stats->used_context       = (naccepted > 0) ? 1 : 0;
                stats->source_count       = naccepted;
                stats->response_confidence =
                    ctx_ok ? (ctx->top_score * 0.8f + 0.15f)
                           : plan->total_confidence;
            }
            break;
        }

        /* ── (ari:response (type qa) ...) ────────────────────────────── */
        case ARI_RESPONSE_QA: {
            if (!ctx_ok) {
                pos = emit_no_context(output, cap, lang);
                if (stats) stats->response_confidence = 0.0f;
                break;
            }

            /* R007/R008: coherence filter. */
            int accepted[ARI_CTX_MAX_CHUNKS];
            int naccepted = coherence_filter(ctx, accepted, ARI_CTX_MAX_CHUNKS,
                                             pol_coherence_ratio, pol_score_drop_gate);
            if (naccepted == 0) {
                ARI_LOG_W("gen", "coherence filter excluded all chunks");
                pos = emit_no_context(output, cap, lang);
                if (stats) stats->response_confidence = 0.0f;
                break;
            }
            ARI_LOG_D("gen", "coherence filter: %d/%d chunks accepted",
                      naccepted, ctx->chunk_count);

            pos = safe_append(output, cap, pos, "(ari:response", -1);
            pos = sexp_atom  (output, cap, pos, "type", "qa");
            pos = sexp_atom  (output, cap, pos, "lang", lang);
            pos = sexp_str_bounded(output, cap, pos, "query",
                                   input_utf8 ? input_utf8 : "", 120);

            /* Assemble answer from coherence-filtered, poison-scanned chunks.
             * Each chunk is processed through extract_chunk_content which
             * handles leading === headers, fragment skipping, section trimming,
             * and sentence-boundary truncation. */
            {
                char ans[2048];
                int  alen       = 0;
                int  injected   = 0;
                int  chunks_used = 0;
                ans[0] = '\0';

                for (int fi = 0;
                     fi < naccepted &&
                     alen < (int)sizeof(ans) - 4 &&
                     chunks_used < pol_max_chunks; fi++) {

                    int         i    = accepted[fi];
                    const char *text = ctx->chunks[i].text;
                    if (!text || !text[0]) continue;

                    const char *cls = poison_scan(text);
                    if (cls) {
                        ARI_LOG_W("gen", "R44: qa chunk[%d] excluded — "
                                  "class %s", i, cls);
                        continue;
                    }

                    int avail = (int)sizeof(ans) - alen - 2;
                    if (avail <= 0) break;

                    /* R006/R007/R011/R012: clean chunk content. */
                    char chunk_content[1024];
                    int  cc_len = extract_chunk_content(text, avail,
                                                        chunk_content,
                                                        sizeof(chunk_content));
                    if (cc_len <= 0) continue;

                    if (injected > 0 && alen < (int)sizeof(ans) - 2)
                        ans[alen++] = ' ';
                    memcpy(ans + alen, chunk_content, (size_t)cc_len);
                    alen += cc_len;
                    ans[alen] = '\0';
                    injected++;
                    chunks_used++;
                }

                if (injected == 0) {
                    pos = sexp_str(output, cap, pos, "answer", tmpl->fallback);
                    if (stats) stats->used_context = 0;
                } else {
                    /* R013-R016: detect numbered procedure steps. */
                    step_span_t spans[ARI_MAX_STEPS_CAP];
                    int nsteps = detect_steps(ans, spans, pol_max_steps);

                    if (nsteps >= 2) {
                        pos = safe_append(output, cap, pos, " (steps", 7);
                        for (int si = 0; si < nsteps && pos < cap - 64; si++) {
                            pos = safe_append(output, cap, pos, " (step", 6);
                            pos = sexp_int   (output, cap, pos, "n", si + 1);
                            pos = sexp_str_n (output, cap, pos, "text",
                                              ans + spans[si].offset,
                                              spans[si].len);
                            pos = safe_append(output, cap, pos, ")", 1);
                        }
                        pos = safe_append(output, cap, pos, ")", 1);
                        ARI_LOG_D("gen", "procedure detected: %d steps", nsteps);
                    } else {
                        pos = sexp_str(output, cap, pos, "answer", ans);
                    }

                    if (stats) {
                        stats->used_context = 1;
                        stats->source_count = injected;
                    }
                }
            }

            /* R010: source provenance (all retrieved chunks, not just used). */
            pos = emit_sources_block(output, cap, pos, ctx,
                                     accepted, naccepted);

            /* Scalar confidence + R023 multi-dimensional detail. */
            {
                float retrieval_conf = ctx->top_score * 0.8f + 0.15f;
                float intent_conf    = reasoning
                                       ? reasoning->intent_confidence : 0.5f;
                float combined = retrieval_conf * 0.6f + intent_conf * 0.4f;
                pos = sexp_float(output, cap, pos, "confidence", combined);
                pos = emit_confidence_detail(output, cap, pos,
                                             retrieval_conf,
                                             intent_conf, combined);
            }

            pos = safe_append(output, cap, pos, ")", 1);
            if (stats)
                stats->response_confidence = ctx->top_score * 0.8f + 0.15f;
            break;
        }

        /* ── (ari:response (type summary) ...) ───────────────────────── */
        case ARI_RESPONSE_SUMMARY: {
            if (!ctx_ok) {
                pos = emit_no_context(output, cap, lang);
                if (stats) stats->response_confidence = 0.0f;
                break;
            }
            int accepted[ARI_CTX_MAX_CHUNKS];
            int naccepted = coherence_filter(ctx, accepted, ARI_CTX_MAX_CHUNKS,
                                             pol_coherence_ratio, pol_score_drop_gate);

            pos = safe_append(output, cap, pos, "(ari:response", -1);
            pos = sexp_atom  (output, cap, pos, "type", "summary");
            pos = sexp_atom  (output, cap, pos, "lang", lang);

            int injected = 0;
            for (int fi = 0; fi < naccepted && pos < cap - 64; fi++) {
                int         i    = accepted[fi];
                const char *text = ctx->chunks[i].text;
                if (!text || !text[0]) continue;
                const char *cls = poison_scan(text);
                if (cls) {
                    ARI_LOG_W("gen", "R44: summary chunk[%d] excluded — "
                              "class %s", i, cls);
                    continue;
                }
                char sentence[256];
                int  slen = extract_chunk_content(text, 150,
                                                   sentence, sizeof(sentence));
                if (slen <= 0) continue;
                /* Keep only first sentence of the extracted content. */
                int flen = 0;
                while (sentence[flen] && flen < slen) {
                    char c = sentence[flen];
                    if (c == '.' || c == '!' || c == '?') { flen++; break; }
                    flen++;
                }
                sentence[flen] = '\0';
                pos = sexp_str(output, cap, pos, "point", sentence);
                injected++;
            }
            if (injected == 0)
                pos = sexp_str(output, cap, pos, "point", tmpl->fallback);
            if (naccepted > 0)
                pos = emit_sources_block(output, cap, pos, ctx,
                                         accepted, naccepted);
            pos = safe_append(output, cap, pos, ")", 1);
            if (stats) {
                stats->used_context        = injected > 0 ? 1 : 0;
                stats->source_count        = injected;
                stats->response_confidence =
                    injected > 0 ? (ctx->top_score * 0.8f + 0.15f) : 0.20f;
            }
            break;
        }

        default:
            pos = safe_append(output, cap, pos, "(ari:response", -1);
            pos = sexp_atom  (output, cap, pos, "type",  "error");
            pos = sexp_atom  (output, cap, pos, "lang",  lang);
            pos = sexp_atom  (output, cap, pos, "code",  "unknown-mode");
            pos = sexp_str   (output, cap, pos, "text",  tmpl->fallback);
            pos = safe_append(output, cap, pos, ")", 1);
            if (stats) stats->response_confidence = 0.0f;
            break;
    }

    /* R022/R004: post-generation schema validation. */
    if (!validate_sexp_output(output, pos)) {
        ARI_LOG_W("gen", "R022: output failed schema validation — "
                  "len=%d first='%c'", pos, pos > 0 ? output[0] : '?');
        pos = 0; output[0] = '\0';
        pos = safe_append(output, cap, pos, "(ari:response", -1);
        pos = sexp_atom  (output, cap, pos, "type", "error");
        pos = sexp_atom  (output, cap, pos, "lang", lang);
        pos = sexp_atom  (output, cap, pos, "code", "schema-validation-failed");
        pos = sexp_str   (output, cap, pos, "text", tmpl->fallback);
        pos = safe_append(output, cap, pos, ")", 1);
        if (stats) stats->response_confidence = 0.0f;
    }

    int truncated = (pos >= cap - 1) ? 1 : 0;
    if (stats) {
        stats->chars_written = pos;
        stats->truncated     = truncated;
    }
    ARI_LOG_D("gen", "mode=%s chars=%d truncated=%d",
              ari_response_mode_name(plan->mode), pos, truncated);
    return pos;
}

/* ── Clarification response (R46) ────────────────────────────────────────── */
int ari_generator_generate_clarify(ari_generator_t *g,
                                    const char      *lang_code,
                                    char            *output,
                                    int              cap) {
    if (!g || !output || cap <= 1) return ARI_ERR_CAPACITY;
    output[0] = '\0';
    const char            *lang = lang_code ? lang_code : "en";
    const lang_template_t *tmpl = find_template(g, lang);
    int pos = 0;
    pos = safe_append(output, cap, pos, "(ari:response", -1);
    pos = sexp_atom  (output, cap, pos, "type", "clarify");
    pos = sexp_atom  (output, cap, pos, "lang", lang);
    pos = sexp_str   (output, cap, pos, "text", tmpl->clarify);
    pos = safe_append(output, cap, pos, ")", 1);
    return pos;
}

/* ── Template overrides (R49) ────────────────────────────────────────────── */
int ari_generator_set_greeting(ari_generator_t *g,
                                const char      *lang_code,
                                const char      *tmpl) {
    if (!g || !lang_code || !tmpl) return -1;
    const char *cls = poison_scan(tmpl);
    if (cls) {
        ARI_LOG_W("gen", "R49: greeting override rejected — class %s", cls);
        return ARI_ERR_INVALID_TEMPLATE;
    }
    for (int i = 0; i < g->template_count; i++) {
        if (strncmp(g->templates[i].lang_code, lang_code, 2) == 0) {
            strncpy(g->templates[i].greeting, tmpl, TEMPL_LEN - 1);
            g->templates[i].greeting[TEMPL_LEN - 1] = '\0';
            return 0;
        }
    }
    return -1;
}

int ari_generator_set_fallback(ari_generator_t *g,
                                const char      *lang_code,
                                const char      *tmpl) {
    if (!g || !lang_code || !tmpl) return -1;
    const char *cls = poison_scan(tmpl);
    if (cls) {
        ARI_LOG_W("gen", "R49: fallback override rejected — class %s", cls);
        return ARI_ERR_INVALID_TEMPLATE;
    }
    for (int i = 0; i < g->template_count; i++) {
        if (strncmp(g->templates[i].lang_code, lang_code, 2) == 0) {
            strncpy(g->templates[i].fallback, tmpl, TEMPL_LEN - 1);
            g->templates[i].fallback[TEMPL_LEN - 1] = '\0';
            return 0;
        }
    }
    return -1;
}
