/*
 * vocabulary_coordinator.c — Sorkuvai wrapper for tokenization and embeddings.
 *
 * Initialises the Sorkuvai global engine once per Arivular engine lifetime.
 * On failure, all process calls return empty results (valid=0) so the
 * pipeline can continue in degraded mode.
 *
 * R35 fix: when KANNIPPU is available, kn_init() initialises SORKUVAI
 * internally.  We do NOT call ve_init() separately before kn_init() — doing
 * so caused a double flush-reload (ve_init re-initialises when already active,
 * discarding in-flight vocabulary state).  A single flush-reload at kn_init
 * time is sufficient.
 *
 * R33 fix: KANNIPPU DLL paths are resolved relative to the current module
 * directory rather than relative to the working directory, eliminating the
 * DLL planting risk on Windows and removing the requirement for callers to
 * arrange a specific CWD.
 */
#include "include/vocabulary_coordinator.h"
#include "include/logger.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>

#ifdef ARIVULAR_WITH_SORKUVAI
#  include "sorkuvai_dll.h"
#  define SK_AVAILABLE 1
#else
#  define SK_AVAILABLE 0
#endif

#ifdef ARIVULAR_WITH_KANIPPU
#  include "kannippu.h"
#  define KN_AVAILABLE 1
#else
#  define KN_AVAILABLE 0
#endif

/* ── R33: module-relative DLL path resolution ────────────────────────────── */

#if KN_AVAILABLE
#  ifdef _WIN32
#    ifndef WIN32_LEAN_AND_MEAN
#      define WIN32_LEAN_AND_MEAN
#    endif
#    include <windows.h>

static void get_module_dir(char *buf, size_t cap) {
    HMODULE hmod = NULL;
    /* Obtain handle to whichever DLL or EXE contains this function.
     * Using FROM_ADDRESS avoids depending on a module name string. */
    GetModuleHandleExA(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        (LPCSTR)(void *)get_module_dir, &hmod);
    DWORD n = GetModuleFileNameA(hmod, buf, (DWORD)(cap - 1));
    if (n == 0 || n >= (DWORD)(cap - 1)) { buf[0] = '\0'; return; }
    buf[n] = '\0';
    char *sep = strrchr(buf, '\\');
    if (sep) *(sep + 1) = '\0';
    else     buf[0]     = '\0';
}

#    define KN_TDE_NAME "tharavu.dll"
#    define KN_SK_NAME  "sorkuvai.dll"

#  else  /* POSIX */
#    include <dlfcn.h>

static void get_module_dir(char *buf, size_t cap) {
    Dl_info info;
    buf[0] = '\0';
    if (dladdr((void *)get_module_dir, &info) && info.dli_fname) {
        strncpy(buf, info.dli_fname, cap - 1);
        buf[cap - 1] = '\0';
        char *sep = strrchr(buf, '/');
        if (sep) *(sep + 1) = '\0';
        else     buf[0]     = '\0';
    }
}

#    define KN_TDE_NAME "libtharavu.so"
#    define KN_SK_NAME  "libsorkuvai.so"

#  endif /* _WIN32 */

/* Build absolute DLL paths in caller-provided buffers (size >= 640). */
static void resolve_dll_paths(char *tde_out, size_t tde_cap,
                               char *sk_out,  size_t sk_cap) {
    char dir[512] = {0};
    get_module_dir(dir, sizeof(dir));
    if (dir[0]) {
        snprintf(tde_out, tde_cap, "%s%s", dir, KN_TDE_NAME);
        snprintf(sk_out,  sk_cap,  "%s%s", dir, KN_SK_NAME);
    } else {
        /* Fallback: rely on system DLL search order (original behaviour). */
        strncpy(tde_out, KN_TDE_NAME, tde_cap - 1); tde_out[tde_cap - 1] = '\0';
        strncpy(sk_out,  KN_SK_NAME,  sk_cap  - 1); sk_out [sk_cap  - 1] = '\0';
    }
}
#if KN_AVAILABLE
static void kn_log_bridge(int level, const char *msg, void *ud)
{
    (void)ud;
    if      (level == 0) ARI_LOG_E("kanippu", "%s", msg);
    else if (level == 1) ARI_LOG_W("kanippu", "%s", msg);
    else                 ARI_LOG_I("kanippu", "%s", msg);
}
#endif

