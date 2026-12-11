/* UI state wiring to the shared services (owner: B-UI).
 * Settings go only through C's bbf_settings contract; while C's implementation is absent the store reports
 * NOT_IMPLEMENTED/UNAVAILABLE and the UI says so ("changes last until you close the app") instead of pretending to
 * persist. Jobs are read only through A's bbf_jobs contract; no private scheduler, no fabricated jobs.
 *
 * UI settings persistence (schema reviewed by A, INTEGRATION_ENABLEMENT.md "B REQ-5"; C stores, B validates):
 *   bbf_appearance        mode, locale, independent Dark/Light palettes (bbf_settings_get/set_appearance)
 *   ui.digits             follow | latin | persian                       default follow
 *   ui.calendar           jalali | gregorian                             unset: jalali for fa, gregorian for en
 *                                                                        (initial default only; once chosen, the
 *                                                                        choice is independent of the language, CAL-06)
 *   ui.reduce_motion      0 | 1                                          absent -> follow the OS
 *   ui.sidebar_collapsed  0 | 1                                          default 0
 *   ui.route              bb-route/1|<locale>|<path>                     restored only when the route exists and is
 *                                                                        AVAILABLE, else Overview; never user content
 * An unknown or malformed ui.* value is replaced by its default in memory (counted in ui_keys_repaired) and is not
 * rewritten until the user changes that setting. Recovery notice: only bbf_settings_get_appearance fell_back == 2
 * (corrupt-file recovery, contract v1.1.0 F-19); 0 and 1 (first run) show nothing. */
