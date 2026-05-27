/*
 * transformation_coordinator.c — Text normalization with optional KANIPPU.
 *
 * Tries to load KANIPPU.dll/so at runtime.  If unavailable, applies a
 * built-in normalizer (lowercase ASCII, whitespace collapse, trim).
 * KANIPPU function pointer stubs are defined but not populated until the
 * DLL is actually present; the interface is kept stable either way.
 */
#include "include/transformation_coordinator.h"
#include "include/logger.h"

#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ── KANIPPU dynamic loading ─────────────────────────────────────────────── */
#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
typedef HMODULE dl_handle_t;
#  define DL_OPEN(p)    LoadLibraryA(p)
#  define DL_SYM(h, s)  GetProcAddress((h), (s))
#  define DL_CLOSE(h)   FreeLibrary(h)
#else
#  include <dlfcn.h>
typedef void *dl_handle_t;
#  define DL_OPEN(p)    dlopen((p), RTLD_LAZY)
#  define DL_SYM(h, s)  dlsym((h), (s))
#  define DL_CLOSE(h)   dlclose(h)
#endif

/* Prototype for KANIPPU normalize function (anticipated interface). */
typedef int (*kanippu_normalize_fn)(const char *in, int in_len,
                                    char *out, int out_cap,
                                    const char *lang_code);

/* ── Internal struct ─────────────────────────────────────────────────────── */
struct ari_transform_coord {
    int                 kanippu_loaded;
    dl_handle_t         kanippu_handle;
    kanippu_normalize_fn fn_normalize;
};

/* ── Built-in normalizer ─────────────────────────────────────────────────── */
static int builtin_normalize(const char *in, int in_len,
                              char *out, int cap) {
    if (!in || !out || cap <= 1) return 0;
    int wi = 0;           /* write index */
    int in_space = 1;     /* suppress leading spaces */

    for (int i = 0; i < in_len && wi < cap - 1; i++) {
        unsigned char c = (unsigned char)in[i];
        if (c < 0x20 || c == 0x7F) continue;   /* strip control chars */
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            if (!in_space && wi < cap - 1) { out[wi++] = ' '; in_space = 1; }
        } else {
            out[wi++] = (char)tolower(c);
            in_space  = 0;
        }
    }
    /* Trim trailing space. */
    while (wi > 0 && out[wi - 1] == ' ') wi--;
    out[wi] = '\0';
    return wi;
}

/* ── Lifecycle ───────────────────────────────────────────────────────────── */
ari_transform_coord_t *ari_transform_create(void) {
    return (ari_transform_coord_t *)calloc(1, sizeof(ari_transform_coord_t));
}

void ari_transform_destroy(ari_transform_coord_t *tc) {
    if (!tc) return;
    if (tc->kanippu_loaded && tc->kanippu_handle)
        DL_CLOSE(tc->kanippu_handle);
    free(tc);
}

int ari_transform_init(ari_transform_coord_t *tc, const char *kanippu_path) {
    if (!tc) return 0;

#ifdef ARIVULAR_WITH_KANIPPU
    /* KANNIPPU is linked for vector/token operations (sequence encoding via
     * kn_context_embed in vocabulary_coordinator).  It does not export a
     * text-level normalize function, so text normalization at this pipeline
     * stage always uses the built-in path.
     * If KANNIPPU adds kn_normalize() in a future release, wire it here. */
    (void)kanippu_path;
    ARI_LOG_I("transform", "KANNIPPU linked (vector/token ops via vocab_coordinator) "
              "— text normalization uses built-in");
    tc->kanippu_loaded = 0;
    return 0;
#else
    /* Runtime dlopen: try explicit path then well-known names. */
    const char *paths[] = {
        kanippu_path,
#  ifdef _WIN32
        "kanippu.dll",
#  else
        "libkanippu.so", "./libkanippu.so",
#  endif
        NULL
    };

    for (int i = 0; paths[i]; i++) {
        if (!paths[i]) continue;
        dl_handle_t h = DL_OPEN(paths[i]);
        if (!h) continue;
        kanippu_normalize_fn fn =
            (kanippu_normalize_fn)(void *)DL_SYM(h, "kanippu_normalize");
        if (fn) {
            tc->kanippu_handle = h;
            tc->fn_normalize   = fn;
            tc->kanippu_loaded = 1;
            ARI_LOG_I("transform", "KANIPPU loaded from %s", paths[i]);
            return 1;
        }
        /* kanippu_normalize not exported: KANNIPPU does not yet provide a
         * text normalization API.  This is expected — fall through to built-in. */
        DL_CLOSE(h);
    }

    ARI_LOG_I("transform", "kanippu_normalize not exported — text normalization "
              "uses built-in (KANNIPPU is for vector/token ops)");
    tc->kanippu_loaded = 0;
    return 0;
#endif
}

int ari_transform_has_kanippu(ari_transform_coord_t *tc) {
    return (tc && tc->kanippu_loaded) ? 1 : 0;
}

/* ── Apply transforms ────────────────────────────────────────────────────── */
int ari_transform_apply(ari_transform_coord_t  *tc,
                        const char             *input_utf8,
                        int                     input_len,
                        ari_transform_flags_t   flags,
                        const char             *lang_code,
                        ari_transform_result_t *out,
                        ari_arena_t            *arena) {
    if (!out) return -1;
    memset(out, 0, sizeof(*out));

    if (!input_utf8 || !arena) {
        out->text = "";
        return 0;
    }
    if (input_len <= 0) input_len = (int)strlen(input_utf8);

    /* Fast path: no transforms requested. */
    if (flags == ARI_TRANSFORM_NONE) {
        out->text     = ari_arena_strdup(arena, input_utf8);
        out->text_len = input_len;
        return 0;
    }

    /* Allocate output buffer on arena. */
    char *buf = (char *)ari_arena_alloc(arena, (size_t)input_len + 2);
    if (!buf) {
        ARI_LOG_E("transform", "arena alloc failed");
        return -1;
    }

    int written = 0;
    int used_k  = 0;

    /* Try KANIPPU for advanced transforms (EXPAND, SEGMENT, STEM).
     * Only invoke it when flags contain bits beyond plain NORMALIZE,
     * since those operations are KANIPPU-specific. */
    if (tc && tc->kanippu_loaded && tc->fn_normalize &&
        (flags & ~ARI_TRANSFORM_NORMALIZE)) {
        written = tc->fn_normalize(input_utf8, input_len,
                                   buf, input_len + 1, lang_code);
        if (written > 0) used_k = 1;
    }

    /* If KANIPPU was not used or failed, apply built-in fallback. */
    if (!used_k) {
        if (flags & ARI_TRANSFORM_NORMALIZE) {
            written = builtin_normalize(input_utf8, input_len,
                                        buf, input_len + 2);
        } else {
            /* No normalization requested: copy original bytes verbatim. */
            memcpy(buf, input_utf8, (size_t)input_len);
            buf[input_len] = '\0';
            written        = input_len;
        }
    }

    out->text          = buf;
    out->text_len      = written;
    out->flags_applied = flags;
    out->used_kanippu  = used_k;

    ARI_LOG_T("transform", "in=%d out=%d kanippu=%d",
              input_len, written, used_k);
    return 0;
}
