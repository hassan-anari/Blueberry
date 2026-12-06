/* Blueberry Unified Foundation Lab - shared state of the CUI shell (feasibility prototype, not the final layout). */
#ifndef BBF_LAB_H
#define BBF_LAB_H
#include "bbf/bbf_app.h"
#include "bbf/bbf_caps.h"
#include <cui/cui.h>
#include "bb_design.h"
void lab_set_display_tz(const char *iana);
const char *lab_display_tz(int *fallback);

enum { SCR_WORKSPACE, SCR_MODULES, SCR_PACKAGES, SCR_MEDIA, SCR_ASR, SCR_DIRECTOR, SCR_TEMPLATES, SCR_PROJECT, SCR_SYNC, SCR_GALLERY, SCR_DIAG, SCR_COUNT };
enum { GAL_TEXT, GAL_KANBAN, GAL_CALENDAR, GAL_TIMELINE, GAL_SHELL, GAL_DATA, GAL_COUNT };

#define TL_MAX 64
#define TL_RULER_Y 26
#define TL_TRACK_H 44
typedef struct tl_item { int track; int64_t start_us, dur_us; char label[64]; int kind; } tl_item;   /* kind 0 clip, 1 caption, 2 audio */
typedef struct timeline {
    tl_item items[TL_MAX]; int n;
    int64_t playhead_us, sel_a_us, sel_b_us, duration_us;
    double px_per_s, scroll_s;
    int selected, dragging, drag_mode;   /* drag_mode 0 move, 1 range, 2 playhead */
    float drag_x0; int64_t drag_start0;
    int snap; int64_t last_snap_us; char last_snap_to[32];
    int undo_n; tl_item undo[16][TL_MAX]; int undo_count[16];
} timeline;

typedef struct lab {
    bbf_app app;
    cui_ctx *ui;
    bb_design design;
    int fa, dark, screen, gallery, headless;
    float scale;
    char status[512];
    /* async package operation (the package manager is single-threaded: the UI does not touch it while busy) */
    bbf_job *pkg_job; volatile int pkg_cancel; char pkg_job_id[128], pkg_job_msg[512]; int pkg_job_rc; double pkg_frac; char pkg_stage[64];
    char catalog_url[300];
    /* media / asr / director */
    char media_path[1024], media_info[2048]; cui_texture frame_tex; int frame_w, frame_h; float peaks[400];
    bbf_job *asr_job; volatile int asr_cancel; char asr_text[8192], asr_msg[512]; double asr_frac; char *asr_json; double asr_secs;
    char wav_path[1024];
    bbf_director_scene *scene; cui_texture shot_tex; int shot_w, shot_h, shot_idx; char scene_path[1024], scene_info[1024];
    /* project */
    char content_id[37]; char script[8192]; int64_t script_rev; double last_autosave, last_edit; int dirty;
    char relink_path[1024]; char backup_path[1300];
    /* gallery */
    char rtl_text[4096], ltr_text[2048], mixed_text[2048], rich_note[512];
    int kanban_n; struct { char id[37]; char title[160]; int col; double rank; int64_t rev; } cards[48];
    int last_move_card, last_move_to_col, last_move_to_index, moves;
    int kanban_undo_n; struct { int card; int col; double rank; } kanban_undo[32];
    int cal_mode, cal_jalali; cui_cal_event week_ev[24]; int week_n; char week_titles[24][96];
    struct { int64_t start_ms; char title[96]; char entry_id[37]; int64_t rev; } jcal[64]; int jcal_n; int jcal_drag; float jdrag_x, jdrag_y;
    timeline tl;
    int64_t tl_s1;               /* ui-test: clip start before the snap drag (timeline.undo assertion) */
    float split_ratio, split_ratio2; int sidebar_collapsed, shell_tab; bool dialog_open;
    char search[128]; int list_total; int list_first, list_last; double frame_ms, frame_ms_max; int thumbs_loaded;
    cui_texture thumbs[64]; int thumb_ready[64];
    int list_cache_off, list_cache_n; char list_cache[200][120];
    /* rects recorded during layout (previous frame) for headless interaction tests */
    cui_rect r_vlist, r_rtl, r_cards[48], r_cols[5], r_jgrid, r_timeline; int r_card_valid[48];
    /* diagnostics */
    double frame_t0; int frames;
} lab;

void lab_screen(lab *L);
void lab_gallery(lab *L);
void lab_timeline_init(timeline *t, const char *caption_json);
int lab_timeline_move(timeline *t, int idx, int64_t new_start);   /* snapping move used by UI and tests */
void lab_kanban_load(lab *L);
int lab_kanban_apply_move(lab *L, int card, int to_col, int to_index);
int lab_kanban_undo(lab *L);
int lab_kanban_position(lab *L, int card);
void lab_calendar_load(lab *L);
int lab_calendar_reschedule(lab *L, int idx, int day_delta);
void lab_debug_cell(lab *L, int ev, int *col, int *row);
void lab_jalali(int gy, int gm, int gd, int *jy, int *jm, int *jd);
const char *lab_tr(lab *L, const char *en, const char *fa);
void lab_set_status(lab *L, const char *fmt, ...);
#endif
