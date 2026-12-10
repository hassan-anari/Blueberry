/* PH03-W03-A PLAN-02 Calendar (work/calendar; owner: B-UI) on the canonical calendar_entry + content_item model of the
 * OPEN brand scope (bb_calendar.h / bb_content.h -> bbf_storage_sync.h 1.4.0). Layout: docs/design/layouts/
 * PLAN-02-Calendar.png (Month grid, selected-day panel, Show filters, Cadence check, time note).
 *
 *  - Month / Week / List over every live calendar_entry of the scope; the visible period follows the primary calendar
 *    (Jalali months in Jalali mode, Gregorian months otherwise: the existing ui.calendar setting and the validated
 *    bb_to_jalali / bb_from_jalali converter); every day shows both dates. Weeks start on Saturday in FA and Monday in
 *    EN (bb_week_start); rows mirror in RTL and Previous / Next use the directional icons of the locale.
 *  - Writes (all-day filming / editing / approval create, move, delete) are offered only on an unlinked local workspace
 *    (bb_cal_authority LOCAL); the model re-checks before each write. Each move / delete carries the exact base
 *    rev + sha256 of the entry the user selected; a stale base is refused with a plain message and the page re-reads.
 *  - depends_on: a move that would start an entry before an entry it depends on ends (or end an entry after one that
 *    depends on it starts), or whose references cannot be checked, stops at a warning that needs "Move anyway".
 *  - Linked content opens PLAN-04 on its exact content id at the head (bb_content_request rev 0: no revision claim).
 *  - Unavailable with the reason, never fabricated: timed publication scheduling (time zone resolution, PRE-01),
 *    publication status (PRE-07), occasions (PRE-06), blocked days and crew availability (PRE-08), cadence (PLAN-03).
 *  - States: loading (the first frame of an entry, before the read), unavailable (no workspace / brand), error (the
 *    read failed: retry), empty, pending sync, refused / conflict (outbox outcomes), read-only (authority).
 *  - Model state is keyed by (context generation, workspace, brand): any change drops everything loaded. */
#include "bb_shell_calendar.h"
#include "bb_calendar.h"
#include "bb_content.h"
#include "bb_services.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

enum { NCREATE = 3 };
static const int k_create_kind[NCREATE] = { BB_CALK_FILMING, BB_CALK_EDITING, BB_CALK_APPROVAL };
#define MAX_DAYS_SEL 14
#define BB_DAY_HEADING 320

typedef struct cal_view {
    uint64_t gen;
    char ws[37], brand[37];
    int loaded, rc, frame, loading_drawn;
    bb_cal_entry *e;
    int n;
    bb_cnt_row *items;
    int nitems, items_rc;
    int refused_total, conflict_total, pending_total, undated;
    int auth;
    char link_state[24];
    char err[400], msg[400];
    int msg_role;
    int view, today, sel_day;
    char sel_id[37];
    bool show[BB_CALK_COUNT];
    /* create */
    bool create_open;
    int c_kind, c_content, c_days, c_dep;
    char c_title[BB_TITLE_BUF];
    /* move / delete */
    int warn, warn_start;
    bb_cal_dep_report warn_rep;
    bool del_confirm;
    unsigned loads_shown;            /* loading states drawn (tests) */
    int initd;
} cal_view;

static cal_view g_v;
static cal_view *V(void) {
    if (!g_v.initd) {
        int k;
        memset(&g_v, 0, sizeof g_v);
        for (k = 0; k < BB_CALK_COUNT; k++) g_v.show[k] = true;
        g_v.sel_day = g_v.today = -1000000;
        g_v.initd = 1;
    }
    return &g_v;
}

