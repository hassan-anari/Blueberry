/* Subtitle Engine (module "bb.subtitle", capability subtitle@1) — internal declarations. Owner: I-SUBTITLE (PH06-I01).
 * Contracts used unmodified: include/bbf/bbf_module.h (module ABI 1), contracts/v1/native/bbf_interop_v1.h
 * (bbf_engine_v1, BBF_SUBTITLE_OPS), contracts/v1/schemas/native/{engine,operations,transcript,subtitle,render}.v1.json. */
#ifndef BBS_INTERNAL_H
#define BBS_INTERNAL_H
#include "bbf/bbf_interop.h"   /* native contract 1.5.0: frozen v1 prefix + interop minor 1 (host services); PH06-IJ-ADOPT01 */
#include "cJSON.h"
#include "bbsc.h"
#include <stddef.h>
#include <stdint.h>

#define BBS_MODULE_ID "bb.subtitle"
#ifndef BBS_VERSION
#define BBS_VERSION "1.1.0"
#endif
#ifndef BBS_SOURCE_SHA
#define BBS_SOURCE_SHA "unknown"
#endif
#define BBS_MAX_REQUEST_BYTES (256u << 20)   /* a 20 000-cue document is ~20 MB; transcripts up to 1M words */
#define BBS_MAX_US 9007199254740991LL
#define BBS_FONT_PACKAGE "font.base"
#define BBS_FONT_PACKAGE_VERSION "1.0.0"     /* exact pin (F11): Vazirmatn 33.003 + Inter 4.1 + Noto Emoji */
#define BBS_TEMPLATE_PACK "bb.tpl.core"

/* atomics (GCC/Clang builtins; MinGW-w64 GCC) */
#define BBS_AINC(p) __atomic_add_fetch((p), 1, __ATOMIC_ACQ_REL)
#define BBS_ADEC(p) __atomic_sub_fetch((p), 1, __ATOMIC_ACQ_REL)
#define BBS_ALOAD(p) __atomic_load_n((p), __ATOMIC_ACQUIRE)
#define BBS_ASTORE(p, v) __atomic_store_n((p), (v), __ATOMIC_RELEASE)

typedef struct bbs_counters {
    int calls;         /* run()/describe() in flight */
    int results;       /* owned strings handed to the host and not yet released through free_mem */
    int64_t result_bytes;
    int64_t renders;   /* completed render_preview calls (diagnostics) */
} bbs_counters;
extern bbs_counters g_bbs;

struct bbf_module_inst {
    const bbf_host_api *host;
    char package_dir[1024];
    char packages_root[1024];   /* host BBF_ROOT_PACKAGES (may be empty; NULL from 1.5.0 hosts for signed engines, OD-10) */
    int cancel_epoch;
    /* PH06-IJ-ADOPT01 (native contract 1.5.0, CR-002 IR-04): the host's verified asset services, when it offers them.
     * Set only for a host table of at least BBF_HOST_API_V1_1_SIZE whose services table carries every asset member used
     * here. With services, fonts and templates come ONLY from host asset leases (verified bytes); the store layout is
     * never read. Without services, the pre-1.5 engineering layout path (bbs_resources.c) is kept for engineering hosts
     * that still pass BBF_ROOT_PACKAGES (the frozen QA #57 harness and the author harness). */
    const bbf_host_services_v1 *svc;
    void *module_ctx;
};

/* operation context: cancel (host flag + cancel_all epoch) and deadline */
typedef struct bbs_ctx {
    bbf_module_inst *m;
    const bbf_progress *progress;
    int epoch;
    double deadline;            /* monotonic seconds, 0 = none */
    volatile int cancel_flag;   /* mirror for the compositor poll */
} bbs_ctx;
int bbs_ctx_stop(bbs_ctx *c);           /* 0 continue, BBF_CANCELLED, BBF_E_TIMEOUT */
void bbs_ctx_progress(bbs_ctx *c, double f, const char *stage);
double bbs_now(void);

void bbs_log(int level, const char *fmt, ...);
void bbs_err(char *err, size_t cap, const char *fmt, ...);
char *bbs_owned_strdup(const char *s);  /* tracked result memory */
void bbs_free_mem(void *p);

/* ---------------------------------------------------------------- JSON (bbs_json.c) */
typedef struct bbs_buf { char *p; size_t n, cap; int oom; } bbs_buf;
void bbs_buf_put(bbs_buf *b, const char *s, size_t n);
void bbs_buf_puts(bbs_buf *b, const char *s);
void bbs_buf_printf(bbs_buf *b, const char *fmt, ...);
void bbs_buf_free(bbs_buf *b);
/* writes a cJSON tree; canonical = RFC 8785 JCS (keys sorted by UTF-16 code units), else insertion order. Numbers:
 * integral |x| <= 2^53 as integers, others the ECMAScript shortest round-trip form (JCS). */
