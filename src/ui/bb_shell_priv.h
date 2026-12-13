/* Native shell internals shared by the shell, its views and the component showcase (owner: B-UI). */
#ifndef BB_SHELL_PRIV_H
#define BB_SHELL_PRIV_H
#include "bb_shell.h"
#include "bb_present.h"
#include "bb_icon_glyphs.h"
#include "bb_icon_dir.h"
#include <cui/cui.h>
#include <cui/cui_a11y.h>
#include "bbf/bbf_jobs.h"

#define BB_JOBS_VIEW_MAX 48
/* BB-UX03-I02: the shell OWNS the focused control's name (callers pass stack buffers, e.g. bb_ws_sidebar tip[300],
 * bb_nav_row/calendar nm[160]); bounded, NUL-terminated, truncated on a UTF-8 boundary. */
#define BB_FOCUS_NAME_MAX 320

/* OV-03 overlay states and triggers */
enum { BB_OV_NONE = 0, BB_OV_JOBS = 1, BB_OV_NOTIF = 2 };
enum { BB_OV_TRIGGER_JOBS = 0, BB_OV_TRIGGER_BELL = 1, BB_OV_TRIGGER_HOME = 2, BB_OV_TRIGGERS = 3 };

enum { BB_FONT_SEMIBOLD_SLOT = 0 };

typedef struct bb_shell_settings_view {
    int which;                       /* palette shown in the single-column layout */
    char hex[2][BB_EDITABLE_COUNT][12];   /* text fields (draft) */
    unsigned synced_generation;
    int scale_pct;                   /* interface scale (100..200) */
    int toast_pending;
} bb_shell_settings_view;

typedef struct bb_shell_showcase_view {
    char text[256], text_err[64], mixed[256];
    char area[1024];                 /* multi-line FA/EN text area (BB-CUI-004/005 editing and composition) */
    bool sw_on, sw_off, check_on, busy;
    int seg, select;
    float slider;
    char path[512];                  /* LIB-01 local-file check */
    int path_verdict;                /* -1 not checked yet, else BB_PATH_* */
} bb_shell_showcase_view;

/* Populated Overview FIXTURE for visual tests and labelled previews only (UI-POLISH-03). Never read from or written
 * to a user's workspace; production never installs one (bb_shell_set_home_fixture is called only by tests). The
 * Overview shows a "Test fixture" badge whenever one is installed. pending = 1 previews the loading surfaces. */
typedef struct bb_home_fixture {
    const char *label;                       /* shown in the badge, e.g. "Test fixture - not real data" */
    int pending;                             /* draw the pending (skeleton + Thinking) state instead of the values */
    int n_continue;
    struct { const char *title, *stage; int percent; } cont[3];
    int n_attention;
    struct { const char *title, *detail; } attention[4];
    int pipeline[6];                         /* ideas .. scheduled */
    int results[7];                          /* last 7 days, a series to chart */
    const char *results_label;
} bb_home_fixture;

