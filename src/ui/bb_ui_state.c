/* UI state wiring to the shared services (owner: B-UI).
 * Settings go only through C's bbf_settings contract; while C's implementation is absent the store reports
 * NOT_IMPLEMENTED and the UI says so ("changes last until you close the app") instead of pretending to persist.
 * Jobs are read only through A's bbf_jobs contract; no private scheduler, no fabricated jobs. */
#include "bb_ui_state.h"
#include <string.h>

void bb_ui_state_init(bb_ui_state *s, const bbf_ui_services *svc, int locale) {
    bbf_appearance a;
    bbf_error e;
    memset(s, 0, sizeof *s);
    if (svc) s->svc = *svc;
    s->locale = locale == BBF_LOCALE_FA ? BBF_LOCALE_FA : BBF_LOCALE_EN;
    bb_theme_init(&s->theme);
    s->settings_status = BBF_E_UNAVAILABLE;
    if (s->svc.settings) {
        int fb = 0;
        BBF_STRUCT_INIT_HEADER(a, bbf_appearance, 1);
        s->settings_status = bbf_settings_get_appearance(s->svc.settings, &a, &fb, &e);
        if (s->settings_status == BBF_OK) {
            int fb2 = 0;
            bb_theme_from_appearance(&s->theme, &a, &fb2);
            s->settings_fell_back = fb || fb2;
            if (a.locale == BBF_LOCALE_EN || a.locale == BBF_LOCALE_FA) s->locale = a.locale;
        }
    }
    s->calendar_jalali = s->locale == BBF_LOCALE_FA;
    s->jobs_status = BBF_E_UNAVAILABLE;
    if (s->svc.jobs) {
        int n = bbf_jobs_active((bbf_jobs *)s->svc.jobs, NULL);
        s->jobs_status = n >= 0 ? BBF_OK : n;
    }
    bb_router_init(&s->router, s->locale);
}

int bb_ui_state_apply_theme(bb_ui_state *s, bb_validation *why) {
    int rc = bb_theme_apply(&s->theme, why);
    if (rc != BBF_OK) return rc;
    if (s->svc.settings) {
        bbf_appearance a;
        bbf_error e;
        bb_theme_to_appearance(&s->theme, s->locale, &a);
        s->settings_status = bbf_settings_set_appearance(s->svc.settings, &a, &e);
    } else {
        s->settings_status = BBF_E_UNAVAILABLE;
    }
    return BBF_OK;
}

int bb_ui_state_set_locale(bb_ui_state *s, int locale) {
    if (locale != BBF_LOCALE_EN && locale != BBF_LOCALE_FA) return BBF_E_ARG;
    s->locale = locale;
    s->router.locale = locale;   /* route, parameters, history and workspace context are kept */
    s->theme.generation++;
    if (s->svc.settings && s->settings_status == BBF_OK) {
        bbf_appearance a;
        bbf_error e;
        bb_theme_to_appearance(&s->theme, s->locale, &a);
        s->settings_status = bbf_settings_set_appearance(s->svc.settings, &a, &e);
    }
    return BBF_OK;
}
