/*
 * aarivaalan_coordinator.c — Arivular wrapper for the AARIVAALAN semantic
 *                            enrichment and vocabulary evolution subsystem.
 *
 * When built without ARIVULAR_WITH_AARIVAALAN, all functions degrade gracefully:
 *   ari_aav_init()               returns -1 (logs a WARN)
 *   ari_aav_is_ready()           returns 0
 *   ari_aav_normalize()          returns -1 (out_buf unchanged)
 *   ari_aav_term_count()         returns -1
 *   ari_aav_slot_pct()           returns -1
 *   ari_aav_status()             writes "AARIVAALAN stub mode (not linked)"
 *   ari_aav_check_integrity()    returns ARI_ERR_AAV_NOT_READY
 *   ari_aav_drift_score()        returns ARI_ERR_AAV_NOT_READY
 *   ari_aav_evolution_count()    returns ARI_ERR_AAV_NOT_READY
 *   ari_aav_evolution_export()   returns ARI_ERR_AAV_NOT_READY
 */
#include "include/aarivaalan_coordinator.h"
#include "include/arivular.h"
#include "include/logger.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#ifdef ARIVULAR_WITH_AARIVAALAN
#  include "aarivaalan.h"
#  define AAV_AVAILABLE 1
#else
#  define AAV_AVAILABLE 0
#endif

/* ── Internal struct ─────────────────────────────────────────────────────── */

struct ari_aarivaalan_coord {
    int initialized;
    /* R39 additive flag: 1 when a vocabulary file was successfully loaded.
     * initialized==1 with vocab_loaded==0 means the engine is up but has no
     * vocabulary — integrity/drift checks return NOT_READY in that state. */
    int vocab_loaded;
#if AAV_AVAILABLE
    av_ctx_t *av;
#endif
};

/* ── Lifecycle ───────────────────────────────────────────────────────────── */

ari_aav_coord_t *ari_aav_create(void) {
    return (ari_aav_coord_t *)calloc(1, sizeof(ari_aav_coord_t));
}

void ari_aav_destroy(ari_aav_coord_t *ac) {
    free(ac);
}

int ari_aav_init(ari_aav_coord_t *ac, const char *voc_path) {
    if (!ac) return -1;

#if AAV_AVAILABLE
    av_config_t cfg;
    av_config_defaults(&cfg);

    ac->av = av_create();
    if (!ac->av) {
        ARI_LOG_W("aarivaalan", "av_create() returned NULL");
        return -1;
    }

    int rc = av_init(ac->av, &cfg);
    if (rc != AV_OK) {
        ARI_LOG_W("aarivaalan", "av_init() failed (%d)", rc);
        av_destroy(ac->av);
        ac->av = NULL;
        return -1;
    }

    /* initialized=1 after av_init() succeeds, regardless of vocab load. */
    ac->initialized = 1;

    if (voc_path && voc_path[0] != '\0') {
        /* Auto-detect source type from file extension. */
        av_source_type_t src = AV_SRC_WORD_LIST;
        const char *ext = strrchr(voc_path, '.');
        if (ext) {
            if (strcmp(ext, ".csv") == 0)
                src = AV_SRC_CSV;
            else if (strcmp(ext, ".json") == 0)
                src = AV_SRC_DICT_JSON;
        }

        av_enrich_report_t rpt;
        memset(&rpt, 0, sizeof(rpt));
        int frc = av_acquire_file(ac->av, voc_path, src, &rpt);
        if (frc != AV_OK) {
            ARI_LOG_W("aarivaalan", "vocabulary load failed (%d): %s", frc, voc_path);
            /* R39: vocab_loaded remains 0 — integrity checks will return NOT_READY. */
        } else {
            ac->vocab_loaded = 1;
            ARI_LOG_I("aarivaalan",
                      "loaded %u terms (%u rejected, %u duplicate) from %s",
                      rpt.terms_added, rpt.terms_rejected_invalid, rpt.terms_duplicate,
                      voc_path);
        }
    }

    ARI_LOG_I("aarivaalan", "AARIVAALAN %s ready (terms=%d slots_pct=%d%% vocab_loaded=%d)",
              av_version(), av_term_count(ac->av),
              av_slot_utilization_pct(ac->av), ac->vocab_loaded);
    return 0;

#else
    (void)voc_path;
    ARI_LOG_W("aarivaalan",
              "built without AARIVAALAN — semantic enrichment in stub mode");
    return -1;
#endif
}