struct bb_shell {
    bb_ui_state *st;
    cui_ctx *ui;
    void *app;                       /* cui_app* (Win32 window) or NULL (headless) */
    void *sw;                        /* cui_sw_renderer* for headless */
    unsigned char *pixels;
    int width, height;
    float scale;
    cui_font f_regular, f_medium, f_semibold;
    int fonts_ok;                    /* Inter + Vazirmatn loaded from the embedded, licensed resources */
    int frame_count;
    /* overlays and transient UI */
    bool search_open, dock_open;
    bool ph_details_open;       /* BB-UX02: placeholder "Details" disclosure (collapsed by default) */
    char search[128];
    int palette_choice;
    char focus_name[BB_FOCUS_NAME_MAX];   /* last focused named control (headless probe); owned copy, BB-UX03-I02 */
    unsigned applied_generation;
    int last_os_dark;
    bb_shell_settings_view set;
    bb_shell_showcase_view show;
    /* OV-03 job center (bbf_jobs_list snapshot while open) */
    bbf_job_info jobs_view[BB_JOBS_VIEW_MAX];
    int jobs_count, jobs_list_status;
    uint64_t jobs_hidden_upto;       /* "Clear done": finished jobs up to this id are hidden in this window */
    cui_id jobs_live_id;             /* OV-03 live region (BB-CUI-003) */
    uint64_t cancel_note_id;         /* row whose Cancel answered something worth saying (BBF_E_STATE: already finished) */
    int cancel_note_rc;
    /* OV-03 overlay: the ONE authoritative state (BB_OV_*). CUI's popup only mirrors it; a dismissal CUI performs
     * (outside click, Escape) is read back into it in the same frame, never overwritten (owner report 2026-12-08). */
    int overlay;
    int overlay_route[2];            /* router index and history position when it opened: a route change closes it */
    cui_id overlay_opener;           /* trigger that opened it: focus returns there after Escape */
    cui_id ov_trigger_id[BB_OV_TRIGGERS];
    cui_rect ov_trigger_rect[BB_OV_TRIGGERS];   /* last frame's trigger rectangles (a press there is not "outside") */
    bool ov_mouse_down;              /* pointer button state last frame (press edge for outside dismissal) */
    cui_id ov_anchor;                /* the jobs button's id when the popover was placed */
    cui_rect ov_panel;               /* where the panel was laid out (tests, placement checks) */
    /* idle rendering (owner report 2026-12-08): a static UI draws nothing until input, a timer or a state change */
    char title_set[160];             /* window title last given to the OS (set only on change: setting it redraws) */
    cui_id nav_hover, nav_hover_next;   /* hovered sidebar row: painted from last frame's answer, redraw only on change */
    int minimized;                   /* host window minimized: no periodic wakeups */
    volatile int os_settings_dirty;  /* WM_SETTINGCHANGE / WM_THEMECHANGED seen: re-read theme and animation settings */
    unsigned long long redraw_requests;  /* frames that ended asking for another frame (tests, probe) */
    cui_rect probe_nav_rect;         /* idle probe: where the "Settings" row is (stationary hover target) */
    /* transitions (UI-POLISH-02): stepped once per frame; a frame is requested only while one moves */
    bb_motion mo_nav;                /* page change: content fade + rise (0 -> 1) */
    bb_motion mo_dock;               /* OV-01 agent dock: 0 closed .. 1 open (width, fade) */
    bb_motion mo_side;               /* sidebar: 0 expanded .. 1 collapsed (width) */
    int nav_key[2];                  /* route index and history position the content was drawn for */
    int motion_started;              /* first frame drawn: nothing animates in at startup */
    cui_id dock_opener;              /* "Ask Agent": focus returns there when the dock's close button closes it */
    unsigned long long motion_frames;   /* frames that asked for another because a transition moved (tests) */
    /* Overview alignment (UI-POLISH-01): the right column starts below a spacer as tall as the left column's section
     * heading, so both columns' first cards share one top edge; measured from the heading's laid-out height */
    float home_head_h;
    /* SET-02 / SET-05 / OV-05 (bb_shell_packages.c) */
    char pkg_note[160];
    int first_idle_done;          /* REQ-9: the root was told about the first usable idle frame (trial health) */
    unsigned pkg_pin_calls, pkg_release_calls;   /* user decisions passed to the services (tests) */
    int pkg_rows_shown, pkg_plan_ready, pkg_plan_refused;   /* PRV-R02 (tests): registry rows shown, plan READY / refused counts */
    int pins_stale_shown, pins_pending_shown;
    bool ov05_open;
    char ov05_id[96];
    const bb_home_fixture *home_fx;  /* tests / labelled preview only; NULL in the product */
    bb_pending home_fx_pending;
    /* skeletons (UI-POLISH-03): timed wakes only while a genuine operation is pending */
    double clock;                    /* seconds of frame time (skeleton pulse phase) */
    int skel_animating;              /* a pulsing skeleton was drawn this frame */
    float pending_wake;              /* seconds to the nearest pending deadline drawn this frame (0 none) */
    unsigned long long skel_frames;  /* frames that asked for a skeleton wake (tests) */
    cui_id home_left_card, home_right_card;   /* ids of the two first cards (tests read their rectangles) */
    /* Phase 03 chrome (bb_shell_chrome.c): header icon buttons and the shared Back control */
    cui_id ib_hover, ib_hover_next;  /* hovered header icon button (same idle rule as nav_hover) */
    cui_id back_id;                  /* the shared Back control drawn this frame */
    unsigned back_controls;          /* Back controls drawn in the current frame (UI-POLISH-06: exactly one) */
    unsigned back_controls_last;     /* ... in the previous complete frame (tests) */
    /* BB-UX02 S-06: page context crumbs set by the page (bb_shell_context), drawn by the next frame's top bar */
    struct { int route, n, fresh; char label[4][128]; char route_id[4][16]; char param[4][64]; } ctx;
    /* BB-UX02 S-07: focused editors collapse the sidebar to a rail below 1600 px; the user's expand wins (session) */
    int rail_auto, rail_override;
    cui_id nav_focus_row, nav_reveal_last;   /* BB-UX03: focused sidebar row this frame; last one handled by nav_reveal */
    int nav_reveal_tries, nav_reveal_count;
    /* Phase 03 workspace / brand / account (bb_shell_workspace.c) */
    struct bb_ws_view *ws;
    /* Phase 04 Agent (bb_shell_agent.c, owner L-AGENT-UI): one model shared by AGENT-01 and the OV-01 dock */
    struct bb_agent_view *ag;
};

