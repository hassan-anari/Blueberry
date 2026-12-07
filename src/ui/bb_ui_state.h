/* UI state shared by the contract layer and the native shell (owner: B-UI, internal). */
#ifndef BB_UI_STATE_H
#define BB_UI_STATE_H
#include "bb_ui_core.h"
#include "bbf/bbf_jobs.h"

typedef struct bb_ui_state {
    bbf_ui_services svc;
    bb_router router;
    bb_theme theme;
    int locale;                 /* bbf_locale */
    int digits;                 /* BB_DIGITS_* */
    int calendar_jalali;        /* primary calendar (1 Jalali, 0 Gregorian) */
    int reduce_motion;
    int sidebar_collapsed;
    int settings_status;        /* bbf status of the last settings read/write (NOT_IMPLEMENTED until C lands) */
    int settings_fell_back;     /* stored appearance unreadable -> safe defaults */
    int jobs_status;            /* BBF_OK when a job service is wired, else why not */
    char note[256];             /* last user-visible status line (localised at draw time by key) */
} bb_ui_state;

void bb_ui_state_init(bb_ui_state *s, const bbf_ui_services *svc, int locale);
/* apply the theme draft and persist through C's settings API; returns the apply status (persistence is reported
 * separately in settings_status so an unavailable store never masquerades as success) */
int bb_ui_state_apply_theme(bb_ui_state *s, bb_validation *why);
int bb_ui_state_set_locale(bb_ui_state *s, int locale);   /* keeps route, params and workspace context */

#endif
