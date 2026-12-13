/* PH06-SEM-ACT01 — Subtitle Studio "Optional" card: the optional Semantic FP32 module (owner: J-MODEL with B-UI's kit).
 * Engineering Studio build only (BB_ENG_SUBTITLE_STUDIO). One module UI, inside the existing Studio card: no separate
 * module manager, no duplicated provider UI. The controller (engines/semantic/activation) is created on the first render
 * of the card and reads package METADATA and the persisted opt-in only (zero eager initialization). */
#ifndef BB_SEMANTIC_OPT_H
#define BB_SEMANTIC_OPT_H
#include "bb_shell_priv.h"

void bb_semopt_card(bb_shell *sh);                 /* renders the contents of card "ss-optional" */
int bb_semopt_quiesce(int timeout_ms);             /* shell destroy: cancel install, release session, free */
/* the state token shown as the a11y value of the module row ("NOT_INSTALLED", "INSTALLED_INACTIVE", ...) */
const char *bb_semopt_state_token(void);
/* explicit FP32 request from the Studio provider choice: BBF_OK submitted (Job Center), else the refusal status */
int bb_semopt_request_fp32(bb_shell *sh);
int bb_semopt_fp32_selectable(void);               /* installed AND opted in */
/* tests: stats of the live controller (0 when none was created) */
int bb_semopt_created(void);
#if defined(BB_ENG_SUBTITLE_STUDIO)
#include "bbsem_install.h"
/* engineering Studio builds only (TEST trust): package pins of the fixture identities (NULL = the D4 pins); Resource Admission adapter counters */
void bb_semopt__test_pins(const bbsem_install_pins *p);
int bb_semopt__test_opt_in(int on);
void bb_semopt__test_memory_settings(int on);
int bb_semopt__ra_stats(int *reserves, int *submits, int *release_calls, int *listener_calls);
#endif
#endif