/* tokens -> CUI */
cui_color bb_c(bb_shell *sh, int role);             /* resolved theme role (draft when previewing) */
cui_color bb_c_saved(bb_shell *sh, int role);       /* applied theme role */
cui_color bb_rgb(uint32_t rgb);
const char *bb_t(bb_shell *sh, const char *key);    /* localized string */
int bb_rtl(bb_shell *sh);

/* widgets built from CUI primitives with the approved metrics */
void bb_icon(bb_shell *sh, const char *name, float size, cui_color color);
/* icon-font string for a semantic directional icon in the current locale (bb_icon_dir.c decides the direction) */
const char *bb_dir_icon(bb_shell *sh, bb_sem_icon sem);
bool bb_nav_row(bb_shell *sh, const char *id, const char *icon, const char *label, const char *tag, bool selected, bool disabled, bool collapsed);
cui_id bb_panel_begin(bb_shell *sh, const char *title, const char *icon);
cui_id bb_panel_begin_id(bb_shell *sh, const char *box_id, const char *title, const char *icon);   /* named card: its id */
void bb_panel_end(bb_shell *sh);
void bb_page_title(bb_shell *sh, const char *title, const char *sub);
void bb_status_line(bb_shell *sh, const char *icon, int role, const char *text);
void bb_note_focus(bb_shell *sh, const char *name);   /* copies the focused control's accessible name (BB-UX03-I02:
                                                         `name` is borrowed only for the call; any lifetime is safe) */
/* BB-CUI-003: describe a control for UI Automation (id 0 = the previous component); no-op without a client */
void bb_a11y(bb_shell *sh, cui_id id, int role, const char *name, const char *value, unsigned state);

/* Phase 03 chrome (bb_shell_chrome.c). Component spec: icon button 38 x 38, radius 9; header glyph 20, Back 22. */
#define BB_ICON_BTN_SIZE 38.0f
#define BB_ICON_BTN_RADIUS 9.0f
#define BB_ICON_BTN_GLYPH 20.0f
#define BB_BACK_GLYPH 22.0f
void bb_tooltip(bb_shell *sh, const char *label, const char *shortcut);   /* UI-POLISH-04 */
bool bb_icon_btn(bb_shell *sh, const char *id, const char *glyph, const char *name, const char *shortcut, bool disabled,
                 bool selected);
bool bb_icon_btn_px(bb_shell *sh, const char *id, const char *glyph, float icon_px, const char *name, const char *shortcut,
                    bool disabled, bool selected);
int bb_back_control(bb_shell *sh);   /* UI-POLISH-06: the one shared Back control; 1 = navigated */

/* idle rendering: what the frame asked of the host (1 = wants another frame now; wake = seconds until a timed
 * frame, or < 0 for "only on input") */
int bb_shell_wants_frame(bb_shell *sh, float *wake);
int bb_motion_snap(bb_shell *sh);     /* Reduce Motion or a minimized window: transitions snap */

/* skeletons and "Thinking…" (UI-POLISH-03, bb_shell_skeleton.c) */
enum { BB_SKEL_CARD = 0, BB_SKEL_LIST = 1, BB_SKEL_CHART = 2 };
void bb_skeleton_card(bb_shell *sh, int lines, int animate);
void bb_skeleton_list(bb_shell *sh, int rows, int animate);
void bb_skeleton_chart(bb_shell *sh, int bars, int animate);
void bb_thinking(bb_shell *sh, const char *what);
int bb_pending_surface(bb_shell *sh, bb_pending *p, int kind, int n, const char *what);   /* 1 = DONE */

/* views */
#include <time.h>
void bb_localtime(time_t t, struct tm *out);   /* thread-safe local time on every platform */
void bb_view_home(bb_shell *sh);
void bb_shell_set_home_fixture(bb_shell *sh, const bb_home_fixture *fx);   /* tests only */
/* PRV-R07 tests: the live Overview model as the page last read it (bb_shell_views.c). counts: board read status or -1
 * (not loaded); pub_drafts / perf -1 when the document list was not read */
