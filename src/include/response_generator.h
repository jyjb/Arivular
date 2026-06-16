/*
 * response_generator.h — Assemble the final UTF-8 response string.
 *
 * All output is a valid S-expression in one of two forms:
 *   (ari:plan (lang L) (objective "O") (confidence C) (step ...) ...)
 *   (ari:response (type TYPE) (lang L) ...)
 *     TYPE = plan | greeting | error | qa | summary | clarify
 *
 * Text content in str-fields comes only from retrieved context chunks
 * and static language-specific templates — never from generative models.
 */
#ifndef ARIVULAR_RESPONSE_GENERATOR_H
#define ARIVULAR_RESPONSE_GENERATOR_H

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

#include "planning_engine.h"
#include "reasoning_engine.h"
#include "context_coordinator.h"
#include "tool_registry.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ── Generation stats ────────────────────────────────────────────────────── */
typedef struct {
    int   chars_written;
    int   truncated;        /* 1 if output was capped to budget */
    int   used_context;     /* 1 if retrieved chunks were included */
    int   source_count;
    float response_confidence;
} ari_gen_stats_t;

/* ── Per-language templates ──────────────────────────────────────────────── */
#define ARI_GEN_MAX_LANGS     8
#define ARI_GEN_TEMPLATE_LEN 320   /* multi-byte UTF-8 templates */

/* ── Generator handle (opaque) ───────────────────────────────────────────── */
typedef struct ari_generator ari_generator_t;

ARI_API ari_generator_t *ari_generator_create (void);
ARI_API void             ari_generator_destroy(ari_generator_t *g);
ARI_API int              ari_generator_init   (ari_generator_t *g);

/*
 * Generate response text into output_utf8[output_capacity].
 * Returns the number of characters written (>=0), or negative on error.
 * stats_out may be NULL.
 */
ARI_API int ari_generator_generate(ari_generator_t              *g,
                                    const char                   *input_utf8,
                                    const ari_plan_t             *plan,
                                    const ari_reasoning_result_t *reasoning,
                                    const ari_ctx_result_t       *ctx,
                                    char                         *output_utf8,
                                    int                           output_capacity,
                                    ari_gen_stats_t              *stats_out);

/*
 * Generate a structured clarification request using the language-appropriate
 * clarify template (R46).  Returns the number of bytes written.
 */
ARI_API int ari_generator_generate_clarify(ari_generator_t *g,
                                            const char      *lang_code,
                                            char            *output_utf8,
                                            int              output_capacity);

/*
 * Override greeting template for a specific language ("en", "ta", …).
 * The template content is validated by the corpus injection content policy
 * scanner (R49).  Returns ARI_ERR_INVALID_TEMPLATE if the content matches
 * any registered poison pattern class; returns -1 if the language is
 * unknown; returns 0 on success.
 */
ARI_API int ari_generator_set_greeting(ari_generator_t *g,
                                        const char      *lang_code,
                                        const char      *template_str);

/*
 * Override fallback (escalate) message for a language.
 * Same validation semantics as ari_generator_set_greeting() (R49).
 */
ARI_API int ari_generator_set_fallback(ari_generator_t *g,
                                        const char      *lang_code,
                                        const char      *template_str);

/* ── Option A: tool-aware generation ─────────────────────────────────────── */
/*
 * Provide the caller's tool catalog for this request so plan steps emit a real
 * registered tool name (matched against name+description) and a best-effort
 * (args …) node.  Pass NULL to clear (restores concept-keyword tool tagging).
 */
ARI_API void ari_generator_set_tools(ari_generator_t     *g,
                                     const ari_toolcat_t *tools);

/*
 * Provide value sources for best-effort argument filling: the parsed
 * document-entity S-expression (from ari_sp_parse_doc) and the raw user prompt.
 * Either may be NULL.  Pass (NULL, NULL) to clear.
 */
ARI_API void ari_generator_set_arg_sources(ari_generator_t *g,
                                           const char      *doc_sexp,
                                           const char      *user_prompt);

#ifdef __cplusplus
}
#endif

#endif /* ARIVULAR_RESPONSE_GENERATOR_H */
