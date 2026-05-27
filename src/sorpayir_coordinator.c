/*
 * sorpayir_coordinator.c — SORPAYIR vocabulary manager wrapper.
 *
 * Initialises the SORPAYIR context once per Arivular engine lifetime.
 * On success it either loads an existing .voc or ingests a CSV and compiles
 * a new one, preserving any existing token IDs.
 * On failure all functions degrade silently so the rest of the engine runs.
 */
#include "include/sorpayir_coordinator.h"
#include "include/logger.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/*
 * Include SORPAYIR only when the DLL headers are available.
 * The ARIVULAR_WITH_SORPAYIR cmake/make option controls this.
 */
#ifdef ARIVULAR_WITH_SORPAYIR
#  include "sorpayir.h"
#  define SP_AVAILABLE 1
#else
#  define SP_AVAILABLE 0
#endif

/* When SORKUVAI is also linked, sync SORPAYIR's vector dim to SK_DEFAULT_DIM
 * so the .ovoc is compiled with the same dimension the runtime will expect. */
#ifdef ARIVULAR_WITH_SORKUVAI
#  include "sorkuvai_dll.h"
#  define SORPAYIR_TARGET_DIM (SK_DEFAULT_DIM)
#else
#  define SORPAYIR_TARGET_DIM 0   /* 0 → SORPAYIR uses its own VOCAB_VEC_DIM default */
#endif

/* ── Internal struct ─────────────────────────────────────────────────────── */
struct ari_sorpayir_coord {
    int      initialized;
    int      vector_dim;   /* dim used when compiling the .ovoc (0 = unknown) */
    uint32_t vocab_count;
    char     voc_path[512];
#if SP_AVAILABLE
    SorpayirCtx *ctx;
#endif
};

/* ── Lifecycle ───────────────────────────────────────────────────────────── */
ari_sorpayir_coord_t *ari_sorpayir_create(void) {
    ari_sorpayir_coord_t *sc =
        (ari_sorpayir_coord_t *)calloc(1, sizeof(*sc));
    return sc;
}

void ari_sorpayir_destroy(ari_sorpayir_coord_t *sc) {
    free(sc);
}

int ari_sorpayir_init(ari_sorpayir_coord_t *sc,
                      const char           *voc_path,
                      const char           *csv_path) {
    if (!sc) return -1;

    /* Nothing to do when no path was provided. */
    if (!voc_path && !csv_path) {
        ARI_LOG_I("sorpayir", "no voc_path or csv_path — vocabulary manager inactive");
        return 0;
    }

#if SP_AVAILABLE
    SorpayirConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
#if SORPAYIR_TARGET_DIM > 0
    /* Sync dim to SORKUVAI's compile-time default so .ovoc and runtime use
     * the same vector dimension (R22). */
    cfg.vector_dim = (uint16_t)SORPAYIR_TARGET_DIM;
    ARI_LOG_D("sorpayir", "vector_dim=%d (synced to SK_DEFAULT_DIM)", SORPAYIR_TARGET_DIM);
#endif
    sc->vector_dim = (cfg.vector_dim > 0) ? (int)cfg.vector_dim : 64; /* 64 = VOCAB_VEC_DIM default */

    sc->ctx = sorpayir_init(&cfg);
    if (!sc->ctx) {
        ARI_LOG_W("sorpayir", "sorpayir_init failed — vocabulary manager degraded");
        return -1;
    }

    int rc = SORPAYIR_OK;

    if (csv_path) {
        /* Require an explicit voc_path when compiling from CSV.
         * Falling back to "arivular.voc" in CWD silently pollutes
         * the working directory in production deployments (R30). */
        if (!voc_path) {
            ARI_LOG_W("sorpayir", "csv_path given but voc_path is NULL — "
                      "explicit output path required; refusing CWD fallback");
            sorpayir_shutdown(sc->ctx);
            sc->ctx = NULL;
            return -1;
        }

        /* Optionally seed from existing .voc first so token IDs of
         * already-known words are preserved, then ingest and recompile. */
        {
            int load_rc = sorpayir_load_ovoc(sc->ctx, voc_path, NULL);
            if (load_rc == SORPAYIR_OK)
                ARI_LOG_D("sorpayir", "seeded from existing voc: %s", voc_path);
            /* Non-fatal: fresh compile if the file doesn't exist yet. */
        }

        rc = sorpayir_ingest_csv(sc->ctx, csv_path);
        if (rc != SORPAYIR_OK) {
            ARI_LOG_W("sorpayir", "ingest_csv failed (%s): %s",
                      sorpayir_error_str(rc), csv_path);
            sorpayir_shutdown(sc->ctx);
            sc->ctx = NULL;
            return -1;
        }

        const char *out = voc_path;
        rc = sorpayir_write_ovoc(sc->ctx, out);
        if (rc != SORPAYIR_OK) {
            ARI_LOG_W("sorpayir", "compile_voc failed (%s): %s",
                      sorpayir_error_str(rc), out);
            sorpayir_shutdown(sc->ctx);
            sc->ctx = NULL;
            return -1;
        }

        strncpy(sc->voc_path, out, sizeof(sc->voc_path) - 1);
        ARI_LOG_I("sorpayir", "ingested '%s' → compiled '%s'", csv_path, out);

    } else {
        /* Load-only mode: read an existing .voc for stats and readiness. */
        rc = sorpayir_load_ovoc(sc->ctx, voc_path, NULL);
        if (rc != SORPAYIR_OK) {
            ARI_LOG_W("sorpayir", "load_voc failed (%s): %s",
                      sorpayir_error_str(rc), voc_path);
            sorpayir_shutdown(sc->ctx);
            sc->ctx = NULL;
            return -1;
        }

        strncpy(sc->voc_path, voc_path, sizeof(sc->voc_path) - 1);
        ARI_LOG_I("sorpayir", "loaded existing voc: %s", voc_path);
    }

    sc->vocab_count = sorpayir_vocab_count(sc->ctx);
    sc->initialized = 1;
    ARI_LOG_I("sorpayir", "ready — %u entries  version=%s",
              sc->vocab_count, sorpayir_version());
    return 0;

#else
    (void)voc_path;
    (void)csv_path;
    ARI_LOG_W("sorpayir", "built without SORPAYIR — vocabulary manager unavailable");
    return -1;
#endif
}

void ari_sorpayir_cleanup(ari_sorpayir_coord_t *sc) {
    if (!sc || !sc->initialized) return;
#if SP_AVAILABLE
    if (sc->ctx) {
        sorpayir_shutdown(sc->ctx);
        sc->ctx = NULL;
    }
#endif
    sc->initialized = 0;
    ARI_LOG_I("sorpayir", "cleanup done");
}

/* ── Accessors ───────────────────────────────────────────────────────────── */
int ari_sorpayir_is_ready(ari_sorpayir_coord_t *sc) {
    return (sc && sc->initialized) ? 1 : 0;
}

uint32_t ari_sorpayir_vocab_count(ari_sorpayir_coord_t *sc) {
    return (sc && sc->initialized) ? sc->vocab_count : 0;
}

const char *ari_sorpayir_get_voc_path(ari_sorpayir_coord_t *sc) {
    return (sc && sc->initialized) ? sc->voc_path : "";
}

const char *ari_sorpayir_version(void) {
#if SP_AVAILABLE
    return sorpayir_version();
#else
    return "(unavailable)";
#endif
}

int ari_sorpayir_get_dim(ari_sorpayir_coord_t *sc) {
    return (sc && sc->initialized) ? sc->vector_dim : 0;
}