int bb_home_t_counts(int pipe[6], int *published, int *archived, int *slots, int *recent, int *attention, int *pub_drafts, int *perf);
unsigned bb_home_t_loads(void);                 /* reads performed so far (re-read on entry / scope change only) */
const char *bb_home_t_recent_id(int i);         /* exact content id of "Continue working" card i (NULL none) */
const char *bb_home_t_scope(void);              /* brand id the model belongs to */
void bb_view_packages(bb_shell *sh);
void bb_ops_refresh_list(void);          /* PRV-R03 hook: installed rows re-read */        /* SET-02 */
#ifdef BB_HAVE_PREP
/* PRV-R09 Models section of SET-02 (src/ui/bb_shell_models.c), PRV-INT01 composition hooks */
void bb_models_panel(bb_shell *sh);
int bb_models_quiesce(int timeout_ms);              /* cancel + join a preparation, close the handle (BBF_E_BUSY: still running) */
void bb_models_request_focus(void);                 /* next SET-02 visit scrolls the Models section into view */
void bb_models_content_after(bb_shell *sh);         /* shell, after the "content" scroll is closed */
#endif
/* PRV-INT01: the next SET-02 visit scrolls R02's "Add packages from a folder" section into view (R03 card / first use) */
void bb_pkg_request_import_focus(void);
void bb_pkg_content_after(bb_shell *sh);
void bb_view_updates(bb_shell *sh);         /* SET-05 */
void bb_ov05_open(bb_shell *sh, const char *package_id);
void bb_ov05(bb_shell *sh);                 /* OV-05 dialog (overlay pass) */
void bb_ops_poll(bb_shell *sh);             /* service jobs: completion, deadlines, network grant end */
void bb_ops_cancel_all(void);
void bb_ops_set_timeout_scale(double s);   /* tests only */
int bb_op_state(int kind);                  /* BB_PEND_* of an operation (tests): 0 list, 1 update check, 2 plan, 3 install,
                                             * 4 import (batch), 5 scan, 6 remove, 7 verify, 8 rollback, 9 catalogue (PRV-R02) */
const char *bb_op_message(int kind);        /* the service's failure detail of an operation (tests, a11y) */
void bb_pkg_import_set_path(const char *path);   /* tests / self-test: the path the Check action plans (the field's value) */
void bb_view_placeholder(bb_shell *sh, int index);
void bb_view_settings(bb_shell *sh);
void bb_view_showcase(bb_shell *sh);
/* OV-03 */
int bb_jobs_snapshot(bb_shell *sh);
void bb_jobs_summary(bb_shell *sh, char *out, size_t cap);
void bb_job_center(bb_shell *sh);
int bb_jobs_cancel_row(bb_shell *sh, uint64_t id);   /* bbf_jobs_cancel_id (REQ-6); BBF_E_STATE = already finished */
/* OV-03 overlay state (single source of truth) */
void bb_overlay_trigger(bb_shell *sh, int slot, int which, bool clicked);   /* call right after the trigger control */
void bb_overlay_set(bb_shell *sh, int which, cui_id opener);                 /* programmatic open/close */
void bb_overlay_check_route(bb_shell *sh);                                   /* navigation closes it */
int bb_overlay_open(bb_shell *sh);           /* BB_OV_* */
int bb_overlay_tab(bb_shell *sh);            /* 0 Jobs, 1 Notifications */
cui_rect bb_overlay_panel_rect(bb_shell *sh);
int bb_overlay_tab(bb_shell *sh);
int bb_overlay_open(bb_shell *sh);
cui_rect bb_overlay_panel_rect(bb_shell *sh);
/* Phase 03 workspace / brand / account (bb_shell_workspace.c) */
void bb_view_workspaces(bb_shell *sh);      /* AUTH-03 */
void bb_view_account(bb_shell *sh);         /* AUTH-01 */
void bb_view_recovery(bb_shell *sh);        /* AUTH-02 */
void bb_ws_sidebar(bb_shell *sh, int collapsed);   /* shell identity + switcher entry */
void bb_ws_overlay(bb_shell *sh);           /* switch confirmation (overlay pass) */
int bb_startup_gate(bb_shell *sh);          /* PRV-R01: 1 = the startup gate / workspace entry owns this frame */
void bb_startup_view(bb_shell *sh);         /* PRV-R01: recovery screen, workspace setup, initial Brand, chooser */
int bb_startup_host_present(void);          /* PRV-R01: the product composition published the startup host */
int bb_startup_open_request(bb_shell *sh, const char *ws_id);   /* AUTH-03 open through the entry rules */
int bb_startup_create_request(bb_shell *sh, const char *ws_name, const char *brand_name, const char *locale, bbf_error *err);
int bb_ws_request_switch(bb_shell *sh, const char *ws_id, const char *brand_id);   /* BBF_OK switched; BUSY asked */
int bb_ws_close(bb_shell *sh);   /* PH03-INT02 R2: OD-6 close of the open workspace (guards as a switch) */
unsigned bb_ws_switch_count(bb_shell *sh);
int bb_ws_confirm_open(bb_shell *sh);
int bb_ws_busy(bb_shell *sh);               /* UI work in flight (package operations, active jobs) */
int bb_ws_dirty(bb_shell *sh);              /* drafts in the workspace / account forms */
/* PH03-W01 Content Workspace (bb_shell_content.c): PLAN-01 board, PLAN-04 detail on the canonical content model */
void bb_view_board(bb_shell *sh);           /* PLAN-01 work/board */
void bb_view_content(bb_shell *sh);         /* PLAN-04 work/content/:id */
#ifdef BB_ENG_MEDIA_WORKFLOW
void bb_view_media(bb_shell *sh);           /* PH06-MA-I01 MEDIA-01/02 + OV-06 + OV-10 + media jobs (engineering configuration only) */
void bb_media_view_select(const char *asset_id, int open_tx);
/* PH06-MA-I02: the shared header's title/breadcrumb and actions for MEDIA-01/02 (like bb_content_header) */
int bb_media_header(bb_shell *sh, int screen, char *title, size_t tcap, char *sub, size_t scap);
void bb_media_header_actions(bb_shell *sh, int screen);
void bb_media_view_provenance(const char *job_id);
int bb_media_view_quiesce(bb_shell *sh, int timeout_ms);
/* PRV-R04 (PRV-006): Subtitle Studio's video/audio entry into the EXISTING Media import (no second pipeline).
 * bb_media_caps reads the verified package state the Media page itself uses (registry list only: nothing is loaded,
 * leased or probed), refreshed at most every 5 s or when force is set. import_ok: exact runtime + Media verified (import,
 * inspection, preview); asr_ok: module.asr verified; models_ok: number of declared ASR models whose exact pin is verified.
 * known 0: the package manager is unavailable (nothing is claimed). */