void ari_aav_cleanup(ari_aav_coord_t *ac) {
    if (!ac || !ac->initialized) return;
#if AAV_AVAILABLE
    if (ac->av) {
        av_destroy(ac->av);
        ac->av = NULL;
    }
#endif
    ac->initialized = 0;
    ac->vocab_loaded = 0;
    ARI_LOG_I("aarivaalan", "cleanup done");
}

int ari_aav_is_ready(ari_aav_coord_t *ac) {
    return (ac && ac->initialized) ? 1 : 0;
}

/* ── Term normalization ───────────────────────────────────────────────────── */

int ari_aav_normalize(ari_aav_coord_t *ac,
                       const char      *input,
                       char            *out_buf,
                       int              out_cap) {
    if (!out_buf || out_cap < 1) return -1;

#if AAV_AVAILABLE
    if (!ac || !ac->initialized || !ac->av || !input) return -1;

    av_norm_result_t res;
    int rc = av_normalize_term(ac->av, input, &res);
    if (rc != AV_OK) return -1;

    const char *src = (res.canonical[0] != '\0') ? res.canonical : input;
    strncpy(out_buf, src, (size_t)(out_cap - 1));
    out_buf[out_cap - 1] = '\0';
    return 0;
#else
    (void)ac; (void)input;
    return -1;
#endif
}

/* ── Full-text normalization (AD-W01 per-request path) ───────────────────── */

int ari_aav_normalize_text(ari_aav_coord_t *ac,
                            const char      *input,
                            char            *out_buf,
                            int              out_cap) {
    if (!out_buf || out_cap < 1 || !input) return -1;

#if AAV_AVAILABLE
    if (!ac || !ac->initialized || !ac->av) return -1;

    /* Walk whitespace-delimited tokens, normalize each, rejoin with spaces. */
    char token[128];
    char norm [128];
    int  out_pos = 0;
    const char *p = input;

    while (*p) {
        /* skip leading whitespace */
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (!*p) break;

        /* collect token */
        int tlen = 0;
        while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n'
               && tlen < (int)(sizeof(token) - 1))
            token[tlen++] = *p++;
        token[tlen] = '\0';
        /* skip any remaining chars for overlong tokens */
        while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') p++;

        /* normalize via AARIVAALAN */
        av_norm_result_t res;
        const char *word = token;
        if (av_normalize_term(ac->av, token, &res) == AV_OK &&
            res.canonical[0] != '\0')
            word = res.canonical;

        /* write space separator (not before first token) */
        if (out_pos > 0 && out_pos < out_cap - 1)
            out_buf[out_pos++] = ' ';

        int wlen = (int)strlen(word);
        if (out_pos + wlen >= out_cap) wlen = out_cap - out_pos - 1;
        if (wlen > 0) { memcpy(&out_buf[out_pos], word, (size_t)wlen); out_pos += wlen; }
    }
    out_buf[out_pos] = '\0';
    return 0;

#else
    (void)ac; (void)input;
    return -1;
#endif
}

/* ── Introspection ───────────────────────────────────────────────────────── */

int ari_aav_term_count(ari_aav_coord_t *ac) {
#if AAV_AVAILABLE
    if (!ac || !ac->initialized || !ac->av) return -1;
    return av_term_count(ac->av);
#else
    (void)ac;
    return -1;
#endif
}

int ari_aav_slot_pct(ari_aav_coord_t *ac) {
#if AAV_AVAILABLE
    if (!ac || !ac->initialized || !ac->av) return -1;
    return av_slot_utilization_pct(ac->av);
#else
    (void)ac;
    return -1;
#endif
}

int ari_aav_status(ari_aav_coord_t *ac, char *buf, int cap) {
    if (!buf || cap < 1) return 0;
#if AAV_AVAILABLE
    if (!ac || !ac->initialized || !ac->av) {
        int n = snprintf(buf, (size_t)cap, "AARIVAALAN not initialized");
        return (n < 0) ? 0 : (n >= cap ? cap - 1 : n);
    }
    return av_status(ac->av, buf, cap);
#else
    (void)ac;
    int n = snprintf(buf, (size_t)cap, "AARIVAALAN stub mode (not linked)");
    return (n < 0) ? 0 : (n >= cap ? cap - 1 : n);
#endif
}