static int today_days(void) {
    struct tm t;
    bb_localtime(time(NULL), &t);
    return bb_days_from_civil(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
}

static void drop(cal_view *v) {
    bb_cal_entries_free(v->e, v->n);
    v->e = NULL;
    v->n = 0;
    bbf_free(v->items);
    v->items = NULL;
    v->nitems = 0;
}

static void scope_check(const bb_content_service *s) {
    cal_view *v = V();
    uint64_t g = bb_services_generation();
    if (v->gen == g && !strcmp(v->ws, s->workspace_id) && !strcmp(v->brand, s->brand_id)) return;
    drop(v);
    v->loaded = 0;
    v->sel_id[0] = v->msg[0] = v->err[0] = 0;
    v->create_open = v->del_confirm = false;
    v->warn = 0;
    v->c_content = v->c_dep = 0;
    v->gen = g;
    bbf_strlcpy(v->ws, s->workspace_id, sizeof v->ws);
    bbf_strlcpy(v->brand, s->brand_id, sizeof v->brand);
}

static const char *err_key(int code) {
    switch (code) {
    case BBF_E_CONFLICT: return "cal2.err.conflict";
    case BBF_E_FORBIDDEN: return "cal2.err.forbidden";
    case BBF_E_STATE: return "cal2.err.state";
    case BBF_E_ARG: case BBF_E_FORMAT: return "cal2.err.arg";
    case BBF_E_NOT_FOUND: return "cal2.err.not_found";
    case BBF_E_DISK_FULL: return "cnt.err.disk_full";
    case BBF_E_UNAVAILABLE: case BBF_E_NOT_IMPLEMENTED: return "cnt.err.unavailable";
    default: return "cnt.err.storage";
    }
}
static void say(bb_shell *sh, const char *key, const bbf_error *e, int role) {
    cal_view *v = V();
    if (e && e->code) {
        bbf_log(BBF_LOG_WARN, "ui", "calendar: %s: %s %s", key, bbf_status_name(e->code), e->message);
        snprintf(v->msg, sizeof v->msg, "%s %s", bb_t(sh, key), bb_t(sh, err_key(e->code)));
    } else snprintf(v->msg, sizeof v->msg, "%s", bb_t(sh, key));
    v->msg_role = role;
}

static void load(bb_shell *sh, const bb_content_service *s) {
    cal_view *v = V();
    bbf_error e;
    char *j;
    int i;
    memset(&e, 0, sizeof e);
    drop(v);
    v->err[0] = 0;
    v->refused_total = v->conflict_total = v->pending_total = v->undated = 0;
    v->auth = bb_cal_authority(s, v->link_state);
    if (!(j = bb_cal_list_json(s, &e))) {
        v->rc = e.code ? e.code : BBF_E_IO;
        bbf_log(BBF_LOG_WARN, "ui", "calendar list: %s %s", bbf_status_name(v->rc), e.message);
        snprintf(v->err, sizeof v->err, "%s %s", bb_t(sh, "cal2.list_failed"), bb_t(sh, err_key(v->rc)));
    } else {
        int n = bb_cal_rows_all(j, &v->e);
        bbf_free(j);
        if (n < 0) { v->rc = BBF_E_FORMAT; snprintf(v->err, sizeof v->err, "%s", bb_t(sh, "cal2.list_failed")); }
        else {
            v->n = n;
            v->rc = BBF_OK;
            memset(&e, 0, sizeof e);
            if (bb_cal_sync(s, v->e, n, &v->refused_total, &v->conflict_total, &e) != BBF_OK)
                bbf_log(BBF_LOG_WARN, "ui", "calendar outbox read: %s", bbf_status_name(e.code));
            for (i = 0; i < n; i++) {
                if (v->e[i].pending_ops > 0) v->pending_total++;
                if (!v->e[i].dated) v->undated++;
            }
        }
    }
    memset(&e, 0, sizeof e);
    if (!(j = bb_content_list_json(s, &e))) v->items_rc = e.code ? e.code : BBF_E_IO;
    else {
        int n = bb_cnt_rows_all(j, &v->items);
        bbf_free(j);
        v->items_rc = n < 0 ? BBF_E_FORMAT : BBF_OK;
        v->nitems = n < 0 ? 0 : n;
    }
    if (v->sel_id[0] && bb_cal_find(v->e, v->n, v->sel_id) < 0) v->sel_id[0] = 0;
    if (v->c_content > v->nitems) v->c_content = 0;
    if (v->c_dep > v->n) v->c_dep = 0;
    v->loaded = 1;
}

/* every entry of the page re-reads; the first frame of an entry draws the loading state, the read follows */
static int ensure(bb_shell *sh, const bb_content_service *s) {
    cal_view *v = V();
    int entered;
    scope_check(s);
    if (v->today < -900000) v->today = today_days();
    if (v->sel_day < -900000) v->sel_day = v->today;
    if (v->frame == sh->frame_count) return v->loaded;
    entered = v->frame + 1 < sh->frame_count;   /* a gap in drawn frames: the page was (re-)entered */
    if (!v->loaded || entered) {
        if (!v->loading_drawn) {   /* draw the loading state for this frame; the read follows on the next */
            v->loaded = 0;
            v->loading_drawn = 1;
            v->loads_shown++;
            v->msg[0] = 0;
            v->frame = sh->frame_count;
            return 0;
        }
        v->loading_drawn = 0;
        v->today = today_days();
        load(sh, s);
    }
    v->frame = sh->frame_count;
    return v->loaded;
}

/* ------------------------------------------------------------------ labels */
static void num(bb_shell *sh, const char *in, char *out, size_t cap) { bb_digits(sh->st->locale, sh->st->digits, in, out, cap); }
static const char *gm(bb_shell *sh, int m) { char k[32]; snprintf(k, sizeof k, "cal.gm.%d", m - 1); return bb_t(sh, k); }
static const char *jmn(bb_shell *sh, int m) { char k[32]; snprintf(k, sizeof k, "cal.jm.%d", m - 1); return bb_t(sh, k); }
static const char *wd_short(bb_shell *sh, int days) { char k[32]; snprintf(k, sizeof k, "cal.wds.%d", bb_weekday(days)); return bb_t(sh, k); }

/* "7 Dec 2026" / "16 Azar 1405" in the primary (secondary = 0) or the other calendar */
static void date_label(bb_shell *sh, int days, int secondary, int with_year, char *out, size_t cap) {
    char raw[96];
    bb_date g = bb_civil_from_days(days);
    int jy, jm, jd, jal = sh->st->calendar_jalali ? !secondary : secondary;
    bb_to_jalali(g.y, g.m, g.d, &jy, &jm, &jd);
    if (jal) {
        if (with_year) snprintf(raw, sizeof raw, "%d %s %d", jd, jmn(sh, jm), jy);
        else snprintf(raw, sizeof raw, "%d %s", jd, jmn(sh, jm));
    } else {
        if (with_year) snprintf(raw, sizeof raw, "%d %s %d", g.d, gm(sh, g.m), g.y);
        else snprintf(raw, sizeof raw, "%d %s", g.d, gm(sh, g.m));
    }
    num(sh, raw, out, cap);
}
static void day_heading(bb_shell *sh, int days, char *out, size_t cap) {
    char a[96], b[96];   /* callers give >= BB_DAY_HEADING bytes */
    date_label(sh, days, 0, 1, a, sizeof a);
    date_label(sh, days, 1, 0, b, sizeof b);
    snprintf(out, cap, "%s %s \xC2\xB7 %s", wd_short(sh, days), a, b);
}

/* the visible period: [first, first + len) */
static void period(bb_shell *sh, int *first, int *len) {
    cal_view *v = V();
    bb_date g = bb_civil_from_days(v->sel_day);
    if (v->view == BB_CALV_WEEK) {
        *first = bb_week_first_day(v->sel_day, sh->st->locale);
        *len = 7;
        return;
    }
    if (sh->st->calendar_jalali) {
        int jy, jm, jd;
        bb_to_jalali(g.y, g.m, g.d, &jy, &jm, &jd);
        if (bb_cal_jalali_month(jy, jm, first, len) == 0) return;
    }
    *first = bb_days_from_civil(g.y, g.m, 1);
    *len = bb_cal_greg_month_len(g.y, g.m);
}
/* "December 2026 · Azar–Dey 1405" (month/list) or "7–13 December 2026 · 16–22 Azar 1405" (week) */
static void period_label(bb_shell *sh, char *out, size_t cap) {
    cal_view *v = V();
    int first, len, last, s;
    char raw[2][200];
    bb_date a, b;
    int ja[3], jb[3];
    period(sh, &first, &len);
    last = first + len - 1;
    a = bb_civil_from_days(first);
    b = bb_civil_from_days(last);
    bb_to_jalali(a.y, a.m, a.d, &ja[0], &ja[1], &ja[2]);
    bb_to_jalali(b.y, b.m, b.d, &jb[0], &jb[1], &jb[2]);
    for (s = 0; s < 2; s++) {
        int jal = sh->st->calendar_jalali ? s == 0 : s == 1;
        char *o = raw[s];
        if (v->view == BB_CALV_WEEK) {
            if (jal) {
                if (ja[1] == jb[1]) snprintf(o, 200, "%d\xE2\x80\x93%d %s %d", ja[2], jb[2], jmn(sh, ja[1]), ja[0]);
                else snprintf(o, 200, "%d %s \xE2\x80\x93 %d %s %d", ja[2], jmn(sh, ja[1]), jb[2], jmn(sh, jb[1]), jb[0]);
            } else {
                if (a.m == b.m) snprintf(o, 200, "%d\xE2\x80\x93%d %s %d", a.d, b.d, gm(sh, a.m), a.y);
                else snprintf(o, 200, "%d %s \xE2\x80\x93 %d %s %d", a.d, gm(sh, a.m), b.d, gm(sh, b.m), b.y);
            }
        } else if (jal) {
            if (ja[1] == jb[1]) snprintf(o, 200, "%s %d", jmn(sh, ja[1]), ja[0]);
            else if (ja[0] == jb[0]) snprintf(o, 200, "%s\xE2\x80\x93%s %d", jmn(sh, ja[1]), jmn(sh, jb[1]), jb[0]);
            else snprintf(o, 200, "%s %d\xE2\x80\x93%s %d", jmn(sh, ja[1]), ja[0], jmn(sh, jb[1]), jb[0]);
        } else {
            if (a.m == b.m) snprintf(o, 200, "%s %d", gm(sh, a.m), a.y);
            else if (a.y == b.y) snprintf(o, 200, "%s\xE2\x80\x93%s %d", gm(sh, a.m), gm(sh, b.m), b.y);
            else snprintf(o, 200, "%s %d\xE2\x80\x93%s %d", gm(sh, a.m), a.y, gm(sh, b.m), b.y);
        }
    }
    {
        char joined[420];
        snprintf(joined, sizeof joined, "%s \xC2\xB7 %s", raw[0], raw[1]);
        num(sh, joined, out, cap);
    }
}

static const char *kind_key(int k) {
    static const char *const keys[BB_CALK_COUNT] = { "cal2.kind.filming", "cal2.kind.editing", "cal2.kind.approval",
                                                     "cal2.kind.publication", "cal2.kind.custom" };
    return keys[k >= 0 && k < BB_CALK_COUNT ? k : BB_CALK_CUSTOM];
}
static const char *kind_icon(int k) {
    switch (k) {
    case BB_CALK_FILMING: return CUI_ICON_VIDEO;
    case BB_CALK_EDITING: return CUI_ICON_SCISSORS;
    case BB_CALK_APPROVAL: return CUI_ICON_CIRCLE_CHECK;
    case BB_CALK_PUBLICATION: return CUI_ICON_CLOCK;
    default: return CUI_ICON_STAR;
    }
}
static int kind_role(int k) {
    switch (k) {
    case BB_CALK_FILMING: return BB_ROLE_INFO;
    case BB_CALK_EDITING: return BB_ROLE_SUCCESS;
    case BB_CALK_APPROVAL: return BB_ROLE_WARNING;
    case BB_CALK_PUBLICATION: return BB_ROLE_ACCENT;
    default: return BB_ROLE_TEXT_MUTED;
    }
}
static const bb_cnt_row *content_of(const char *id) {
    cal_view *v = V();
    int i;
    if (!id || !id[0]) return NULL;
    for (i = 0; i < v->nitems; i++) if (!strcmp(v->items[i].id, id)) return &v->items[i];
    return NULL;
}
/* what the entry is called: its own title, else its content's title, else the kind */
static void entry_name(bb_shell *sh, const bb_cal_entry *x, char *out, size_t cap) {
    const bb_cnt_row *c = content_of(x->content_id);
    const char *what = x->has_title ? x->title : c ? c->title : x->content_id[0] ? bb_t(sh, "cal2.content_unavailable") : bb_t(sh, kind_key(x->kind));
    snprintf(out, cap, "%s", what);
}
static void entry_label(bb_shell *sh, const bb_cal_entry *x, char *out, size_t cap) {
    char nm[BB_TITLE_BUF];
    entry_name(sh, x, nm, sizeof nm);
    if (x->kind == BB_CALK_CUSTOM && x->kind_raw[0] && strcmp(x->kind_raw, "custom"))
        snprintf(out, cap, "%s (%s) \xC2\xB7 %s", bb_t(sh, kind_key(x->kind)), x->kind_raw, nm);
    else snprintf(out, cap, "%s \xC2\xB7 %s", bb_t(sh, kind_key(x->kind)), nm);
}
static int visible(const bb_cal_entry *x) { return !x->deleted && x->dated && V()->show[x->kind]; }
static int on_day(const bb_cal_entry *x, int d) { return visible(x) && x->start_day <= d && d <= x->end_day; }

/* ------------------------------------------------------------------ actions (the controls and the tests share them) */
static int writable(void) { return V()->auth == BB_CAL_AUTH_LOCAL; }
static const char *readonly_key(void) {
    return V()->auth == BB_CAL_AUTH_LINKED ? "cal2.readonly_linked" : "cal2.readonly_unknown";
}

static int act_create(bb_shell *sh, int kind, const char *content_id, const char *title, int start, int days, const char *dep) {
    const bb_content_service *s = bb_content_svc();
    cal_view *v = V();
    bbf_error e;
    char id[37], *d;
    const char *deps[1];
    int rc;
    memset(&e, 0, sizeof e);
    if (!s->available) return BBF_E_UNAVAILABLE;
    deps[0] = dep;
    d = bb_cal_build_new(kind, content_id, title, start, start + (days > 0 ? days : 1) - 1, deps, dep && dep[0] ? 1 : 0, &e);
    if (!d) { say(sh, "cal2.create_failed", &e, BB_ROLE_ERROR); return e.code ? e.code : BBF_E_ARG; }
    rc = bb_cal_create(s, d, id, &e);
    bbf_free(d);
    if (rc == BBF_OK) {
        load(sh, s);
        bbf_strlcpy(v->sel_id, id, sizeof v->sel_id);
        v->sel_day = start;
        v->c_title[0] = 0;
        v->create_open = false;
        say(sh, "cal2.created", NULL, BB_ROLE_SUCCESS);
    } else {
        say(sh, "cal2.create_failed", &e, BB_ROLE_ERROR);
        load(sh, s);
    }
    return rc;
}

static int act_move(bb_shell *sh, int new_start, int confirm) {
    const bb_content_service *s = bb_content_svc();
    cal_view *v = V();
    bbf_error e;
    int i = bb_cal_find(v->e, v->n, v->sel_id), rc;
    char *d;
    bb_cal_entry *x;
    memset(&e, 0, sizeof e);
    if (!s->available || i < 0) return BBF_E_NOT_FOUND;
    x = &v->e[i];
    if (!x->editable_shape) { say(sh, "cal2.move_unsupported", NULL, BB_ROLE_WARNING); return BBF_E_STATE; }
    if (new_start == x->start_day) return BBF_OK;
    if (!confirm) {
        bb_cal_dep_report r;
        bb_cal_dep_check(v->e, v->n, i, new_start, new_start + (x->end_day - x->start_day), &r);
        if (r.violations || r.unresolved) {   /* explicit confirmation required: nothing is written yet */
            v->warn = 1;
            v->warn_start = new_start;
            v->warn_rep = r;
            return BBF_E_STATE;
        }
    }
    v->warn = 0;
    if (!(d = bb_cal_build_move(x, new_start, &e))) { say(sh, "cal2.move_failed", &e, BB_ROLE_ERROR); return e.code; }
    rc = bb_cal_update(s, x->id, x->rev, x->sha256, d, NULL, &e);   /* exact base: the revision the user selected */
    bbf_free(d);
    if (rc == BBF_OK) {
        v->sel_day = new_start;
        say(sh, "cal2.moved", NULL, BB_ROLE_SUCCESS);
    } else if (rc == BBF_E_CONFLICT) {   /* the stale-base message is complete on its own; the status goes to the log */
        bbf_log(BBF_LOG_WARN, "ui", "calendar: move refused: %s %s", bbf_status_name(rc), e.message);
        say(sh, "cal2.stale", NULL, BB_ROLE_ERROR);
    } else say(sh, "cal2.move_failed", &e, BB_ROLE_ERROR);
    load(sh, s);   /* a refusal shows the current head; nothing is retried */
    return rc;
}

static int act_delete(bb_shell *sh) {
    const bb_content_service *s = bb_content_svc();
    cal_view *v = V();
    bbf_error e;
    int i = bb_cal_find(v->e, v->n, v->sel_id), rc;
    memset(&e, 0, sizeof e);
    v->del_confirm = false;
    if (!s->available || i < 0) return BBF_E_NOT_FOUND;
    if (v->e[i].kind == BB_CALK_PUBLICATION || !v->e[i].all_day) { say(sh, "cal2.delete_unsupported", NULL, BB_ROLE_WARNING); return BBF_E_STATE; }
    rc = bb_cal_delete(s, v->e[i].id, v->e[i].rev, v->e[i].sha256, &e);
    if (rc == BBF_OK) { v->sel_id[0] = 0; say(sh, "cal2.deleted", NULL, BB_ROLE_SUCCESS); }
    else if (rc == BBF_E_CONFLICT) {
        bbf_log(BBF_LOG_WARN, "ui", "calendar: delete refused: %s %s", bbf_status_name(rc), e.message);
        say(sh, "cal2.stale", NULL, BB_ROLE_ERROR);
    } else say(sh, "cal2.delete_failed", &e, BB_ROLE_ERROR);
    load(sh, s);
    return rc;
}

static void open_content(bb_shell *sh, const char *cid) {
    if (!content_of(cid)) return;   /* only an id this scope holds; the detail page states its own head */
    bb_content_request(sh, cid, 0);
}

/* ------------------------------------------------------------------ header */
int bb_calendar_header(bb_shell *sh, int screen, char *sub, size_t scap) {
    const bb_content_service *s = bb_content_svc();
    cal_view *v = V();
    char p[420];
    if (screen != bb_router_find_id("PLAN-02")) return 0;
    if (v->today < -900000) { v->today = today_days(); v->sel_day = v->today; }
    period_label(sh, p, sizeof p);
    if (s->available) {
        scope_check(s);
        if (v->loaded && v->rc == BBF_OK && v->pending_total > 0) {
            char n[16], nl[32];
            snprintf(n, sizeof n, "%d", v->pending_total);
            num(sh, n, nl, sizeof nl);
            snprintf(sub, scap, "%s \xC2\xB7 %s %s", p, bb_t(sh, "cal2.pending_n"), nl);
            return 1;
        }
    }
    snprintf(sub, scap, "%s", p);
    return 1;
}

void bb_calendar_header_actions(bb_shell *sh, int screen) {
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    cal_view *v = V();
    bool can;
    if (screen != bb_router_find_id("PLAN-02") || !s->available) return;
    can = v->loaded && v->rc == BBF_OK && writable();
    if (cui_button(ui, bb_t(sh, "cal2.schedule"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_PLUS, .disabled = !can,
                   .tooltip = can ? NULL : bb_t(sh, v->loaded ? readonly_key() : "cal2.loading")))
        v->create_open = !v->create_open;
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cal2.schedule"), can ? "" : bb_t(sh, readonly_key()), can ? 0u : CUI_A11Y_DISABLED);
    cui_gap(ui, 6);
}

/* ------------------------------------------------------------------ pieces */
static void chip(bb_shell *sh, const bb_cal_entry *x, int compact) {
    cui_ctx *ui = sh->ui;
    cal_view *v = V();
    char lab[BB_TITLE_BUF + 160], nm[BB_TITLE_BUF + 200], shown[BB_TITLE_BUF + 160];
    bool sel = !strcmp(v->sel_id, x->id), hit;
    int attention = x->refused || x->conflicts || x->blocked;
    entry_label(sh, x, lab, sizeof lab);
    /* a grid chip shows the name (its icon and colour bar carry the kind); the accessible name keeps the kind */
    if (compact) entry_name(sh, x, shown, sizeof shown);
    else bbf_strlcpy(shown, lab, sizeof shown);
    cui_push_id(ui, x->id);
    cui_row(ui, .width = CUI_FILL, .gap = 0, .align = CUI_ALIGN_CENTER, .radius = 6,
            .bg = bb_c(sh, sel ? BB_ROLE_ACCENT_SOFT : BB_ROLE_ELEVATED), .border = attention ? 1.0f : 0.0f,
            .border_color = bb_c(sh, BB_ROLE_ERROR)) {
        cui_box(ui, .width = CUI_PX(3), .height = CUI_PX(compact ? 22 : 26), .radius = 2, .bg = bb_c(sh, kind_role(x->kind))) {}
        hit = cui_button(ui, shown, .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = kind_icon(x->kind), .width = CUI_FILL,
                         .icon_right = attention ? CUI_ICON_CIRCLE_X : x->pending_ops > 0 ? CUI_ICON_REFRESH_CW : NULL,
                         .selected = sel);
        snprintf(nm, sizeof nm, "%s %s", bb_t(sh, "cal2.select_entry"), lab);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, x->id, sel ? CUI_A11Y_SELECTED : 0u);
    }
    cui_pop_id(ui);
    if (hit) {
        bbf_strlcpy(v->sel_id, x->id, sizeof v->sel_id);
        v->warn = 0;
        v->del_confirm = false;
        if (v->sel_day < x->start_day || v->sel_day > x->end_day) v->sel_day = x->start_day;
    }
}

static void day_cell(bb_shell *sh, int d, int in_period, float h, int max_chips) {
    cui_ctx *ui = sh->ui;
    cal_view *v = V();
    char id[48], a[48], b[96], al[BB_DAY_HEADING], nm[BB_DAY_HEADING + 64];
    bb_date g = bb_civil_from_days(d);
    int jy, jm, jd, i, shown = 0, more = 0, is_today = d == v->today, sel = d == v->sel_day;
    bool clicked;
    bb_to_jalali(g.y, g.m, g.d, &jy, &jm, &jd);
    if (sh->st->calendar_jalali) {
        snprintf(id, sizeof id, "%d", jd);
        snprintf(nm, sizeof nm, "%d %s", g.d, gm(sh, g.m));
    } else {
        snprintf(id, sizeof id, "%d", g.d);
        snprintf(nm, sizeof nm, "%d %s", jd, jmn(sh, jm));
    }
    num(sh, id, a, sizeof a);
    num(sh, nm, b, sizeof b);
    day_heading(sh, d, al, sizeof al);
    snprintf(nm, sizeof nm, "%s%s%s", al, is_today ? " \xC2\xB7 " : "", is_today ? bb_t(sh, "cal2.today") : "");
    snprintf(id, sizeof id, "cal-day-%d", d);
    cui_push_id(ui, id);
    /* the cell is a surface; its one focusable "select this day" control is the date button (named with the full
     * date in both calendars), so Tab reaches every day and then each entry chip inside it */
    cui_column(ui, .width = CUI_GROW(1), .min_width = 60, .height = CUI_PX(h), .pad = 5, .gap = 3, .radius = 10, .clip = true,
               .border = sel ? 1.5f : 1.0f, .border_color = bb_c(sh, sel ? BB_ROLE_ACCENT : BB_ROLE_BORDER),
               .bg = bb_c(sh, in_period ? BB_ROLE_SURFACE : BB_ROLE_BACKGROUND)) {
        cui_row(ui, .width = CUI_FILL, .gap = 4, .align = CUI_ALIGN_CENTER) {
            clicked = cui_button(ui, a, .variant = is_today ? CUI_BUTTON_PRIMARY : CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .selected = sel && !is_today);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, sel ? "selected" : "", sel ? CUI_A11Y_SELECTED : 0u);
            cui_spacer(ui);
            cui_text(ui, b, .size = 11, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .nowrap = true);
        }
            {   /* chips that fit the cell; when some do not, one line says how many more (never clipped half-way) */
            int total = 0, fit;
            for (i = 0; i < v->n; i++) if (on_day(&v->e[i], d)) total++;
            fit = max_chips;
            if (total > fit) fit = (int)((h - 58.0f) / 29.0f);
            if (fit < 0) fit = 0;
            for (i = 0; i < v->n; i++) {
                if (!on_day(&v->e[i], d)) continue;
                if (shown < fit) { chip(sh, &v->e[i], 1); shown++; }
                else more++;
            }
        }
        if (more) {
            char m[48], ml[64];
            snprintf(m, sizeof m, "+%d %s", more, bb_t(sh, "cal2.more"));
            num(sh, m, ml, sizeof ml);
            cui_text(ui, ml, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
        }
    }
    cui_pop_id(ui);
    (void)in_period;
    if (clicked) v->sel_day = d;   /* the selected entry stays selected: "Move to <day>" uses the day */
}

static void weekday_header(bb_shell *sh, int first) {
    cui_ctx *ui = sh->ui;
    int i;
    cui_row(ui, .width = CUI_FILL, .gap = 6) {
        for (i = 0; i < 7; i++)
            cui_box(ui, .width = CUI_GROW(1), .min_width = 60, .pad_x = 8) {
                cui_text(ui, wd_short(sh, first + i), .font = sh->f_medium, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .nowrap = true);
            }
    }
}

static void month_grid(bb_shell *sh, float avail_h) {
    cui_ctx *ui = sh->ui;
    int first, len, start, rows, r, c;
    float h;
    period(sh, &first, &len);
    start = bb_week_first_day(first, sh->st->locale);
    rows = (first - start + len + 6) / 7;
    h = (avail_h - 34.0f - 6.0f * (float)rows) / (float)rows;
    if (h < 84.0f) h = 84.0f;
    cui_column(ui, .width = CUI_FILL, .gap = 6, .id = "cal-month") {
        weekday_header(sh, start);
        for (r = 0; r < rows; r++)
            cui_row(ui, .width = CUI_FILL, .gap = 6) {
                for (c = 0; c < 7; c++) {
                    int d = start + r * 7 + c;
                    day_cell(sh, d, d >= first && d < first + len, h, (int)((h - 41.0f) / 29.0f));
                }
            }
    }
}

static void week_grid(bb_shell *sh, float avail_h) {
    cui_ctx *ui = sh->ui;
    int first, len, c;
    period(sh, &first, &len);
    cui_column(ui, .width = CUI_FILL, .gap = 6, .id = "cal-week") {
        weekday_header(sh, first);
        cui_row(ui, .width = CUI_FILL, .gap = 6) {
            float h = avail_h - 40.0f > 260.0f ? avail_h - 40.0f : 260.0f;
            for (c = 0; c < 7; c++) day_cell(sh, first + c, 1, h, (int)((h - 41.0f) / 29.0f));
        }
    }
}

static void list_view(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    cal_view *v = V();
    int first, len, d, i, any = 0;
    period(sh, &first, &len);
    cui_column(ui, .width = CUI_FILL, .gap = 10, .id = "cal-list") {
        for (d = first; d < first + len; d++) {
            int has = 0;
            for (i = 0; i < v->n && !has; i++) has = on_day(&v->e[i], d) && (v->e[i].start_day == d || (d == first && v->e[i].start_day < first));
            if (!has) continue;
            any = 1;
            cui_row(ui, .width = CUI_FILL, .gap = 14, .align = CUI_ALIGN_START) {
                char hd[BB_DAY_HEADING];
                day_heading(sh, d, hd, sizeof hd);
                cui_text(ui, hd, .font = sh->f_medium, .size = 13, .color = bb_c(sh, d == v->today ? BB_ROLE_ACCENT : BB_ROLE_TEXT),
                         .width = CUI_PX(210));
                cui_column(ui, .width = CUI_FILL, .gap = 4) {
                    for (i = 0; i < v->n; i++)
                        if (on_day(&v->e[i], d) && (v->e[i].start_day == d || (d == first && v->e[i].start_day < first))) chip(sh, &v->e[i], 0);
                }
            }
            cui_separator(ui);
        }
        if (!any) cui_empty_state(ui, bb_t(sh, "cal2.period_empty"), .icon = CUI_ICON_CALENDAR, .description = bb_t(sh, "cal2.period_empty_body"));
    }
}

static void dep_lines(bb_shell *sh, const bb_cal_entry *x) {
    cal_view *v = V();
    int k, i;
    char l[BB_TITLE_BUF + 300], nm[BB_TITLE_BUF + 160], dl[96];
    if (x->deps_unfit) bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, bb_t(sh, "cal2.deps_unfit"));
    for (k = 0; k < x->ndeps; k++) {
        int a = bb_cal_find(v->e, v->n, x->deps[k]);
        if (a < 0) { bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, bb_t(sh, "cal2.dep_unresolved")); continue; }
        entry_label(sh, &v->e[a], nm, sizeof nm);
        if (v->e[a].dated && v->e[a].all_day) {
            date_label(sh, v->e[a].end_day, 0, 0, dl, sizeof dl);
            snprintf(l, sizeof l, "%s %s (%s %s)", bb_t(sh, "cal2.depends_on"), nm, bb_t(sh, "cal2.ends"), dl);
            bb_status_line(sh, "link", x->start_day < v->e[a].end_day ? BB_ROLE_WARNING : BB_ROLE_TEXT_MUTED, l);
        } else {
            snprintf(l, sizeof l, "%s %s \xC2\xB7 %s", bb_t(sh, "cal2.depends_on"), nm, bb_t(sh, "cal2.dep_uncheckable"));
            bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, l);
        }
    }
    for (i = 0; i < v->n; i++)
        for (k = 0; k < v->e[i].ndeps; k++)
            if (!strcmp(v->e[i].deps[k], x->id)) {
                entry_label(sh, &v->e[i], nm, sizeof nm);
                snprintf(l, sizeof l, "%s %s", bb_t(sh, "cal2.required_by"), nm);
                bb_status_line(sh, "link", BB_ROLE_TEXT_MUTED, l);
            }
}