#endif /* KN_AVAILABLE */

/* ── Internal struct ─────────────────────────────────────────────────────── */
struct ari_vocab_coord {
    int  initialized;
    int  kanippu_ready;
    int  dim;
    char vocab_name[128];
    char ini_path  [256];
};

/* ── Lifecycle ───────────────────────────────────────────────────────────── */
ari_vocab_coord_t *ari_vocab_create(void) {
    ari_vocab_coord_t *vc = (ari_vocab_coord_t *)calloc(1, sizeof(*vc));
    return vc;
}

void ari_vocab_destroy(ari_vocab_coord_t *vc) {
    free(vc);
}

int ari_vocab_init(ari_vocab_coord_t *vc,
                   const char        *vocab_logical_name,
                   const char        *ini_path) {
    if (!vc) return -1;
    if (!vocab_logical_name || !vocab_logical_name[0])
        vocab_logical_name = "general.english";

    strncpy(vc->vocab_name, vocab_logical_name, sizeof(vc->vocab_name) - 1);
    if (ini_path) strncpy(vc->ini_path, ini_path, sizeof(vc->ini_path) - 1);

#if KN_AVAILABLE
    /* kn_init 2026-05-30: loads THARAVU + SORKUVAI DLLs and sets transformer
     * globals (g_heads, g_head_dim etc.) but no longer calls ve_init.
     * vocabulary_coordinator explicitly calls ve_init after kn_init so SORKUVAI
     * vocabulary is loaded before POROOL creates its first instance (R35 fix).
     * R33: DLL paths resolved relative to module directory. */
    {
        char tde_path[640] = {0};
        char sk_path [640] = {0};
        resolve_dll_paths(tde_path, sizeof(tde_path),
                          sk_path,  sizeof(sk_path));   /* R33 */

        kn_config_t kn_cfg;
        int i; unsigned char *p = (unsigned char *)&kn_cfg;
        for (i = 0; i < (int)sizeof(kn_cfg); i++) p[i] = 0;
        kn_cfg.vocab_logical_name = vocab_logical_name;
        kn_cfg.tharavu_dll_path   = tde_path;
        kn_cfg.sorkuvai_dll_path  = sk_path;
        kn_cfg.ini_path           = NULL;      /* deprecated 2026-05-30 */
        kn_cfg.embedding_dim      = 0;         /* derive from SORKUVAI after ve_init */
        kn_cfg.log_fn             = kn_log_bridge;
        kn_cfg.log_ud             = NULL;

        int kn_rc = kn_init(&kn_cfg);
        if (kn_rc == KN_OK) {
#  if SK_AVAILABLE
            /* kn_init loaded SORKUVAI DLL but no longer calls ve_init.
               Explicitly init SORKUVAI vocabulary now. */
            int sk_rc = ve_init(vocab_logical_name, NULL);
            if (sk_rc != VE_OK) {
                ARI_LOG_W("vocab", "ve_init failed (%d) after kn_init — "
                          "vocabulary degraded", sk_rc);
                kn_shutdown();
                vc->initialized = 0;
                return -1;
            }
#  endif
            vc->dim           = kn_dim();
            vc->kanippu_ready = 1;
            vc->initialized   = 1;
            ARI_LOG_I("vocab", "KANNIPPU init OK dim=%d vocab=%u "
                      "(SORKUVAI via KANNIPPU, R35 fixed)",
                      kn_dim(), kn_vocab_size());
            return 0;
        }
        ARI_LOG_W("vocab", "KANNIPPU init failed (%d) — falling back to "
                  "direct SORKUVAI init", kn_rc);
    }
#endif

#if SK_AVAILABLE
    int rc = ve_init(vocab_logical_name, ini_path);
    if (rc != VE_OK) {
        ARI_LOG_W("vocab", "ve_init failed (%d) — vocabulary degraded", rc);
        vc->initialized = 0;
        return -1;
    }
    vc->dim         = sk_get_dim();
    vc->initialized = 1;
    ARI_LOG_I("vocab", "Sorkuvai init OK: db=%s dim=%d vocab=%u",
              vocab_logical_name, vc->dim, sk_vocab_size());
    return 0;
#else
    ARI_LOG_W("vocab", "built without SORKUVAI — vocabulary unavailable");
    vc->initialized = 0;
    return -1;
#endif
}