typedef struct bb_media_caps { int known, import_ok, asr_ok, models_ok, nmodels; int dep_state[3]; } bb_media_caps;
void bb_media_caps_get(bb_shell *sh, int force, bb_media_caps *out);
/* opens MEDIA-01 with the import dialog (native Browse, consent, progress, cancel) attached to content item cnt (the
 * Studio route's item; NULL/"" = the Media page's own new item). Returns BBF_OK or the router's status. */
int bb_media_open_import(bb_shell *sh, const char *cnt);
void bb_media_selftest_begin(bb_shell *sh);                       /* BB_MA_SELFTEST: open the last workspace, install the shot list */
void bb_media_selftest_prepare(bb_shell *sh, const char *label);   /* per shot: selection, dialog, provenance, a live job */
/* I02-CONT A: the shell finished a frame of an MA- shot (keyboard traversal keys go in BETWEEN frames); the shell captured
 * <png_name> from that frame (its accessibility tree is written under the same name for the contrast measurement) */
void bb_media_selftest_before_build(bb_shell *sh);   /* CONT: after cui_begin_frame, before the shell builds the frame */
int bb_media_selftest_holding(void);                   /* 1 while a keyboard traversal runs: the shot is not captured yet */
void bb_media_selftest_captured(bb_shell *sh, const char *dir, const char *png_name, int frame_w, int frame_h);
/* PH06-MA-I04 (self-test evidence only; no effect unless BB_MA_SELFTEST=1): geometry of non-text indicators and of the
 * OV-03 drawer written beside each capture (ma_geom_<shot>.tsv), the drawer's accessibility ids (so the contrast harness
 * measures the drawer's own nodes and skips page nodes it covers), and the "drawer scrolled to its end" shot state */
void bb_media_selftest_geom(const char *kind, cui_rect r, const char *value);
void bb_media_selftest_drawer_ids(cui_id panel, cui_id rows);
int bb_media_selftest_jc_end(void);
/* PH06-MA-I05 Q2-B1: called by the shell right after the page's "content" scroll is closed, in the id scope that made it.
 * On MEDIA-02 a control that receives keyboard focus (focus ring showing) is scrolled into the content viewport with a
 * margin for its ring; CUI does not follow the focus. Pointer focus, other pages and open dialogs/drawers are left alone. */