#include "bb_ui_state.h"
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ store seam (production: C's bbf_settings) */
static int real_get_app(void *s, bbf_appearance *a, int *fb, bbf_error *e) {
    return bbf_settings_get_appearance((bbf_settings *)s, a, fb, e);
}
static int real_set_app(void *s, const bbf_appearance *a, bbf_error *e) {
    return bbf_settings_set_appearance((bbf_settings *)s, a, e);
}
static char *real_get(void *s, const char *k, const char *def) { return bbf_settings_get((bbf_settings *)s, k, def); }
static int real_set(void *s, const char *k, const char *v, bbf_error *e) { return bbf_settings_set((bbf_settings *)s, k, v, e); }
static void real_free(char *p) { bbf_free(p); }
static const bb_settings_store real_store = { real_get_app, real_set_app, real_get, real_set, real_free };
static const bb_settings_store *g_store = &real_store;

void bb_ui_state_set_store(const bb_settings_store *store) { g_store = store ? store : &real_store; }

/* ------------------------------------------------------------------ ui.* keys */
static const char *const digits_v[3] = { "follow", "latin", "persian" };

static int read_key(bb_ui_state *s, const char *key, char *out, size_t cap) {
    char *v;
    out[0] = 0;
    if (!s->svc.settings) return 0;
    v = g_store->get(s->svc.settings, key, "");
    if (!v) return 0;
    if (strlen(v) < cap) strcpy(out, v);
    g_store->release(v);
    return out[0] != 0;
}

static int write_key(bb_ui_state *s, const char *key, const char *value) {
    bbf_error e;
    if (!s->svc.settings || s->settings_status != BBF_OK) return s->settings_status == BBF_OK ? BBF_E_UNAVAILABLE : s->settings_status;
    s->ui_keys_status = g_store->set(s->svc.settings, key, value, &e);
    return s->ui_keys_status;
}

static void load_ui_keys(bb_ui_state *s) {
    char v[200];
    int i;
    s->digits = BB_DIGITS_FOLLOW;
    s->calendar_jalali = s->locale == BBF_LOCALE_FA;
    s->reduce_motion_follow_os = 1;
    s->sidebar_collapsed = 0;
    if (s->settings_status != BBF_OK) return;
    if (read_key(s, "ui.digits", v, sizeof v)) {
        for (i = 0; i < 3 && strcmp(v, digits_v[i]); i++) {}
        if (i < 3) s->digits = i; else s->ui_keys_repaired++;
    }
    if (read_key(s, "ui.calendar", v, sizeof v)) {
        if (!strcmp(v, "jalali")) { s->calendar_jalali = 1; s->calendar_explicit = 1; }
        else if (!strcmp(v, "gregorian")) { s->calendar_jalali = 0; s->calendar_explicit = 1; }
        else s->ui_keys_repaired++;   /* invalid: not a choice, the language default applies */
    }
    if (read_key(s, "ui.reduce_motion", v, sizeof v)) {
        if (!strcmp(v, "0") || !strcmp(v, "1")) { s->reduce_motion = v[0] == '1'; s->reduce_motion_follow_os = 0; }
        else s->ui_keys_repaired++;
    }
    if (read_key(s, "ui.sidebar_collapsed", v, sizeof v)) {
        if (!strcmp(v, "0") || !strcmp(v, "1")) s->sidebar_collapsed = v[0] == '1';
        else s->ui_keys_repaired++;
    }
    if (read_key(s, "ui.route", v, sizeof v)) {
        bbf_error e;
        if (bb_router_restore(&s->router, v, &e) != BBF_OK) s->ui_keys_repaired++;
        s->router.locale = s->locale;          /* the appearance locale wins; the route keeps its path */
        bb_router_save(&s->router, s->route_saved, sizeof s->route_saved);
    }
}

int bb_ui_state_save_ui(bb_ui_state *s, const char *key) {
    char v[16];
    if (!strcmp(key, "ui.digits")) return write_key(s, key, digits_v[s->digits >= 0 && s->digits < 3 ? s->digits : 0]);
    if (!strcmp(key, "ui.calendar")) {
        s->calendar_explicit = 1;   /* a saved value is an explicit preference from now on */
        return write_key(s, key, s->calendar_jalali ? "jalali" : "gregorian");
    }
    if (!strcmp(key, "ui.reduce_motion")) {
        s->reduce_motion_follow_os = 0;
        return write_key(s, key, s->reduce_motion ? "1" : "0");
    }
    if (!strcmp(key, "ui.sidebar_collapsed")) {
        v[0] = s->sidebar_collapsed ? '1' : '0'; v[1] = 0;
        return write_key(s, key, v);
    }
    if (!strcmp(key, "ui.route")) {
        char r[sizeof s->route_saved];
        int rc;
        if (!bb_router_save(&s->router, r, sizeof r)) return BBF_E_ARG;
        if (!strcmp(r, s->route_saved)) return BBF_OK;
        rc = write_key(s, key, r);
        if (rc == BBF_OK) strcpy(s->route_saved, r);
        return rc;
    }
    return BBF_E_ARG;
}

/* ------------------------------------------------------------------ calendar system (CAL-06) */
const char *const bb_calseg_label_key[BB_CALSEG_COUNT] = { "set.gregorian", "set.jalali" };

int bb_ui_state_calseg_index(const bb_ui_state *s) { return s->calendar_jalali ? BB_CALSEG_JALALI : BB_CALSEG_GREGORIAN; }

int bb_ui_state_set_calendar(bb_ui_state *s, int jalali) {
    s->calendar_jalali = jalali ? 1 : 0;
    return bb_ui_state_save_ui(s, "ui.calendar");   /* marks it explicit even when the store is unavailable */
}

/* ------------------------------------------------------------------ init / theme / locale */
void bb_ui_state_init(bb_ui_state *s, const bbf_ui_services *svc, int locale) {
    bbf_appearance a;
    bbf_error e;
    memset(s, 0, sizeof *s);
    if (svc) {   /* REQ-9: copy only what the caller declared (v1 callers have no context); the rest stays zero */
        uint32_t n = svc->size < (uint32_t)sizeof s->svc ? svc->size : (uint32_t)sizeof s->svc;
        memcpy(&s->svc, svc, n);
        s->svc.size = (uint32_t)sizeof s->svc;
    }
    s->locale = locale == BBF_LOCALE_FA ? BBF_LOCALE_FA : BBF_LOCALE_EN;
    bb_theme_init(&s->theme);
    s->settings_status = BBF_E_UNAVAILABLE;
    s->ui_keys_status = BBF_E_UNAVAILABLE;
    if (s->svc.settings) {
        int fb = 0;
        memset(&a, 0, sizeof a);
        BBF_STRUCT_INIT_HEADER(a, bbf_appearance, 1);
        s->settings_status = g_store->get_appearance(s->svc.settings, &a, &fb, &e);
        if (s->settings_status == BBF_OK) {
            int fb2 = 0;
            s->settings_fell_back = fb >= 0 && fb <= 2 ? fb : 2;   /* the contract never reports anything else */
            if (fb != 1) {                                            /* 1 = first run: defaults, nothing to read */
                bb_theme_from_appearance(&s->theme, &a, &fb2);
                s->theme_values_repaired = fb2;
                if (a.locale == BBF_LOCALE_EN || a.locale == BBF_LOCALE_FA) s->locale = a.locale;
            }
            s->ui_keys_status = BBF_OK;
        }
    }
    s->jobs_status = BBF_E_UNAVAILABLE;
    if (s->svc.jobs) {
        int n = bbf_jobs_active((bbf_jobs *)s->svc.jobs, NULL);
        s->jobs_status = n >= 0 ? BBF_OK : n;
    }
    bb_router_init(&s->router, s->locale);
    load_ui_keys(s);
}

int bb_ui_state_recovery_notice(const bb_ui_state *s) {
    return s->settings_status == BBF_OK && s->settings_fell_back == 2 && !s->recovery_dismissed;
}

int bb_ui_state_apply_theme(bb_ui_state *s, bb_validation *why) {
    int rc = bb_theme_apply(&s->theme, why);
    if (rc != BBF_OK) return rc;
    if (s->svc.settings && s->settings_status != BBF_E_NOT_IMPLEMENTED) {
        bbf_appearance a;
        bbf_error e;
        bb_theme_to_appearance(&s->theme, s->locale, &a);
        s->settings_status = g_store->set_appearance(s->svc.settings, &a, &e);
        if (s->settings_status == BBF_OK && s->settings_fell_back == 2) s->settings_fell_back = 0;   /* explicit save */
    } else {
        s->settings_status = s->svc.settings ? s->settings_status : BBF_E_UNAVAILABLE;
    }
    return BBF_OK;
}

int bb_ui_state_set_locale(bb_ui_state *s, int locale) {
    int had_default_calendar;
    if (locale != BBF_LOCALE_EN && locale != BBF_LOCALE_FA) return BBF_E_ARG;
    had_default_calendar = s->calendar_jalali == (s->locale == BBF_LOCALE_FA);
    s->locale = locale;
    s->router.locale = locale;   /* route, parameters, history and workspace context are kept */
    /* CAL-06-B1: only an unset preference follows the language default; an explicit ui.calendar choice is never
     * replaced, and nothing here writes ui.calendar */
    if (!s->calendar_explicit && had_default_calendar) s->calendar_jalali = locale == BBF_LOCALE_FA;
    s->theme.generation++;
    if (s->svc.settings && s->settings_status == BBF_OK) {
        bbf_appearance a;
        bbf_error e;
        bb_theme_to_appearance(&s->theme, s->locale, &a);
        s->settings_status = g_store->set_appearance(s->svc.settings, &a, &e);
    }
    return BBF_OK;
}