int bbs_json_write(bbs_buf *b, const cJSON *v, int canonical);
int bbs_jcs_sha256(const cJSON *v, char hex[65]);
int bbs_es_number(double x, char *out, size_t cap);

/* strict validation helpers: every failure writes "path: reason" to err and returns non-zero */
typedef struct bbs_v { char *err; size_t cap; int bad; } bbs_v;
int bbs_v_fail(bbs_v *v, const char *path, const char *fmt, ...);
int bbs_v_keys(bbs_v *v, const cJSON *o, const char *path, const char *const *required, const char *const *optional);
const cJSON *bbs_v_get(bbs_v *v, const cJSON *o, const char *path, const char *key, int type_mask);
int bbs_v_int(bbs_v *v, const cJSON *o, const char *path, const char *key, int64_t lo, int64_t hi, int64_t *out);
int bbs_v_num(bbs_v *v, const cJSON *o, const char *path, const char *key, double lo, double hi, double *out);
const char *bbs_v_str(bbs_v *v, const cJSON *o, const char *path, const char *key, int min_cp, int max_cp, int (*pat)(const char *));
int bbs_utf8_valid(const char *s);
int bbs_utf8_cps(const char *s);
int bbs_pat_uuid(const char *s);
int bbs_pat_sha256(const char *s);
int bbs_pat_lang(const char *s);
int bbs_pat_word_id(const char *s);
int bbs_pat_seg_id(const char *s);
int bbs_pat_cue_id(const char *s);
int bbs_pat_color(const char *s);
int bbs_pat_pkg_id(const char *s);       /* ^[a-z0-9._-]{1,128}$ */
int bbs_pat_engine_id(const char *s);    /* ^[a-z0-9._-]{1,64}$ */
int bbs_pat_template_id(const char *s);  /* ^[a-z0-9._-]{1,96}$ */
int bbs_pat_semver(const char *s);
int bbs_pat_utc(const char *s);
int bbs_pat_safe_name(const char *s);    /* common.v1.json SafeFileName */
enum { BJ_NULL = 1, BJ_BOOL = 2, BJ_NUM = 4, BJ_STR = 8, BJ_ARR = 16, BJ_OBJ = 32 };

/* ---------------------------------------------------------------- canonical documents (bbs_model.c) */
int bbs_validate_transcript(const cJSON *t, char *err, size_t cap);    /* schema + semantic rules */
int bbs_validate_style(bbs_v *v, const cJSON *s, const char *path);
int bbs_validate_style_ref(bbs_v *v, const cJSON *s, const char *path);
int bbs_validate_media(bbs_v *v, const cJSON *m, const char *path);
int bbs_validate_rules(bbs_v *v, const cJSON *r, const char *path);
int bbs_validate_document(const cJSON *d, char *err, size_t cap);      /* SubtitleDocument schema + semantic rules */
int bbs_validate_output_ref(bbs_v *v, const cJSON *o, const char *path);

/* ---------------------------------------------------------------- operations */
typedef struct bbs_out { cJSON *output; int status; char msg[512]; } bbs_out;
int bbs_op_compose(bbs_ctx *c, const cJSON *in, bbs_out *o);
/* private Rules semantic for compose (bbs_semantic.c, PH06-IJ-ADOPT01): fills per transcript word emphasis/highlight and
 * user break overrides; msg receives the provenance line. BBF_OK or a status with err. */
int bbs_semantic_apply(bbs_ctx *c, const cJSON *sem, const cJSON *tr, const char *tsha, const char *doc_id, int nw,
                       double *emph, int *hl, unsigned char *force_break, char *msg, size_t mcap, char *err, size_t cap);
#ifdef BBS_SEMANTIC_MODEL
/* PH06-SEM-ACT03 (engineering FP32 variant only): the retained FP32 session lives in the module instance and ends with
 * it (m_destroy). bbs_semantic_model_loaded: 1 while a model session is loaded. */
void bbs_semantic_model_shutdown(void);
int bbs_semantic_model_loaded(void);
#endif
int bbs_op_render_preview(bbs_ctx *c, const cJSON *in, const char *path, bbs_out *o);
int bbs_op_import_srt(bbs_ctx *c, const cJSON *in, const char *path, bbs_out *o);
int bbs_op_export(bbs_ctx *c, const char *op, const cJSON *in, const char *path, bbs_out *o);

