/*
 * language_detector.c — Unicode block-based script and language detection.
 *
 * Algorithm:
 *   1. Walk UTF-8 codepoints and map each to a Unicode script bucket.
 *   2. Find the dominant script by character count.
 *   3. For Latin-script text, apply a diacritic-frequency heuristic to
 *      disambiguate common Western European languages.
 *   4. Return a lang_code (ISO 639-1) and confidence score.
 */
#include "include/language_detector.h"
#include "include/logger.h"

#include <string.h>
#include <stdlib.h>
#include <stdint.h>

/* ── UTF-8 decoder ───────────────────────────────────────────────────────── */
static int utf8_next(const unsigned char *s, const unsigned char *end,
                     uint32_t *cp) {
    if (s >= end) { *cp = 0; return 0; }
    unsigned char c = s[0];
    if ((c & 0x80) == 0x00) {
        *cp = c;
        return 1;
    }
    if ((c & 0xE0) == 0xC0 && s + 2 <= end) {
        *cp = ((uint32_t)(c & 0x1F) << 6) | (s[1] & 0x3F);
        return 2;
    }
    if ((c & 0xF0) == 0xE0 && s + 3 <= end) {
        *cp = ((uint32_t)(c & 0x0F) << 12)
            | ((uint32_t)(s[1] & 0x3F) << 6)
            |  (uint32_t)(s[2] & 0x3F);
        return 3;
    }
    if ((c & 0xF8) == 0xF0 && s + 4 <= end) {
        *cp = ((uint32_t)(c & 0x07) << 18)
            | ((uint32_t)(s[1] & 0x3F) << 12)
            | ((uint32_t)(s[2] & 0x3F) <<  6)
            |  (uint32_t)(s[3] & 0x3F);
        return 4;
    }
    /* Truncated or invalid sequence — emit replacement character, skip 1 byte. */
    *cp = 0xFFFD;
    return 1;
}

/* ── Unicode block → script ──────────────────────────────────────────────── */
static ari_script_t cp_to_script(uint32_t cp) {
    /* Basic Latin (printable) */
    if (cp >= 0x0021 && cp <= 0x007E) return ARI_SCRIPT_LATIN;
    /* Latin Extended */
    if (cp >= 0x00C0 && cp <= 0x024F) return ARI_SCRIPT_LATIN;
    if (cp >= 0x0250 && cp <= 0x02AF) return ARI_SCRIPT_LATIN;
    if (cp >= 0x1E00 && cp <= 0x1EFF) return ARI_SCRIPT_LATIN;
    /* Greek */
    if (cp >= 0x0370 && cp <= 0x03FF) return ARI_SCRIPT_GREEK;
    if (cp >= 0x1F00 && cp <= 0x1FFF) return ARI_SCRIPT_GREEK;
    /* Cyrillic */
    if (cp >= 0x0400 && cp <= 0x04FF) return ARI_SCRIPT_CYRILLIC;
    if (cp >= 0x0500 && cp <= 0x052F) return ARI_SCRIPT_CYRILLIC;
    /* Hebrew */
    if (cp >= 0x0590 && cp <= 0x05FF) return ARI_SCRIPT_HEBREW;
    /* Arabic */
    if (cp >= 0x0600 && cp <= 0x06FF) return ARI_SCRIPT_ARABIC;
    if (cp >= 0x0750 && cp <= 0x077F) return ARI_SCRIPT_ARABIC;
    if (cp >= 0xFB50 && cp <= 0xFDFF) return ARI_SCRIPT_ARABIC;
    /* Devanagari */
    if (cp >= 0x0900 && cp <= 0x097F) return ARI_SCRIPT_DEVANAGARI;
    /* Bengali */
    if (cp >= 0x0980 && cp <= 0x09FF) return ARI_SCRIPT_BENGALI;
    /* Tamil */
    if (cp >= 0x0B80 && cp <= 0x0BFF) return ARI_SCRIPT_TAMIL;
    /* Telugu */
    if (cp >= 0x0C00 && cp <= 0x0C7F) return ARI_SCRIPT_TELUGU;
    /* Kannada */
    if (cp >= 0x0C80 && cp <= 0x0CFF) return ARI_SCRIPT_KANNADA;
    /* Malayalam */
    if (cp >= 0x0D00 && cp <= 0x0D7F) return ARI_SCRIPT_MALAYALAM;
    /* Thai */
    if (cp >= 0x0E00 && cp <= 0x0E7F) return ARI_SCRIPT_THAI;
    /* Georgian */
    if (cp >= 0x10A0 && cp <= 0x10FF) return ARI_SCRIPT_GEORGIAN;
    /* Hangul */
    if (cp >= 0x1100 && cp <= 0x11FF) return ARI_SCRIPT_HANGUL;
    if (cp >= 0xAC00 && cp <= 0xD7AF) return ARI_SCRIPT_HANGUL;
    /* CJK Unified Ideographs + Hiragana + Katakana */
    if (cp >= 0x3040 && cp <= 0x9FFF) return ARI_SCRIPT_CJK;
    if (cp >= 0xF900 && cp <= 0xFAFF) return ARI_SCRIPT_CJK;
    if (cp >= 0x20000 && cp <= 0x2A6DF) return ARI_SCRIPT_CJK;
    return ARI_SCRIPT_UNKNOWN;
}

