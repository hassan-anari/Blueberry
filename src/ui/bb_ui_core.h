/* Blueberry B-UI internal API (owner: B-UI; not a public contract header).
 *
 * Portable core of the native UI: colour maths, the single semantic theme resolver, the product identity, FA/EN
 * catalogs, calendar/digit/bidi helpers and the route registry. It has no third-party dependency and builds with
 * BB_FETCH_DEPS=OFF, so CTest exercises it on every platform. The CUI shell (bb_shell*.c) consumes only this API:
 * screens never hold their own colours, strings, routes or product names.
 * Thread: main (UI thread) for every function.
 */
#ifndef BB_UI_CORE_H
#define BB_UI_CORE_H
#include "bb_ui_gen.h"
#include "bbf/bbf_core.h"
#include "bbf/bbf_settings.h"
#include "bbf/bbf_ui.h"
#include <stddef.h>
#include <stdint.h>

/* ------------------------------------------------------------------ colour */
int bb_color_parse(const char *s, uint32_t *rgb);            /* "#RRGGBB" (exactly) -> 0, else -1 */
void bb_color_format(uint32_t rgb, char out[8]);             /* "#RRGGBB" uppercase */
double bb_color_luminance(uint32_t rgb);                     /* WCAG 2.x relative luminance */
double bb_contrast(uint32_t a, uint32_t b);                  /* WCAG contrast ratio, 1..21 */
uint32_t bb_color_mix(uint32_t a, uint32_t b, double t);     /* linear-light mix, t=0 -> a */
/* nearest colour along a -> (black|white) that reaches `ratio` against bg; returns a when it already passes */
uint32_t bb_color_fix_contrast(uint32_t fg, uint32_t bg, double ratio);

/* ------------------------------------------------------------------ theme */
enum { BB_PAL_DARK = 0, BB_PAL_LIGHT = 1 };
typedef struct bb_palette {
    int custom;                          /* 0 = bundled default preset, 1 = custom */
    uint32_t c[BB_ROLE_COUNT];           /* editable roles set by the user; derived roles computed */
} bb_palette;

typedef enum bb_issue_kind { BB_ISSUE_SYNTAX = 1, BB_ISSUE_CONTRAST = 2, BB_ISSUE_FOCUS = 3, BB_ISSUE_SEMANTIC = 4 } bb_issue_kind;
typedef struct bb_issue {
    int kind, role, against;             /* bb_role of the failing colour and the colour it was measured against */
    double ratio, required;
    uint32_t suggestion;                 /* safe correction (the design default when it passes) */
} bb_issue;
typedef struct bb_validation {
    int ok, count;
    bb_issue issue[16];
    double text_ratio, focus_ratio;      /* worst measured primary-text and focus ratios (for "All checks pass") */
} bb_validation;

typedef struct bb_theme {
    int mode;                            /* bbf_theme_mode: SYSTEM (default) | DARK | LIGHT */
    int os_known, os_dark;               /* OS appearance; unknown -> fallback Dark */
    bb_palette saved[2];                 /* last applied */
    bb_palette draft[2];                 /* live preview */
    int draft_mode;
    int editing;                         /* draft differs from saved */
    unsigned generation;                 /* bumps on every change: the shell re-reads tokens without reloading screens */
} bb_theme;

void bb_palette_default(bb_palette *p, int which);
void bb_palette_derive(bb_palette *p, int which);             /* recompute derived roles from editable roles */
void bb_palette_validate(const bb_palette *p, int which, bb_validation *out);
void bb_theme_init(bb_theme *t);
int bb_theme_effective(const bb_theme *t, int use_draft);   /* BB_PAL_DARK | BB_PAL_LIGHT */
const uint32_t *bb_theme_colors(const bb_theme *t, int use_draft);   /* resolved role table */
void bb_theme_set_os(bb_theme *t, int known, int dark);
int bb_theme_set_mode(bb_theme *t, int mode);               /* draft; BBF_E_ARG for unknown */
int bb_theme_set_role(bb_theme *t, int which, int role, const char *hex);   /* draft; editable roles only */
int bb_theme_apply(bb_theme *t, bb_validation *why);       /* BBF_E_ARG + report when the draft is inaccessible */
void bb_theme_cancel(bb_theme *t);
void bb_theme_reset_palette(bb_theme *t, int which);       /* draft palette back to default */
void bb_theme_reset_all(bb_theme *t);                      /* draft: mode System, both palettes default */
/* versioned persistence through C's settings contract (bbf_appearance). Unknown/corrupt -> defaults, *fell_back=1 */
void bb_theme_from_appearance(bb_theme *t, const bbf_appearance *a, int *fell_back);
void bb_theme_to_appearance(const bb_theme *t, int locale, bbf_appearance *a);
int bb_role_is_editable(int role);

