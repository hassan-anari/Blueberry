/* Blueberry Phase 01R-D - Persian Subtitle Intelligence & Template Factory (feasibility spike, NOT product code).
 *
 * Public C99 API of the subtitle-intelligence library (libbbsi):
 *   - Persian text utilities (normalisation analysis, token classes, digits)          bbsi_fa_*
 *   - canonical caption document (blueberry.caption/1): load/save/validate/edit         bbsi_doc_*
 *   - provider-independent semantic analysis (rules, frequency, ShenavaSanj plugin)    bbsi_sem_*
 *   - declarative templates (blueberry.template/1): parse/validate/params               bbsi_tpl_*
 *   - caption compositor (HarfBuzz + FriBidi + FreeType), CPU, deterministic            bbsi_render_*
 *   - text exports (TXT/SRT/ASS with unsupported-feature report)                        bbsi_export_*
 *   - local template catalog (immutable versions, install/update/rollback)              bbsi_cat_*
 * All times are integer microseconds (rational timebase 1/1000000). Strings are UTF-8.
 */
#ifndef BBSI_H
#define BBSI_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BBSI_VERSION "0.1.0"
#define BBSI_RENDERER_VERSION "0.2.0"  /* 0.2.0: animation.<i>.<field> parameter bindings, karaoke past-fill colour */
#define BBSI_DOC_SCHEMA "blueberry.caption/1"
#define BBSI_TPL_SCHEMA "blueberry.template/1"
#define BBSI_MAX_MEDIA_US (24LL * 3600 * 1000000)  /* 24 h */
#define BBSI_MAX_DOC_BYTES (64LL << 20)
#define BBSI_MAX_MASK_DIM 8192

typedef struct bbsi_err { int code; char msg[512]; } bbsi_err;
enum { BBSI_OK = 0, BBSI_EINVAL = 1, BBSI_EIO = 2, BBSI_ESCHEMA = 3, BBSI_ECAP = 4, BBSI_EMISSING = 5, BBSI_EINTEGRITY = 6,
       BBSI_ECANCEL = 7, BBSI_ELIMIT = 8 };
void bbsi_seterr(bbsi_err *e, int code, const char *fmt, ...);

/* ------------------------------------------------------------------ Persian text */
enum { BBSI_TAG_FILLER = 1 << 0, BBSI_TAG_STOP = 1 << 1, BBSI_TAG_NUMBER = 1 << 2, BBSI_TAG_CURRENCY = 1 << 3,
       BBSI_TAG_PERCENT = 1 << 4, BBSI_TAG_LATIN = 1 << 5, BBSI_TAG_NAME = 1 << 6, BBSI_TAG_QUESTION = 1 << 7,
       BBSI_TAG_NEGATION = 1 << 8, BBSI_TAG_CTA = 1 << 9, BBSI_TAG_PUNCT_END = 1 << 10, BBSI_TAG_PUNCT_COMMA = 1 << 11,
       BBSI_TAG_PRICE = 1 << 12, BBSI_TAG_TIME_UNIT = 1 << 13, BBSI_TAG_EMOJI = 1 << 14, BBSI_TAG_MIXED = 1 << 15,
       BBSI_TAG_ENDS_QUESTION = 1 << 16, BBSI_TAG_INTENSIFIER = 1 << 17 };
/* analysis key: Arabic->Persian letters, digits->Latin, tatweel/harakat removed, ZWNJ kept, punctuation stripped */
void bbsi_fa_key(const char *word, char *out, size_t cap);
uint32_t bbsi_fa_tags(const char *word);          /* lexical classes of one whitespace token */
const char *bbsi_fa_tag_name(uint32_t bit);
/* digit display transform (does not change stored text): mode 0 keep, 1 Persian digits, 2 Latin digits */
void bbsi_fa_digits(const char *in, char *out, size_t cap, int mode);
/* ZWNJ/half-space suggestions (never applied automatically). returns 1 if a suggestion was produced */
/* context-aware display policy (Latin terms and numbers next to Latin words keep their digits) */
void bbsi_fa_digits_ctx(const char *word, const char *prev, const char *next, char *out, size_t cap, int mode);
int bbsi_fa_zwnj_suggest(const char *word, const char *next, char *out, size_t cap);
int bbsi_utf8_len(const char *s);
int bbsi_utf8_next(const char *s, uint32_t *cp);  /* bytes consumed */
int bbsi_is_rtl_cp(uint32_t cp);

