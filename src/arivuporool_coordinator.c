/*
 * arivuporool_coordinator.c — Arivular wrapper for the ARIVUPOROOL domain
 *                             knowledge graph engine.
 *
 * When built without ARIVULAR_WITH_ARIVUPOROOL, all functions degrade:
 *   ari_avp_init()    returns -1 (logs a WARN)
 *   ari_avp_is_ready() returns 0
 *   ari_avp_enrich()  returns 0 (no enrichment)
 *   ari_avp_status()  writes "ARIVUPOROOL stub mode (not linked)"
 */
#include "arivular_internal.h"
#include "include/logger.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#ifdef ARIVULAR_WITH_ARIVUPOROOL
#  include "tharavu_dll.h"   /* tde_* reverse-lookup, only used when linked */
#  include "arivuporool.h"
#  define AVP_AVAILABLE 1
#else
#  define AVP_AVAILABLE 0
#endif

/* ── Internal struct ─────────────────────────────────────────────────────── */

struct ari_avp_coord {
    int initialized;
#if AVP_AVAILABLE
    avp_ctx_t   *avp;
    tde_handle_t vocab_h;    /* .ovoc handle for token → word reverse lookup */
#endif
};

/* ── Lifecycle ───────────────────────────────────────────────────────────── */

ari_avp_coord_t *ari_avp_create(void) {
    return (ari_avp_coord_t *)calloc(1, sizeof(ari_avp_coord_t));
}

void ari_avp_destroy(ari_avp_coord_t *ac) {
    free(ac);
}

int ari_avp_init(ari_avp_coord_t *ac, arivular_engine_t *engine) {
    if (!ac) return -1;

#if AVP_AVAILABLE
    const ari_config_t *cfg = &engine->config;

    /* Prefer explicit config; fall back to the resolved avp_graph_root set during
     * engine init (defaults to "general.knowledgegraph" when ocfg has no entry). */
    const char *graph = (cfg->avp_domain_graph && cfg->avp_domain_graph[0])
                        ? cfg->avp_domain_graph
                        : engine->avp_graph_root;

    if (!graph || !graph[0]) {
        ARI_LOG_I("arivuporool", "avp_domain_graph not set — disabled");
        return -1;
    }

    avp_config_t avp_cfg;
    avp_config_defaults(&avp_cfg);
    /* tharavu_sxp_path removed — THARAVU already configured by host ARIVULAR */
    avp_cfg.domain_graph = graph;  /* pass resolved logical name */
    avp_cfg.log_level    = cfg->log_level;

    ac->avp = avp_init(&avp_cfg);
    if (!ac->avp) {
        ARI_LOG_W("arivuporool", "avp_init() returned NULL");
        return -1;
    }

    /* Open vocabulary .ovoc for token → word reverse lookup.
     * THARAVU base path already set; SORKUVAI has already loaded this file
     * so a second mmap handle is safe (shared read-only mapping). */
    /* cfg->vocab_logical_name may be a bare namespace prefix (e.g. "general")
     * under the language-routing convention; the reverse-lookup needs a full
     * table name, so append the bootstrap language when no '.' is present. */
    const char *vcfg = (cfg->vocab_logical_name && cfg->vocab_logical_name[0])
                       ? cfg->vocab_logical_name : "general.english";
    char vname_buf[160];
    if (strchr(vcfg, '.'))
        snprintf(vname_buf, sizeof(vname_buf), "%s", vcfg);
    else
        snprintf(vname_buf, sizeof(vname_buf), "%s.english", vcfg);
    const char *vname = vname_buf;
    ac->vocab_h = tde_open_ovoc(vname);
    if (!ac->vocab_h)
        ARI_LOG_W("arivuporool", "could not open vocab '%s' — "
                  "token matching degraded to hash mode", vname);

    ac->initialized = 1;
    ARI_LOG_I("arivuporool", "ARIVUPOROOL %s ready (graph=%s concepts=%d)",
              avp_version(),
              avp_is_ready(ac->avp) ? "loaded" : "empty",
              avp_concept_count(ac->avp));
    return 0;

#else
    (void)ac; (void)engine;
    ARI_LOG_W("arivuporool", "built without ARIVUPOROOL — stub mode");
    return -1;
#endif
}

void ari_avp_cleanup(ari_avp_coord_t *ac) {
    if (!ac || !ac->initialized) return;
#if AVP_AVAILABLE
    if (ac->vocab_h) { tde_close(ac->vocab_h); ac->vocab_h = NULL; }
    if (ac->avp)     { avp_shutdown(ac->avp);  ac->avp     = NULL; }
#endif
    ac->initialized = 0;
    ARI_LOG_I("arivuporool", "cleanup done");
}

int ari_avp_is_ready(ari_avp_coord_t *ac) {
    return (ac && ac->initialized) ? 1 : 0;
}