/* ------------------------------------------------------------------ i18n, digits, bidi */
const char *bb_tr(int locale, const char *key);             /* missing key -> key itself (and counted) */
int bb_tr_missing_count(void);
enum { BB_DIGITS_FOLLOW = 0, BB_DIGITS_LATIN = 1, BB_DIGITS_PERSIAN = 2 };
/* localise ASCII digits and separators of an already formatted number/date string */
size_t bb_digits(int locale, int pref, const char *in, char *out, size_t cap);
/* wrap a left-to-right run (path, URL, hash, code) in U+2066 LRI ... U+2069 PDI for RTL paragraphs */
size_t bb_bidi_isolate_ltr(const char *in, char *out, size_t cap);
int bb_text_has_rtl(const char *utf8);                       /* any Arabic/Hebrew strong character */

/* ------------------------------------------------------------------ identity */
const char *bb_identity_name(int locale);
const char *bb_identity_short(int locale);
const char *bb_identity_tagline(int locale);
const char *bb_identity_publisher(int locale);
const char *bb_identity_about(int locale);

/* ------------------------------------------------------------------ local-path guidance (F-22, bb_path_guard.c) */
/* verdicts map A's bbf_path_reason (contract v1.2.0, REQ-7) to guidance; REFUSED = unknown/unsafe (generic) */
enum { BB_PATH_LOCAL = 0, BB_PATH_ONLINE_ONLY = 1, BB_PATH_REFUSED = 2, BB_PATH_INVALID = 3, BB_PATH_NETWORK = 4,
       BB_PATH_DEVICE = 5, BB_PATH_LINK = 6, BB_PATH_CLOUD = 7 };
int bb_path_classify(const char *path, bbf_error *diag);   /* never opens or hydrates; bbf_path_check_local decides */
int bb_path_verdict_from(int rc, int reason);               /* (bbf status, bbf_path_reason) -> BB_PATH_*, fails closed */
const char *bb_path_verdict_body_key(int verdict);          /* i18n key of the explanation, or NULL */
const char *bb_path_verdict_key(int verdict);               /* i18n key of the user-facing message */

/* ------------------------------------------------------------------ transitions (UI-POLISH-02, bb_motion.c) */
#define BB_MOTION_NAV 0.18f      /* page change: fade + 8 px rise */
#define BB_MOTION_PANEL 0.20f    /* agent dock, sidebar width */
typedef struct bb_motion { float value, from, to, t, dur; int active; } bb_motion;
void bb_motion_init(bb_motion *m, float value);
void bb_motion_set(bb_motion *m, float target, float duration, int snap);   /* continues from the current value */
int bb_motion_step(bb_motion *m, float dt);                                 /* 1 while still moving */

/* ------------------------------------------------------------------ pending operations (UI-POLISH-03, bb_motion.c)
 * Skeletons and "Thinking…" are drawn ONLY while a genuine operation is PENDING (a job running on bbf_jobs, a service
 * call in flight) or in an explicitly labelled design preview. Every pending state ends: DONE, FAILED, CANCELLED, or
 * TIMED_OUT once its deadline passes (never an indefinite animation). Unavailable or unimplemented services never
 * enter PENDING: they are shown as what they are. */
enum { BB_PEND_IDLE = 0, BB_PEND_PENDING = 1, BB_PEND_DONE = 2, BB_PEND_FAILED = 3, BB_PEND_CANCELLED = 4, BB_PEND_TIMED_OUT = 5 };
typedef struct bb_pending { int state; double started, deadline; int result; uint64_t job_id; } bb_pending;
void bb_pending_begin(bb_pending *p, double now, double timeout_s, uint64_t job_id);
void bb_pending_finish(bb_pending *p, int status);      /* BBF_OK -> DONE, BBF_CANCELLED -> CANCELLED, else FAILED */
int bb_pending_tick(bb_pending *p, double now);         /* PENDING past its deadline -> TIMED_OUT; returns state */
double bb_pending_left(const bb_pending *p, double now);   /* seconds to the deadline (0 when not pending) */

