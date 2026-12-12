/* Shared product UI kit (owner: BB-UX02, UX/UI Quality Lead). Native CUI components that every feature surface uses
 * instead of a bespoke variant. Interfaces are frozen per checkpoint; additions are append-only.
 *
 *   bb_status_sentence_s   localized status sentence for a bbf status (S-01); never the code
 *   bb_details_*           collapsed "Details" disclosure holding technical data (codes, ids, versions) (S-01)
 *   bb_capability_notice   truthful unavailable / limitation notice: title, one sentence, optional action (P7, S-08)
 *   bb_region_unavailable  an approved region kept in place, its frame holding a capability notice (S-08)
 *   bb_thumb_tile          media / content tile: aspect frame, poster or typed placeholder, duration, status (P4, S-05)
 *   bb_template_tile       subtitle template preview tile, 9:16 sample frame + human traits (P4 template conventions)
 *   bb_inspector_section   inspector section header with optional collapse (P4)
 *   bb_breadcrumb          context breadcrumb for focused editors (P3, S-06)
 *   bb_timeline_*          timeline presentation primitives: ruler, track, block, playhead (P4)
 *   bb_layout_*            responsive rules (P5, S-07)
 *   bb_shell_context       page context breadcrumb shown in the shell top bar (P3, S-06)
 *   bb_inspector_pane      editor inspector column that becomes a side sheet below 1366 px (P5, S-07)
 *   bb_board_*             flexible board column layout primitives (P5, S-07; PLAN-01 page logic stays with its owner)
 *
 * Feature owners: call these from your own branch after rebasing on the shared foundation. Do not copy them. */
#ifndef BB_UI_KIT_H
#define BB_UI_KIT_H
#include "bb_shell_priv.h"

/* ------------------------------------------------------------------ statuses and details (S-01) */
const char *bb_status_sentence_s(bb_shell *sh, int code);   /* rotating static buffers (8), valid for this frame */
/* begin a collapsed technical-details disclosure; returns true while open (then call bb_details_end) */
bool bb_details_begin(bb_shell *sh, const char *id, bool *open);
void bb_details_end(bb_shell *sh);
/* one "label  value" row inside Details; value rendered LTR-isolated with a Copy button */
void bb_details_row(bb_shell *sh, const char *label, const char *value);
void bb_details_status(bb_shell *sh, int code);              /* "Error code  BBF_E_… (-13)" row */

/* ------------------------------------------------------------------ capability notice (P7) */
enum { BB_NOTICE_UNAVAILABLE = 0,   /* not in this build / package not installed */
       BB_NOTICE_LIMITATION = 1,    /* works, with a stated limit */
       BB_NOTICE_OFFLINE = 2,       /* needs a connection */
       BB_NOTICE_PROBLEM = 3 };     /* something failed; recovery action expected */
typedef struct bb_notice {
    int kind;
    const char *title;               /* one line, localized */
    const char *body;                /* <= 1 sentence, localized; NULL for none */
    const char *action;              /* button label; NULL for none */
    const char *action_icon;         /* CUI icon or NULL */
    int status;                      /* bbf status for the Details row; BBF_OK for none */
    bool compact;                    /* single row (inline in a card) instead of a framed block */
} bb_notice;
/* returns true when the action was pressed */
bool bb_capability_notice(bb_shell *sh, const char *id, const bb_notice *n);
/* a region of the approved layout whose module is absent: keeps the region's title and frame (never removed) */
bool bb_region_unavailable(bb_shell *sh, const char *id, const char *title, const char *icon, const bb_notice *n,
                           float min_height);

/* ------------------------------------------------------------------ thumbnails and cards (P4, S-05) */
enum { BB_THUMB_VIDEO = 0, BB_THUMB_AUDIO, BB_THUMB_IMAGE, BB_THUMB_DOCUMENT, BB_THUMB_CONTENT, BB_THUMB_SCENE,
       BB_THUMB_SUBTITLE, BB_THUMB_KIND_COUNT };
