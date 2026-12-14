/* PRV-R03 — acquisition card and entrypoint interface for SET-02 and feature entrypoints (see bb_shell_provision.c).
 * Agreed surface for R02 (Packages screen), R04 (Media/Subtitle entrypoints) and R09 (model provisioning). */
#ifndef BB_SHELL_PROVISION_H
#define BB_SHELL_PROVISION_H
struct bb_shell;
void bb_prov_card(struct bb_shell *sh);
void bb_prov_first_use(struct bb_shell *sh);                           /* Overview first-use offer (essentials missing) */                                /* draws the Essential media + optional card */
int bb_prov_ui_request(struct bb_shell *sh, const char *selection);    /* user's explicit Install: download + verify + import */
int bb_prov_ui_busy(void);                                             /* 1 while a provisioning job runs */
int bb_prov_ui_essentials_state(void);                                 /* 1 ready, 0 not, BBF_E_BUSY unknown now */
int bb_prov_ui_quiesce(int timeout_ms);                                /* cancel + join before handles are replaced */
#endif