/* ------------------------------------------------------------------ caption document */
typedef struct bbsi_word {
    char id[16];            /* stable, never reused (w000001) */
    char *text;             /* current (edited) text */
    char *orig;             /* original ASR text ("" for user-inserted words) */
    int64_t start_us, end_us;
    int64_t orig_start_us, orig_end_us;
    char seg[16];
    double asr_conf;        /* acoustic confidence from ASR, <0 = not provided */
    int deleted;            /* soft delete: kept for mapping, not rendered */
    char origin[16];        /* asr | insert | split | join | replace */
    char joined_into[16];
    /* analysis (model output; never user edits) */
    double semantic;        /* semantic importance 0..1, <0 = not analysed */
    uint32_t tags;
    char sem_provider[32];
    /* user overrides */
    int ov_highlight;       /* -1 none, 0 force off, 1 force on */
    double ov_emphasis;     /* <0 none */
    /* derived presentation (recomputed, not persisted except as cache) */
    double emphasis;        /* visual emphasis 0..1 */
    int highlight;
    int line, phrase, sentence;
} bbsi_word;

typedef struct bbsi_segment { char id[16]; int64_t start_us, end_us; } bbsi_segment;
typedef struct bbsi_rev { int rev; char op[24]; char *detail; char author[16]; } bbsi_rev;

typedef struct bbsi_doc {
    char document_id[48], content_id[48];
    char media_uri[1024], media_sha256[72];
    int64_t duration_us; int fps_num, fps_den, width, height, vfr;
    char language[8], direction[8];
    char src_engine[64], src_package[128], src_package_version[32], src_word_ts[24], src_sha256[72];
    bbsi_word *w; int nw, capw; int next_word_seq;
    bbsi_segment *seg; int nseg;
    /* analysis meta */
    char sem_provider[64], sem_provider_version[64];
    double sem_ms;
    /* presentation */
    char tpl_id[96], tpl_version[24], tpl_sha256[72];
    char *tpl_params_json;  /* user parameter values (JSON object text) */
    char anchor[24]; double pos_x, pos_y;       /* user position override (<0 = template default) */
    int out_w, out_h, out_fps_num, out_fps_den;
    char *mask_uri;         /* optional subject-mask sequence reference */
    bbsi_rev *revs; int nrev, caprev; int revision;
    char created[32];
} bbsi_doc;

bbsi_doc *bbsi_doc_new(void);
void bbsi_doc_free(bbsi_doc *d);
/* import PR #7 blueberry.asr.result/1 JSON (tinyasr output); word ids assigned in order */
bbsi_doc *bbsi_doc_import_asr_json(const char *json_text, const char *media_uri, bbsi_err *e);
bbsi_doc *bbsi_doc_import_text(const char *text, int64_t start_us, int64_t ms_per_word, bbsi_err *e); /* synthetic timing */
bbsi_doc *bbsi_doc_load(const char *path, bbsi_err *e);
bbsi_doc *bbsi_doc_parse(const char *json_text, bbsi_err *e);
char *bbsi_doc_serialize(const bbsi_doc *d);          /* deterministic, malloc'd */
int bbsi_doc_save(const bbsi_doc *d, const char *path, bbsi_err *e);
int bbsi_doc_validate(const bbsi_doc *d, bbsi_err *e);
int bbsi_doc_find(const bbsi_doc *d, const char *word_id);
void bbsi_doc_add_rev(bbsi_doc *d, const char *op, const char *author, const char *detail_json);
/* edits (all recorded as revisions; deterministic timing rules, see CAPTION_DOCUMENT_SPECIFICATION.md) */
int bbsi_doc_replace(bbsi_doc *d, const char *word_id, const char *text, bbsi_err *e);
int bbsi_doc_insert_after(bbsi_doc *d, const char *after_id, const char *text, char *new_id, bbsi_err *e); /* after_id "" = at start */
int bbsi_doc_delete(bbsi_doc *d, const char *word_id, bbsi_err *e);
int bbsi_doc_restore(bbsi_doc *d, const char *word_id, bbsi_err *e);
int bbsi_doc_split(bbsi_doc *d, const char *word_id, const char *const *parts, int nparts, bbsi_err *e);
int bbsi_doc_join(bbsi_doc *d, const char *id_a, const char *id_b, bbsi_err *e);
int bbsi_doc_set_highlight(bbsi_doc *d, const char *word_id, int v, bbsi_err *e); /* -1 clears */
char *bbsi_doc_text(const bbsi_doc *d, int original);  /* visible text joined with spaces */

