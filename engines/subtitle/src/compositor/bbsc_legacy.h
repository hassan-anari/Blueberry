/* Internal declarations of the transferred feasibility compositor (PR #8, tested source 9cceb5de,
 * spikes/subtitle_intelligence/include/bbsi.h). Only what the compositor needs is kept: the Phase 01R-D caption
 * document, semantic analysis, catalogue, MP4 export and model plug-ins are NOT part of subtitle@1 and were not
 * transferred. Nothing here is visible outside the subtitle module; the supported interface is bbsc.h.
 *
 * Changes against the feasibility header (I-SUBTITLE, PH06-I01):
 *   - bbsi_doc is reduced to the presentation view the renderer reads; it is built from the canonical
 *     blueberry.subtitle.v1 document by bbsc_scene.c (cues -> phrases, CueWord -> words). No editing, no analysis.
 *   - cue timing, per-cue line budget and per-cue direction are explicit (bbsi_cue), never derived from word gaps.
 *   - frames are premultiplied BGRA (bbf_pixel_format bgra8_premul), not RGBA. */
#ifndef BBSC_LEGACY_H
#define BBSC_LEGACY_H
#include <stddef.h>
#include <stdint.h>

#define BBSI_RENDERER_VERSION "0.2.0"   /* template compatibility version, unchanged from PR #8 (templates pin 0.1.0..0.999.0) */
#define BBSI_TPL_SCHEMA "blueberry.template/1"

typedef struct bbsi_err { int code; char msg[512]; } bbsi_err;
enum { BBSI_OK = 0, BBSI_EINVAL = 1, BBSI_EIO = 2, BBSI_ESCHEMA = 3, BBSI_ECAP = 4, BBSI_EMISSING = 5, BBSI_EINTEGRITY = 6,
       BBSI_ECANCEL = 7, BBSI_ELIMIT = 8, BBSI_ENOMEM = 9 };
void bbsi_seterr(bbsi_err *e, int code, const char *fmt, ...);

/* lexical classes (bbsc_text.c); used by the renderer only for the digit-shaping exception next to Latin tokens */
enum { BBSI_TAG_FILLER = 1 << 0, BBSI_TAG_STOP = 1 << 1, BBSI_TAG_NUMBER = 1 << 2, BBSI_TAG_CURRENCY = 1 << 3,
       BBSI_TAG_PERCENT = 1 << 4, BBSI_TAG_LATIN = 1 << 5, BBSI_TAG_NAME = 1 << 6, BBSI_TAG_QUESTION = 1 << 7,
       BBSI_TAG_NEGATION = 1 << 8, BBSI_TAG_CTA = 1 << 9, BBSI_TAG_PUNCT_END = 1 << 10, BBSI_TAG_PUNCT_COMMA = 1 << 11,
       BBSI_TAG_PRICE = 1 << 12, BBSI_TAG_TIME_UNIT = 1 << 13, BBSI_TAG_EMOJI = 1 << 14, BBSI_TAG_MIXED = 1 << 15,
       BBSI_TAG_ENDS_QUESTION = 1 << 16, BBSI_TAG_INTENSIFIER = 1 << 17 };
void bbsi_fa_key(const char *word, char *out, size_t cap);
uint32_t bbsi_fa_tags(const char *word);
const char *bbsi_fa_tag_name(uint32_t bit);
void bbsi_fa_digits(const char *in, char *out, size_t cap, int mode);   /* mode 0 keep, 1 Persian, 2 Latin */
void bbsi_fa_digits_ctx(const char *word, const char *prev, const char *next, char *out, size_t cap, int mode);
int bbsi_fa_zwnj_suggest(const char *word, const char *next, char *out, size_t cap);
int bbsi_utf8_len(const char *s);
int bbsi_utf8_next(const char *s, uint32_t *cp);   /* bytes consumed */
int bbsi_is_rtl_cp(uint32_t cp);

/* presentation view of one cue word */
typedef struct bbsi_word {
    const char *text;       /* borrowed from the canonical document */
    int64_t start_us, end_us;
    double emphasis;        /* CueWord.emphasis */
    int highlight;          /* CueWord.highlight */
    int phrase;             /* index of the cue */
} bbsi_word;

/* one canonical cue: explicit visibility interval, line budget and paragraph direction */
typedef struct bbsi_cue {
    int64_t start_us, end_us;
    int max_lines;          /* Cue.lines (1..3) */
    int dir;                /* 0 ltr, 1 rtl, 2 auto (first strong character) */
    int first, count;       /* word range in bbsi_doc.w */
} bbsi_cue;