/* ------------------------------------------------------------------ calendar */
typedef struct bb_date { int y, m, d; } bb_date;
int bb_days_from_civil(int y, int m, int d);                /* days since 1970-01-01 */
bb_date bb_civil_from_days(int days);
int bb_weekday(int days);                                    /* 0 = Monday ... 6 = Sunday */
void bb_to_jalali(int gy, int gm, int gd, int *jy, int *jm, int *jd);
void bb_from_jalali(int jy, int jm, int jd, int *gy, int *gm, int *gd);
int bb_week_start(int locale);                               /* FA: Saturday (5), EN: Monday (0) */
int bb_week_first_day(int days, int locale);                 /* first day (days since epoch) of the week holding `days` */

/* ------------------------------------------------------------------ router */
#define BB_ROUTE_LIB_INDEX (BB_SCREEN_COUNT + BB_OVERLAY_COUNT)   /* internal component showcase (LIB-01) */
#define BB_ROUTE_TOTAL (BB_ROUTE_LIB_INDEX + 1)
#define BB_PARAM_MAX 4
#define BB_HISTORY_MAX 64
typedef struct bb_location {
    int index;                           /* screen index (0..45), or BB_ROUTE_LIB_INDEX */
    char path[160];                      /* concrete path, e.g. "work/content/0b8c..." */
    int nparams;
    char key[BB_PARAM_MAX][16], val[BB_PARAM_MAX][64];
    int missing_context;                 /* a ":param" had no value: placeholder states it, nothing is guessed */
    /* BB-PRODUCT-I01: originating content item of a cross-module link (NAVIGATION_ROUTING.md §1 "cross-module links
     * carry the canonical content ID"), written "?cnt=<uuid>" after the path. "" = none. It is the EXACT item the user
     * chose; a view resolves it in the current scope and never substitutes another item for it. */
    char cnt[37];
} bb_location;

typedef struct bb_router {
    int state[BB_ROUTE_TOTAL];           /* bbf_route_state */
    char cap[BB_ROUTE_TOTAL][64];        /* required optional capability ("" none) */
    bb_location hist[BB_HISTORY_MAX];
    int count, pos;                      /* history entries and current position */
    uint32_t open_overlays;              /* bit n-1 = OV-n open (not part of history) */
    int locale;
} bb_router;

void bb_router_init(bb_router *r, int locale);
int bb_router_find_id(const char *id);                       /* screen/overlay/LIB index, or -1 */
const char *bb_router_id(int index);
const char *bb_router_pattern(int index);                    /* "" for overlays */
/* PH04-AB-INT02: 1 when the screen's route pattern has a ":param" (an identity the opener must supply), else 0 */
int bb_router_route_needs_param(int index);
int bb_router_match(const char *path, bb_location *out);     /* 0 ok, BBF_E_NOT_FOUND */
int bb_router_navigate_path(bb_router *r, const char *path, bbf_error *err);
int bb_router_navigate_id(bb_router *r, const char *id, const char *const *params, int nparams, bbf_error *err);
/* BB-PRODUCT-I01: as bb_router_navigate_id with the originating content item (canonical lowercase UUID) carried as
 * "?cnt=<uuid>"; cnt NULL/"" = none. BBF_E_ARG for a cnt that is not a canonical UUID (nothing is guessed). */
int bb_router_navigate_ctx(bb_router *r, const char *id, const char *const *params, int nparams, const char *cnt, bbf_error *err);
int bb_router_uuid_ok(const char *s);                         /* canonical lowercase 8-4-4-4-12 */
int bb_router_back(bb_router *r);                            /* 1 moved, 0 at start */
int bb_router_forward(bb_router *r);
int bb_router_drop_scoped(bb_router *r, const bb_location *keep);   /* workspace switch: drop entity entries */
const bb_location *bb_router_current(const bb_router *r);
const char *bb_router_active_nav(const bb_router *r);       /* sidebar key of the parent module, "" none */
int bb_router_tabs(int index, int *out, int cap);            /* sibling tab screens of a module, in design order */
int bb_router_overlay_open(bb_router *r, const char *ov_id, bbf_error *err);
void bb_router_overlay_close(bb_router *r, const char *ov_id);
int bb_router_route_info(const bb_router *r, int index, bbf_route_info *out);
/* state restoration: "bb-route/1|<locale>|<path>"; anything else restores Overview and reports BBF_E_FORMAT */
size_t bb_router_save(const bb_router *r, char *buf, size_t cap);
int bb_router_restore(bb_router *r, const char *saved, bbf_error *err);
int bb_router_search(int locale, const char *query, int *out, int cap);   /* screen titles, case-insensitive */

#endif