/* ── Per-request enrichment ──────────────────────────────────────────────── */

int ari_avp_enrich(arivular_engine_t *engine,
                    const uint32_t    *token_ids,
                    int                token_count,
                    const char        *query_text,
                    char              *out_sexp,
                    int                out_cap) {
    if (!out_sexp || out_cap < 2) return 0;
    out_sexp[0] = '\0';

#if AVP_AVAILABLE
    if (!engine || !engine->arivuporool || !engine->arivuporool->initialized) {
        ARI_LOG_D("arivuporool", "enrich: not initialized");
        return 0;
    }

    ari_avp_coord_t *ac  = engine->arivuporool;
    avp_ctx_t       *avp = ac->avp;

    ARI_LOG_D("arivuporool", "enrich: avp_ready=%d token_count=%d query='%.30s'",
              avp_is_ready(avp), token_count, query_text ? query_text : "(null)");

    if (!avp_is_ready(avp)) return 0;
    if ((!token_ids || token_count <= 0) && (!query_text || !query_text[0])) return 0;

    /* Build a temporary S-expression inline.
     * For each token: resolve to a word string via vocab reverse-lookup,
     * then check if it's a known domain concept. */
    char buf[1024];
    int  pos = 0;
    int  n_concepts = 0;

    pos += snprintf(buf + pos, sizeof(buf) - pos, "(domain-knowledge");

    /* Track which concepts we've already serialised */
    char done[256];
    memset(done, 0, sizeof(done));

    /* First pass: vocab reverse lookup via token_ids */
    for (int ti = 0; ti < token_count && pos < (int)sizeof(buf) - 60; ti++) {
        const char *word = NULL;
        char word_buf[128];

        if (ac->vocab_h && token_ids) {
            uint16_t wlen = 0;
            const char *rev = tde_vocab_reverse_lookup(ac->vocab_h, token_ids[ti], &wlen);
            if (rev && wlen > 0 && wlen < (int)sizeof(word_buf) - 1) {
                memcpy(word_buf, rev, wlen);
                word_buf[wlen] = '\0';
                word = word_buf;
            }
        }

        if (!word || !word[0]) continue;

        /* Check concept count limit */
        if (n_concepts >= (int)sizeof(done)) break;

        /* Check if already included */
        int type_id = avp_concept_type(avp, word);
        if (type_id < 0) continue;
        if (done[n_concepts < (int)sizeof(done) ? n_concepts : 0]) continue;

        /* Deduplicate by scanning already-written concepts */
        int already = 0;
        for (int k = 0; k < n_concepts; k++) {
            /* Simple dedup: check word appears in buf already */
            char search[130];
            snprintf(search, sizeof(search), "\"%s\"", word);
            if (strstr(buf, search)) { already = 1; break; }
        }
        if (already) continue;

        int before = pos;
        pos += snprintf(buf + pos, sizeof(buf) - pos,
                        "\n  (concept \"%s\"\n    (type %s)",
                        word, avp_node_type_name((uint32_t)type_id));

        /* IS_A */
        char is_a[4][128]; int n = avp_get_is_a(avp, word, is_a, 4);
        if (n > 0) {
            pos += snprintf(buf + pos, sizeof(buf) - pos, "\n    (is-a");
            for (int j = 0; j < n; j++)
                pos += snprintf(buf + pos, sizeof(buf) - pos, " \"%s\"", is_a[j]);
            pos += snprintf(buf + pos, sizeof(buf) - pos, ")");
        }
        /* REQUIRES */
        char req[4][128]; n = avp_get_requires(avp, word, req, 4);
        if (n > 0) {
            pos += snprintf(buf + pos, sizeof(buf) - pos, "\n    (requires");
            for (int j = 0; j < n; j++)
                pos += snprintf(buf + pos, sizeof(buf) - pos, " \"%s\"", req[j]);
            pos += snprintf(buf + pos, sizeof(buf) - pos, ")");
        }
        /* HAS */
        char has[4][128]; n = avp_get_has(avp, word, has, 4);
        if (n > 0) {
            pos += snprintf(buf + pos, sizeof(buf) - pos, "\n    (has");
            for (int j = 0; j < n; j++)
                pos += snprintf(buf + pos, sizeof(buf) - pos, " \"%s\"", has[j]);
            pos += snprintf(buf + pos, sizeof(buf) - pos, ")");
        }
        /* RECOVERS_VIA */
        char rec[4][128]; n = avp_get_recoveries(avp, word, rec, 4);
        if (n > 0) {
            pos += snprintf(buf + pos, sizeof(buf) - pos, "\n    (recovers-via");
            for (int j = 0; j < n; j++)
                pos += snprintf(buf + pos, sizeof(buf) - pos, " \"%s\"", rec[j]);
            pos += snprintf(buf + pos, sizeof(buf) - pos, ")");
        }

        pos += snprintf(buf + pos, sizeof(buf) - pos, ")");

        if (pos >= 1020) { pos = before; break; }
        n_concepts++;
    }

    /* Second pass: direct word scan of query text when vocab lookup yielded no concepts */
    if (n_concepts == 0 && query_text && query_text[0]) {
        char qtmp[1024];
        int  qlen = (int)strlen(query_text);
        if (qlen >= (int)sizeof(qtmp)) qlen = (int)sizeof(qtmp) - 1;
        memcpy(qtmp, query_text, (size_t)qlen);
        qtmp[qlen] = '\0';

        char *saveptr = NULL;
        char *tok = strtok_s ? strtok_s(qtmp, " \t\n\r,.?!;:\"'()[]{}/<>", &saveptr)
                             : strtok(qtmp, " \t\n\r,.?!;:\"'()[]{}/<>");
        while (tok && pos < (int)sizeof(buf) - 60) {
            /* Lowercase the token for concept matching */
            char lower[128];
            int llen = (int)strlen(tok);
            if (llen >= (int)sizeof(lower)) llen = (int)sizeof(lower) - 1;
            for (int i = 0; i < llen; i++)
                lower[i] = (tok[i] >= 'A' && tok[i] <= 'Z') ? (tok[i] + 32) : tok[i];
            lower[llen] = '\0';

            if (llen >= 3) {
                int type_id = avp_concept_type(avp, lower);
                if (type_id >= 0) {
                    int already = 0;
                    char search[130];
                    snprintf(search, sizeof(search), "\"%s\"", lower);
                    if (strstr(buf, search)) already = 1;

                    if (!already) {
                        int before = pos;
                        pos += snprintf(buf + pos, sizeof(buf) - pos,
                                        "\n  (concept \"%s\"\n    (type %s)",
                                        lower, avp_node_type_name((uint32_t)type_id));
                        char is_a[4][128]; int n = avp_get_is_a(avp, lower, is_a, 4);
                        if (n > 0) {
                            pos += snprintf(buf + pos, sizeof(buf) - pos, "\n    (is-a");
                            for (int j = 0; j < n; j++)
                                pos += snprintf(buf + pos, sizeof(buf) - pos, " \"%s\"", is_a[j]);
                            pos += snprintf(buf + pos, sizeof(buf) - pos, ")");
                        }
                        char req[4][128]; n = avp_get_requires(avp, lower, req, 4);
                        if (n > 0) {
                            pos += snprintf(buf + pos, sizeof(buf) - pos, "\n    (requires");
                            for (int j = 0; j < n; j++)
                                pos += snprintf(buf + pos, sizeof(buf) - pos, " \"%s\"", req[j]);
                            pos += snprintf(buf + pos, sizeof(buf) - pos, ")");
                        }
                        pos += snprintf(buf + pos, sizeof(buf) - pos, ")");
                        if (pos >= 1020) { pos = before; break; }
                        n_concepts++;
                    }
                }
            }
            tok = strtok_s ? strtok_s(NULL, " \t\n\r,.?!;:\"'()[]{}/<>", &saveptr)
                           : strtok(NULL, " \t\n\r,.?!;:\"'()[]{}/<>");
        }
    }

    if (n_concepts == 0) {
        out_sexp[0] = '\0';
        return 0;
    }

    pos += snprintf(buf + pos, sizeof(buf) - pos, ")");

    int to_copy = pos < out_cap - 1 ? pos : out_cap - 1;
    memcpy(out_sexp, buf, (size_t)to_copy);
    out_sexp[to_copy] = '\0';

    ARI_LOG_I("arivuporool", "enriched %d concepts (%d bytes)", n_concepts, to_copy);
    return to_copy;

#else
    (void)engine; (void)token_ids; (void)token_count;
    return 0;
#endif
}

/* ── Introspection ───────────────────────────────────────────────────────── */

int ari_avp_status(ari_avp_coord_t *ac, char *buf, int cap) {
    if (!buf || cap < 1) return 0;
#if AVP_AVAILABLE
    if (!ac || !ac->initialized || !ac->avp) {
        int n = snprintf(buf, (size_t)cap, "ARIVUPOROOL not initialized");
        return (n < 0) ? 0 : (n >= cap ? cap - 1 : n);
    }
    {
        int n = snprintf(buf, (size_t)cap,
                         "ARIVUPOROOL %s ready (%d concepts %d relations)",
                         avp_version(),
                         avp_concept_count(ac->avp),
                         avp_relation_count(ac->avp));
        return (n < 0) ? 0 : (n >= cap ? cap - 1 : n);
    }
#else
    (void)ac;
    {
        int n = snprintf(buf, (size_t)cap, "ARIVUPOROOL stub mode (not linked)");
        return (n < 0) ? 0 : (n >= cap ? cap - 1 : n);
    }
#endif
}
