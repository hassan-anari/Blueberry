/* Native shell entry points (owner: B-UI, internal). bb_shell.c implements them on CUI when BB_UI_NATIVE=ON;
 * bb_shell_stub.c reports that the backend is absent otherwise. */
#ifndef BB_SHELL_H
#define BB_SHELL_H
#include "bb_ui_state.h"

typedef struct bb_shell bb_shell;

int bb_shell_available(void);                    /* 1 when this build has the CUI window backend */
int bb_shell_default_locale(void);               /* OS UI language (fa -> BBF_LOCALE_FA), else English */
bb_shell *bb_shell_create(bb_ui_state *st, bbf_error *err);       /* native window (Win32) */
int bb_shell_run(bb_shell *sh, bbf_error *err);  /* message loop until the window closes */
void bb_shell_destroy(bb_shell *sh);

/* Headless: the same shell drawn by CUI's software renderer into memory (tests, visual comparison).
 * Never a substitute for a Windows GUI result. */
bb_shell *bb_shell_create_headless(bb_ui_state *st, int width, int height, float scale, bbf_error *err);
void bb_shell_frame(bb_shell *sh, double dt);
int bb_shell_write_png(bb_shell *sh, const char *path);   /* last frame */
void *bb_shell_cui(bb_shell *sh);                /* cui_ctx* for input injection in tests */
int bb_shell_resize(bb_shell *sh, int width, int height, float scale);
/* accessibility/semantics probe for tests: name of the focused control ("" none) */
const char *bb_shell_focus_name(bb_shell *sh);
/* Phase 04 (L-AGENT-UI) owner-review preview only (tests/ui/agent; never called by blueberry.exe): replaces the
 * BB_UI_SELFTEST list; prepare(sh, index, user) runs before each state settles (fixture conversation, dialogs). */
typedef struct bb_selftest_shot { const char *route; int light, fa, w, h, collapsed, uia; const char *tag; } bb_selftest_shot;
void bb_shell_selftest_override(const bb_selftest_shot *shots, int n, void (*prepare)(bb_shell *, int, void *), void *user);
#endif
