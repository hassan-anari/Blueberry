/* Native shell internals shared by the shell, its views and the component showcase (owner: B-UI). */
#ifndef BB_SHELL_PRIV_H
#define BB_SHELL_PRIV_H
#include "bb_shell.h"
#include "bb_icons.h"
#include <cui/cui.h>
#include <cui/cui_a11y.h>
#include "bbf/bbf_jobs.h"

#define BB_JOBS_VIEW_MAX 48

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
    bool search_open, jobs_open, notif_open, dock_open;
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
    int jobs_count, jobs_list_status, jobs_tab;
    uint64_t jobs_hidden_upto;
    cui_id jobs_live_id;             /* OV-03 live region (BB-CUI-003) */       /* "Clear done": finished jobs up to this id are hidden in this window */
};

/* tokens -> CUI */
cui_color bb_c(bb_shell *sh, int role);             /* resolved theme role (draft when previewing) */
cui_color bb_c_saved(bb_shell *sh, int role);       /* applied theme role */
cui_color bb_rgb(uint32_t rgb);
const char *bb_t(bb_shell *sh, const char *key);    /* localized string */
int bb_rtl(bb_shell *sh);

/* widgets built from CUI primitives with the approved metrics */
void bb_icon(bb_shell *sh, const char *name, float size, cui_color color);
bool bb_nav_row(bb_shell *sh, const char *id, const char *icon, const char *label, const char *tag, bool selected, bool disabled, bool collapsed);
void bb_panel_begin(bb_shell *sh, const char *title, const char *icon);
void bb_panel_end(bb_shell *sh);
void bb_page_title(bb_shell *sh, const char *title, const char *sub);
void bb_status_line(bb_shell *sh, const char *icon, int role, const char *text);
void bb_note_focus(bb_shell *sh, const char *name);   /* records the focused control's accessible name */
/* BB-CUI-003: describe a control for UI Automation (id 0 = the previous component); no-op without a client */
void bb_a11y(bb_shell *sh, cui_id id, int role, const char *name, const char *value, unsigned state);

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
/* F-22 local-path guidance; returns 1 when "Try again" was pressed (the caller classifies again) */
int bb_path_guidance(bb_shell *sh, int verdict);
#endif