static void inspector(bb_shell *sh, const bb_cal_entry *x) {
    cui_ctx *ui = sh->ui;
    cal_view *v = V();
    char lab[BB_TITLE_BUF + 160], l[BB_TITLE_BUF + 400], a[96], b[96];
    const bb_cnt_row *c = content_of(x->content_id);
    bool can = writable() && x->editable_shape;
    entry_label(sh, x, lab, sizeof lab);
    cui_column(ui, .width = CUI_FILL, .gap = 8, .pad = 12, .radius = 10, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER),
               .bg = bb_c(sh, BB_ROLE_BACKGROUND), .id = "cal-inspector") {
        cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
            cui_badge(ui, bb_t(sh, kind_key(x->kind)), .tone = CUI_TONE_NEUTRAL, .icon = kind_icon(x->kind), .size = CUI_SIZE_SM);
            if (x->refused) cui_badge(ui, bb_t(sh, "cnt.refused_badge"), .tone = CUI_TONE_DANGER, .size = CUI_SIZE_SM, .icon = CUI_ICON_CIRCLE_X);
            else if (x->conflicts || x->blocked) cui_badge(ui, bb_t(sh, "cnt.conflict_badge"), .tone = CUI_TONE_DANGER, .size = CUI_SIZE_SM);
            else if (x->pending_ops > 0) cui_badge(ui, bb_t(sh, "cnt.pending_badge"), .tone = CUI_TONE_WARNING, .size = CUI_SIZE_SM, .icon = CUI_ICON_REFRESH_CW);
        }
        cui_text(ui, lab, .font = sh->f_semibold, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
        if (x->all_day && x->dated) {
            date_label(sh, x->start_day, 0, 1, a, sizeof a);
            if (x->end_day != x->start_day) {
                date_label(sh, x->end_day, 0, 1, b, sizeof b);
                snprintf(l, sizeof l, "%s \xE2\x80\x93 %s \xC2\xB7 %s", a, b, bb_t(sh, "cal2.all_day"));
            } else snprintf(l, sizeof l, "%s \xC2\xB7 %s", a, bb_t(sh, "cal2.all_day"));
            cui_text(ui, l, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        } else if (!x->all_day) {
            /* timed: the stored local time and zone exactly as written; never re-resolved, never a guessed UTC */
            snprintf(l, sizeof l, "%s %s (%s)", bb_t(sh, "cal2.stored_local"), x->local[0] ? x->local : "\xE2\x80\x94",
                     x->zone[0] ? x->zone : "\xE2\x80\x94");
            cui_text(ui, l, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
            bb_status_line(sh, "clock", BB_ROLE_TEXT_MUTED, bb_t(sh, "cal2.timed_readonly"));
        }
        if (x->kind == BB_CALK_PUBLICATION) bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "cal2.pub_status_unavailable"));
        if (x->kind == BB_CALK_APPROVAL) bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "cal2.approval_note"));
        if (x->refused && x->refused_reason[0]) {
            snprintf(l, sizeof l, "%s: %s", bb_t(sh, "cnt.refused_badge"), x->refused_reason);
            bb_status_line(sh, "circle-x", BB_ROLE_ERROR, l);
        }
        if (x->content_id[0]) {
            if (c) {
                snprintf(l, sizeof l, "%s %s", bb_t(sh, "cnt.open"), c->title);
                if (cui_button(ui, bb_t(sh, "cal2.open_content"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_EXTERNAL_LINK))
                    open_content(sh, x->content_id);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, l, x->content_id, 0u);
            } else {
                cui_button(ui, bb_t(sh, "cal2.open_content"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .disabled = true,
                           .tooltip = bb_t(sh, "cal2.content_unavailable_why"));
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cal2.open_content"), bb_t(sh, "cal2.content_unavailable_why"), CUI_A11Y_DISABLED);
                bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, bb_t(sh, "cal2.content_unavailable_why"));
            }
        }
        dep_lines(sh, x);
        if (v->warn) {   /* explicit confirmation of a move that breaks or cannot check its dependencies */
            char nm[BB_TITLE_BUF + 160];
            cui_column(ui, .width = CUI_FILL, .gap = 6, .pad = 10, .radius = 8, .border = 1, .border_color = bb_c(sh, BB_ROLE_WARNING),
                       .id = "cal-dep-warning") {
                if (v->warn_rep.violations && v->warn_rep.first_other >= 0) {
                    entry_label(sh, &v->e[v->warn_rep.first_other], nm, sizeof nm);
                    snprintf(l, sizeof l, "%s %s", bb_t(sh, v->warn_rep.first_is_dependent ? "cal2.warn_dependent" : "cal2.warn_before"), nm);
                    bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, l);
                }
                if (v->warn_rep.unresolved) bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, bb_t(sh, "cal2.warn_unresolved"));
                cui_row(ui, .gap = 8) {
                    if (cui_button(ui, bb_t(sh, "cal2.move_anyway"), .variant = CUI_BUTTON_DANGER, .size = CUI_SIZE_SM))
                        act_move(sh, v->warn_start, 1);
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cal2.move_anyway"), "", 0u);
                    if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) v->warn = 0;
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.cancel"), "", 0u);
                }
            }
        }
        if (!writable()) bb_status_line(sh, "lock", BB_ROLE_TEXT_MUTED, bb_t(sh, readonly_key()));
        else if (!x->editable_shape) bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "cal2.move_unsupported"));
        cui_row(ui, .gap = 6, .wrap = true, .width = CUI_FILL) {
            char ms[200], dl[96];
            bool other_day = v->sel_day != x->start_day;
            const char *why = !writable() ? bb_t(sh, readonly_key()) : bb_t(sh, "cal2.move_unsupported");
            if (cui_button(ui, bb_t(sh, "cal2.earlier"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_CHEVRON_LEFT,   /* CUI mirrors button icons in RTL */
                           .disabled = !can, .tooltip = can ? NULL : why))
                act_move(sh, x->start_day - 1, 0);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cal2.earlier"), can ? "" : why, can ? 0u : CUI_A11Y_DISABLED);
            if (cui_button(ui, bb_t(sh, "cal2.later"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon_right = CUI_ICON_CHEVRON_RIGHT,
                           .disabled = !can, .tooltip = can ? NULL : why))
                act_move(sh, x->start_day + 1, 0);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cal2.later"), can ? "" : why, can ? 0u : CUI_A11Y_DISABLED);
            date_label(sh, v->sel_day, 0, 0, dl, sizeof dl);
            snprintf(ms, sizeof ms, "%s %s", bb_t(sh, "cal2.move_to"), dl);
            if (cui_button(ui, ms, .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_MOVE, .disabled = !can || !other_day,
                           .tooltip = can ? (other_day ? NULL : bb_t(sh, "cal2.move_to_why")) : why))
                act_move(sh, v->sel_day, 0);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, ms, "", can && other_day ? 0u : CUI_A11Y_DISABLED);
            {
                bool dcan = writable() && x->all_day && x->kind != BB_CALK_PUBLICATION;
                if (!v->del_confirm) {
                    if (cui_button(ui, bb_t(sh, "cal2.delete"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_TRASH_2,
                                   .disabled = !dcan, .tooltip = dcan ? NULL : why))
                        v->del_confirm = true;
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cal2.delete"), dcan ? "" : why, dcan ? 0u : CUI_A11Y_DISABLED);
                } else {
                    if (cui_button(ui, bb_t(sh, "cal2.delete_confirm"), .variant = CUI_BUTTON_DANGER, .size = CUI_SIZE_SM, .icon = CUI_ICON_TRASH_2))
                        act_delete(sh);
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cal2.delete_confirm"), "", 0u);
                    if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) v->del_confirm = false;
                }
            }
        }
    }
}