void bb_media_content_after(bb_shell *sh);
#endif
#ifdef BB_ENG_SUBTITLE_STUDIO
int bb_ss_header_actions(bb_shell *sh);      /* PH06-SS-I03: Studio header actions in the foundation top bar */
void bb_view_subtitles(bb_shell *sh);       /* PH06-SS-I01 SUB-01/02/04 Subtitle Studio (engineering configuration only) */
int bb_ss_view_tab(void);
void bb_ss_view_set_tab(int tab);
#endif
#ifdef BB_ENG_DIRECTOR_STUDIO
void bb_view_director(bb_shell *sh);        /* PH05-DS-I01 DIR-03 Director Studio (engineering configuration only) */
#endif
/* open PLAN-04 on an exact content id; rev > 0 = the revision the opener displayed (a mismatch is reported) */
void bb_content_request(bb_shell *sh, const char *id, long long rev);
/* tests */
unsigned bb_content_creates(void);
unsigned bb_content_saves(void);
unsigned bb_content_refusals(void);
int bb_content_editing(void);
void bb_content_reset_view(void);
void bb_content_draft_set(int field, const char *text);
int bb_content_save_now(bb_shell *sh);
void bb_content_edit_now(void);
int bb_content_quick_add(bb_shell *sh, const char *title);
int bb_content_visible_rows(void);
void bb_content_board_filters(int stage_sel, int fmt_sel, int archived, const char *text);
int bb_content_bad_field(void);                 /* field the last brief validation refused (-1 none) */
void bb_content_board_pages(int col, int pages);   /* tests: pages of cards a column shows (as "Show more" sets) */
const char *bb_content_save_message(void);      /* the brief panel's last save message as shown */
/* PH03-W04-I01 tests: the same paths the controls take */
int bb_content_board_act(bb_shell *sh, const char *act, const char *id, const char *to_stage);   /* move|approve|revoke on the board's row */
const char *bb_content_note(void);
void bb_content_board_layout(int *scroll, float *colw);   /* PH03-W04-R01: shared bb_board_* layout of the last board frame */
const char *bb_content_last_created(void);      /* exact id the last page create returned ("" none) - Issue #90 */
unsigned bb_content_moves(void);
unsigned bb_content_move_refusals(void);
void bb_content_rev_tab(int tab);               /* PLAN-04 revisions: 0 content item, 1 brief (re-read next frame) */
int bb_content_compare_rev(bb_shell *sh, long long rev);   /* compare that revision of the selected tab with the head */
int bb_content_compare_diffs(void);
int bb_content_restore_rev(bb_shell *sh, long long rev, int confirm);   /* restore_begin (+ confirm) */
int bb_content_undo_now(bb_shell *sh);
int bb_content_undo_available(void);
void bb_content_board_attention(int on);
/* PRV-R06 (Issue #136) tests: title edit, delete confirmation, board wrap */
int bb_content_title_editing(void);
void bb_content_title_set(const char *t);
int bb_content_title_save(bb_shell *sh);
int bb_content_title_confirm(bb_shell *sh);
void bb_content_title_cancel(void);
int bb_content_delete_confirm(bb_shell *sh);
int bb_content_board_wrapped(void);
unsigned bb_content_renames(void);
unsigned bb_content_deletes(void);
const char *bb_content_board_message(void);     /* the board's last create message as shown */
/* D-1 / D-5: page header of PLAN-01 (subtitle: counts + sync) and PLAN-04 (breadcrumb title); 1 = title/sub set */
int bb_content_header(bb_shell *sh, int screen, char *title, size_t tcap, char *sub, size_t scap);
void bb_content_header_actions(bb_shell *sh, int screen);   /* PLAN-01: Stage settings (unavailable), New content */
/* PH03-W05-I01 Brand Profile & Strategy (bb_shell_brand.c): BRAND-01 brand/profile, AUTH-04 manual onboarding */
void bb_view_brand(bb_shell *sh);           /* BRAND-01 */
void bb_view_onboarding(bb_shell *sh);      /* AUTH-04 */
int bb_brand_header(bb_shell *sh, int screen, char *title, size_t tcap, char *sub, size_t scap);
void bb_brand_header_actions(bb_shell *sh, int screen);
/* tests */
struct bb_brand_profile;
unsigned bb_brand_saves(void);
unsigned bb_brand_refusals(void);
int bb_brand_editing(void);
int bb_brand_read_only(void);
int bb_brand_last_rc(void);
const char *bb_brand_message(void);
void bb_brand_set_tab(int tab);
int bb_brand_step(void);
void bb_brand_set_step(int step);
void bb_brand_edit_now(int section);
void bb_brand_cancel_edit(void);
struct bb_brand_profile *bb_brand_draft(void);
const struct bb_brand_profile *bb_brand_current(void);
int bb_brand_save_now(bb_shell *sh);
void bb_brand_reload(void);
/* PH03-W05-INT02 presentation seams (bb_present.h): a stored "YYYY-MM-DD" as a localized date in the user's calendar and
 * digits (the stored text as is when it is not a valid date); "<label><sep><user text>" with the user text isolated */
void bb_brand_date_text(bb_shell *sh, const char *ymd, char *out, size_t cap);
void bb_brand_labelled_text(const char *label, const char *sep, const char *user, char *out, size_t cap);
void bb_brand_reset_view(void);
/* PRV-R05 (PRV-009) leave-section decision seams: dialog open, active draft changed, counts {asked, saved, discarded,
 * stayed}, current tab */