int ari_vocab_select(ari_vocab_coord_t *vc, const char *vocab_logical_name) {
    if (!vc || !vc->initialized) return -1;
    if (!vocab_logical_name || !vocab_logical_name[0]) return -1;
    if (strcmp(vc->vocab_name, vocab_logical_name) == 0)
        return 0;   /* requested table already active — no reload */

#if SK_AVAILABLE
    /* ve_init() re-initialises the active table (flush-reload).  SORKUVAI
     * persists each word addition immediately (see ve_get_token_id), so the
     * outgoing table loses no state.  When KANNIPPU is active it keeps its DLL
     * bindings and transformer globals; only the vocabulary backing the global
     * SORKUVAI ve_ and sk_ calls changes.  This fires only on a language change,
     * so the flush-reload cost is amortised across same-language requests. */
    char prev[128];
    strncpy(prev, vc->vocab_name, sizeof(prev) - 1);
    prev[sizeof(prev) - 1] = '\0';

    int rc = ve_init(vocab_logical_name, NULL);
    if (rc != VE_OK) {
        ARI_LOG_W("vocab", "vocab switch to '%s' failed (%d) — restoring '%s'",
                  vocab_logical_name, rc, prev);
        ve_init(prev, NULL);            /* best-effort restore */
        return -1;
    }

    int new_dim = sk_get_dim();
    if (vc->dim > 0 && new_dim > 0 && new_dim != vc->dim) {
        /* A different embedding dimension would corrupt POROOL retrieval and
         * KANNIPPU attention (both pinned to the bootstrap dim). Refuse. */
        ARI_LOG_E("vocab", "vocab '%s' dim=%d != active dim=%d — switch refused",
                  vocab_logical_name, new_dim, vc->dim);
        ve_init(prev, NULL);
        return -1;
    }

    strncpy(vc->vocab_name, vocab_logical_name, sizeof(vc->vocab_name) - 1);
    vc->vocab_name[sizeof(vc->vocab_name) - 1] = '\0';
    if (new_dim > 0) vc->dim = new_dim;
    ARI_LOG_I("vocab", "vocab switched to '%s' dim=%d", vc->vocab_name, vc->dim);
    return 0;
#else
    (void)vocab_logical_name;
    return -1;
#endif
}

void ari_vocab_cleanup(ari_vocab_coord_t *vc) {
    if (!vc || !vc->initialized) return;
#if KN_AVAILABLE
    if (vc->kanippu_ready) {
        /* kn_shutdown() calls kn_sk.cleanup() → ve_cleanup() internally.
         * Do NOT call ve_cleanup() again below (R29 — double-cleanup). */
        kn_shutdown();
        vc->kanippu_ready = 0;
        vc->initialized = 0;
        ARI_LOG_I("vocab", "Sorkuvai cleanup done (via KANNIPPU)");
        return;
    }
#endif
#if SK_AVAILABLE
    ve_cleanup();
#endif
    vc->initialized = 0;
    ARI_LOG_I("vocab", "Sorkuvai cleanup done");
}