enum { BB_ASPECT_16_9 = 0, BB_ASPECT_9_16, BB_ASPECT_1_1, BB_ASPECT_4_5 };
typedef struct bb_thumb {
    int kind;                        /* BB_THUMB_*: drives the typed placeholder glyph and label */
    int aspect;                      /* BB_ASPECT_* of the frame */
    cui_texture poster;         /* 0 when no poster is available yet (typed placeholder shown) */
    const char *title;               /* user content: shown byte-exact, FSI-isolated, 2-line clamp */
    const char *subtitle;            /* UI-generated meta line (already formatted with bb_fmt_*) */
    long long duration_ms;           /* < 0: none; else drawn on the frame (BB_DUR_CLOCK) */
    const char *badge;               /* status badge text (localized) or NULL */
    int badge_tone;                  /* BB_TONE_* */
    bool selected;
    float width;                     /* tile width in px; 0 = 220 */
    /* BB-UX03 (L-2), appended (zero = the BB-UX02 behaviour, unchanged): how a BB_ASPECT_9_16 frame is presented */
    int frame;                       /* BB_THUMB_FRAME_DEFAULT: 9:16 clamped to 1.2:1 (cropped; rows stay short);
                                        BB_THUMB_FRAME_FULL_9_16: the whole 9:16 frame, never cropped */
    float frame_height;              /* FULL_9_16 only: > 0 fixes the frame box height so rows align; the 9:16 frame is
                                        centred in it (letterboxed when narrower than the tile); 0 = tile width x 16/9 */
    bool title_fit;                  /* PUB-F02: one line bounded to the tile (middle ellipsis keeping the file extension);
                                      * the full title stays the tile's accessible name */
} bb_thumb;
enum { BB_THUMB_FRAME_DEFAULT = 0, BB_THUMB_FRAME_FULL_9_16 = 1 };
/* the frame box a tile draws for t (tests and owners aligning rows): outer box w x h and the image area inside it */
typedef struct bb_thumb_geom { float box_w, box_h, img_w, img_h; } bb_thumb_geom;
bb_thumb_geom bb_thumb_frame_geom(const bb_thumb *t);
/* the longest form of `text` that fits `maxw` px on one line: the text itself when it fits, else head + U+2026 + tail,
 * where the tail is the file extension (".mp4") when there is a short one; never cuts a code point; out always fits cap */
void bb_fit_text(cui_ctx *ui, cui_font font, float size, const char *text, float maxw, char *out, size_t cap);
bool bb_thumb_tile(bb_shell *sh, const char *id, const bb_thumb *t);   /* true when clicked */
/* grid that adapts its column count to the available width (min tile width) */
void bb_thumb_grid_begin(bb_shell *sh, const char *id, float min_tile_width);
void bb_thumb_grid_end(bb_shell *sh);

/* ------------------------------------------------------------------ template preview tile (P4 conventions)
 * Conventions: the frame is 9:16 and shows a frame rendered by the subtitle engine's own preview with the
 * sample line (never a static picture); traits are human words ("Highlights the spoken word"), never capability
 * ids; package id, version and hash belong in Details (OV-08). */
typedef struct bb_template_tile_opts {
    const char *name;                /* localized display name */
    cui_texture preview;        /* rendered sample frame; 0 shows the typed placeholder */
    const char *const *traits;       /* up to 3 localized human traits */
    int ntraits;
    bool in_use, selected;
    float width;                     /* 0 = 160 */
} bb_template_tile_opts;
bool bb_template_tile(bb_shell *sh, const char *id, const bb_template_tile_opts *o);

/* ------------------------------------------------------------------ inspector (P4) */
/* section with a title and optional collapse (open may be NULL for a fixed section); returns true when the body
 * should be drawn; always pair with bb_inspector_section_end */
bool bb_inspector_section_begin(bb_shell *sh, const char *title, const char *icon, bool *open);
void bb_inspector_section_end(bb_shell *sh);
/* one labelled read-only fact; value is user content or a pre-formatted UI value */
void bb_inspector_fact(bb_shell *sh, const char *label, const char *value);

/* ------------------------------------------------------------------ breadcrumb (P3) */
/* labels are display names (never ids). Returns the index of the clicked crumb, or -1. The last crumb is the
 * current page (not a link). Separators follow reading direction. */
int bb_breadcrumb(bb_shell *sh, const char *id, const char *const *labels, int n);

/* ------------------------------------------------------------------ timeline primitives (P4)
 * The time axis is always left-to-right in both locales (owner decision 3). Positions are fractions of the visible
 * range [t0, t1]; blocks narrower than 2 px are drawn at 2 px. */
