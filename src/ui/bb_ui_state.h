/* UI state shared by the contract layer and the native shell (owner: B-UI, internal). */
#ifndef BB_UI_STATE_H
#define BB_UI_STATE_H
#include "bb_ui_core.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_settings.h"

typedef struct bb_ui_state {
    bbf_ui_services svc;
    bb_router router;
    bb_theme theme;
    int locale;                 /* bbf_locale */
    int digits;                 /* BB_DIGITS_* */
    int calendar_jalali;        /* primary calendar (1 Jalali, 0 Gregorian) */
    int calendar_explicit;      /* CAL-06: ui.calendar was chosen by the user (control click or a valid persisted
                                 * value); a language change never alters an explicit choice */
    int reduce_motion;
    int reduce_motion_follow_os;   /* ui.reduce_motion absent: the shell follows the OS setting */
    int sidebar_collapsed;
    int settings_status;        /* bbf status of the last settings read/write (NOT_IMPLEMENTED until C lands) */
    int settings_fell_back;     /* bbf_settings_get_appearance fell_back: 0 saved, 1 first run, 2 corrupt recovery */
    int theme_values_repaired;  /* B's validation replaced stored palette values (no notice; diagnostics only) */
    int recovery_dismissed;     /* the user closed the recovery notice in this session */
    int ui_keys_status;         /* status of the last ui.* write */
    int ui_keys_repaired;       /* ui.* values that were unknown and replaced by defaults in memory */
    char route_saved[200];      /* last persisted ui.route value */
    int jobs_status;            /* BBF_OK when a job service is wired, else why not */
    char note[256];             /* last user-visible status line (localised at draw time by key) */
} bb_ui_state;

void bb_ui_state_init(bb_ui_state *s, const bbf_ui_services *svc, int locale);
/* apply the theme draft and persist through C's settings API; returns the apply status (persistence is reported
 * separately in settings_status so an unavailable store never masquerades as success) */
int bb_ui_state_apply_theme(bb_ui_state *s, bb_validation *why);
int bb_ui_state_set_locale(bb_ui_state *s, int locale);   /* keeps route, params and workspace context */
/* persist one ui.* key from the current state (ui.digits, ui.calendar, ui.reduce_motion, ui.sidebar_collapsed,
 * ui.route); ui.route is written only when it changed. Returns the store status (UNAVAILABLE without a store). */
int bb_ui_state_save_ui(bb_ui_state *s, const char *key);
/* CAL-06: the single semantic order of the calendar-system choice, shared by Settings > Calendar and the Calendar
 * toolbar. Index 0 = Gregorian, 1 = Jalali in logical (reading) order; the segmented control mirrors it visually in
 * RTL, so the value mapping never depends on language, locale or text direction. */
enum { BB_CALSEG_GREGORIAN = 0, BB_CALSEG_JALALI = 1, BB_CALSEG_COUNT = 2 };
extern const char *const bb_calseg_label_key[BB_CALSEG_COUNT];   /* i18n keys: set.gregorian, set.jalali */
int bb_ui_state_calseg_index(const bb_ui_state *s);
/* explicit user choice from either control: sets calendar_jalali, marks it explicit and persists ui.calendar.
 * Returns the store status (UNAVAILABLE without a store; the choice still holds for the session). */
int bb_ui_state_set_calendar(bb_ui_state *s, int jalali);
/* 1 only for corrupt-file recovery (fell_back == 2) that the user has not dismissed */
int bb_ui_state_recovery_notice(const bb_ui_state *s);

/* settings store seam: production uses C's bbf_settings_*; tests install an in-memory store (never in the app) */
typedef struct bb_settings_store {
    int (*get_appearance)(void *s, bbf_appearance *a, int *fell_back, bbf_error *e);
    int (*set_appearance)(void *s, const bbf_appearance *a, bbf_error *e);
    char *(*get)(void *s, const char *key, const char *def);
    int (*set)(void *s, const char *key, const char *value, bbf_error *e);
    void (*release)(char *p);
} bb_settings_store;
void bb_ui_state_set_store(const bb_settings_store *store);   /* NULL restores bbf_settings */

#endif