/* ── Health and drift API (R41) ───────────────────────────────────────────── */

int ari_aav_check_integrity(ari_aav_coord_t *ac) {
#if AAV_AVAILABLE
    /* R39: vocab must be loaded for a meaningful integrity check. */
    if (!ac || !ac->initialized || !ac->av || !ac->vocab_loaded)
        return ARI_ERR_AAV_NOT_READY;
    {
        av_integrity_report_t report;
        int rc = av_check_integrity(ac->av, &report);
        if (rc == AV_OK) return ARI_OK;
        return ARI_ERR_VOCAB_INTEGRITY_FAIL;
    }
#else
    (void)ac;
    return ARI_ERR_AAV_NOT_READY;
#endif
}

int ari_aav_drift_score(ari_aav_coord_t *ac, float *out_score) {
    if (!out_score) return ARI_ERR_AAV_NOT_READY;
#if AAV_AVAILABLE
    if (!ac || !ac->initialized || !ac->av || !ac->vocab_loaded)
        return ARI_ERR_AAV_NOT_READY;
    {
        /* Use the last evolution event's drift_score as the scalar drift signal. */
        unsigned cnt = av_evolution_count(ac->av);
        if (cnt == 0) { *out_score = 0.0f; return ARI_OK; }
        av_evolution_event_t ev;
        int rc = av_evolution_get(ac->av, cnt - 1, &ev);
        *out_score = (rc == AV_OK) ? ev.drift_score : 0.0f;
        return (rc == AV_OK) ? ARI_OK : ARI_ERR_AAV_NOT_READY;
    }
#else
    (void)ac;
    *out_score = 0.0f;
    return ARI_ERR_AAV_NOT_READY;
#endif
}

int ari_aav_evolution_count(ari_aav_coord_t *ac, uint32_t *out_count) {
    if (!out_count) return ARI_ERR_AAV_NOT_READY;
#if AAV_AVAILABLE
    if (!ac || !ac->initialized || !ac->av || !ac->vocab_loaded)
        return ARI_ERR_AAV_NOT_READY;
    {
        *out_count = (uint32_t)av_evolution_count(ac->av);
        return ARI_OK;
    }
#else
    (void)ac;
    *out_count = 0;
    return ARI_ERR_AAV_NOT_READY;
#endif
}

int ari_aav_evolution_export(ari_aav_coord_t           *ac,
                              ari_aav_evolution_entry_t *buf,
                              uint32_t                   cap,
                              uint32_t                  *out_written) {
    if (!buf || !out_written) return ARI_ERR_AAV_NOT_READY;
    *out_written = 0;
#if AAV_AVAILABLE
    if (!ac || !ac->initialized || !ac->av || !ac->vocab_loaded)
        return ARI_ERR_AAV_NOT_READY;
    {
        /* Walk the AARIVAALAN ring buffer via av_evolution_get() and copy
         * field-by-field into the coordinator's flat entry type. */
        unsigned total = av_evolution_count(ac->av);
        uint32_t i, lim = (uint32_t)total < cap ? (uint32_t)total : cap;
        for (i = 0; i < lim; i++) {
            av_evolution_event_t ev;
            if (av_evolution_get(ac->av, i, &ev) != AV_OK) break;
            buf[i].timestamp_us = ev.epoch;
            buf[i].drift_delta  = ev.drift_score;
            strncpy(buf[i].term,        ev.term,   sizeof(buf[i].term)        - 1);
            strncpy(buf[i].change_type, ev.detail, sizeof(buf[i].change_type) - 1);
            buf[i].term[sizeof(buf[i].term)        - 1] = '\0';
            buf[i].change_type[sizeof(buf[i].change_type) - 1] = '\0';
        }
        *out_written = i;
        return ARI_OK;
    }
#else
    (void)ac; (void)cap;
    return ARI_ERR_AAV_NOT_READY;
#endif
}