/* ── Process text → tokens + query vector ────────────────────────────────── */
int ari_vocab_process(ari_vocab_coord_t  *vc,
                      const char         *utf8_text,
                      ari_vocab_result_t *out,
                      ari_arena_t        *arena) {
    if (!out) return -1;
    memset(out, 0, sizeof(*out));

    if (!vc || !vc->initialized || !utf8_text || !arena) {
        out->valid = 0;
        return 0;   /* degraded mode, not an error */
    }

#if SK_AVAILABLE
    uint32_t *dll_ids = NULL;
    int       count   = 0;

    int rc = ve_process_text(utf8_text, &dll_ids, &count);
    if (rc != VE_OK || count <= 0) {
        ARI_LOG_W("vocab", "ve_process_text failed rc=%d", rc);
        if (dll_ids) ve_free_ids(dll_ids);
        out->valid = 0;
        return 0;
    }

    if (count > ARI_VOCAB_MAX_TOKENS) count = ARI_VOCAB_MAX_TOKENS;

    int dim = vc->dim > 0 ? vc->dim : sk_get_dim();

    out->token_ids         = (uint32_t *)ari_arena_alloc(arena, (size_t)count * sizeof(uint32_t));
    out->query_vector      = (float    *)ari_arena_alloc_zero(arena, (size_t)dim * sizeof(float));
    out->retrieval_vector  = (float    *)ari_arena_alloc_zero(arena, (size_t)dim * sizeof(float));
    if (!out->token_ids || !out->query_vector || !out->retrieval_vector) {
        ve_free_ids(dll_ids);
        ARI_LOG_E("vocab", "arena alloc failed for vocab result");
        return -1;
    }

    memcpy(out->token_ids, dll_ids, (size_t)count * sizeof(uint32_t));
    ve_free_ids(dll_ids);
    dll_ids = NULL;
    out->token_count = count;
    out->vector_dim  = dim;

    /* Always compute plain SORKUVAI mean-pool for retrieval_vector.
     * This must match the embedding space of ingested POROOL chunks. */
    {
        float *tmp = (float *)ari_arena_alloc(arena, (size_t)dim * sizeof(float));
        int valid_vecs = 0;
        if (tmp) {
            for (int i = 0; i < count; i++) {
                memset(tmp, 0, (size_t)dim * sizeof(float));
                if (ve_get_vector(out->token_ids[i], tmp, dim) == VE_OK) {
                    for (int d = 0; d < dim; d++)
                        out->retrieval_vector[d] += tmp[d];
                    valid_vecs++;
                } else {
                    out->oov_count++;
                }
            }
            if (valid_vecs > 0) {
                float inv = 1.0f / (float)valid_vecs;
                for (int d = 0; d < dim; d++) out->retrieval_vector[d] *= inv;
            }
        }
    }

#if KN_AVAILABLE
    if (vc->kanippu_ready) {
        kn_arena_t *kn_ar = kn_scratch_acquire();
        int kn_rc = kn_context_embed(out->token_ids, count,
                                      out->query_vector, dim, kn_ar);
        kn_scratch_release(kn_ar);
        if (kn_rc == KN_OK) {
            out->valid = 1;
            ARI_LOG_D("vocab", "KANNIPPU encoded %d tokens dim=%d", count, dim);
            return 0;
        }
        ARI_LOG_W("vocab", "kn_context_embed failed (%d) — using mean-pool", kn_rc);
    }
#endif

    /* Fallback: copy retrieval_vector into query_vector (already computed above). */
    if (dim > 0) {
        int d; for (d = 0; d < dim; d++) out->query_vector[d] = out->retrieval_vector[d];
    }
    out->valid = 1;
    ARI_LOG_D("vocab", "processed %d tokens dim=%d oov=%d",
              count, dim, out->oov_count);
    return 0;
#else
    out->valid = 0;
    return 0;
#endif
}

/* ── Accessors ───────────────────────────────────────────────────────────── */
int ari_vocab_get_dim(ari_vocab_coord_t *vc) {
#if SK_AVAILABLE
    return (vc && vc->initialized) ? sk_get_dim() : 0;
#else
    (void)vc; return 0;
#endif
}

int ari_vocab_get_size(ari_vocab_coord_t *vc) {
#if SK_AVAILABLE
    return (vc && vc->initialized) ? (int)sk_vocab_size() : 0;
#else
    (void)vc; return 0;
#endif
}

int ari_vocab_is_ready(ari_vocab_coord_t *vc) {
    return (vc && vc->initialized) ? 1 : 0;
}

