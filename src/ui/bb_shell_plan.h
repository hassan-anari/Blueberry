/* PLAN-03 Plan Builder view (PH03-W06-I01; owner: B-UI, internal): entry points the shell calls and the test hooks. */
#ifndef BB_SHELL_PLAN_H
#define BB_SHELL_PLAN_H
#include "bb_shell_priv.h"

void bb_view_plan(bb_shell *sh);                                   /* PLAN-03 work/plan */
/* page header of PLAN-03 (subtitle: stored plan revision, horizon, time zone); 1 = sub set */
int bb_plan_header(bb_shell *sh, int screen, char *sub, size_t scap);

/* tests: the same paths the controls take (each returns the model / storage status) */
void bb_plan_t_reset(void);
void bb_plan_t_horizon(int horizon, const char *start, const char *custom_end);   /* NULL keeps the field */
void bb_plan_t_days(unsigned mask);                                               /* bit 0 = Monday */
int bb_plan_t_add_blocked(bb_shell *sh, const char *start, const char *end, int kind, const char *note);   /* BB_PV_* */
int bb_plan_t_remove_blocked(int index);
int bb_plan_t_set_title(const char *date, const char *title);                    /* draft title of a slot */
int bb_plan_t_select(const char *date, int selected);                            /* row of that slot */
void bb_plan_t_counts(int *n_new, int *n_unchanged, int *n_conflict, int *n_selected, int *n_skipped);
int bb_plan_t_row(const char *date, int *kind, int *reason);                     /* first row of that slot; 0 found */
int bb_plan_t_save(bb_shell *sh);
int bb_plan_t_approve(bb_shell *sh);
int bb_plan_t_apply(bb_shell *sh);
int bb_plan_t_created(int i, char id[37]);                                       /* created ids of the last application */
int bb_plan_t_open_created(bb_shell *sh, int i);                                 /* the created-id link: PLAN-04 by exact UUID */
const char *bb_plan_t_message(void);
const char *bb_plan_t_refusal(void);                                             /* reason code of the last refusal ("" none) */
int bb_plan_t_dirty(void);                                                       /* settings differ from the stored plan */
int bb_plan_t_approval_effective(void);
int bb_plan_t_payload_edited(void);                                              /* I02: typed titles / selection not covered by approval */
int bb_plan_t_compat_rc(void);                                                   /* I03 AC-2: emission gate of the open workspace */
const char *bb_plan_t_compat_version(void);                                      /* I03: recorded advertised blueberry.domain */
int bb_plan_t_board_too_large(void);                                             /* I02: the snapshot refused board_too_large */
const char *bb_plan_t_digest(void);                                              /* I02: board digest of the loaded snapshot */
int bb_plan_t_writable(void);
#endif
