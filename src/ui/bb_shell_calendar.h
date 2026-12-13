/* PLAN-02 Calendar view (PH03-W03-A; owner: B-UI, internal): entry points the shell calls and the test hooks. */
#ifndef BB_SHELL_CALENDAR_H
#define BB_SHELL_CALENDAR_H
#include "bb_shell_priv.h"

void bb_view_calendar(bb_shell *sh);                       /* PLAN-02 work/calendar */
/* page header of PLAN-02 (subtitle: visible period in both calendars + sync); 1 = sub set */
int bb_calendar_header(bb_shell *sh, int screen, char *sub, size_t scap);
void bb_calendar_header_actions(bb_shell *sh, int screen); /* "Schedule content" (create) */
/* R02 D-03: the page controls in the shell sub-nav end slot (view, calendar system, Previous / Today / Next) */
void bb_calendar_subnav(bb_shell *sh, int screen);

/* views and their order in the Month / Week / List control */
enum { BB_CALV_MONTH = 0, BB_CALV_WEEK, BB_CALV_LIST, BB_CALV_COUNT };

/* tests: the same actions the controls perform (each returns the storage / model status) */
void bb_cal_t_reset(void);
void bb_cal_t_view(int view);
void bb_cal_t_select_day(int days);
int bb_cal_t_selected_day(void);
int bb_cal_t_select_entry(const char *id);               /* 0 found */
int bb_cal_t_create(bb_shell *sh, int kind, const char *content_id, const char *title, int start_day, int days, const char *dep_id);
/* move the selected entry to new_start; confirm = the explicit "Move anyway" answer to a dependency warning (0: a move
 * that needs it stops at the warning and answers BBF_E_STATE without writing) */
int bb_cal_t_move(bb_shell *sh, int new_start, int confirm);
int bb_cal_t_delete(bb_shell *sh);                        /* delete the selected entry (confirmed) */
int bb_cal_t_entries(void);                               /* live entries loaded for the scope (-1 not loaded) */
/* PRV-R07: projected applied plan slots (-1 not loaded / plan list unreadable), slot i (content id, day), why slots
 * were not drawn, and the slot card's own action (open the exact content) */
int bb_cal_t_slots(void);
int bb_cal_t_slot(int i, char cid[37], int *day);
void bb_cal_t_slot_stats(int *archived, int *missing, int *duplicate, int *covered);
int bb_cal_t_open_slot(bb_shell *sh, const char *cid);
int bb_cal_t_warning(void);                               /* a dependency warning is waiting for an answer */
int bb_cal_t_writable(void);                              /* the page offers writes (authority LOCAL) */
const char *bb_cal_t_message(void);                       /* last action message as shown */
int bb_cal_t_loading(void);                               /* loading states drawn so far */
int bb_cal_t_view_chosen(void);                           /* R02: the user's Month / Week / List choice */
int bb_cal_t_view_shown(void);                            /* R02: the view on screen (D-06 fit) */
int bb_cal_t_auto_reason(void);                           /* R02: 0 shown = chosen, 1 Month -> Week, 2 -> List */
unsigned bb_cal_t_requests_run(void);                     /* R01: page writes run at the frame boundary so far */
void bb_cal_t_layout(cui_rect *main_r, cui_rect *side_r, float *cell_w, float *cell_h);   /* R02: latest layout (window points) */
#endif