static void create_panel(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    cal_view *v = V();
    const char *kinds[NCREATE], *days[MAX_DAYS_SEL];
    const char **items, **deps;
    char dbuf[MAX_DAYS_SEL][24], hd[BB_DAY_HEADING], l[BB_DAY_HEADING + 200];
    static char (*names)[BB_TITLE_BUF + 160];
    static int names_cap;
    int i, need = 1 + v->nitems + 1 + v->n;
    if (names_cap < need) {
        bbf_free(names);
        names = (char (*)[BB_TITLE_BUF + 160])bbf_alloc((size_t)need * sizeof *names);
        names_cap = names ? need : 0;
        if (!names) return;
    }
    items = (const char **)bbf_alloc((size_t)(1 + v->nitems) * sizeof *items);
    deps = (const char **)bbf_alloc((size_t)(1 + v->n) * sizeof *deps);
    if (!items || !deps) { bbf_free(items); bbf_free(deps); return; }
    for (i = 0; i < NCREATE; i++) kinds[i] = bb_t(sh, kind_key(k_create_kind[i]));
    for (i = 0; i < MAX_DAYS_SEL; i++) {
        char r[24];
        snprintf(r, sizeof r, "%d", i + 1);
        num(sh, r, dbuf[i], sizeof dbuf[i]);
        days[i] = dbuf[i];
    }
    items[0] = bb_t(sh, "cal2.no_content");
    for (i = 0; i < v->nitems; i++) { bbf_strlcpy(names[1 + i], v->items[i].title, sizeof names[0]); items[1 + i] = names[1 + i]; }
    deps[0] = bb_t(sh, "cal2.no_dependency");
    for (i = 0; i < v->n; i++) {
        entry_label(sh, &v->e[i], names[1 + v->nitems + i], sizeof names[0]);
        deps[1 + i] = names[1 + v->nitems + i];
    }
    cui_column(ui, .width = CUI_FILL, .gap = 8, .pad = 12, .radius = 10, .border = 1, .border_color = bb_c(sh, BB_ROLE_ACCENT_SOFT),
               .bg = bb_c(sh, BB_ROLE_BACKGROUND), .id = "cal-create") {
        day_heading(sh, v->sel_day, hd, sizeof hd);
        snprintf(l, sizeof l, "%s \xC2\xB7 %s", bb_t(sh, "cal2.new_entry"), hd);
        cui_text(ui, l, .font = sh->f_semibold, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
        cui_select(ui, "cal-c-kind", kinds, NCREATE, &v->c_kind, .width = CUI_FILL);
        bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "cal2.kind"), kinds[v->c_kind], 0u);
        cui_select(ui, "cal-c-content", items, 1 + v->nitems, &v->c_content, .width = CUI_FILL, .searchable = v->nitems > 8);
        bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "cal2.content"), items[v->c_content], 0u);
        cui_input(ui, "cal-c-title", v->c_title, sizeof v->c_title, .placeholder = bb_t(sh, "cal2.title_optional"), .width = CUI_FILL);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "cal2.title_optional"), v->c_title, 0u);
        cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
            cui_text(ui, bb_t(sh, "cal2.days"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
            if (v->c_days < 0 || v->c_days >= MAX_DAYS_SEL) v->c_days = 0;
            cui_select(ui, "cal-c-days", days, MAX_DAYS_SEL, &v->c_days, .width = CUI_PX(80));
            bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "cal2.days"), days[v->c_days], 0u);
        }
        cui_select(ui, "cal-c-dep", deps, 1 + v->n, &v->c_dep, .width = CUI_FILL, .searchable = v->n > 8);
        bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "cal2.depends_on"), deps[v->c_dep], 0u);
        bb_status_line(sh, "clock", BB_ROLE_TEXT_MUTED, bb_t(sh, "cal2.timed_unavailable"));
        cui_row(ui, .gap = 8) {
            if (cui_button(ui, bb_t(sh, "cal2.create"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM)) {
                const char *cid = v->c_content > 0 && v->c_content <= v->nitems ? v->items[v->c_content - 1].id : NULL;
                const char *dep = v->c_dep > 0 && v->c_dep <= v->n ? v->e[v->c_dep - 1].id : NULL;
                act_create(sh, k_create_kind[v->c_kind], cid, v->c_title, v->sel_day, v->c_days + 1, dep);
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cal2.create"), "", 0u);
            if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) v->create_open = false;
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.cancel"), "", 0u);
        }
    }
    bbf_free(items);
    bbf_free(deps);
}