/* ── Latin language disambiguation via diacritic scoring ─────────────────── */
static const char *detect_latin_lang(const unsigned char *s,
                                      const unsigned char *end) {
    int fr=0, de=0, es=0, pt=0, it=0;
    const unsigned char *p = s;
    while (p < end) {
        uint32_t cp;
        int n = utf8_next(p, end, &cp);
        p += (n > 0) ? n : 1;
        /* French-exclusive markers */
        if (cp==0x00E9||cp==0x00C9||cp==0x00FB||cp==0x00CE||
            cp==0x0153||cp==0x00E6||cp==0x00C6)              { fr++; continue; }
        /* German-exclusive markers */
        if (cp==0x00E4||cp==0x00F6||cp==0x00FC||
            cp==0x00C4||cp==0x00D6||cp==0x00DC||cp==0x00DF)  { de++; continue; }
        /* Spanish-exclusive markers */
        if (cp==0x00F1||cp==0x00C1||cp==0x00ED||cp==0x00CD||
            cp==0x00FA||cp==0x00DA||cp==0x00BF||cp==0x00A1)  { es++; continue; }
        /* Portuguese-exclusive markers */
        if (cp==0x00E3||cp==0x00F5||cp==0x00C3||cp==0x00D5||
            cp==0x00E7||cp==0x00C7||cp==0x00F4||cp==0x00D4)  { pt++; continue; }
        /* Italian-exclusive markers */
        if (cp==0x00EC||cp==0x00CC||cp==0x00F2||cp==0x00D2)  { it++; continue; }
        /* Shared accented vowels: score multiple languages */
        if (cp==0x00E8||cp==0x00E0) { fr++; it++; }
        if (cp==0x00EA||cp==0x00E2) { fr++; pt++; }
        if (cp==0x00F9)             { fr++; it++; }
        if (cp==0x00E1)             { es++; pt++; }
    }
    /* Pick highest scorer; default to "en". */
    int max = 0; const char *lang = "en";
    if (fr > max) { max = fr; lang = "fr"; }
    if (de > max) { max = de; lang = "de"; }
    if (es > max) { max = es; lang = "es"; }
    if (pt > max) { max = pt; lang = "pt"; }
    if (it > max) { max = it; lang = "it"; }
    return lang;
}

/* ── Script → default language code ─────────────────────────────────────── */
static const char *script_default_lang(ari_script_t s) {
    switch (s) {
        case ARI_SCRIPT_TAMIL:      return "ta";
        case ARI_SCRIPT_DEVANAGARI: return "hi";
        case ARI_SCRIPT_ARABIC:     return "ar";
        case ARI_SCRIPT_CYRILLIC:   return "ru";
        case ARI_SCRIPT_CJK:        return "zh";
        case ARI_SCRIPT_HANGUL:     return "ko";
        case ARI_SCRIPT_HEBREW:     return "he";
        case ARI_SCRIPT_GREEK:      return "el";
        case ARI_SCRIPT_THAI:       return "th";
        case ARI_SCRIPT_GEORGIAN:   return "ka";
        case ARI_SCRIPT_TELUGU:     return "te";
        case ARI_SCRIPT_KANNADA:    return "kn";
        case ARI_SCRIPT_MALAYALAM:  return "ml";
        case ARI_SCRIPT_BENGALI:    return "bn";
        default:                    return "en";
    }
}

/* ── Script name table ───────────────────────────────────────────────────── */
static const char *const s_script_names[ARI_SCRIPT_COUNT] = {
    "Unknown", "Latin", "Tamil", "Devanagari", "Arabic",
    "Cyrillic", "CJK", "Hangul", "Hebrew", "Greek",
    "Georgian", "Thai", "Telugu", "Kannada", "Malayalam", "Bengali"
};

const char *ari_script_name(ari_script_t s) {
    if (s < 0 || s >= ARI_SCRIPT_COUNT) return "Unknown";
    return s_script_names[s];
}

