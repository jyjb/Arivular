/*
 * tool_coordinator.h — Lightweight tool dispatch for Arivular.
 *
 * Tools are named callable units that the pipeline invokes when context
 * retrieval is insufficient (ESCALATE strategy).  Each tool receives the
 * normalized input text and writes a UTF-8 response into a caller-provided
 * buffer.
 *
 * Registration is explicit and synchronous.  Tools are matched by whole-word
 * case-insensitive match against the registered tool name — the name must
 * appear as a delimited token in the input, not as a substring (R12).  Tool
 * names must be registered in lowercase.  The first matching tool wins.
 *
 * Input length is capped at ARI_MAX_TOOL_INPUT_LEN before any match occurs.
 * If output_cap is below ARI_TOOL_MIN_OUTPUT_CAP the dispatch returns
 * ARI_ERR_BUF_TOO_SMALL (R13).
 */

#ifndef ARI_TOOL_COORDINATOR_H
#define ARI_TOOL_COORDINATOR_H

#ifdef __cplusplus
extern "C" {
#endif

/* ── Tool function signature ─────────────────────────────────────────────── */

/* A tool receives the raw input, writes a UTF-8 response into output, and
 * returns the number of bytes written (> 0) or 0 / negative on failure. */
typedef int (*ari_tool_fn)(const char *input_utf8,
                            char       *output_utf8,
                            int         output_cap,
                            void       *userdata);

/* ── Tool descriptor ─────────────────────────────────────────────────────── */
#define ARI_TOOL_NAME_MAX        48
#define ARI_TOOL_MAX             16

/* Input length ceiling applied inside ari_tool_dispatch() (R16/R42). */
#define ARI_MAX_TOOL_INPUT_LEN   16384

/* Minimum viable output_cap for ari_tool_dispatch() to proceed (R13).
 * Callers passing a smaller buffer receive ARI_ERR_BUF_TOO_SMALL. */
#define ARI_TOOL_MIN_OUTPUT_CAP  64

typedef struct {
    char        name       [ARI_TOOL_NAME_MAX]; /* match keyword in input   */
    char        description[128];               /* human-readable purpose   */
    ari_tool_fn fn;
    void       *userdata;
} ari_tool_descriptor_t;

/* ── Registry ────────────────────────────────────────────────────────────── */
typedef struct {
    ari_tool_descriptor_t tools[ARI_TOOL_MAX];
    int                   count;
} ari_tool_registry_t;

/* ── API ─────────────────────────────────────────────────────────────────── */

/* Register a tool.  name is the keyword matched against input text.
 * Returns 0 on success, -1 if registry is full or name is empty. */
int ari_tool_register(ari_tool_registry_t *reg,
                      const char          *name,
                      ari_tool_fn          fn,
                      void                *userdata,
                      const char          *description);

/* Dispatch: scan tools in registration order.  For each tool whose name
 * appears as a whole-word token (case-sensitive) in input_utf8, invoke it.
 * Returns the byte count written by the first successful tool (> 0).
 * Returns 0 if no tool matched or all tools returned non-positive counts.
 * Returns ARI_ERR_BUF_TOO_SMALL (negative) if output_cap < ARI_TOOL_MIN_OUTPUT_CAP.
 * Inputs longer than ARI_MAX_TOOL_INPUT_LEN are rejected (returns 0 after log).
 * Matching is case-insensitive on the input side; tool names must be lowercase. */
int ari_tool_dispatch(ari_tool_registry_t *reg,
                      const char          *input_utf8,
                      char                *output_utf8,
                      int                  output_cap);

#ifdef __cplusplus
}
#endif

#endif /* ARI_TOOL_COORDINATOR_H */
