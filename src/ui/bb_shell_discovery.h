/* Discovery research workspace views (PH04-DISC-I01; owner: B-UI, internal): DISC-01 Research (discovery), DISC-02
 * Inspiration library (discovery/saved), DISC-03 Reference detail (discovery/ref/:id). Entry points the shell calls and
 * the test hooks (each hook runs the same action the page control runs and answers the storage / model status). */
#ifndef BB_SHELL_DISCOVERY_H
#define BB_SHELL_DISCOVERY_H
#include "bb_shell_priv.h"
#include "bb_discovery.h"

int bb_discovery_is_screen(int screen);                         /* DISC-01 / 02 / 03 */
void bb_view_discovery(bb_shell *sh, int screen);
/* page header: title (DISC-03 = "Discovery / <reference>") and subtitle; 1 = set */
int bb_discovery_header(bb_shell *sh, int screen, char *title, size_t tcap, char *sub, size_t scap);
void bb_discovery_header_actions(bb_shell *sh, int screen);     /* Import link / Add reference */

/* tests */
void bb_disc_t_reset(void);
int bb_disc_t_counts(int *sessions, int *sources, int *findings);   /* live records loaded (-1 not loaded) */
int bb_disc_t_select_session(const char *id);                       /* 0 found */
const char *bb_disc_t_selected_session(void);
int bb_disc_t_create_session(bb_shell *sh, const char *title, const char *topic, char out_id[37]);
int bb_disc_t_save_session(bb_shell *sh, const char *title, const char *topic, const char *content_id, int archived);
int bb_disc_t_session_source(bb_shell *sh, const char *source_id, int add);
int bb_disc_t_add_source(bb_shell *sh, const bb_rs_source_in *in, const char *session_id, char out_id[37]);
const char *bb_disc_t_duplicate_of(void);                           /* existing source id after a duplicate refusal */
int bb_disc_t_edit_source(bb_shell *sh, const char *source_id, int avail, int verified, const char *note);
int bb_disc_t_delete_source(bb_shell *sh, const char *source_id);
int bb_disc_t_add_finding(bb_shell *sh, const char *topic, int intent, const char *text, int ready, const char *source_id, char out_id[37]);
int bb_disc_t_finding_ready(bb_shell *sh, const char *finding_id, int ready);
int bb_disc_t_prepare_handoff(bb_shell *sh, bb_rs_handoff_report *rep);   /* builds the preview against the brief head */
int bb_disc_t_apply_handoff(bb_shell *sh);
void bb_disc_t_query(const char *q);
int bb_disc_t_results(void);                                         /* saved references matching the query */
const char *bb_disc_t_message(void);
int bb_disc_t_loading(void);
unsigned bb_disc_t_requests_run(void);
void bb_disc_t_open_add(int open);                                   /* DISC-02 "Add a link manually" panel */
#endif