int bb_brand_leave_open(void);
int bb_brand_dirty(void);
void bb_brand_leave_counts(unsigned out[4]);
int bb_brand_tab(void);
/* PH08-ANL-I01 local Analytics workspace (bb_shell_analytics.c): ANL-01 overview, ANL-02 content insights on the exact
 * content id, ANL-03 review (structured findings). Model: bb_analytics.h. */
void bb_view_analytics(bb_shell *sh);           /* ANL-01 analytics */
void bb_view_content_insights(bb_shell *sh);    /* ANL-02 analytics/content/:id */
void bb_view_analytics_review(bb_shell *sh);    /* ANL-03 analytics/review */
int bb_analytics_header(bb_shell *sh, int screen, char *title, size_t tcap);   /* "Analytics / <title>" */
/* tests */
struct bb_anl_summary;
struct bb_anl_entry;
struct bb_anl_finding;
void bb_analytics_reset_view(void);
void bb_analytics_set_range(long long from_day, long long to_day);   /* explicit inclusive range (days since epoch) */
void bb_analytics_set_metric(int m);
const struct bb_anl_summary *bb_analytics_summary(void);
int bb_analytics_entries(const struct bb_anl_entry **out);
int bb_analytics_findings(const struct bb_anl_finding **out);
int bb_analytics_new_record(void);
int bb_analytics_select_record(const char *id);
/* field: metric index (BB_ANL_M_*), or -1 start, -2 end, -3 observed, -4 published, -5 remote id, -6 reference */
void bb_analytics_set_text(int field, const char *text);
void bb_analytics_set_verified(int on);
int bb_analytics_save_now(bb_shell *sh);
const char *bb_analytics_message(void);
int bb_analytics_dirty(void);
int bb_analytics_stale(void);
int bb_analytics_recovery_offered(void);
void bb_analytics_restore_now(void);
const char *bb_analytics_record_id(void);
long long bb_analytics_record_rev(void);
int bb_analytics_copy_findings(bb_shell *sh);
const char *bb_analytics_findings_text(void);
unsigned bb_analytics_count(int which);   /* 0 saves 1 refusals 2 conflicts 3 autosaves 4 recovered 5 copies */
/* PH07-PUB-I01 local Publishing workspace (SOC-02) and Post Composer (SOC-03) (bb_shell_publish.c) */
void bb_view_publishing(bb_shell *sh);      /* SOC-02 publish: local drafts of the open brand */
void bb_view_composer(bb_shell *sh);        /* SOC-03 publish/:id on the exact content id */
/* open SOC-03 on an exact content id; rev > 0 = the revision the opener displayed (a mismatch is reported) */
void bb_publish_request(bb_shell *sh, const char *id, long long rev);
int bb_publish_header(bb_shell *sh, int screen, char *title, size_t tcap);   /* "Publishing / <title>" */
/* tests */
void bb_publish_reset_view(void);
int bb_publish_save_now(bb_shell *sh, int confirmed);
void bb_publish_set_caption(const char *text);
void bb_publish_set_tags(const char *tags);
void bb_publish_set_format(int fmt);
int bb_publish_select(const char *asset_id);
void bb_publish_attach_path(bb_shell *sh, const char *path);
void bb_publish_verify_now(void);   /* "Verify files again" (the button may be scrolled out of a test's viewport) */
int bb_publish_manual_copy(bb_shell *sh);
int bb_publish_manual_open(bb_shell *sh);
int bb_publish_ready(void);
int bb_publish_check_state(int chk);
const char *bb_publish_message(void);
int bb_publish_dirty(void);
int bb_publish_stale(void);
int bb_publish_confirm_pending(void);
int bb_publish_recovery_offered(void);
void bb_publish_restore_now(void);
unsigned bb_publish_count(int which);   /* 0 saves 1 refusals 2 copies 3 opens 4 attaches 5 autosaves 6 recovered */
int bb_publish_asset_state(const char *asset_id);
int bb_publish_dup_count(void);                      /* QA-M1: live drafts listed for resolution (0 when one or none) */
int bb_publish_recovery_examined(void);              /* INT01 C: rows the last bounded recovery scan examined (-1 failed) */
int bb_publish_keep_draft(bb_shell *sh, int idx);    /* QA-M1: the "Keep this draft" action of row idx */
int bb_publish_unresolved_count(void);               /* INT02: exports of the open content waiting for the user's ownership choice */
int bb_publish_resolve_export(bb_shell *sh, int idx, int choice);   /* INT02: the Keep-on-device (1) / Allow-sync (2) action of row idx */
const char *bb_publish_draft_id(void);
long long bb_publish_draft_rev(void);
int bb_publish_list_rows(void);
/* Windows engineering evidence (tests only): replace the BB_UI_SELFTEST route list for this process. route is a screen
 * id ("PLAN-01") or a route path ("work/content/<uuid>"); label (may be NULL) names the screenshot. NULL restores. */
