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
 *  - Model state is keyed by (context generation, workspace, brand): any change drops everything loaded.
 *  - PRV-R07 (Issue #136 PRV-018): the APPLIED plan slots (every live plan record's items[] {content_id, slot_date},
 *    written by the PLAN-03 application) are projected read-only as "Planned" items on their Gregorian slot date
 *    (bb_ovw_plan_slots): a local planning date with the exact content link, never a calendar_entry write, never a
 *    scheduled publication. Archived / deleted content, a second plan record of the same content and day, and a day
 *    already covered by a stored publication entry of that content are not drawn twice. Moving a slot stays a plan
 *    change (PLAN-03); the page never rewrites plan records. */
#include "bb_shell_calendar.h"
#include "bb_calendar.h"
#include "bb_plan.h"
#include "bb_overview.h"
#include "bb_content.h"
#include "bb_services.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

enum { NCREATE = 3 };
static const int k_create_kind[NCREATE] = { BB_CALK_FILMING, BB_CALK_EDITING, BB_CALK_APPROVAL };
#define MAX_DAYS_SEL 14
#define BB_DAY_HEADING 320

/* PH03-W03-INT01-R01 lifetime boundary: a write (move / delete / create) re-reads the scope, which frees the entry and
 * content arrays and with them every row pointer the drawing code of the frame still holds (inspector's x, side_panel's
 * selected index, content_of rows). A control therefore never writes while the page is drawn: it records ONE request
 * (plain values and copied ids, no row pointer) and cal_run_request() executes it after the last row access of the
 * frame, at the end of bb_view_calendar(). The next frame draws the re-read state. */
enum { CAL_REQ_NONE = 0, CAL_REQ_MOVE, CAL_REQ_DELETE, CAL_REQ_CREATE };
typedef struct cal_req {
    int kind;
    int start, confirm;              /* move: new start day, explicit dependency confirmation; create: first day */
    int c_kind, c_days;              /* create */
    char c_content[37], c_dep[37];   /* create: copied ids ("" none), never pointers into the arrays a re-read frees */
} cal_req;

typedef struct cal_view {
    uint64_t gen;
    char ws[37], brand[37];
    int loaded, rc, frame, loading_drawn;
    bb_cal_entry *e;
    int n;
    bb_cnt_row *items;
    int nitems, items_rc;
    bb_ovw_slot *slots;              /* PRV-R07: applied plan slots (projection, never written) */
    int nslots, slots_rc;
    bb_ovw_slot_stats sst;
    bool show_plan;
    char sel_slot[37];               /* content id of the selected plan slot ("" none) */
    int sel_slot_day;
    int refused_total, conflict_total, pending_total, undated;
    int auth;
    char link_state[24];
    char err[400], msg[400];
    int msg_role;
    int view, today, sel_day;
    int eff_view, auto_reason;       /* R02 D-06: the view shown (fits the window) and why it differs from view */
    cui_rect lay_main, lay_side;     /* R02 tests: latest layout of the grid column and the side column */
    float lay_cell_w, lay_cell_h;    /* R02 tests: the day cell size the last frame laid out */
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
    cal_req req;                     /* R01: the write a control requested this frame, run after drawing */
    unsigned reqs_run;               /* R01 tests: requests executed at the frame boundary */
    int initd;
} cal_view;