/* ── Main detection ──────────────────────────────────────────────────────── */
int ari_lang_detect(const char *utf8_text, int len,
                    ari_lang_detection_t *out) {
    if (!utf8_text || !out) return -1;
    memset(out, 0, sizeof(*out));

    if (len <= 0) len = (int)strlen(utf8_text);
    if (len == 0) {
        strcpy(out->primary.lang_code, "en");
        out->primary.confidence = 0.5f;
        return 0;
    }

    const unsigned char *start = (const unsigned char *)utf8_text;
    const unsigned char *end   = start + len;
    const unsigned char *p     = start;

    int counts[ARI_SCRIPT_COUNT];
    memset(counts, 0, sizeof(counts));
    int total = 0;

    while (p < end) {
        uint32_t cp;
        int n = utf8_next(p, end, &cp);
        p += (n > 0) ? n : 1;
        /* Skip whitespace and control characters. */
        if (cp <= 0x0020 || cp == 0x00A0) continue;
        ari_script_t sc = cp_to_script(cp);
        if (sc >= 0 && sc < ARI_SCRIPT_COUNT) counts[sc]++;
        total++;
    }

    if (total == 0) {
        strcpy(out->primary.lang_code, "en");
        out->primary.confidence = 0.5f;
        return 0;
    }

    /* Find dominant script. */
    int dominant = ARI_SCRIPT_UNKNOWN, max_count = 0;
    int active = 0;
    for (int i = 1; i < ARI_SCRIPT_COUNT; i++) {
        if (counts[i] > max_count) { max_count = counts[i]; dominant = i; }
        if (counts[i] > 0) active++;
    }
    out->is_mixed = (active > 1) ? 1 : 0;

    float dom_ratio = (float)max_count / (float)total;
    float conf = (dom_ratio > 0.85f) ? 0.95f :
                 (dom_ratio > 0.65f) ? 0.80f :
                 (dom_ratio > 0.45f) ? 0.65f : 0.50f;

    out->primary.script      = (ari_script_t)dominant;
    out->primary.char_count  = total;
    out->primary.non_ascii_count = total - counts[ARI_SCRIPT_LATIN];
    out->primary.confidence  = conf;
    strncpy(out->primary.script_name, ari_script_name((ari_script_t)dominant),
            sizeof(out->primary.script_name) - 1);

    const char *lang_code = (dominant == ARI_SCRIPT_LATIN)
        ? detect_latin_lang(start, end)
        : script_default_lang((ari_script_t)dominant);
    strncpy(out->primary.lang_code, lang_code,
            sizeof(out->primary.lang_code) - 1);

    ARI_LOG_T("lang", "detect: script=%s lang=%s conf=%.2f mixed=%d",
              out->primary.script_name, out->primary.lang_code,
              conf, out->is_mixed);
    return 0;
}

ari_script_t ari_lang_detect_script(const char *utf8, int len) {
    ari_lang_detection_t det;
    if (ari_lang_detect(utf8, len, &det) != 0) return ARI_SCRIPT_UNKNOWN;
    return det.primary.script;
}

const char *ari_lang_vocab_suffix(const char *lang_code) {
    if (!lang_code) return "english";
    if (lang_code[0]=='t' && lang_code[1]=='a') return "tamil";
    if (lang_code[0]=='f' && lang_code[1]=='r') return "french";
    if (lang_code[0]=='d' && lang_code[1]=='e') return "german";
    if (lang_code[0]=='a' && lang_code[1]=='r') return "arabic";
    if (lang_code[0]=='r' && lang_code[1]=='u') return "russian";
    if (lang_code[0]=='z' && lang_code[1]=='h') return "chinese";
    if (lang_code[0]=='k' && lang_code[1]=='o') return "korean";
    if (lang_code[0]=='h' && lang_code[1]=='i') return "hindi";
    if (lang_code[0]=='h' && lang_code[1]=='e') return "hebrew";
    if (lang_code[0]=='e' && lang_code[1]=='l') return "greek";
    if (lang_code[0]=='t' && lang_code[1]=='h') return "thai";
    if (lang_code[0]=='k' && lang_code[1]=='a') return "georgian";
    if (lang_code[0]=='t' && lang_code[1]=='e') return "telugu";
    if (lang_code[0]=='k' && lang_code[1]=='n') return "kannada";
    if (lang_code[0]=='m' && lang_code[1]=='l') return "malayalam";
    if (lang_code[0]=='b' && lang_code[1]=='n') return "bengali";
    if (lang_code[0]=='e' && lang_code[1]=='s') return "spanish";
    if (lang_code[0]=='p' && lang_code[1]=='t') return "portuguese";
    if (lang_code[0]=='i' && lang_code[1]=='t') return "italian";
    return "english";
}
