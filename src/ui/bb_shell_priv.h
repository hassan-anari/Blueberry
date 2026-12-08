/* Native shell internals shared by the shell, its views and the component showcase (owner: B-UI). */
#ifndef BB_SHELL_PRIV_H
#define BB_SHELL_PRIV_H
#include "bb_shell.h"
#include "bb_icon_glyphs.h"
#include "bb_icon_dir.h"
#include <cui/cui.h>
#include <cui/cui_a11y.h>
#include "bbf/bbf_jobs.h"

#define BB_JOBS_VIEW_MAX 48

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
    char search[128];
    int palette_choice;
    const char *focus_name;          /* last focused named control (headless probe) */
    unsigned applied_generation;
    int last_os_dark;
    bb_shell_settings_view set;
    bb_shell_showcase_view show;
    char today[192];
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
void bb_panel_begin(bb_shell *sh, const char *title, const char *icon);
void bb_panel_end(bb_shell *sh);
void bb_page_title(bb_shell *sh, const char *title, const char *sub);
void bb_status_line(bb_shell *sh, const char *icon, int role, const char *text);
void bb_note_focus(bb_shell *sh, const char *name);   /* records the focused control's accessible name */
/* BB-CUI-003: describe a control for UI Automation (id 0 = the previous component); no-op without a client */
void bb_a11y(bb_shell *sh, cui_id id, int role, const char *name, const char *value, unsigned state);

/* idle rendering: what the frame asked of the host (1 = wants another frame now; wake = seconds until a timed
 * frame, or < 0 for "only on input") */
int bb_shell_wants_frame(bb_shell *sh, float *wake);

/* views */
#include <time.h>
void bb_localtime(time_t t, struct tm *out);   /* thread-safe local time on every platform */
void bb_view_home(bb_shell *sh);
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
/* F-22 local-path guidance; returns 1 when "Try again" was pressed (the caller classifies again) */
int bb_path_guidance(bb_shell *sh, int verdict);
#endif