/* line wrapping shared by compose and the text exports: greedy by characters, never splitting a word */
int bbs_display_len(const char *s);   /* code points that occupy a cell: no ZWNJ/ZWJ/bidi marks/combining diacritics */
int bbs_wrap(const char *const *words, int n, int max_chars, int *line_of_word);   /* returns line count */
int bbs_text_dir(const char *s);      /* first strong character: 1 rtl, 0 ltr, -1 none */
int bbs_has_dir(const char *s, int dir);   /* any strong character of that direction */

/* ---------------------------------------------------------------- files (bbs_fs.c) */
/* policy check for a host-supplied output path: absolute, local, no traversal/UNC/device/stream, existing directory,
 * file name with the expected extension; returns BBF_OK, BBF_E_ARG or BBF_E_FORBIDDEN */
int bbs_output_path_check(const char *path, const char *ext, char *err, size_t cap);
int bbs_input_path_check(const char *path, char *err, size_t cap);
/* temp file in the same directory -> verify size + SHA-256 by re-reading -> rename over the final name.
 * On cancel/failure nothing is left under the final name and the temp file is removed. */
int bbs_write_verified(bbs_ctx *c, const char *path, const void *data, size_t len, char sha_hex[65], char *err, size_t cap);
char *bbs_read_all(const char *path, size_t max, size_t *len, char *err, size_t cap);
int bbs_is_file(const char *path);
int bbs_is_dir(const char *path);
void bbs_join(char *out, size_t cap, const char *a, const char *b);
int bbs_list_dir(const char *dir, char (*names)[256], int cap);   /* sorted subdirectory names */

/* PH06-IJ-ADOPT01 asset resolution (bbs_assets.c). One bbs_assets per scene: it owns the leases, open asset files and
 * template bytes, and must be released after bbsc_scene_free (font views are referenced, not copied, by the scene).
 * Status mapping (CR-002 Amendment B, OD-13 not approved = I02 behaviour kept):
 *   pinned template not installed / not in the active pack / removed  -> BBF_E_NOT_FOUND (never a substitute)
 *   pinned template present with other bytes (content pin, digest)    -> BBF_E_VERIFY
 *   font package (unpinned dependency) not installed                   -> BBF_E_UNAVAILABLE (I02 status kept)
 *   trust not ready / not consumable / package-manager busy            -> BBF_E_STATE / BBF_E_FORBIDDEN / BBF_E_BUSY
 *   no asset service and no engineering packages root                  -> BBF_E_UNAVAILABLE */
#define BBS_MAX_FONT_FILES 32
typedef struct bbs_assets {
    bbf_module_inst *m;
    int services;                          /* 1 = host asset services, 0 = engineering layout */
    struct bbf_asset_lease *tpl_lease, *font_lease;
    struct bbf_asset_file *files[BBS_MAX_FONT_FILES + 1];
    int nfiles;
    bbsc_font_mem fonts[BBS_MAX_FONT_FILES]; /* nfonts entries: verified views of font_lease (services only) */
    int nfonts;
    char font_names[BBS_MAX_FONT_FILES][128];
    unsigned char *font_copies[BBS_MAX_FONT_FILES];   /* only when a view had no mapping (> BBF_ASSET_VIEW_MAX) */
    char tpl_identity[400];                /* "bb.tpl.core@1.0.0 templates/..." for diagnostics */
    char font_identity[200];
    char dirs[4][1100]; int ndirs;         /* engineering layout only */
    char tpl_dir[1100];
} bbs_assets;
void bbs_assets_init(bbs_assets *a, bbf_module_inst *m);
/* BBF_OK with *json (malloc'd, NUL-terminated, SHA-256 == sha256) or a status with err */
int bbs_assets_template(bbs_assets *a, const char *id, const char *version, const char *sha256, char **json, char *err, size_t cap);
/* BBF_OK with fonts available (services: a->fonts; engineering: a->dirs) or a status with err */
int bbs_assets_fonts(bbs_assets *a, char *err, size_t cap);
void bbs_assets_release(bbs_assets *a);

/* resources (bbs_resources.c): font directories and template resolution (exact id + version + sha256) — engineering
 * layout path, used only when the host offers no asset services */
int bbs_font_dirs(bbf_module_inst *m, char (*dirs)[1100], int cap);
/* 1 found + verified (json malloc'd, dir filled), 0 not installed, <0 present but sha256 mismatch (BBF_E_VERIFY) */
int bbs_find_template(bbf_module_inst *m, const char *id, const char *version, const char *sha256, char **json, char *dir, size_t dcap,
                      char *err, size_t cap);
#endif
