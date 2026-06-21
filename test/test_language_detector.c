/*
 * test_language_detector.c — Unit tests for Unicode script and language
 * detection.  No external dependencies required.
 */
#include "../src/include/language_detector.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>

static int s_pass = 0, s_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { s_pass++; printf("[PASS] %s\n", (msg)); } \
    else       { s_fail++; printf("[FAIL] %s  (line %d)\n", (msg), __LINE__); } \
} while (0)

/* ── Test cases ──────────────────────────────────────────────────────────── */
static void test_english(void) {
    ari_lang_detection_t det;
    int rc = ari_lang_detect("Hello, this is a test of the language detector.", -1, &det);
    CHECK(rc == 0,                          "english: rc==0");
    CHECK(det.primary.script == ARI_SCRIPT_LATIN, "english: script=Latin");
    CHECK(strcmp(det.primary.lang_code, "en") == 0, "english: lang=en");
    CHECK(det.primary.confidence > 0.5f,    "english: confidence>0.5");
    CHECK(det.is_mixed == 0,                "english: not mixed");
}

static void test_french(void) {
    ari_lang_detection_t det;
    /* Contains French diacritics: é, è, à, â */
    ari_lang_detect("Bonjour, comment allez-vous? J'espère que vous êtes bien.",
                    -1, &det);
    CHECK(det.primary.script == ARI_SCRIPT_LATIN, "french: script=Latin");
    CHECK(strcmp(det.primary.lang_code, "fr") == 0, "french: lang=fr");
}

static void test_german(void) {
    ari_lang_detection_t det;
    ari_lang_detect("Wie geht es Ihnen? Ich möchte Würstchen und Käse.", -1, &det);
    CHECK(det.primary.script == ARI_SCRIPT_LATIN, "german: script=Latin");
    CHECK(strcmp(det.primary.lang_code, "de") == 0, "german: lang=de");
}

static void test_tamil(void) {
    ari_lang_detection_t det;
    /* Tamil Unicode block: U+0B80–U+0BFF */
    ari_lang_detect("வணக்கம்! இது ஒரு சோதனை.", -1, &det);
    CHECK(det.primary.script == ARI_SCRIPT_TAMIL,  "tamil: script=Tamil");
    CHECK(strcmp(det.primary.lang_code, "ta") == 0, "tamil: lang=ta");
    CHECK(det.primary.confidence > 0.5f,            "tamil: confidence>0.5");
}

static void test_arabic(void) {
    ari_lang_detection_t det;
    ari_lang_detect("مرحباً بالعالم! هذا اختبار للكشف عن اللغة.", -1, &det);
    CHECK(det.primary.script == ARI_SCRIPT_ARABIC, "arabic: script=Arabic");
    CHECK(strcmp(det.primary.lang_code, "ar") == 0, "arabic: lang=ar");
}

static void test_hindi(void) {
    ari_lang_detection_t det;
    ari_lang_detect("नमस्ते दुनिया! यह एक परीक्षण है।", -1, &det);
    CHECK(det.primary.script == ARI_SCRIPT_DEVANAGARI, "hindi: script=Devanagari");
    CHECK(strcmp(det.primary.lang_code, "hi") == 0,    "hindi: lang=hi");
}

static void test_chinese(void) {
    ari_lang_detection_t det;
    ari_lang_detect("你好世界！这是一个测试。", -1, &det);
    CHECK(det.primary.script == ARI_SCRIPT_CJK, "chinese: script=CJK");
    CHECK(strcmp(det.primary.lang_code, "zh") == 0, "chinese: lang=zh");
}

static void test_russian(void) {
    ari_lang_detection_t det;
    ari_lang_detect("Привет мир! Это тест для обнаружения языка.", -1, &det);
    CHECK(det.primary.script == ARI_SCRIPT_CYRILLIC, "russian: script=Cyrillic");
    CHECK(strcmp(det.primary.lang_code, "ru") == 0,  "russian: lang=ru");
}

static void test_empty_input(void) {
    ari_lang_detection_t det;
    int rc = ari_lang_detect("", -1, &det);
    CHECK(rc == 0,                           "empty: rc==0");
    CHECK(det.primary.lang_code[0] != '\0',  "empty: lang_code non-empty");
}

static void test_whitespace_only(void) {
    ari_lang_detection_t det;
    int rc = ari_lang_detect("   \t  \n  ", -1, &det);
    CHECK(rc == 0, "whitespace: rc==0");
    /* Should default gracefully. */
    CHECK(det.primary.lang_code[0] != '\0', "whitespace: lang_code set");
}

static void test_null_input(void) {
    ari_lang_detection_t det;
    int rc = ari_lang_detect(NULL, -1, &det);
    CHECK(rc != 0, "null input: returns error");
}

static void test_mixed_script(void) {
    ari_lang_detection_t det;
    /* Mix English and Tamil. */
    ari_lang_detect("Hello வணக்கம் hello வணக்கம் hello", -1, &det);
    CHECK(det.is_mixed == 1, "mixed: is_mixed=1");
}

static void test_script_name(void) {
    CHECK(strcmp(ari_script_name(ARI_SCRIPT_LATIN),      "Latin")      == 0, "name Latin");
    CHECK(strcmp(ari_script_name(ARI_SCRIPT_TAMIL),      "Tamil")      == 0, "name Tamil");
    CHECK(strcmp(ari_script_name(ARI_SCRIPT_ARABIC),     "Arabic")     == 0, "name Arabic");
    CHECK(strcmp(ari_script_name(ARI_SCRIPT_DEVANAGARI), "Devanagari") == 0, "name Devanagari");
    CHECK(strcmp(ari_script_name(ARI_SCRIPT_CJK),        "CJK")        == 0, "name CJK");
    CHECK(strcmp(ari_script_name(ARI_SCRIPT_UNKNOWN),    "Unknown")    == 0, "name Unknown");
}

static void test_detect_script_quick(void) {
    CHECK(ari_lang_detect_script("hello world", -1) == ARI_SCRIPT_LATIN,
          "quick script: English → Latin");
    CHECK(ari_lang_detect_script("வணக்கம்", -1) == ARI_SCRIPT_TAMIL,
          "quick script: Tamil");
}

static void test_len_param(void) {
    ari_lang_detection_t det;
    /* Only look at first 5 bytes "hello" — should be Latin/en. */
    ari_lang_detect("hello world and more text", 5, &det);
    CHECK(det.primary.script == ARI_SCRIPT_LATIN, "len param: Latin");
}

/* ── Entry point ─────────────────────────────────────────────────────────── */
int main(void) {
    printf("=== test_language_detector ===\n");

    test_english();
    test_french();
    test_german();
    test_tamil();
    test_arabic();
    test_hindi();
    test_chinese();
    test_russian();
    test_empty_input();
    test_whitespace_only();
    test_null_input();
    test_mixed_script();
    test_script_name();
    test_detect_script_quick();
    test_len_param();

    printf("\nResults: %d passed, %d failed\n", s_pass, s_fail);
    return (s_fail > 0) ? 1 : 0;
}