/* route NULL: keep the current page (a capture after an invoked action) */
typedef struct bb_selftest_shot { const char *route; int light, fa, w, h, collapsed, jobs, uia; const char *label; } bb_selftest_shot;
void bb_shell_selftest_shots(const bb_selftest_shot *shots, int n);
/* PH03-W06-I01 opt-in: invoke[k] (NULL = none) is a UIA Name ("Name*" = prefix) the in-process UIA client invokes after
 * shot k's capture and walk (shot k needs uia = 1); the next shot shows the result. Call after bb_shell_selftest_shots
 * with the same n; NULL / 0 turns it off (the default, so every existing self-test is unchanged). */
void bb_shell_selftest_invokes(const char *const *invoke, int n);
/* Windows engineering evidence (tests only, PH05-DS-I02): observers of the BB_UI_SELFTEST loop. before(shot) runs on the
 * UI thread when shot `index` is set up (a test may act on the page: change the camera, pick ...); after(shot) receives
 * the pixels the Win32 backend presented for it (RGBA, device pixels) with the live cui_ctx, so a test can check what was
 * really drawn. NULL removes them. Nothing is called outside BB_UI_SELFTEST. */
typedef void (*bb_selftest_before_fn)(void *user, int index, void *cui);
typedef void (*bb_selftest_after_fn)(void *user, int index, const char *file, void *cui, const unsigned char *rgba, int w, int h);
void bb_shell_selftest_observe(bb_selftest_before_fn before, bb_selftest_after_fn after, void *user);
/* PH03-W06-I01 opt-in: invoke[k] (NULL = none) is a UIA Name ("Name*" = prefix) the in-process UIA client invokes after
 * shot k's capture and walk (shot k needs uia = 1); the next shot shows the result. Call after bb_shell_selftest_shots
 * with the same n; NULL / 0 turns it off (the default, so every existing self-test is unchanged). */
void bb_shell_selftest_invokes(const char *const *invoke, int n);
/* PH04-AB-INT02 (IP-1): prepare(sh, index, user) runs before each shot of the caller's list settles (the Agent
 * owner-review preview's fixture states, never blueberry.exe). Cleared with the list (bb_shell_selftest_shots(NULL, 0)). */
void bb_shell_selftest_set_prepare(void (*prepare)(bb_shell *, int, void *), void *user);
/* Phase 04 Agent (bb_shell_agent.c, owner L-AGENT-UI) */
void bb_view_agent(bb_shell *sh);            /* AGENT-01 (full height, no page scroll) */
void bb_agent_dock_body(bb_shell *sh);       /* OV-01 content (same model) */
void bb_agent_topbar_actions(bb_shell *sh);  /* AGENT-01 header: New chat */
void bb_agent_overlays(bb_shell *sh);        /* OV-04 / OV-06 / OV-09 / link / save dialogs */
void bb_shell_agent_tick(bb_shell *sh);      /* scope + transport events, every frame */
const char *bb_shell_agent_device_id(bb_shell *sh);   /* originating device of the bound session, "" none */
void bb_shell_agent_free(bb_shell *sh);
/* tests and the owner-review preview only: bind a LABELLED fixture transport (never the product) */
struct bb_agent_transport;
void bb_shell_agent_set_transport(bb_shell *sh, const struct bb_agent_transport *t);
void bb_shell_agent_set_download_dir(bb_shell *sh, const char *dir);
struct bb_agent *bb_shell_agent_model(bb_shell *sh);
struct bb_brc *bb_shell_agent_bridge(bb_shell *sh);   /* PH04-AB-M1 R5: the bridge controller (tests read its cards) */
void bb_shell_agent_test_dialog(bb_shell *sh, int which);   /* preview: 0 none, 1 OV-04, 2 OV-06, 3 OV-09 */
/* R03 test hook (labelled fixture binding only): the account switch host_bind performs for the product transport */
void bb_shell_agent_test_account(bb_shell *sh, const char *account_id);
/* PH04-AG-DRAFT-PERSIST: attach the device-local Agent recovery store (tests: test_protector = 1, labelled) */
int bb_shell_agent_test_recovery(bb_shell *sh, const char *dir, int test_protector);
int bb_shell_agent_test_recovery_reason(bb_shell *sh);   /* I02: bb_agrs_reason of the current account, -1 none */
/* F-22 local-path guidance; returns 1 when "Try again" was pressed (the caller classifies again) */
int bb_path_guidance(bb_shell *sh, int verdict);
#endif
