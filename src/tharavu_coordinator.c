/*
 * tharavu_coordinator.c — THARAVU binary data layer lifecycle manager.
 *
 * THARAVU is the lowest storage tier in the Arivular stack.  Sorkuvai and
 * Porool read from it internally; Arivular's only responsibility is to
 * initialize it before those layers start and shut it down after they stop.
 *
 * When built without ARIVULAR_WITH_THARAVU, this module operates in stub
 * mode: init returns 0 (not an error — Sorkuvai/Porool locate THARAVU
 * independently) and all other calls are no-ops.
 */
#include "include/tharavu_coordinator.h"
#include "include/logger.h"

#include <stdlib.h>
#include <string.h>

#ifdef ARIVULAR_WITH_THARAVU
#  include "tharavu_dll.h"
#  include <stdio.h>
#  define TH_AVAILABLE 1
#else
#  define TH_AVAILABLE 0
#endif

/* ── Internal struct ─────────────────────────────────────────────────────── */
struct ari_tharavu_coord {
    int  initialized;
    /* R51: data_path and ini_path are owned char arrays, not pointers.
     * strncpy is used on every write so the strings are always valid for the
     * lifetime of this struct.  Any future reload path MUST copy into these
     * arrays — never store a raw caller pointer here — to prevent dangling-
     * pointer access if the caller frees its string after init returns. */
    char data_path[512];
    char ini_path [512];
};

/* ── Lifecycle ───────────────────────────────────────────────────────────── */
ari_tharavu_coord_t *ari_tharavu_create(void) {
    return (ari_tharavu_coord_t *)calloc(1, sizeof(ari_tharavu_coord_t));
}

void ari_tharavu_destroy(ari_tharavu_coord_t *tc) {
    free(tc);
}

int ari_tharavu_init(ari_tharavu_coord_t *tc,
                     const char          *data_path,
                     const char          *ini_path) {
    if (!tc) return -1;

    if (data_path) strncpy(tc->data_path, data_path, sizeof(tc->data_path) - 1);
    /* ini_path parameter retained for ABI compatibility but is no longer used —
     * tde_config_load() was removed 2026-05-29; caller configures THARAVU via
     * tde_set_base_path() / tde_set_dim() / tde_set_hash_cap() before init. */

#if TH_AVAILABLE
    /* When an explicit path is given, apply it.  When NULL, leave whatever
     * the caller already configured (e.g. via cognitive_core.c ocfg loading).
     * Only fall back to "./knowledge" when tde has no base_path set yet. */
    if (data_path) {
        tde_set_base_path(data_path);
    } else if (!tde_get_base_path() || tde_get_base_path()[0] == '\0') {
        tde_set_base_path("./knowledge");
    }
    tc->initialized = 1;
    ARI_LOG_I("tharavu", "THARAVU init OK path=%s", tde_get_base_path());
    return 0;
#else
    ARI_LOG_I("tharavu", "built without THARAVU — stub mode "
              "(Sorkuvai/Porool will locate THARAVU independently)");
    tc->initialized = 0;
    return 0;   /* not an error in stub mode */
#endif
}

void ari_tharavu_cleanup(ari_tharavu_coord_t *tc) {
    if (!tc || !tc->initialized) return;
    tc->initialized = 0;
    ARI_LOG_I("tharavu", "THARAVU shutdown done");
}

/* ── Accessors ───────────────────────────────────────────────────────────── */
int ari_tharavu_is_ready(const ari_tharavu_coord_t *tc) {
    return (tc && tc->initialized) ? 1 : 0;
}

const char *ari_tharavu_data_path(const ari_tharavu_coord_t *tc) {
    if (!tc || !tc->data_path[0]) return NULL;
    return tc->data_path;
}

const char *ari_tharavu_version(const ari_tharavu_coord_t *tc) {
#if TH_AVAILABLE
    if (tc && tc->initialized) {
        static char ver[16];
        snprintf(ver, sizeof(ver), "%d.%d",
                 tde_version_major(), tde_version_minor());
        return ver;
    }
#else
    (void)tc;
#endif
    return "(stub)";
}