typedef enum { BBSI_ANCHOR_BOTTOM = 0, BBSI_ANCHOR_CENTER, BBSI_ANCHOR_TOP, BBSI_ANCHOR_CUSTOM } bbsi_anchor;

typedef struct bbsi_doc {
    bbsi_word *w; int nw;
    bbsi_cue *cue; int ncue;
    bbsi_anchor anchor;
    double pos_x, pos_y;    /* custom anchor (Style.position), fractions of the frame; < 0 = template default */
} bbsi_doc;

typedef struct bbsi_tpl bbsi_tpl;
bbsi_tpl *bbsi_tpl_parse(const char *json_text, const char *base_dir, bbsi_err *e);
void bbsi_tpl_free(bbsi_tpl *t);
const char *bbsi_tpl_id(const bbsi_tpl *t);
const char *bbsi_tpl_version(const bbsi_tpl *t);
const char *bbsi_tpl_json(const bbsi_tpl *t);
const char *bbsi_tpl_sha256(const bbsi_tpl *t);
int bbsi_tpl_param_count(const bbsi_tpl *t);
int bbsi_tpl_param_info(const bbsi_tpl *t, int i, const char **id, const char **type, const char **label_en, const char **label_fa,
                        double *min, double *max);
int bbsi_tpl_set_param(bbsi_tpl *t, const char *id, const char *value, bbsi_err *e);
int bbsi_tpl_get_param(const bbsi_tpl *t, const char *id, char *out, size_t cap);
int bbsi_tpl_apply_params_json(bbsi_tpl *t, const char *params_json, bbsi_err *e);
const char *const *bbsi_renderer_capabilities(int *n);

typedef struct bbsi_renderer bbsi_renderer;
typedef struct bbsi_frame { int w, h, stride; uint8_t *px; } bbsi_frame;   /* premultiplied BGRA8 */
typedef struct bbsi_render_stats { int words_drawn, glyphs, lines, phrases_shaped; int missing_glyphs, font_fallbacks; } bbsi_render_stats;
bbsi_renderer *bbsi_render_new(bbsi_err *e);
void bbsi_render_free(bbsi_renderer *r);
int bbsi_render_add_font_dir(bbsi_renderer *r, const char *dir);
struct bbsc_font_mem;
/* PH06-IJ-ADOPT01: verified in-memory fonts (not copied; must outlive the renderer), searched before the font dirs */
void bbsi_render_set_font_mems(bbsi_renderer *r, const struct bbsc_font_mem *mems, int n);
/* binds a document + template at an output size; shaping is lazy (a cue is shaped the first time a frame needs it) */
int bbsi_render_prepare(bbsi_renderer *r, const bbsi_doc *d, const bbsi_tpl *t, int w, int h, bbsi_err *e);
/* cancel: polled between cues; returns BBSI_ECANCEL when set */
int bbsi_render_frame(bbsi_renderer *r, int64_t t_us, bbsi_frame *dst, const volatile int *cancel, bbsi_render_stats *st);
/* PH06-I02: bounded polling inside the expensive loops (rasterisation, blur, compositing rows). poll() returning non-zero
 * stops the frame (BBSI_ECANCEL). A frame that exceeds an engine limit or fails an allocation returns BBSI_ELIMIT /
 * BBSI_ENOMEM with a message (bbsi_render_error). The renderer stays reusable after any of these. */
int bbsi_render_frame_ex(bbsi_renderer *r, int64_t t_us, bbsi_frame *dst, const volatile int *cancel, int (*poll)(void *), void *poll_ctx,
                         bbsi_render_stats *st);
const char *bbsi_render_error(const bbsi_renderer *r);
int bbsi_render_word_count(const bbsi_renderer *r);
int bbsi_render_word_info(const bbsi_renderer *r, int i, int *doc_index, float *x, float *y, float *w, float *h, int *line, int *phrase,
                          int *rtl, int *glyphs, int *runs);
int bbsi_render_word_glyphs(const bbsi_renderer *r, int i, unsigned *out, int cap);
int bbsi_render_word_clusters(const bbsi_renderer *r, int i, unsigned *out, int cap);
int bbsi_render_safe_area(const bbsi_renderer *r, int *x0, int *y0, int *x1, int *y1);
int bbsi_render_shape_all(bbsi_renderer *r, const volatile int *cancel);   /* layout introspection without drawing */

/* small file helpers (bbsc_util.c) */
int bb_file_exists(const char *path);
char *bb_read_file(const char *path, size_t *len);   /* malloc'd, NUL-terminated */
void bb_path_join(char *out, size_t cap, const char *a, const char *b);
#endif