/* ------------------------------------------------------------------ semantic analysis */
typedef enum { BBSI_SEM_RULES = 0, BBSI_SEM_FREQ = 1, BBSI_SEM_MODEL = 2, BBSI_SEM_HYBRID = 3 } bbsi_sem_kind;
typedef struct bbsi_sem_model bbsi_sem_model;  /* optional ShenavaSanj plugin (dynamic library) */
/* plugin = path of bb_sem_shenavasanj.dll/.so, model = .onnx, vocab = vocab.txt */
bbsi_sem_model *bbsi_sem_model_load(const char *plugin, const char *model, const char *vocab, int threads, bbsi_err *e);
void bbsi_sem_model_free(bbsi_sem_model *m);
double bbsi_sem_model_load_ms(const bbsi_sem_model *m);
const char *bbsi_sem_model_info(const bbsi_sem_model *m);
/* scores for whitespace words (first-subword alignment, windows of <=62 sub-words with 16-token context overlap) */
int bbsi_sem_model_score(bbsi_sem_model *m, const char *const *words, int n, double *out, bbsi_err *e);
/* WordPiece tokenizer (BERT uncased basic+wordpiece; ParsBERT vocab) - native, no Python */
typedef struct bbsi_wordpiece bbsi_wordpiece;
bbsi_wordpiece *bbsi_wp_load(const char *vocab_path, bbsi_err *e);
void bbsi_wp_free(bbsi_wordpiece *wp);
/* tokenises words (is_split_into_words semantics); returns n tokens, fills ids (with CLS/SEP) and word index per token (-1) */
int bbsi_wp_encode(const bbsi_wordpiece *wp, const char *const *words, int n, int max_len, int32_t *ids, int *word_of, int cap);

int bbsi_sem_score_words(bbsi_sem_kind kind, bbsi_sem_model *m, const char *const *words, int n, double *out, bbsi_err *e);
typedef struct bbsi_analysis_opts {
    bbsi_sem_kind kind; bbsi_sem_model *model;
    int64_t sentence_pause_us, phrase_pause_us;     /* defaults 700 ms / 280 ms */
    int max_chars_per_line, max_lines;              /* phrase grouping */
    double highlight_threshold, max_highlight_ratio;
    int suppress_fillers;
} bbsi_analysis_opts;
void bbsi_analysis_defaults(bbsi_analysis_opts *o);
/* fills semantic, tags, sentence, phrase, line, emphasis, highlight; returns 0 */
int bbsi_doc_analyze(bbsi_doc *d, const bbsi_analysis_opts *o, bbsi_err *e);
/* recompute only grouping/emphasis/highlight (after edits or template change) */
void bbsi_doc_group(bbsi_doc *d, const bbsi_analysis_opts *o);
/* deep copy (serialize+parse) for immutable worker snapshots */
bbsi_doc *bbsi_doc_clone(const bbsi_doc *d, bbsi_err *e);
/* merge snapshot analysis into the live doc: only semantic/tags/provider of words whose id+text still match; overrides kept */
int bbsi_doc_merge_semantic(bbsi_doc *dst, const bbsi_doc *src, const bbsi_analysis_opts *o, int *merged, int *stale, bbsi_err *e);
typedef struct bbsi_readability { double max_cps, mean_cps; int lines, lines_over_chars, cues_too_short, cues_too_fast; double highlight_density; } bbsi_readability;
void bbsi_doc_readability(const bbsi_doc *d, int max_chars, bbsi_readability *r);

/* ------------------------------------------------------------------ templates */
typedef struct bbsi_tpl bbsi_tpl;
/* strict parse + validate; dir = package directory (assets resolved relative to it) */
bbsi_tpl *bbsi_tpl_load(const char *template_json_path, bbsi_err *e);
bbsi_tpl *bbsi_tpl_parse(const char *json_text, const char *base_dir, bbsi_err *e);
void bbsi_tpl_free(bbsi_tpl *t);
const char *bbsi_tpl_id(const bbsi_tpl *t);
const char *bbsi_tpl_version(const bbsi_tpl *t);
const char *bbsi_tpl_name(const bbsi_tpl *t, int fa);
const char *bbsi_tpl_category(const bbsi_tpl *t);
const char *bbsi_tpl_json(const bbsi_tpl *t);   /* canonical JSON after parameter application */
int bbsi_tpl_param_count(const bbsi_tpl *t);
/* parameter i: id, type ("color","number","bool","choice"), label; value as text */
int bbsi_tpl_param_info(const bbsi_tpl *t, int i, const char **id, const char **type, const char **label_en, const char **label_fa,
                        double *min, double *max);