int ari_vocab_has_kanippu(ari_vocab_coord_t *vc) {
    return (vc && vc->kanippu_ready) ? 1 : 0;
}

int ari_vocab_kanippu_dim(ari_vocab_coord_t *vc) {
#if KN_AVAILABLE
    return (vc && vc->kanippu_ready) ? kn_dim() : 0;
#else
    (void)vc; return 0;
#endif
}

/* ── Cosine similarity ───────────────────────────────────────────────────── */
float ari_vocab_cosine_sim(const float *a, const float *b, int dim) {
    if (!a || !b || dim <= 0) return 0.0f;
    float dot = 0.0f, na = 0.0f, nb = 0.0f;
    for (int i = 0; i < dim; i++) {
        dot += a[i] * b[i];
        na  += a[i] * a[i];
        nb  += b[i] * b[i];
    }
    float denom = sqrtf(na) * sqrtf(nb);
    return (denom < 1e-9f) ? 0.0f : (dot / denom);
}

/* ── KANNIPPU transformer encode ─────────────────────────────────────────── */
int ari_vocab_kn_encode(ari_vocab_coord_t      *vc,
                         const uint32_t         *token_ids,
                         int                     token_count,
                         ari_arena_t            *arena,
                         ari_kn_encode_result_t *out)
{
    if (!out) return -1;
    memset(out, 0, sizeof *out);

#if KN_AVAILABLE
    if (!vc || !vc->kanippu_ready || !token_ids || token_count <= 0 || !arena) {
        return 0; /* ok=0 degraded path */
    }

    /* Bridge ARIVULAR's opaque arena to a KANNIPPU arena.
     * ari_arena_t and kn_arena_t have DIFFERENT layouts (ARIVULAR:
     * {buf, used, capacity, peak}; KANNIPPU: {base, cap, used, owns}), so a
     * direct cast misreads cap/used: kn_encode then saw a bogus full arena and
     * failed every time, silently degrading to mean-pool (the attention lane
     * never ran).  Instead carve a correctly-sized byte buffer from the
     * ARIVULAR arena and wrap it in a real kn_arena_t.  Results live in
     * ARIVULAR-arena memory and stay valid for the whole request. */
    int n     = token_count;
    int cap_n = kn_max_seq_len();
    if (cap_n > 0 && n > cap_n) n = cap_n;   /* kn_encode truncates the same */
    int dim = kn_dim();
    if (dim <= 0) return 0;

    /* kn_encode + multihead attention allocate per pass:
     *   E[n*dim], seq_vec[dim], O[n*dim], W_mean[n*n], A_h[n*n], pool scratch.
     * Bound generously (extra n*dim + n*n terms + per-alloc alignment slack). */
    size_t fl = (size_t)4 * (size_t)n * (size_t)dim
              + (size_t)3 * (size_t)n * (size_t)n
              + (size_t)4 * (size_t)dim
              + (size_t)4 * (size_t)n
              + 256;
    size_t bridge_cap = fl * sizeof(float) + 1024;

    void *bridge_buf = ari_arena_alloc(arena, bridge_cap);
    if (!bridge_buf) {
        ARI_LOG_W("vocab", "kn_encode bridge: arena lacks %zu bytes "
                  "(n=%d dim=%d) — mean-pool fallback", bridge_cap, n, dim);
        return 0;   /* ok=0 degraded path */
    }

    kn_arena_t kar;
    if (kn_arena_init(&kar, bridge_buf, bridge_cap) != 0)
        return 0;

    kn_attended_result_t enc;
    int rc = kn_encode(token_ids, token_count, &kar, &enc);
    if (rc != KN_OK || !enc.ok) {
        return 0; /* ok=0: caller falls back to mean-pooled vector */
    }

    out->attended_tokens   = enc.attended_tokens;
    out->attended_sequence = enc.attended_sequence;
    out->attention_weights = enc.attention_weights;
    out->token_count       = enc.token_count;
    out->dim               = enc.dim;
    out->ok                = 1;
    return 0;
#else
    (void)vc; (void)token_ids; (void)token_count; (void)arena;
    return 0; /* ok=0 stub */
#endif
}