static void side_panel(bb_shell *sh, float w) {
    cui_ctx *ui = sh->ui;
    cal_view *v = V();
    int i, k, cnt[BB_CALK_COUNT], sel = bb_cal_find(v->e, v->n, v->sel_id);
    char hd[BB_DAY_HEADING];
    memset(cnt, 0, sizeof cnt);
    for (i = 0; i < v->n; i++) if (!v->e[i].deleted && v->e[i].dated) cnt[v->e[i].kind]++;
    cui_column(ui, .width = w > 0 ? CUI_PX(w) : CUI_FILL, .gap = 12, .id = "cal-side") {
        /* selected day */
        cui_column(ui, .width = CUI_FILL, .gap = 8, .pad = 14, .radius = 12, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER),
                   .bg = bb_c(sh, BB_ROLE_SURFACE), .id = "cal-day-panel") {
            int any = 0;
            day_heading(sh, v->sel_day, hd, sizeof hd);
            cui_row(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = 6) {
                cui_text(ui, hd, .font = sh->f_semibold, .size = 15, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
                if (v->sel_day == v->today) cui_badge(ui, bb_t(sh, "cal2.today"), .tone = CUI_TONE_INFO, .size = CUI_SIZE_SM);
            }
            for (i = 0; i < v->n; i++) if (on_day(&v->e[i], v->sel_day)) { chip(sh, &v->e[i], 0); any = 1; }
            if (!any) cui_text(ui, bb_t(sh, "cal2.day_empty"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            if (writable()) {
                if (!v->create_open && cui_button(ui, bb_t(sh, "cal2.add_entry"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_PLUS))
                    v->create_open = true;
                if (!v->create_open) bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cal2.add_entry"), "", 0u);
            }
            if (v->create_open && writable()) create_panel(sh);
            if (sel >= 0) inspector(sh, &v->e[sel]);
        }
        /* Show: real counts per kind; occasions have no data pack */
        cui_column(ui, .width = CUI_FILL, .gap = 6, .pad = 14, .radius = 12, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER),
                   .bg = bb_c(sh, BB_ROLE_SURFACE), .id = "cal-show") {
            cui_text(ui, bb_t(sh, "cal2.show"), .font = sh->f_semibold, .size = 15, .color = bb_c(sh, BB_ROLE_TEXT));
            for (k = 0; k < BB_CALK_COUNT; k++) {
                char n[16], nl[32];
                snprintf(n, sizeof n, "%d", cnt[k]);
                num(sh, n, nl, sizeof nl);
                cui_push_id(ui, kind_key(k));
                cui_row(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = 6) {
                    cui_box(ui, .width = CUI_PX(8), .height = CUI_PX(8), .radius = 2, .bg = bb_c(sh, kind_role(k))) {}
                    cui_checkbox(ui, bb_t(sh, kind_key(k)), &v->show[k], .disabled = false);
                    bb_a11y(sh, 0, CUI_A11Y_CHECKBOX, bb_t(sh, kind_key(k)), v->show[k] ? "on" : "off", v->show[k] ? CUI_A11Y_CHECKED : 0u);
                    cui_spacer(ui);
                    cui_text(ui, nl, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .tabular = true);
                }
                cui_pop_id(ui);
            }
            cui_row(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = 6) {
                bool off = false;
                cui_checkbox(ui, bb_t(sh, "cal2.occasions"), &off, .disabled = true);
                bb_a11y(sh, 0, CUI_A11Y_CHECKBOX, bb_t(sh, "cal2.occasions"), bb_t(sh, "cal2.occasions_why"), CUI_A11Y_DISABLED);
            }
            cui_text(ui, bb_t(sh, "cal2.occasions_why"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
            if (v->undated) {
                char n[160], nl[200];
                snprintf(n, sizeof n, "%s: %d", bb_t(sh, "cal2.undated"), v->undated);
                num(sh, n, nl, sizeof nl);
                bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, nl);
            }
        }
        /* Cadence check: needs the plan (PLAN-03); never a fabricated result */
        cui_column(ui, .width = CUI_FILL, .gap = 6, .pad = 14, .radius = 12, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER),
                   .bg = bb_c(sh, BB_ROLE_SURFACE), .id = "cal-cadence") {
            cui_text(ui, bb_t(sh, "cal2.cadence"), .font = sh->f_semibold, .size = 15, .color = bb_c(sh, BB_ROLE_TEXT));
            bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "cal2.cadence_why"));
            cui_button(ui, bb_t(sh, "cal2.rebalance"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_SPARKLES, .disabled = true,
                       .width = CUI_FILL, .tooltip = bb_t(sh, "cal2.rebalance_why"));
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cal2.rebalance"), bb_t(sh, "cal2.rebalance_why"), CUI_A11Y_DISABLED);
        }
        cui_column(ui, .width = CUI_FILL, .gap = 6, .pad = 14, .radius = 12, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER),
                   .bg = bb_c(sh, BB_ROLE_SURFACE), .id = "cal-note") {
            bb_status_line(sh, "globe", BB_ROLE_TEXT_MUTED, bb_t(sh, "cal2.time_note"));
        }
    }
}