int bbsi_tpl_set_param(bbsi_tpl *t, const char *id, const char *value, bbsi_err *e);   /* validated, bounded */
int bbsi_tpl_get_param(const bbsi_tpl *t, const char *id, char *out, size_t cap);
int bbsi_tpl_apply_params_json(bbsi_tpl *t, const char *params_json, bbsi_err *e);
char *bbsi_tpl_params_json(const bbsi_tpl *t);
void bbsi_tpl_analysis_opts(const bbsi_tpl *t, bbsi_analysis_opts *o); /* template semantic/layout rules -> analysis options */
const char *const *bbsi_renderer_capabilities(int *n); /* whitelist supported by this renderer build */

/* ------------------------------------------------------------------ renderer */
typedef struct bbsi_renderer bbsi_renderer;
typedef struct bbsi_frame { int w, h, stride; uint8_t *rgba; } bbsi_frame; /* premultiplied RGBA8 */
typedef struct bbsi_render_stats { int words_drawn, glyphs, lines; double ms; int missing_glyphs; int font_fallbacks; } bbsi_render_stats;
bbsi_renderer *bbsi_render_new(const char *fonts_dir, bbsi_err *e);
void bbsi_render_free(bbsi_renderer *r);
int bbsi_render_add_font_dir(bbsi_renderer *r, const char *dir);
/* prepare layout for (doc, template, output size); call again after edits/param changes */
int bbsi_render_prepare(bbsi_renderer *r, bbsi_doc *d, const bbsi_tpl *t, int w, int h, bbsi_err *e);
/* draw the caption overlay at time t into dst (cleared first); mask (optional, w*h 8-bit, 255=subject) for behind-subject */
int bbsi_render_frame(bbsi_renderer *r, int64_t t_us, bbsi_frame *dst, const uint8_t *mask, int mask_w, int mask_h, bbsi_render_stats *st);
/* composite premultiplied overlay over an opaque RGBA background (in place) */
void bbsi_composite_over(uint8_t *bg_rgba, int bg_stride, const bbsi_frame *ov);
int bbsi_render_word_count(const bbsi_renderer *r);
int bbsi_render_word_info(const bbsi_renderer *r, int i, int *doc_index, float *x, float *y, float *w, float *h, int *line, int *phrase, int *rtl, int *glyphs, int *runs);
int bbsi_render_word_glyphs(const bbsi_renderer *r, int i, unsigned *out, int cap);
int bbsi_render_hit(const bbsi_renderer *r, int64_t t_us, float x, float y);   /* doc word index under a point, -1 none */
int bbsi_render_safe_area(const bbsi_renderer *r, int *x0, int *y0, int *x1, int *y1);

/* ------------------------------------------------------------------ text exports */
/* report receives one line per unsupported/approximated template feature */
int bbsi_export_txt(const bbsi_doc *d, const char *path);
int bbsi_export_srt(const bbsi_doc *d, const char *path);
int bbsi_export_ass(const bbsi_doc *d, const bbsi_tpl *t, int w, int h, const char *path, char *report, size_t report_cap);