typedef struct bb_tl_view { long long t0_ms, t1_ms; float width_px; } bb_tl_view;
void bb_timeline_ruler(bb_shell *sh, const bb_tl_view *v);
typedef struct bb_tl_block { long long start_ms, end_ms; const char *label; int tone; bool selected; } bb_tl_block;
/* draws one track of non-overlapping blocks; returns the index of a clicked block or -1 */
int bb_timeline_track(bb_shell *sh, const char *id, const bb_tl_view *v, const bb_tl_block *b, int n, float height);
/* playhead position as a fraction of the view (for overlays drawn by the caller) */
float bb_timeline_frac(const bb_tl_view *v, long long t_ms);

/* ------------------------------------------------------------------ responsive layout rules (P5, S-07) */
enum { BB_BP_COMPACT = 0,    /* < 1366 px logical: inspectors become side sheets, sidebar rail */
       BB_BP_MEDIUM = 1,     /* 1366..1599: focused editors collapse the sidebar to a rail */
       BB_BP_WIDE = 2 };     /* >= 1600 */
int bb_layout_breakpoint(float window_width_logical);
/* 1 when a focused editor (Director, Subtitle) should collapse the sidebar at this width */
int bb_layout_editor_rail(float window_width_logical);
/* calendar month cells below 120 x 96 px switch to week (PLAN-02 spec "Minimum-size behaviour") */
int bb_layout_calendar_month_fits(float cell_w, float cell_h);
/* board columns flex between 240 and 320 px; returns the column width for n columns in the available width */
float bb_layout_board_column(float avail_w, int ncolumns, float gap);
/* form pages (Auth, Settings) cap their content width so wide windows do not leave a stranded narrow column */
#define BB_FORM_MAX_WIDTH 1120.0f

/* ------------------------------------------------------------------ page context in the top bar (P3, S-06)
 * A page with a content identity (an editor opened for a content item) calls this every frame it is shown. The top
 * bar draws the crumbs under the page title on the next frame; ancestors are links that navigate to their route.
 * Labels are display names (never ids, never route templates); at most BB_CTX_MAX crumbs; the last is the current
 * page and is not a link. A page that stops calling it loses its crumbs on the following frame. */
#define BB_CTX_MAX 4
typedef struct bb_crumb {
    const char *label;     /* display name, user content allowed (isolated on draw) */
    const char *route;     /* route id to open (e.g. "PLAN-04"), NULL for the current page */
    const char *param;     /* one route parameter (e.g. the content id), NULL when none */
} bb_crumb;
void bb_shell_context(bb_shell *sh, const bb_crumb *crumbs, int n);
/* 1 when the current route is a focused editor (Director scene editor, Subtitle studio): auto rail below 1600 px */
int bb_route_is_focused_editor(const char *route_id);

/* ------------------------------------------------------------------ editor inspector pane (P5, S-07)
 * >= 1366 px logical: a fixed column of `width` beside the canvas (scrolls on its own).
 * <  1366 px: a 44 px edge strip with a toggle; open, the inspector is a side sheet over the canvas edge, never stacked
 * below the canvas. Returns true when the inspector body should be drawn now; always call bb_inspector_pane_end. */
bool bb_inspector_pane_begin(bb_shell *sh, const char *id, const char *title, float width);
void bb_inspector_pane_end(bb_shell *sh);

/* ------------------------------------------------------------------ board columns (P5, S-07)
 * Columns flex between 240 and 320 px and fill the canvas; a horizontal scroll appears only when n * 240 + gaps
 * exceeds it. Columns size to their content height (no fixed-height column clipping its last cards). */
typedef struct bb_board_layout {
    float column_w;        /* width of each column */
    float content_w;       /* total width of all columns and gaps */
    int scroll;            /* 1 when content_w exceeds the available width */
} bb_board_layout;
bb_board_layout bb_board_measure(float avail_w, int ncolumns, float gap);
void bb_board_begin(bb_shell *sh, const char *id, const bb_board_layout *l, float gap);
void bb_board_column_begin(bb_shell *sh, int index, const bb_board_layout *l);
void bb_board_column_end(bb_shell *sh);
void bb_board_end(bb_shell *sh);

#endif