static void toolbar(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    cal_view *v = V();
    const char *views[BB_CALV_COUNT], *cals[2];
    cui_row(ui, .width = CUI_FILL, .gap = 8, .wrap = true, .align = CUI_ALIGN_CENTER, .id = "cal-toolbar") {
        int before = v->view, ci = bb_ui_state_calseg_index(sh->st), cb;
        views[0] = bb_t(sh, "cal2.month");
        views[1] = bb_t(sh, "cal2.week");
        views[2] = bb_t(sh, "cal2.list");
        cui_segmented(ui, "cal-view", views, BB_CALV_COUNT, &v->view, .size = CUI_SIZE_SM);
        bb_a11y(sh, 0, CUI_A11Y_TAB, bb_t(sh, "cal2.view"), views[v->view], 0u);
        (void)before;
        cals[BB_CALSEG_GREGORIAN] = bb_t(sh, bb_calseg_label_key[BB_CALSEG_GREGORIAN]);   /* CAL-06-F2: same order */
        cals[BB_CALSEG_JALALI] = bb_t(sh, bb_calseg_label_key[BB_CALSEG_JALALI]);         /* as Settings > Calendar */
        cb = ci;
        cui_segmented(ui, "cal-system", cals, BB_CALSEG_COUNT, &ci, .size = CUI_SIZE_SM);
        bb_a11y(sh, 0, CUI_A11Y_TAB, bb_t(sh, "set.calendar"), cals[ci], 0u);
        if (ci != cb) bb_ui_state_set_calendar(sh->st, ci == BB_CALSEG_JALALI);   /* the existing ui.calendar setting */
        cui_spacer(ui);
        if (bb_icon_btn(sh, "cal-prev", bb_dir_icon(sh, BB_SEM_PREVIOUS), bb_t(sh, "cal2.previous"), NULL, false, false)) {
            int first, len;
            period(sh, &first, &len);
            v->sel_day = v->view == BB_CALV_WEEK ? v->sel_day - 7 : first - 1;
            if (v->view != BB_CALV_WEEK) { period(sh, &first, &len); v->sel_day = first; }
        }
        if (cui_button(ui, bb_t(sh, "cal2.today"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) { v->today = today_days(); v->sel_day = v->today; }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cal2.today"), "", 0u);
        if (bb_icon_btn(sh, "cal-next", bb_dir_icon(sh, BB_SEM_NEXT), bb_t(sh, "cal2.next"), NULL, false, false)) {
            int first, len;
            period(sh, &first, &len);
            v->sel_day = v->view == BB_CALV_WEEK ? v->sel_day + 7 : first + len;
        }
    }
}

void bb_view_calendar(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    cal_view *v = V();
    float avail_h, side_w;
    int wide;
    if (!s->available) {
        bb_panel_begin_id(sh, "cal-unavailable", bb_t(sh, "cnt.unavailable_title"), "database");
        bb_status_line(sh, "circle-alert", BB_ROLE_TEXT_MUTED, bb_t(sh, s->reason_key ? s->reason_key : "cnt.no_workspace"));
        if (cui_button(ui, bb_t(sh, "cnt.choose_workspace"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
            bbf_error e;
            bb_router_navigate_id(&sh->st->router, "AUTH-03", NULL, 0, &e);
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.choose_workspace"), "", 0u);
        bb_panel_end(sh);
        return;
    }
    if (!ensure(sh, s)) {   /* loading: drawn for the frame before the read */
        bb_thinking(sh, bb_t(sh, "cal2.loading"));
        bb_skeleton_card(sh, 6, 0);
        return;
    }
    if (s->fixture) cui_badge(ui, s->fixture, .tone = CUI_TONE_WARNING, .icon = CUI_ICON_INFO);
    toolbar(sh);
    if (v->rc != BBF_OK) {
        bb_panel_begin_id(sh, "cal-error", bb_t(sh, "cal2.list_failed"), "circle-x");
        bb_status_line(sh, "circle-x", BB_ROLE_ERROR, v->err);
        if (cui_button(ui, bb_t(sh, "common.retry"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) load(sh, s);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.retry"), "", 0u);
        bb_panel_end(sh);
        return;
    }
    if (!writable()) bb_status_line(sh, "lock", BB_ROLE_TEXT_MUTED, bb_t(sh, readonly_key()));
    if (v->refused_total > 0 || v->conflict_total > 0) {
        char l[200], ln[240];
        snprintf(l, sizeof l, "%s: %d", bb_t(sh, "cal2.sync_attention"), v->refused_total + v->conflict_total);
        num(sh, l, ln, sizeof ln);
        bb_status_line(sh, "circle-x", BB_ROLE_ERROR, ln);
    } else if (v->pending_total > 0) {
        char l[200], ln[240];
        snprintf(l, sizeof l, "%s %d", bb_t(sh, "cal2.pending_n"), v->pending_total);
        num(sh, l, ln, sizeof ln);
        bb_status_line(sh, "refresh-cw", BB_ROLE_WARNING, ln);
    }
    if (v->msg[0]) bb_status_line(sh, v->msg_role == BB_ROLE_SUCCESS ? "circle-check" : v->msg_role == BB_ROLE_WARNING ? "circle-alert" : "circle-x",
                                  v->msg_role, v->msg);
    if (v->n == 0)
        cui_empty_state(ui, bb_t(sh, "cal2.empty"), .icon = CUI_ICON_CALENDAR,
                        .description = bb_t(sh, writable() ? "cal2.empty_body" : "cal2.empty_body_ro"));
    avail_h = (float)sh->height - 270.0f;
    if (avail_h < 420.0f) avail_h = 420.0f;
    wide = sh->width >= 1180;
    side_w = sh->width >= 1500 ? 330.0f : 290.0f;
    if (wide)
        cui_row(ui, .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START, .id = "cal-body") {
            cui_column(ui, .width = CUI_FILL, .gap = 8, .id = "cal-main") {
                if (v->view == BB_CALV_MONTH) month_grid(sh, avail_h);
                else if (v->view == BB_CALV_WEEK) week_grid(sh, avail_h);
                else list_view(sh);
            }
            side_panel(sh, side_w);
        }
    else
        cui_column(ui, .width = CUI_FILL, .gap = 16, .id = "cal-body") {
            if (v->view == BB_CALV_MONTH) month_grid(sh, avail_h);
            else if (v->view == BB_CALV_WEEK) week_grid(sh, avail_h);
            else list_view(sh);
            side_panel(sh, 0);
        }
}

/* ------------------------------------------------------------------ tests */
void bb_cal_t_reset(void) { drop(V()); g_v.initd = 0; V(); }
void bb_cal_t_view(int view) { if (view >= 0 && view < BB_CALV_COUNT) V()->view = view; }
void bb_cal_t_select_day(int d) { V()->sel_day = d; }
int bb_cal_t_selected_day(void) { return V()->sel_day; }
int bb_cal_t_select_entry(const char *id) {
    cal_view *v = V();
    int i = bb_cal_find(v->e, v->n, id);
    if (i < 0) return -1;
    bbf_strlcpy(v->sel_id, id, sizeof v->sel_id);
    v->warn = 0;
    return 0;
}
int bb_cal_t_create(bb_shell *sh, int kind, const char *cid, const char *title, int start, int days, const char *dep) {
    return act_create(sh, kind, cid, title, start, days, dep);
}
int bb_cal_t_move(bb_shell *sh, int new_start, int confirm) { return act_move(sh, new_start, confirm); }
int bb_cal_t_delete(bb_shell *sh) { return act_delete(sh); }
int bb_cal_t_entries(void) { return V()->loaded ? V()->n : -1; }
int bb_cal_t_warning(void) { return V()->warn; }
int bb_cal_t_writable(void) { return writable(); }
const char *bb_cal_t_message(void) { return V()->msg; }
int bb_cal_t_loading(void) { return (int)V()->loads_shown; }
