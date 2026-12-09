/* bbsc — Blueberry shared subtitle compositor, internal interface (I-SUBTITLE, PH06-I01).
 *
 * The one text layout / animation / rasterisation path for subtitles. subtitle@1 render_preview uses it today; a future
 * render@1 implementation links the same static library (bb_subtitle_compositor) and calls the same functions per output
 * frame, so preview and final export cannot diverge. Documented in
 * docs/development/phase06/agents/I-SUBTITLE/COMPOSITOR_INTERFACE.md.
 *
 * Platform independence: no OS, window, input, clock or thread API is used here. Input is plain data (the presentation
 * view of a canonical blueberry.subtitle.v1 document, already validated by the caller), output is a caller-owned
 * premultiplied BGRA8 buffer (bbf_pixel_format "bgra8_premul"). Files are read only to open fonts and the template the
 * caller resolved. Frame time (t_us, media microseconds) is an explicit argument and the only time input: there is no
 * wall clock, no pointer/keyboard state and no hidden playback state, so evaluating the same scene at the same t_us is
 * byte-identical, in any order (seek forward/backward, repeated evaluation).
 *
 * Threading: a bbsc_scene is single-threaded (one caller at a time); distinct scenes are independent (each owns its
 * FreeType library and HarfBuzz fonts) and may render concurrently on different threads.
 * Memory: everything a scene allocates is released by bbsc_scene_free(); no global state, no caches outside a scene.
 * Cancellation: bbsc_scene_render polls *cancel between cues and returns BBSC_CANCELLED. */
#ifndef BBSC_H
#define BBSC_H
#include <stddef.h>
#include <stdint.h>

#define BBSC_INTERFACE_VERSION 1

enum { BBSC_OK = 0, BBSC_E_ARG = 1, BBSC_E_FONT = 2, BBSC_E_TEMPLATE = 3, BBSC_E_UNSUPPORTED = 4, BBSC_E_NOMEM = 5,
       BBSC_CANCELLED = 6 };

typedef struct bbsc_err { int code; char msg[512]; } bbsc_err;

typedef enum { BBSC_DIR_LTR = 0, BBSC_DIR_RTL = 1, BBSC_DIR_AUTO = 2 } bbsc_dir;
typedef enum { BBSC_ANCHOR_BOTTOM_CENTER = 0, BBSC_ANCHOR_CENTER, BBSC_ANCHOR_TOP_CENTER, BBSC_ANCHOR_CUSTOM } bbsc_anchor;

typedef struct bbsc_color { uint8_t r, g, b, a; } bbsc_color;   /* straight (non-premultiplied) #rrggbbaa */

/* Resolved style = blueberry.subtitle.v1 Style. Pixel values are in the document's media pixel space (media.width x
 * media.height); the compositor scales them uniformly by min(out_w/ref_w, out_h/ref_h). */
typedef struct bbsc_style {
    char font_family[129];
    int weight;                       /* 100..900 */
    float font_size_px;
    bbsc_color fill;
    /* optional Style members, tri-state: 1 = value given, -1 = explicitly null (none), 0 = absent (template default) */
    int has_outline; bbsc_color outline; float outline_px;
    int has_shadow; bbsc_color shadow; float shadow_dx, shadow_dy, shadow_blur;
    int has_background; bbsc_color background;
    int has_highlight; bbsc_color highlight;
    bbsc_anchor anchor; float pos_x, pos_y;        /* pos_* used only for BBSC_ANCHOR_CUSTOM */
    float safe_top, safe_bottom, safe_left, safe_right;
} bbsc_style;

typedef struct bbsc_word { const char *text; int64_t start_us, end_us; float emphasis; int highlight; } bbsc_word;
typedef struct bbsc_cue { int64_t start_us, end_us; int lines; bbsc_dir dir; int first_word, word_count; } bbsc_cue;

typedef struct bbsc_scene_desc {
    int ref_w, ref_h;                 /* media.width / media.height */
    const bbsc_style *style;
    int max_chars_per_line;           /* rules.max_chars_per_line */
    const bbsc_cue *cues; int ncues;  /* ordered, non-overlapping */
    const bbsc_word *words; int nwords;
    /* Optional declarative template (blueberry.template/1 JSON text) whose bytes the caller already verified against
     * StyleRef.template_sha256, its package directory, and StyleRef.params (JSON object text). NULL = no template: the
     * resolved Style is rendered statically (no animation). Template animation, layout mode and alignment apply; the
     * resolved Style always wins for typography, colours, outline, shadow, background, highlight colour and anchor. */
    const char *template_json; const char *template_dir; const char *template_params_json;
    const char *const *font_dirs; int nfont_dirs;   /* searched in order for font files */
} bbsc_scene_desc;

typedef struct bbsc_scene bbsc_scene;
typedef struct bbsc_stats { int words_drawn, glyphs, lines, cues_shaped, missing_glyphs, font_fallbacks; } bbsc_stats;

/* builds a scene for an output size (16..8192 each side). The descriptor's strings are copied; nothing it points to
 * needs to outlive the call. */
int bbsc_scene_new(const bbsc_scene_desc *desc, int out_w, int out_h, bbsc_scene **out, bbsc_err *err);
/* draws the frame at media time t_us into bgra (stride >= 4*out_w bytes, cleared to transparent first) */
int bbsc_scene_render(bbsc_scene *s, int64_t t_us, uint8_t *bgra, size_t stride, const volatile int *cancel, bbsc_stats *st);
/* index of the cue visible at t_us, or -1 (cue visibility is [start_us, end_us)) */
int bbsc_scene_active_cue(const bbsc_scene *s, int64_t t_us);
void bbsc_scene_free(bbsc_scene *s);

/* layout introspection (tests, hit testing, future editors). Shapes every cue first when needed. */
typedef struct bbsc_word_box { int word, cue, line, rtl, glyphs, runs; float x, y, w, h; } bbsc_word_box;
int bbsc_scene_layout(bbsc_scene *s, const volatile int *cancel);
int bbsc_scene_word_box(const bbsc_scene *s, int i, bbsc_word_box *out);   /* i in layout (visual) word order */
int bbsc_scene_word_glyphs(const bbsc_scene *s, int i, unsigned *gids, unsigned *clusters, int cap);

/* the template capability whitelist and animation primitive inventory of this compositor build */
const char *const *bbsc_capabilities(int *n);
const char *bbsc_renderer_version(void);

/* PNG encoding of a premultiplied BGRA frame (un-premultiplied RGBA8, zlib level 6, no ancillary chunks: deterministic) */
int bbsc_png_encode(const uint8_t *bgra, int w, int h, size_t stride, uint8_t **out, size_t *out_len);
void bbsc_free(void *p);
#endif