static cal_view g_v;
static cal_view *V(void) {
    if (!g_v.initd) {
        int k;
        memset(&g_v, 0, sizeof g_v);
        for (k = 0; k < BB_CALK_COUNT; k++) g_v.show[k] = true;
        g_v.show_plan = true;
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
    bbf_free(v->slots);
    v->slots = NULL;
    v->nslots = 0;
    memset(&v->sst, 0, sizeof v->sst);
}

static void scope_check(const bb_content_service *s) {
    cal_view *v = V();
    uint64_t g = bb_services_generation();
    if (v->gen == g && !strcmp(v->ws, s->workspace_id) && !strcmp(v->brand, s->brand_id)) return;
    drop(v);
    v->loaded = 0;
    v->sel_id[0] = v->msg[0] = v->err[0] = v->sel_slot[0] = 0;
    v->create_open = v->del_confirm = false;
    v->warn = 0;
    memset(&v->req, 0, sizeof v->req);   /* a request never crosses a scope change */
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
    /* PRV-R07: applied plan slots of the scope, projected onto the content rows just read */
    v->slots_rc = BBF_E_UNAVAILABLE;
    memset(&e, 0, sizeof e);
    if (v->items_rc == BBF_OK && (j = bb_plan_list_json(s, &e)) != NULL) {
        int n = bb_ovw_plan_slots(j, v->items, v->nitems, v->rc == BBF_OK ? v->e : NULL, v->n, &v->slots, &v->sst);
        bbf_free(j);
        v->slots_rc = n < 0 ? BBF_E_FORMAT : BBF_OK;
        v->nslots = n < 0 ? 0 : n;
    } else if (v->items_rc == BBF_OK) {
        v->slots_rc = e.code ? e.code : BBF_E_IO;
        bbf_log(BBF_LOG_WARN, "ui", "calendar: plan list: %s", bbf_status_name(v->slots_rc));
    }
    if (v->sel_slot[0]) {
        int i2, found = 0;
        for (i2 = 0; i2 < v->nslots && !found; i2++) found = !strcmp(v->slots[i2].content_id, v->sel_slot) && v->slots[i2].day == v->sel_slot_day;
        if (!found) v->sel_slot[0] = 0;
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
static const char *gms(bb_shell *sh, int m) { char k[32]; snprintf(k, sizeof k, "cal2.gms.%d", m - 1); return bb_t(sh, k); }   /* R02: short */
static const char *jms(bb_shell *sh, int m) { char k[32]; snprintf(k, sizeof k, "cal2.jms.%d", m - 1); return bb_t(sh, k); }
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

/* the visible period of a view: [first, first + len) */
static void period_v(bb_shell *sh, int view, int *first, int *len) {
    cal_view *v = V();
    bb_date g = bb_civil_from_days(v->sel_day);
    if (view == BB_CALV_WEEK) {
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
/* the period on screen: the view actually shown (R02 D-06: Week / List when Month does not fit) */
static void period(bb_shell *sh, int *first, int *len) { period_v(sh, V()->eff_view, first, len); }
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
        if (v->eff_view == BB_CALV_WEEK) {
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

/* R01: controls record the write; it runs at the frame boundary (see cal_req) */
static void request_move(int new_start, int confirm) {
    cal_view *v = V();
    memset(&v->req, 0, sizeof v->req);
    v->req.kind = CAL_REQ_MOVE;
    v->req.start = new_start;
    v->req.confirm = confirm;
}
static void request_delete(void) {
    cal_view *v = V();
    memset(&v->req, 0, sizeof v->req);
    v->req.kind = CAL_REQ_DELETE;
}
static void request_create(int kind, const char *content_id, int start, int days, const char *dep) {
    cal_view *v = V();
    memset(&v->req, 0, sizeof v->req);
    v->req.kind = CAL_REQ_CREATE;
    v->req.c_kind = kind;
    v->req.start = start;
    v->req.c_days = days;
    bbf_strlcpy(v->req.c_content, content_id ? content_id : "", sizeof v->req.c_content);
    bbf_strlcpy(v->req.c_dep, dep ? dep : "", sizeof v->req.c_dep);
}
/* called only after the last row access of the frame; the request is taken before it runs, so it runs once */
static void cal_run_request(bb_shell *sh) {
    cal_view *v = V();
    cal_req r = v->req;
    memset(&v->req, 0, sizeof v->req);
    switch (r.kind) {
    case CAL_REQ_MOVE: act_move(sh, r.start, r.confirm); break;
    case CAL_REQ_DELETE: act_delete(sh); break;
    case CAL_REQ_CREATE:
        act_create(sh, r.c_kind, r.c_content[0] ? r.c_content : NULL, v->c_title, r.start, r.c_days, r.c_dep[0] ? r.c_dep : NULL);
        break;
    default: return;
    }
    v->reqs_run++;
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

/* ------------------------------------------------------------------ pieces
 * PH03-W03-A-R02 (QA #102 D-01..D-11): the Month / Week grid is ONE ruled panel (radius 12, clip) whose 1 px hairlines
 * are the panel's border colour showing through 1 px gaps between the cells (no doubled borders, no per-cell radius, no
 * page background between cells); the weekday row is the grid's first row (36 px, surface). Chips and day numbers are
 * painted controls (cui canvas: focusable, Enter / Space / click select), so their geometry follows the approved
 * prototype (base.css .cell / .ev / .cell.today) instead of the generic button metrics. */
static cui_color with_a(cui_color c, int a) { c.a = (uint8_t)a; return c; }

/* draw s inside [x, x + w) on one line; an ellipsis replaces what does not fit (UTF-8 safe) */
static void draw_fit(cui_ctx *ui, cui_font f, float size, float x, float y, float w, int rtl, cui_color c, const char *s) {
    char buf[600];
    size_t n = strlen(s), lo = 0, hi;
    cui_text_metrics m = cui_measure_text(ui, f, size, s, -1);
    if (w <= 4.0f) return;
    if (m.width <= w) {
        cui_draw_text(ui, f, size, (cui_vec2){ rtl ? x + w - m.width : x, y }, c, s, -1);
        return;
    }
    if (n > sizeof buf - 4) n = sizeof buf - 4;
    hi = n;
    while (lo < hi) {   /* the longest prefix (on a code point boundary) that fits with the ellipsis */
        size_t mid = (lo + hi + 1) / 2, k = mid;
        while (k > 0 && ((unsigned char)s[k] & 0xC0) == 0x80) k--;
        memcpy(buf, s, k);
        memcpy(buf + k, "\xE2\x80\xA6", 4);
        if (cui_measure_text(ui, f, size, buf, -1).width <= w) lo = mid; else hi = mid - 1;
    }
    while (lo > 0 && ((unsigned char)s[lo] & 0xC0) == 0x80) lo--;
    while (lo > 0 && s[lo - 1] == ' ') lo--;
    memcpy(buf, s, lo);
    memcpy(buf + lo, "\xE2\x80\xA6", 4);
    m = cui_measure_text(ui, f, size, buf, -1);
    cui_draw_text(ui, f, size, (cui_vec2){ rtl ? x + w - m.width : x, y }, c, buf, -1);
}

/* event chip: 3 px kind stripe as the chip's own inline-start edge, elevated fill, radius 6, pad 3 / 6, 12 px text,
 * ellipsis at the full chip width (D-05). Two-line form (the selected-day panel, D-08): title + secondary line. */
typedef struct chip_paint {
    const char *glyph, *trail, *text, *line2;
    cui_color bg, stripe, fg, fg2, icon_c, trail_c, border, focus, hover, accent;
    cui_font font, font2;
    float size;
    int rtl, focused, hovered, attention, two_line, selected;
} chip_paint;

static void paint_chip(cui_ctx *ui, cui_rect r, void *user) {
    chip_paint *p = (chip_paint *)user;
    float rad = p->two_line ? 8.0f : 6.0f, pad = p->two_line ? 10.0f : 6.0f, isz = p->two_line ? 16.0f : 13.0f, x0, x1, ty;
    cui_rect st;
    cui_corners sc;
    cui_draw_rect(ui, r, CUI_CORNERS(rad), p->bg);
    if (p->hovered) cui_draw_rect(ui, r, CUI_CORNERS(rad), p->hover);
    st.y = r.y; st.h = r.h; st.w = 3.0f; st.x = p->rtl ? r.x + r.w - 3.0f : r.x;
    if (p->rtl) { sc.tl = 0; sc.bl = 0; sc.tr = 3; sc.br = 3; } else { sc.tl = 3; sc.bl = 3; sc.tr = 0; sc.br = 0; }
    cui_draw_rect(ui, st, sc, p->stripe);
    if (p->selected) cui_draw_rect_border(ui, r, CUI_CORNERS(rad), with_a(p->bg, 0), p->accent, 1.5f);   /* selected: accent outline */
    if (p->attention) cui_draw_rect_border(ui, r, CUI_CORNERS(rad), with_a(p->bg, 0), p->border, 1.0f);
    if (p->focused) cui_draw_rect_border(ui, r, CUI_CORNERS(rad), with_a(p->bg, 0), p->focus, 2.0f);
    x0 = r.x + 3.0f + pad;
    x1 = r.x + r.w - pad;
    if (p->rtl) { x0 = r.x + pad; x1 = r.x + r.w - 3.0f - pad; }
    ty = p->two_line ? r.y + 8.0f : r.y + (r.h - isz) / 2.0f;
    if (p->glyph) {   /* kind icon at the inline start */
        float ix = p->rtl ? x1 - isz : x0;
        cui_draw_text(ui, CUI_FONT_ICONS, isz, (cui_vec2){ ix, ty }, p->icon_c, p->glyph, -1);
        if (p->rtl) x1 -= isz + 6.0f; else x0 += isz + 6.0f;
    }
    if (p->trail) {   /* sync state at the inline end */
        float tx = p->rtl ? x0 : x1 - 12.0f;
        cui_draw_text(ui, CUI_FONT_ICONS, 12.0f, (cui_vec2){ tx, r.y + (p->two_line ? 9.0f : (r.h - 12.0f) / 2.0f) }, p->trail_c, p->trail, -1);
        if (p->rtl) x0 += 16.0f; else x1 -= 16.0f;
    }
    if (p->two_line) {
        cui_text_metrics m = cui_measure_text(ui, p->font, 13.0f, "Ag", -1);
        draw_fit(ui, p->font, 13.0f, x0, r.y + 7.0f, x1 - x0, p->rtl, p->fg, p->text);
        if (p->line2 && p->line2[0]) draw_fit(ui, p->font2, 12.0f, x0, r.y + 9.0f + m.height, x1 - x0, p->rtl, p->fg2, p->line2);
    } else {
        cui_text_metrics m = cui_measure_text(ui, p->font, p->size, "Ag", -1);
        draw_fit(ui, p->font, p->size, x0, r.y + (r.h - m.height) / 2.0f, x1 - x0, p->rtl, p->fg, p->text);
    }
}

static const char *chip_trail(const bb_cal_entry *x) {
    if (x->refused || x->conflicts || x->blocked) return CUI_ICON_CIRCLE_X;
    return x->pending_ops > 0 ? CUI_ICON_REFRESH_CW : NULL;
}

/* the secondary line of a selected-day card: the stored all-day range, its dependency, its sync state (D-08); time and
 * location do not exist for all-day production entries and are never invented */
static void card_line2(bb_shell *sh, const bb_cal_entry *x, char *out, size_t cap) {
    cal_view *v = V();
    char a[96], b[96], t[BB_TITLE_BUF + 300];
    out[0] = 0;
    if (x->dated && x->all_day) {
        date_label(sh, x->start_day, 0, 0, a, sizeof a);
        if (x->end_day != x->start_day) {
            date_label(sh, x->end_day, 0, 0, b, sizeof b);
            snprintf(t, sizeof t, "%s \xE2\x80\x93 %s \xC2\xB7 %s", a, b, bb_t(sh, "cal2.all_day"));
        } else snprintf(t, sizeof t, "%s", bb_t(sh, "cal2.all_day"));
    } else snprintf(t, sizeof t, "%s %s", bb_t(sh, "cal2.stored_local"), x->local[0] ? x->local : "\xE2\x80\x94");
    bbf_strlcpy(out, t, cap);
    if (x->ndeps > 0) {
        int a2 = bb_cal_find(v->e, v->n, x->deps[0]);
        char nm[BB_TITLE_BUF];
        if (a2 >= 0) entry_name(sh, &v->e[a2], nm, sizeof nm);
        else bbf_strlcpy(nm, bb_t(sh, "cal2.content_unavailable"), sizeof nm);
        snprintf(t, sizeof t, "%s \xC2\xB7 %s %s", out, bb_t(sh, "cal2.depends_on"), nm);
        bbf_strlcpy(out, t, cap);
    }
    if (x->pending_ops > 0) {
        snprintf(t, sizeof t, "%s \xC2\xB7 %s", out, bb_t(sh, "cnt.pending_badge"));
        bbf_strlcpy(out, t, cap);
    }
}

/* form: 0 = list row ("Kind · Name"), 1 = grid chip (name; icon + stripe carry the kind), 2 = selected-day card */
static void chip(bb_shell *sh, const bb_cal_entry *x, int form) {
    cui_ctx *ui = sh->ui;
    cal_view *v = V();
    char lab[BB_TITLE_BUF + 160], nm[BB_TITLE_BUF + 200], shown[BB_TITLE_BUF + 160], l2[BB_TITLE_BUF + 400];
    bool sel = !strcmp(v->sel_id, x->id);
    int attention = x->refused || x->conflicts || x->blocked;
    chip_paint p;
    cui_canvas_opts o;
    cui_canvas_result r;
    cui_id cid;
    char cidstr[48];
    entry_label(sh, x, lab, sizeof lab);
    if (form == 1) entry_name(sh, x, shown, sizeof shown);
    else bbf_strlcpy(shown, lab, sizeof shown);
    memset(&p, 0, sizeof p);
    memset(&o, 0, sizeof o);
    o.focusable = true;
    snprintf(cidstr, sizeof cidstr, "chip-%d", form);
    cui_push_id(ui, x->id);
    cid = cui_make_id(ui, cidstr);
    p.glyph = kind_icon(x->kind);
    p.trail = chip_trail(x);
    p.text = cui_frame_strdup(ui, shown);
    p.two_line = form == 2;
    if (form == 2) { card_line2(sh, x, l2, sizeof l2); p.line2 = cui_frame_strdup(ui, l2); }
    p.bg = bb_c(sh, BB_ROLE_ELEVATED);
    p.accent = bb_c(sh, BB_ROLE_ACCENT);
    p.selected = sel;
    p.stripe = bb_c(sh, kind_role(x->kind));
    p.fg = bb_c(sh, BB_ROLE_TEXT);
    p.fg2 = bb_c(sh, BB_ROLE_TEXT_MUTED);
    p.icon_c = bb_c(sh, BB_ROLE_TEXT_SECONDARY);
    p.trail_c = bb_c(sh, attention ? BB_ROLE_ERROR : BB_ROLE_WARNING);
    p.border = bb_c(sh, BB_ROLE_ERROR);
    p.focus = bb_c(sh, BB_ROLE_FOCUS);
    p.hover = with_a(bb_c(sh, BB_ROLE_TEXT), 15);
    p.font = form == 2 ? sh->f_semibold : sh->f_regular;
    p.font2 = sh->f_regular;
    p.size = 12.0f;
    p.rtl = bb_rtl(sh);
    p.attention = attention;
    p.focused = cui_focus_visible(ui, cid);
    p.hovered = sh->nav_hover == cid;
    r = cui_canvas_ex(ui, cidstr, CUI_FILL, CUI_PX(form == 2 ? 44 : form == 1 ? 22 : 26), paint_chip, &p, sizeof p, &o);
    if (r.hovered) sh->nav_hover_next = cid;   /* the shell's idle-safe hover rule (redraw only on change) */
    snprintf(nm, sizeof nm, "%s %s", bb_t(sh, "cal2.select_entry"), lab);
    bb_a11y(sh, cid, CUI_A11Y_BUTTON, nm, x->id, sel ? CUI_A11Y_SELECTED : 0u);
    if (form == 1 && cui_focused_id(ui) == cid) bb_note_focus(sh, lab);
    cui_pop_id(ui);
    if (r.clicked) {
        bbf_strlcpy(v->sel_id, x->id, sizeof v->sel_id);
        v->warn = 0;
        v->del_confirm = false;
        if (v->sel_day < x->start_day || v->sel_day > x->end_day) v->sel_day = x->start_day;
    }
}

/* PRV-R07: a projected plan slot. form 1 = grid chip (selects it and its day), 2 = selected-day card (opens the exact
 * content), 0 = list row (opens the exact content). Distinct glyph and stripe; the secondary line says what it is. */
static int slot_on_day(const bb_ovw_slot *x, int d) { return V()->show_plan && x->day == d; }
static void slot_chip(bb_shell *sh, const bb_ovw_slot *x, int form) {
    cui_ctx *ui = sh->ui;
    cal_view *v = V();
    const bb_cnt_row *c = &v->items[x->row];
    char cidstr[48], lab[BB_TITLE_BUF + 160], l2[400], nm[BB_TITLE_BUF + 300], key[64];
    bool sel = !strcmp(v->sel_slot, x->content_id) && v->sel_slot_day == x->day;
    chip_paint p;
    cui_canvas_opts o;
    cui_canvas_result r;
    cui_id cid;
    snprintf(lab, sizeof lab, "%s \xC2\xB7 %s", bb_t(sh, "cal2.kind.plan_slot"), c->title);
    snprintf(key, sizeof key, "cnt.stage.%.40s", c->stage);
    snprintf(l2, sizeof l2, "%s \xC2\xB7 %s", bb_t(sh, "cal2.plan_slot_line"), bb_stage_of(c->stage) == BB_STAGE_UNKNOWN ? c->stage : bb_t(sh, key));
    memset(&p, 0, sizeof p);
    memset(&o, 0, sizeof o);
    o.focusable = true;
    snprintf(cidstr, sizeof cidstr, "slot-%d-%d", form, x->day);
    cui_push_id(ui, x->content_id);
    cid = cui_make_id(ui, cidstr);
    p.glyph = CUI_ICON_CALENDAR;
    p.text = cui_frame_strdup(ui, form == 1 ? c->title : form == 2 ? c->title : lab);
    p.two_line = form == 2;
    if (form == 2) p.line2 = cui_frame_strdup(ui, l2);
    p.bg = bb_c(sh, BB_ROLE_ELEVATED);
    p.accent = bb_c(sh, BB_ROLE_ACCENT);
    p.selected = sel;
    p.stripe = bb_c(sh, BB_ROLE_ACCENT_SOFT);
    p.fg = bb_c(sh, BB_ROLE_TEXT);
    p.fg2 = bb_c(sh, BB_ROLE_TEXT_MUTED);
    p.icon_c = bb_c(sh, BB_ROLE_TEXT_SECONDARY);
    p.border = bb_c(sh, BB_ROLE_ERROR);
    p.focus = bb_c(sh, BB_ROLE_FOCUS);
    p.hover = with_a(bb_c(sh, BB_ROLE_TEXT), 15);
    p.font = form == 2 ? sh->f_semibold : sh->f_regular;
    p.font2 = sh->f_regular;
    p.size = 12.0f;
    p.rtl = bb_rtl(sh);
    p.focused = cui_focus_visible(ui, cid);
    p.hovered = sh->nav_hover == cid;
    r = cui_canvas_ex(ui, cidstr, CUI_FILL, CUI_PX(form == 2 ? 44 : form == 1 ? 22 : 26), paint_chip, &p, sizeof p, &o);
    if (r.hovered) sh->nav_hover_next = cid;
    snprintf(nm, sizeof nm, "%s %s", bb_t(sh, form == 1 ? "cal2.select_entry" : "cal2.open_content"), lab);
    bb_a11y(sh, cid, CUI_A11Y_BUTTON, nm, x->content_id, sel ? CUI_A11Y_SELECTED : 0u);
    if (form == 1 && cui_focused_id(ui) == cid) bb_note_focus(sh, lab);
    cui_pop_id(ui);
    if (r.clicked) {
        if (form == 1) {
            bbf_strlcpy(v->sel_slot, x->content_id, sizeof v->sel_slot);
            v->sel_slot_day = x->day;
            v->sel_day = x->day;
        } else open_content(sh, x->content_id);   /* the exact content id; PLAN-04 states its own head */
    }
}

/* day number row: the primary day number (a compact accent pill on Today, D-09) at the inline start and the short
 * secondary date at the inline end (D-10); the whole row is the cell's one "select this day" control */
typedef struct dayhead_paint {
    const char *num, *sec;
    cui_color pill, num_c, on_pill, sec_c, focus, hover;
    cui_font fnum, fsec;
    int today, rtl, focused, hovered;
} dayhead_paint;

static void paint_dayhead(cui_ctx *ui, cui_rect r, void *user) {
    dayhead_paint *p = (dayhead_paint *)user;
    cui_text_metrics mn = cui_measure_text(ui, p->fnum, 13.0f, p->num, -1);
    cui_text_metrics ms = cui_measure_text(ui, p->fsec, 11.0f, p->sec, -1);
    float pw = mn.width + (p->today ? 12.0f : 0.0f), px = p->rtl ? r.x + r.w - pw : r.x;
    cui_rect pr = { px, r.y + (r.h - 20.0f) / 2.0f, pw, 20.0f };
    if (p->hovered && !p->today) {
        cui_rect hr = { p->rtl ? px - 4.0f : px - 4.0f, pr.y, pw + 8.0f, 20.0f };
        cui_draw_rect(ui, hr, CUI_CORNERS(6), p->hover);
    }
    if (p->today) cui_draw_rect(ui, pr, CUI_CORNERS(6), p->pill);
    cui_draw_text(ui, p->fnum, 13.0f, (cui_vec2){ px + (p->today ? 6.0f : 0.0f), pr.y + (20.0f - mn.height) / 2.0f },
                  p->today ? p->on_pill : p->num_c, p->num, -1);
    if (p->sec && p->sec[0]) {
        float sx = p->rtl ? r.x : r.x + r.w - ms.width;
        if (r.w - pw - 6.0f >= ms.width)
            cui_draw_text(ui, p->fsec, 11.0f, (cui_vec2){ sx, pr.y + (20.0f - ms.height) / 2.0f + 1.0f }, p->sec_c, p->sec, -1);
    }
    if (p->focused) cui_draw_rect_border(ui, (cui_rect){ r.x - 2, r.y, r.w + 4, r.h }, CUI_CORNERS(5), with_a(p->pill, 0), p->focus, 2.0f);
}

/* D-10 short secondary date: EN "9 Aza" (Jalali) / "9 Dec" (Gregorian); FA the day number only, with the month on the
 * 1st of the secondary month ("1 دی") */
static void secondary_short(bb_shell *sh, int days, char *out, size_t cap) {
    char raw[96];
    bb_date g = bb_civil_from_days(days);
    int jy, jm, jd, d, m, jal = !sh->st->calendar_jalali;
    bb_to_jalali(g.y, g.m, g.d, &jy, &jm, &jd);
    d = jal ? jd : g.d;
    m = jal ? jm : g.m;
    if (sh->st->locale == BBF_LOCALE_FA) {
        if (d == 1) snprintf(raw, sizeof raw, "%d %s", d, jal ? jmn(sh, m) : gms(sh, m));
        else snprintf(raw, sizeof raw, "%d", d);
    } else snprintf(raw, sizeof raw, "%d %s", d, jal ? jms(sh, m) : gms(sh, m));
    (void)jy;
    num(sh, raw, out, cap);
}

static void day_cell(bb_shell *sh, int d, int in_period, float h) {
    cui_ctx *ui = sh->ui;
    cal_view *v = V();
    char id[48], a[48], b[96], al[BB_DAY_HEADING], nm[BB_DAY_HEADING + 64];
    bb_date g = bb_civil_from_days(d);
    int jy, jm, jd, i, shown = 0, more = 0, total = 0, fit, is_today = d == v->today, sel = d == v->sel_day;
    dayhead_paint p;
    cui_canvas_opts o;
    cui_canvas_result r;
    cui_id hid;
    bb_to_jalali(g.y, g.m, g.d, &jy, &jm, &jd);
    snprintf(id, sizeof id, "%d", sh->st->calendar_jalali ? jd : g.d);
    num(sh, id, a, sizeof a);
    secondary_short(sh, d, b, sizeof b);
    day_heading(sh, d, al, sizeof al);
    snprintf(nm, sizeof nm, "%s%s%s", al, is_today ? " \xC2\xB7 " : "", is_today ? bb_t(sh, "cal2.today") : "");
    snprintf(id, sizeof id, "cal-day-%d", d);
    cui_push_id(ui, id);
    /* a cell: surface (out-of-period: background), radius 0; the selected day is an inset 1.5 px accent outline */
    cui_column(ui, .width = CUI_GROW(1), .min_width = 40, .height = CUI_PX(h), .pad = 6, .gap = 4, .clip = true,
               .border = sel ? 1.5f : 0.0f, .border_color = bb_c(sh, BB_ROLE_ACCENT),
               .bg = bb_c(sh, in_period ? BB_ROLE_SURFACE : BB_ROLE_BACKGROUND)) {
        memset(&p, 0, sizeof p);
        memset(&o, 0, sizeof o);
        o.focusable = true;
        hid = cui_make_id(ui, "head");
        p.num = cui_frame_strdup(ui, a);
        p.sec = cui_frame_strdup(ui, b);
        p.pill = bb_c(sh, BB_ROLE_ACCENT);
        p.on_pill = bb_c(sh, BB_ROLE_ON_ACCENT);
        p.num_c = bb_c(sh, in_period ? BB_ROLE_TEXT : BB_ROLE_TEXT_MUTED);
        p.sec_c = bb_c(sh, BB_ROLE_TEXT_MUTED);
        p.focus = bb_c(sh, BB_ROLE_FOCUS);
        p.hover = with_a(bb_c(sh, BB_ROLE_TEXT), 15);
        p.fnum = sh->f_semibold;
        p.fsec = sh->f_regular;
        p.today = is_today;
        p.rtl = bb_rtl(sh);
        p.focused = cui_focus_visible(ui, hid);
        p.hovered = sh->nav_hover == hid;
        r = cui_canvas_ex(ui, "head", CUI_FILL, CUI_PX(20), paint_dayhead, &p, sizeof p, &o);
        if (r.hovered) sh->nav_hover_next = hid;
        bb_a11y(sh, hid, CUI_A11Y_BUTTON, nm, sel ? "selected" : "", sel ? CUI_A11Y_SELECTED : 0u);
        if (cui_focused_id(ui) == hid) bb_note_focus(sh, nm);
        /* chips that fit the cell; when some do not, one line says how many more (never clipped half-way) */
        for (i = 0; i < v->n; i++) if (on_day(&v->e[i], d)) total++;
        for (i = 0; i < v->nslots; i++) if (slot_on_day(&v->slots[i], d)) total++;
        fit = (int)((h - 12.0f - 20.0f) / 26.0f);
        if (total > fit) fit = (int)((h - 12.0f - 20.0f - 18.0f) / 26.0f);
        if (fit < 0) fit = 0;
        for (i = 0; i < v->n; i++) {
            if (!on_day(&v->e[i], d)) continue;
            if (shown < fit) { chip(sh, &v->e[i], 1); shown++; }
            else more++;
        }
        for (i = 0; i < v->nslots; i++) {
            if (!slot_on_day(&v->slots[i], d)) continue;
            if (shown < fit) { slot_chip(sh, &v->slots[i], 1); shown++; }
            else more++;
        }
        if (more) {
            char m[48], ml[64];
            snprintf(m, sizeof m, "+%d %s", more, bb_t(sh, "cal2.more"));
            num(sh, m, ml, sizeof ml);
            cui_text(ui, ml, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
        }
    }
    cui_pop_id(ui);
    if (r.clicked) v->sel_day = d;   /* the selected entry stays selected: "Move to <day>" uses the day */
}

static void weekday_row(bb_shell *sh, int first) {
    cui_ctx *ui = sh->ui;
    int i;
    cui_row(ui, .width = CUI_FILL, .gap = 1, .id = "cal-weekdays") {
        for (i = 0; i < 7; i++)
            cui_row(ui, .width = CUI_GROW(1), .min_width = 40, .height = CUI_PX(36), .pad_x = 10, .align = CUI_ALIGN_CENTER,
                    .justify = CUI_JUSTIFY_START, .bg = bb_c(sh, BB_ROLE_SURFACE), .clip = true) {
                cui_text(ui, wd_short(sh, first + i), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .nowrap = true);
            }
    }
}

/* the one ruled panel (D-01 / D-02): border 1, radius 12, clip; the border colour fills the 1 px gaps */
#define GRID_PANEL(sh, idstr) cui_column(ui, .width = CUI_FILL, .gap = 1, .radius = 12, .clip = true, .border = 1, \
                                         .border_color = bb_c(sh, BB_ROLE_BORDER), .bg = bb_c(sh, BB_ROLE_BORDER), .id = idstr)

static int month_rows(bb_shell *sh, int *first_out, int *start_out, int *len_out) {
    int first, len, start;
    period_v(sh, BB_CALV_MONTH, &first, &len);
    start = bb_week_first_day(first, sh->st->locale);
    if (first_out) *first_out = first;
    if (start_out) *start_out = start;
    if (len_out) *len_out = len;
    return (first - start + len + 6) / 7;
}

static void month_grid(bb_shell *sh, float avail_h) {
    cui_ctx *ui = sh->ui;
    int first, len, start, rows = month_rows(sh, &first, &start, &len), r, c;
    float h = (avail_h - 2.0f - 36.0f - (float)rows) / (float)rows;
    if (h < 72.0f) h = 72.0f;
    V()->lay_cell_h = h;
    GRID_PANEL(sh, "cal-month") {
        weekday_row(sh, start);
        for (r = 0; r < rows; r++)
            cui_row(ui, .width = CUI_FILL, .gap = 1) {
                for (c = 0; c < 7; c++) {
                    int d = start + r * 7 + c;
                    day_cell(sh, d, d >= first && d < first + len, h);
                }
            }
    }
}

static void week_grid(bb_shell *sh, float avail_h) {
    cui_ctx *ui = sh->ui;
    int first, len, c;
    float h = avail_h - 2.0f - 36.0f - 1.0f;
    if (h < 260.0f) h = 260.0f;
    V()->lay_cell_h = h;
    period(sh, &first, &len);
    GRID_PANEL(sh, "cal-week") {
        weekday_row(sh, first);
        cui_row(ui, .width = CUI_FILL, .gap = 1) {
            for (c = 0; c < 7; c++) day_cell(sh, first + c, 1, h);
        }
    }
}

static void list_view(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    cal_view *v = V();
    int first, len, d, i, any = 0;
    period(sh, &first, &len);
    cui_column(ui, .width = CUI_FILL, .gap = 0, .radius = 12, .clip = true, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER),
               .bg = bb_c(sh, BB_ROLE_SURFACE), .id = "cal-list") {
        for (d = first; d < first + len; d++) {
            int has = 0;
            for (i = 0; i < v->n && !has; i++) has = on_day(&v->e[i], d) && (v->e[i].start_day == d || (d == first && v->e[i].start_day < first));
            for (i = 0; i < v->nslots && !has; i++) has = slot_on_day(&v->slots[i], d);
            if (!has) continue;
            if (any) cui_separator(ui);
            any = 1;
            cui_row(ui, .width = CUI_FILL, .gap = 14, .pad = 12, .align = CUI_ALIGN_START) {
                char hd[BB_DAY_HEADING];
                day_heading(sh, d, hd, sizeof hd);
                cui_text(ui, hd, .font = sh->f_medium, .size = 13, .color = bb_c(sh, d == v->today ? BB_ROLE_ACCENT : BB_ROLE_TEXT),
                         .width = CUI_PX(190));
                cui_column(ui, .width = CUI_FILL, .gap = 4) {
                    for (i = 0; i < v->n; i++)
                        if (on_day(&v->e[i], d) && (v->e[i].start_day == d || (d == first && v->e[i].start_day < first))) chip(sh, &v->e[i], 0);
                    for (i = 0; i < v->nslots; i++) if (slot_on_day(&v->slots[i], d)) slot_chip(sh, &v->slots[i], 0);
                }
            }
        }
        if (!any)
            cui_box(ui, .width = CUI_FILL, .pad = 16) {
                cui_empty_state(ui, bb_t(sh, "cal2.period_empty"), .icon = CUI_ICON_CALENDAR, .description = bb_t(sh, "cal2.period_empty_body"));
            }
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
                        request_move(v->warn_start, 1);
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
                request_move(x->start_day - 1, 0);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cal2.earlier"), can ? "" : why, can ? 0u : CUI_A11Y_DISABLED);
            if (cui_button(ui, bb_t(sh, "cal2.later"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon_right = CUI_ICON_CHEVRON_RIGHT,
                           .disabled = !can, .tooltip = can ? NULL : why))
                request_move(x->start_day + 1, 0);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cal2.later"), can ? "" : why, can ? 0u : CUI_A11Y_DISABLED);
            date_label(sh, v->sel_day, 0, 0, dl, sizeof dl);
            snprintf(ms, sizeof ms, "%s %s", bb_t(sh, "cal2.move_to"), dl);
            if (cui_button(ui, ms, .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_MOVE, .disabled = !can || !other_day,
                           .tooltip = can ? (other_day ? NULL : bb_t(sh, "cal2.move_to_why")) : why))
                request_move(v->sel_day, 0);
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
                        request_delete();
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
                request_create(k_create_kind[v->c_kind], cid, v->sel_day, v->c_days + 1, dep);
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cal2.create"), "", 0u);
            if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) v->create_open = false;
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.cancel"), "", 0u);
        }
    }
    bbf_free(items);
    bbf_free(deps);
}

/* Show (D-07): checkbox -> colour dot -> label -> count, in the approved order Publication, Filming, Editing deadlines,
 * Approvals, (Other, only while such entries exist), Occasions (unavailable: no data pack, said so). */
static void show_row(bb_shell *sh, int k, int count, int on_off_enabled) {
    cui_ctx *ui = sh->ui;
    cal_view *v = V();
    static const char *const keys[BB_CALK_COUNT] = { "cal2.show.filming", "cal2.show.editing", "cal2.show.approval",
                                                     "cal2.show.publication", "cal2.show.custom" };
    char n[16], nl[32];
    snprintf(n, sizeof n, "%d", count);
    num(sh, n, nl, sizeof nl);
    cui_push_id(ui, kind_key(k));
    cui_row(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = 8) {
        cui_checkbox(ui, "", &v->show[k], .disabled = !on_off_enabled);
        bb_a11y(sh, 0, CUI_A11Y_CHECKBOX, bb_t(sh, keys[k]), v->show[k] ? "on" : "off", v->show[k] ? CUI_A11Y_CHECKED : 0u);
        cui_box(ui, .width = CUI_PX(8), .height = CUI_PX(8), .radius = 2, .bg = bb_c(sh, kind_role(k))) {}
        cui_text(ui, bb_t(sh, keys[k]), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true);
        cui_spacer(ui);
        cui_text(ui, nl, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .tabular = true);
    }
    cui_pop_id(ui);
}

/* "Mon 7 Dec · 16 Azar" (D-08): short weekday, primary day + month, secondary day + month */
static void day_heading_short(bb_shell *sh, int days, char *out, size_t cap) {
    char raw[200];
    bb_date g = bb_civil_from_days(days);
    int jy, jm, jd;
    bb_to_jalali(g.y, g.m, g.d, &jy, &jm, &jd);
    (void)jy;
    if (sh->st->calendar_jalali)
        snprintf(raw, sizeof raw, "%s %d %s \xC2\xB7 %d %s", wd_short(sh, days), jd, jmn(sh, jm), g.d, gms(sh, g.m));
    else snprintf(raw, sizeof raw, "%s %d %s \xC2\xB7 %d %s", wd_short(sh, days), g.d, gms(sh, g.m), jd, jmn(sh, jm));
    num(sh, raw, out, cap);
}

static void side_panel(bb_shell *sh, float w) {
    cui_ctx *ui = sh->ui;
    cal_view *v = V();
    static const int order[] = { BB_CALK_PUBLICATION, BB_CALK_FILMING, BB_CALK_EDITING, BB_CALK_APPROVAL, BB_CALK_CUSTOM };
    int i, k, cnt[BB_CALK_COUNT], sel = bb_cal_find(v->e, v->n, v->sel_id);
    char hd[BB_DAY_HEADING];
    memset(cnt, 0, sizeof cnt);
    for (i = 0; i < v->n; i++) if (!v->e[i].deleted && v->e[i].dated) cnt[v->e[i].kind]++;
    cui_column(ui, .width = w > 0 ? CUI_PX(w) : CUI_FILL, .gap = 12, .id = "cal-side") {
        /* selected day: short heading, entries as two-line cards (D-08) */
        cui_column(ui, .width = CUI_FILL, .gap = 8, .pad = 16, .radius = 12, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER),
                   .bg = bb_c(sh, BB_ROLE_SURFACE), .id = "cal-day-panel") {
            int any = 0;
            char a11[BB_DAY_HEADING + 80], full[BB_DAY_HEADING];
            day_heading_short(sh, v->sel_day, hd, sizeof hd);
            cui_text(ui, hd, .font = sh->f_semibold, .size = 16, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
            day_heading(sh, v->sel_day, full, sizeof full);   /* the full date stays in the accessible name */
            snprintf(a11, sizeof a11, "%s%s%s", full, v->sel_day == v->today ? " \xC2\xB7 " : "", v->sel_day == v->today ? bb_t(sh, "cal2.today") : "");
            bb_a11y(sh, 0, CUI_A11Y_TEXT, a11, "", 0u);
            for (i = 0; i < v->n; i++) if (on_day(&v->e[i], v->sel_day)) { chip(sh, &v->e[i], 2); any = 1; }
            for (i = 0; i < v->nslots; i++) if (slot_on_day(&v->slots[i], v->sel_day)) { slot_chip(sh, &v->slots[i], 2); any = 1; }
            if (v->sel_slot[0] && v->sel_slot_day == v->sel_day) bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "cal2.plan_slot_note"));
            if (!any) cui_text(ui, bb_t(sh, "cal2.day_empty"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            if (writable()) {
                if (!v->create_open && cui_button(ui, bb_t(sh, "cal2.add_entry"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_PLUS))
                    v->create_open = true;
                if (!v->create_open) bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cal2.add_entry"), "", 0u);
            }
            if (v->create_open && writable()) create_panel(sh);
            if (sel >= 0) inspector(sh, &v->e[sel]);
        }
        cui_column(ui, .width = CUI_FILL, .gap = 8, .pad = 16, .radius = 12, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER),
                   .bg = bb_c(sh, BB_ROLE_SURFACE), .id = "cal-show") {
            cui_text(ui, bb_t(sh, "cal2.show"), .font = sh->f_semibold, .size = 16, .color = bb_c(sh, BB_ROLE_TEXT));
            for (i = 0; i < (int)(sizeof order / sizeof order[0]); i++) {
                k = order[i];
                if (k == BB_CALK_CUSTOM && cnt[k] == 0 && v->show[k]) continue;   /* "Other" only while such entries exist */
                show_row(sh, k, cnt[k], 1);
            }
            {   /* PRV-R07: applied plan slots (read-only projection of PLAN-03) */
                char n[16], nl[32];
                snprintf(n, sizeof n, "%d", v->nslots);
                num(sh, n, nl, sizeof nl);
                cui_push_id(ui, "plan-slots");
                cui_row(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = 8) {
                    cui_checkbox(ui, "", &v->show_plan, .disabled = false);
                    bb_a11y(sh, 0, CUI_A11Y_CHECKBOX, bb_t(sh, "cal2.show.plan_slot"), v->show_plan ? "on" : "off", v->show_plan ? CUI_A11Y_CHECKED : 0u);
                    cui_box(ui, .width = CUI_PX(8), .height = CUI_PX(8), .radius = 2, .bg = bb_c(sh, BB_ROLE_ACCENT_SOFT)) {}
                    cui_text(ui, bb_t(sh, "cal2.show.plan_slot"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true);
                    cui_spacer(ui);
                    cui_text(ui, nl, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .tabular = true);
                }
                cui_pop_id(ui);
                if (v->slots_rc != BBF_OK && v->slots_rc != BBF_E_UNAVAILABLE) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "cal2.plan_read_failed"));
                if (v->sst.archived > 0) {
                    char a[200], al[240];
                    snprintf(a, sizeof a, "%s: %d", bb_t(sh, "cal2.plan_hidden_archived"), v->sst.archived);
                    num(sh, a, al, sizeof al);
                    cui_text(ui, al, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
                }
            }
            cui_row(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = 8) {
                bool off = false;
                cui_checkbox(ui, "", &off, .disabled = true);
                bb_a11y(sh, 0, CUI_A11Y_CHECKBOX, bb_t(sh, "cal2.occasions"), bb_t(sh, "cal2.occasions_why"), CUI_A11Y_DISABLED);
                cui_box(ui, .width = CUI_PX(8), .height = CUI_PX(8), .radius = 2, .border = 1, .border_color = bb_c(sh, BB_ROLE_TEXT_MUTED)) {}
                cui_text(ui, bb_t(sh, "cal2.occasions"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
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
        cui_column(ui, .width = CUI_FILL, .gap = 8, .pad = 16, .radius = 12, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER),
                   .bg = bb_c(sh, BB_ROLE_SURFACE), .id = "cal-cadence") {
            cui_text(ui, bb_t(sh, "cal2.cadence"), .font = sh->f_semibold, .size = 16, .color = bb_c(sh, BB_ROLE_TEXT));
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

/* D-03: the page controls live in the shell's sub-nav row, end-aligned, in the approved order
 * [Month Week List] [Gregorian Jalali] [< Today >]. Called by the shell's sub-nav end slot (bb_shell.c tab_rail). The
 * view switch records the user's choice (v->view); a window too small for Month never changes that choice (D-06). */
void bb_calendar_subnav(bb_shell *sh, int screen) {
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    cal_view *v = V();
    const char *views[BB_CALV_COUNT], *cals[2];
    int ci, cb;
    if (screen != bb_router_find_id("PLAN-02") || !s->available) return;
    if (v->today < -900000) { v->today = today_days(); v->sel_day = v->today; }
    cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER, .id = "cal-toolbar") {
        views[0] = bb_t(sh, "cal2.month");
        views[1] = bb_t(sh, "cal2.week");
        views[2] = bb_t(sh, "cal2.list");
        cui_segmented(ui, "cal-view", views, BB_CALV_COUNT, &v->view, .size = CUI_SIZE_SM);
        bb_a11y(sh, 0, CUI_A11Y_TAB, bb_t(sh, "cal2.view"), views[v->view], 0u);
        ci = bb_ui_state_calseg_index(sh->st);
        cals[BB_CALSEG_GREGORIAN] = bb_t(sh, bb_calseg_label_key[BB_CALSEG_GREGORIAN]);   /* CAL-06-F2: same order */
        cals[BB_CALSEG_JALALI] = bb_t(sh, bb_calseg_label_key[BB_CALSEG_JALALI]);         /* as Settings > Calendar */
        cb = ci;
        cui_segmented(ui, "cal-system", cals, BB_CALSEG_COUNT, &ci, .size = CUI_SIZE_SM);
        bb_a11y(sh, 0, CUI_A11Y_TAB, bb_t(sh, "set.calendar"), cals[ci], 0u);
        if (ci != cb) bb_ui_state_set_calendar(sh->st, ci == BB_CALSEG_JALALI);   /* the existing ui.calendar setting */
        cui_row(ui, .gap = 4, .align = CUI_ALIGN_CENTER) {
            int ev = v->eff_view;
            if (bb_icon_btn(sh, "cal-prev", bb_dir_icon(sh, BB_SEM_PREVIOUS), bb_t(sh, "cal2.previous"), NULL, false, false)) {
                int first, len;
                period_v(sh, ev, &first, &len);
                v->sel_day = ev == BB_CALV_WEEK ? v->sel_day - 7 : first - 1;
                if (ev != BB_CALV_WEEK) { period_v(sh, ev, &first, &len); v->sel_day = first; }
            }
            if (cui_button(ui, bb_t(sh, "cal2.today"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) { v->today = today_days(); v->sel_day = v->today; }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cal2.today"), "", 0u);
            if (bb_icon_btn(sh, "cal-next", bb_dir_icon(sh, BB_SEM_NEXT), bb_t(sh, "cal2.next"), NULL, false, false)) {
                int first, len;
                period_v(sh, ev, &first, &len);
                v->sel_day = ev == BB_CALV_WEEK ? v->sel_day + 7 : first + len;
            }
        }
    }
}

/* D-04 / D-06: the room the grid really has, from the latest layout of the body (window points), and the view that
 * fits it. Month needs day cells of at least 120 x 96 (PLAN-02 minimum-size behaviour); below that Week is shown when
 * its columns keep 84 px, else List. The user's choice (v->view) is never rewritten. */
#define CAL_MONTH_MIN_W 120.0f
#define CAL_MONTH_MIN_H 96.0f
#define CAL_WEEK_MIN_W 84.0f
#define CAL_SIDE_GAP 14.0f
static float side_width(bb_shell *sh, float body_w) { (void)sh; return body_w >= 1240.0f ? 320.0f : 290.0f; }

static int fit_view(bb_shell *sh, int want, float grid_w, float avail_h, int *reason) {
    float cw = (grid_w - 2.0f - 6.0f) / 7.0f;
    *reason = 0;
    if (want == BB_CALV_LIST) return want;
    if (want == BB_CALV_MONTH) {
        int rows = month_rows(sh, NULL, NULL, NULL);
        float ch = (avail_h - 2.0f - 36.0f - (float)rows) / (float)rows;
        if (cw >= CAL_MONTH_MIN_W && ch >= CAL_MONTH_MIN_H) return want;
        *reason = 1;
        if (cw >= CAL_WEEK_MIN_W) return BB_CALV_WEEK;
        *reason = 2;
        return BB_CALV_LIST;
    }
    if (cw >= CAL_WEEK_MIN_W) return want;
    *reason = 2;
    return BB_CALV_LIST;
}

void bb_view_calendar(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    cal_view *v = V();
    float avail_h, side_w, body_w, grid_w, vh;
    int wide, reason;
    cui_rect br;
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
    if (v->rc != BBF_OK) {
        bb_panel_begin_id(sh, "cal-error", bb_t(sh, "cal2.list_failed"), "circle-x");
        bb_status_line(sh, "circle-x", BB_ROLE_ERROR, v->err);
        if (cui_button(ui, bb_t(sh, "common.retry"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) load(sh, s);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.retry"), "", 0u);
        bb_panel_end(sh);
        return;
    }
    /* room: the body's latest layout (first frame: the window less the shell's header, sub-nav and sidebar) */
    vh = cui_viewport_size(ui).y;
    if (vh <= 0.0f) vh = (float)sh->height;
    br = cui_get_rect(ui, cui_make_id(ui, "cal-body"));
    v->lay_main = cui_get_rect(ui, cui_make_id(ui, "cal-main"));
    v->lay_side = cui_get_rect(ui, cui_make_id(ui, "cal-side"));
    body_w = br.w > 0.0f ? br.w : (float)sh->width - (sh->st->sidebar_collapsed ? 68.0f : 252.0f) - 52.0f - (sh->dock_open ? 341.0f : 0.0f);
    avail_h = vh - (br.h > 0.0f ? br.y : 128.0f) - 20.0f;
    if (avail_h < 300.0f) avail_h = 300.0f;
    wide = body_w >= 900.0f;
    side_w = side_width(sh, body_w);
    grid_w = wide ? body_w - side_w - CAL_SIDE_GAP : body_w;
    v->eff_view = fit_view(sh, v->view, grid_w, avail_h, &reason);
    v->lay_cell_w = (grid_w - 8.0f) / 7.0f;
    v->auto_reason = reason;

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
    if (v->auto_reason)   /* truthful: what is shown, why, and that the choice is kept */
        bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED,
                       bb_t(sh, v->auto_reason == 1 ? "cal2.auto_week" : v->view == BB_CALV_MONTH ? "cal2.auto_list" : "cal2.auto_list_week"));
    if (v->n == 0 && v->nslots == 0)
        cui_empty_state(ui, bb_t(sh, "cal2.empty"), .icon = CUI_ICON_CALENDAR,
                        .description = bb_t(sh, writable() ? "cal2.empty_body" : "cal2.empty_body_ro"));
    cui_box_begin(ui, &(cui_box){ .id = "cal-body", .width = CUI_FILL, .gap = wide ? CAL_SIDE_GAP : 16.0f, .align = CUI_ALIGN_START,
                                  .dir = wide ? CUI_ROW : CUI_COLUMN });
    cui_column(ui, .width = CUI_FILL, .gap = 8, .id = "cal-main") {
        if (v->eff_view == BB_CALV_MONTH) month_grid(sh, avail_h);
        else if (v->eff_view == BB_CALV_WEEK) week_grid(sh, avail_h);
        else list_view(sh);
    }
    side_panel(sh, wide ? side_w : 0.0f);
    cui_box_end(ui);
    cal_run_request(sh);   /* R01 lifetime boundary: no row pointer of this frame is used after this point */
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
int bb_cal_t_slots(void) { return V()->loaded && V()->slots_rc == BBF_OK ? V()->nslots : -1; }
int bb_cal_t_slot(int i, char cid[37], int *day) {
    cal_view *v = V();
    if (!v->loaded || i < 0 || i >= v->nslots) return BBF_E_NOT_FOUND;
    if (cid) bbf_strlcpy(cid, v->slots[i].content_id, 37);
    if (day) *day = v->slots[i].day;
    return BBF_OK;
}
void bb_cal_t_slot_stats(int *archived, int *missing, int *duplicate, int *covered) {
    cal_view *v = V();
    if (archived) *archived = v->sst.archived;
    if (missing) *missing = v->sst.missing;
    if (duplicate) *duplicate = v->sst.duplicate;
    if (covered) *covered = v->sst.covered;
}
int bb_cal_t_open_slot(bb_shell *sh, const char *cid) {
    cal_view *v = V();
    int i;
    for (i = 0; i < v->nslots; i++) if (!strcmp(v->slots[i].content_id, cid)) { open_content(sh, cid); return BBF_OK; }
    return BBF_E_NOT_FOUND;
}
int bb_cal_t_warning(void) { return V()->warn; }
int bb_cal_t_writable(void) { return writable(); }
const char *bb_cal_t_message(void) { return V()->msg; }
int bb_cal_t_loading(void) { return (int)V()->loads_shown; }
int bb_cal_t_view_chosen(void) { return V()->view; }
int bb_cal_t_view_shown(void) { return V()->eff_view; }
int bb_cal_t_auto_reason(void) { return V()->auto_reason; }
unsigned bb_cal_t_requests_run(void) { return V()->reqs_run; }
void bb_cal_t_layout(cui_rect *main_r, cui_rect *side_r, float *cell_w, float *cell_h) {
    cal_view *v = V();
    if (main_r) *main_r = v->lay_main;
    if (side_r) *side_r = v->lay_side;
    if (cell_w) *cell_w = v->lay_cell_w;
    if (cell_h) *cell_h = v->lay_cell_h;
}
