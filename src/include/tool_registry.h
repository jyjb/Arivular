/*
 * tool_registry.h — Parsed view of the caller-supplied tool catalog.
 *
 * The consumer (e.g. THIRAVIYAN) passes a generic tool catalog to
 * arivular_process_structured() as an S-expression:
 *
 *   (tools
 *     (tool (name "api-tool") (description "HTTP method/url/body")
 *           (params (param (name "method")(type "string")(required true))
 *                   (param (name "url")   (type "string")(required true))))
 *     (tool (name "windows-ui-automation") (description "...")
 *           (params (param (name "input")(type "string")(required true)))))
 *
 * This is the ARIVULAR analogue of the `tools` array an LLM receives for
 * function-calling.  ARIVULAR stays product-independent: it never names a
 * specific framework — it only matches against whatever tools it is handed.
 *
 * The parser here is self-contained (no SLispManager dependency).
 *
 * NOTE: distinct from tool_coordinator.h's ari_tool_registry_t (the ESCALATE
 * callback registry).  This is the planning-time tool *catalog* — prefix
 * `ari_toolcat_` to avoid any collision.
 */
#ifndef ARIVULAR_TOOL_REGISTRY_H
#define ARIVULAR_TOOL_REGISTRY_H

#ifdef __cplusplus
extern "C" {
#endif

#define ARI_TOOLCAT_MAX          32
#define ARI_TOOLCAT_MAX_PARAMS    8
#define ARI_TOOLCAT_NAME_LEN     64
#define ARI_TOOLCAT_DESC_LEN    256
#define ARI_TOOLCAT_PARAM_LEN    48
#define ARI_TOOLCAT_TYPE_LEN     16

typedef struct {
    char name[ARI_TOOLCAT_PARAM_LEN];
    char type[ARI_TOOLCAT_TYPE_LEN];
    int  required;
} ari_toolcat_param_t;

typedef struct {
    char                name[ARI_TOOLCAT_NAME_LEN];
    char                description[ARI_TOOLCAT_DESC_LEN];
    ari_toolcat_param_t params[ARI_TOOLCAT_MAX_PARAMS];
    int                 param_count;
} ari_toolcat_tool_t;

typedef struct {
    ari_toolcat_tool_t tools[ARI_TOOLCAT_MAX];
    int                count;
} ari_toolcat_t;

/*
 * Parse a (tools …) S-expression into `out` (zeroed first).
 * NULL/empty input → out->count = 0.  Returns the number of tools parsed.
 * Tolerates parens and escaped quotes inside quoted values (e.g. descriptions).
 */
int ari_toolcat_parse(const char *tools_sexp, ari_toolcat_t *out);

/* Exact-name lookup; returns NULL if not present. */
const ari_toolcat_tool_t *ari_toolcat_find(const ari_toolcat_t *cat, const char *name);

/*
 * Token-score `text` against every tool's name+description and return the best
 * matching tool's name (pointer into `cat`), or NULL when no token overlaps.
 */
const char *ari_toolcat_resolve(const ari_toolcat_t *cat, const char *text);

#ifdef __cplusplus
}
#endif

#endif /* ARIVULAR_TOOL_REGISTRY_H */
