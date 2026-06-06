/*
 * language_detector.h — Unicode-aware script and language identification.
 *
 * Detects the dominant script (Latin, Tamil, Arabic, …) via Unicode block
 * analysis, then applies lightweight diacritic heuristics for Latin-script
 * language disambiguation.  No external dependencies.
 */
#ifndef ARIVULAR_LANGUAGE_DETECTOR_H
#define ARIVULAR_LANGUAGE_DETECTOR_H

#ifndef ARI_API
#  ifdef _WIN32
#    ifdef ARIVULAR_BUILD_DLL
#      define ARI_API __declspec(dllexport)
#    else
#      define ARI_API __declspec(dllimport)
#    endif
#  else
#    define ARI_API  __attribute__((visibility("default")))
#  endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ── Script enumeration ──────────────────────────────────────────────────── */
typedef enum {
    ARI_SCRIPT_UNKNOWN    =  0,
    ARI_SCRIPT_LATIN      =  1,
    ARI_SCRIPT_TAMIL      =  2,
    ARI_SCRIPT_DEVANAGARI =  3,
    ARI_SCRIPT_ARABIC     =  4,
    ARI_SCRIPT_CYRILLIC   =  5,
    ARI_SCRIPT_CJK        =  6,
    ARI_SCRIPT_HANGUL     =  7,
    ARI_SCRIPT_HEBREW     =  8,
    ARI_SCRIPT_GREEK      =  9,
    ARI_SCRIPT_GEORGIAN   = 10,
    ARI_SCRIPT_THAI       = 11,
    ARI_SCRIPT_TELUGU     = 12,
    ARI_SCRIPT_KANNADA    = 13,
    ARI_SCRIPT_MALAYALAM  = 14,
    ARI_SCRIPT_BENGALI    = 15,
    ARI_SCRIPT_COUNT      = 16
} ari_script_t;

#define ARI_LANG_CODE_MAX   8
#define ARI_SCRIPT_NAME_MAX 24
#define ARI_MAX_CANDIDATES  4

/* ── Per-language result ─────────────────────────────────────────────────── */
typedef struct {
    char         lang_code  [ARI_LANG_CODE_MAX];   /* ISO 639-1: "en","ta","fr" */
    char         script_name[ARI_SCRIPT_NAME_MAX];
    ari_script_t script;
    float        confidence;   /* 0.0–1.0 */
    int          char_count;
    int          non_ascii_count;
} ari_lang_result_t;

/* ── Full detection result ───────────────────────────────────────────────── */
typedef struct {
    ari_lang_result_t primary;
    ari_lang_result_t candidates[ARI_MAX_CANDIDATES];
    int               candidate_count;
    int               is_mixed;   /* >1 script detected */
} ari_lang_detection_t;

/* ── API ─────────────────────────────────────────────────────────────────── */

/* Detect language/script from len bytes of UTF-8 (pass len<=0 to use strlen). */
ARI_API int ari_lang_detect(const char *utf8_text, int len, ari_lang_detection_t *out);

/* Quick script-only detection. */
ARI_API ari_script_t ari_lang_detect_script(const char *utf8_text, int len);

/* Map script enum → human-readable name ("Tamil", "Latin", …). */
ARI_API const char *ari_script_name(ari_script_t script);

/*
 * Map an ISO 639-1 language code to the vocabulary logical-name suffix.
 *   "en" → "english",  "ta" → "tamil",  "fr" → "french", …
 * Use this to construct SORKUVAI logical names: "general." + suffix.
 * Unknown codes return "english".
 */
ARI_API const char *ari_lang_vocab_suffix(const char *lang_code);

#ifdef __cplusplus
}
#endif

#endif /* ARIVULAR_LANGUAGE_DETECTOR_H */