/* ------------------------------------------------------------------ local template catalog */
typedef struct bbsi_cat bbsi_cat;
typedef struct bbsi_cat_entry {
    char id[96], version[24], category[32], name_en[128], name_fa[256], renderer_min[16], sha256[72];
    uint64_t bytes; int compatible, installed, favorite, active; char preview[256];
} bbsi_cat_entry;
/* catalog_src = directory with catalog.json + packages/ (local "server"); library = per-user install dir */
bbsi_cat *bbsi_cat_open(const char *catalog_src, const char *library_dir, bbsi_err *e);
void bbsi_cat_free(bbsi_cat *c);
int bbsi_cat_refresh(bbsi_cat *c, bbsi_err *e);   /* re-read catalog.json (publication visible without restart) */
int bbsi_cat_count(const bbsi_cat *c);
const bbsi_cat_entry *bbsi_cat_get(const bbsi_cat *c, int i);
int bbsi_cat_search(const bbsi_cat *c, const char *query, const char *category, int compatible_only, int *idx, int cap);
int bbsi_cat_install(bbsi_cat *c, const char *id, const char *version, bbsi_err *e);  /* verify sha256 of every file */
int bbsi_cat_activate(bbsi_cat *c, const char *id, const char *version, bbsi_err *e); /* update / rollback */
int bbsi_cat_favorite(bbsi_cat *c, const char *id, int on, bbsi_err *e);
int bbsi_cat_installed_path(const bbsi_cat *c, const char *id, const char *version, char *out, size_t cap); /* "" version = active */
int bbsi_cat_import_dir(bbsi_cat *c, const char *package_dir, bbsi_err *e); /* offline install of a package folder */
int bbsi_cat_list_installed(const bbsi_cat *c, char (*ids)[96], char (*vers)[24], int cap);
/* package manifest helper (Template Factory): writes manifest.json with sha256 of every file */
int bbsi_pkg_write_manifest(const char *package_dir, bbsi_err *e);
int bbsi_pkg_verify(const char *package_dir, bbsi_err *e);

/* ------------------------------------------------------------------ misc */
/* bounded binary PGM (P5, maxval<=255) reader for subject masks; NULL + error on malformed/oversized input */
uint8_t *bbsi_pgm_read(const char *path, int *w, int *h, bbsi_err *e);
int bbsi_png_write(const char *path, const uint8_t *rgba, int w, int h, int stride, int premultiplied);
const char *bbsi_tpl_sha256(const bbsi_tpl *t);
void bbsi_sem_freq_set_idf(char **keys, double *vals, int n, double def);

/* ------------------------------------------------------------------ video (BBSI_HAVE_VIDEO builds only) */
typedef struct bbsi_video bbsi_video;
typedef struct bbsi_video_info { int w, h, rot; int64_t duration_us; int fps_num, fps_den; int vfr; int has_audio; char codec[32]; } bbsi_video_info;
bbsi_video *bbsi_video_open(const char *path, int out_w, int out_h, bbsi_video_info *info, bbsi_err *e);
/* decode the frame displayed at t (exact: last frame with pts <= t), scaled/cropped to out_w x out_h RGBA */
int bbsi_video_frame_at(bbsi_video *v, int64_t t_us, uint8_t *rgba, int stride, int64_t *pts_us, bbsi_err *e);
void bbsi_video_close(bbsi_video *v);
int64_t bbsi_video_start_us(const bbsi_video *v);
int bbsi_media_probe_json(const char *path, char *out, size_t cap);   /* validation helper */
int bbsi_media_avsync(const char *path, char *out, size_t cap);       /* flash/beep A/V offset measurement */
typedef struct bbsi_export_opts { int w, h, fps_num, fps_den; int bitrate_kbps; const char *encoder; volatile int *cancel;
    void (*progress)(void *u, double done_s, double total_s); void *user; const uint8_t *mask; int mask_w, mask_h; int cancel_after_frames;
    const char *mask_dir; /* optional per-frame subject masks: <dir>/fNNNNNN.pgm (8-bit, any size), indexed by output frame */
    int strip_audio;            /* 1 = explicitly export without audio (the only way audio is ever omitted) */
    int force_audio_transcode;  /* 1 = transcode AAC too (test hook) */
    int (*cancel_cb)(void *user); /* preferred over 'cancel': lets the host synchronise the flag (mutex) */ } bbsi_export_opts;
typedef struct bbsi_export_stats { int frames; double seconds, render_ms, encode_ms, decode_ms; char encoder[32]; int cancelled; char audio[48]; } bbsi_export_stats;
/* burns captions into the video (frames at the output frame rate). Audio: AAC is stream-copied, any other decodable codec is
 * transcoded to AAC; undecodable audio makes the export fail with BBSI_ECAP (never dropped silently) unless strip_audio=1.
 * Atomic: writes OUT.partial.mp4 then renames; cancellation/failure removes the partial file. */
int bbsi_export_mp4(const char *in, bbsi_renderer *r, const char *out, const bbsi_export_opts *o, bbsi_export_stats *st, bbsi_err *e);

#ifdef __cplusplus
}
#endif
#endif
