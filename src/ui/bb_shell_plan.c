/* PH03-W06-I01 PLAN-03 Plan Builder (work/plan; owner: B-UI) on the canonical model of the OPEN workspace, after the
 * owner-approved layout docs/design/layouts/PLAN-03-Plan-Builder-Review.png (left: Horizon, Publishing days, Blocked
 * dates; centre: Proposed changes grouped by week; right: approval + one explicit "Apply plan", then Pillar mix and
 * "Why these changes", which are kept in place and state that this build has no data for them).
 *
 *  - Manual plan construction (no Agent): one slot per publishing day of the horizon, never on a blocked date (typed
 *    blocked dates, OD-PL-03); each new slot gets an editable draft title. Nothing is written until the user applies
 *    or saves.
 *  - Preview diff against the board and the stored plan: New (will be created as Planned), Unchanged (the stored plan's
 *    item is live on the board), Conflict with its reason (a stored item on a blocked date, a stored item whose content
 *    is gone, a title already on the board, an invalid title). Nothing existing is ever replaced or moved.
 *  - "Apply plan" is ONE application: bb_plan_apply -> bbf_content_create_staged_batch (engineering candidate N-14):
 *    every precondition (authority, every head the preview read with rev AND sha256, the stored plan's exact base, the
 *    plan approval when reused) is checked before any write, all selected items are created through the per-item
 *    staged path (draft + planned) and the plan record gets the new items, in one storage transaction; a refusal writes
 *    nothing, the preview is re-read and the reason is shown. Success lists the created ids; each opens PLAN-04 by its
 *    exact UUID.
 *  - I02 preview consistency: the board rows, the stored plan and the board digest come from ONE storage read snapshot
 *    (bb_plan_snapshot_load -> bbf_board_snapshot_json); Apply passes that digest and storage recomputes it under the
 *    write lock (any content / plan head created, changed or deleted since -> stale_base, nothing written). A board above
 *    10 000 records is its own state (board_too_large): Apply is disabled and refused, nothing is omitted.
 *  - Exact local plan approval (OD-PL-02): of the stored plan revision, unlinked only; applying an unchanged approved
 *    plan reuses that exact approval (re-checked inside the transaction). The approval covers the plan SETTINGS of that
 *    revision only: typed draft titles and the row selection are never part of it, and the panel says so (I02).
 *    Linked: unavailable until W-5 (OD-PL-04).
 *  - Time zone (OD-PL-01): the system zone (Windows ICU), validated; without one nothing is written.
 *  - Writes run once at the frame boundary (after drawing), never while a row pointer of the frame is held. */
#include "bb_shell_plan.h"
#include "bb_plan.h"
#include "bb_content.h"
#include "bb_content_policy.h"
#include "bb_calendar.h"
#include "bb_services.h"
#include "bb_ui_kit.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

#if defined(__GNUC__)
__attribute__((format(printf, 3, 4)))
#endif
static void pb_fmt(char *out, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!out || !cap) return;
    va_start(ap, fmt);
    (void)vsnprintf(out, cap, fmt, ap);
    va_end(ap);
}
/* a localized template with up to two "%s" (never handed to printf) */
static void tpl2(char *out, size_t cap, const char *tpl, const char *a, const char *b) {
    size_t n = 0;
    int k = 0;
    if (!out || !cap) return;
    while (tpl && *tpl && n + 1 < cap) {
        if (tpl[0] == '%' && tpl[1] == 's' && k < 2) {
            const char *x = k++ ? b : a;
            while (x && *x && n + 1 < cap) out[n++] = *x++;
            tpl += 2;
        } else out[n++] = *tpl++;
    }
    while (n > 0 && n + 1 >= cap && ((unsigned char)out[n - 1] & 0xC0) == 0x80) n--;
    if (n > 0 && n + 1 >= cap && ((unsigned char)out[n - 1] & 0xC0) == 0xC0) n--;
    out[n] = 0;
}

#define PB_TITLES 128
#define PB_SELOV 128
enum { PB_ACT_NONE = 0, PB_ACT_APPLY, PB_ACT_SAVE, PB_ACT_APPROVE, PB_ACT_ADD_BLOCK, PB_ACT_DEL_BLOCK, PB_ACT_OPEN, PB_ACT_RETRY };

typedef struct pb_title { int slot; int user; /* typed by the user */ char t[BB_TITLE_BUF]; } pb_title;
typedef struct pb_view {
    int init;
    uint64_t gen;
    char ws[37], brand[37];
    int loaded, rc, frame;
    char err[400];
    bb_authz authz;
    char link_state[24];
    bb_cnt_row *board;
    int nboard;
    bb_plan_head head;
    char digest[65];                 /* I02: board digest of the snapshot board + head were read from */
    long long heads;
    int too_large;                   /* the snapshot refused board_too_large: nothing is shown as applicable */
    int compat_rc;                   /* I03 AC-2: bb_plan_emit_check of the open workspace (BBF_OK: the plan may be written) */
    char compat_ver[32];             /* the linked server's advertised blueberry.domain ("" unknown) */
    bb_plan_approval_view appr;
    char zone[BB_PLAN_ZONE_BUF], zone_why[32];
    int zone_rc;
    /* the edited settings (the stored plan's when one exists) */
    bb_plan_settings set;
    int set_init;
    char start_txt[24], end_txt[24], date_err[160];
    /* blocked-date form */
    char b_start[24], b_end[24], b_note[BB_PLAN_NOTE_BUF], b_err[200];
    int b_kind;
    /* draft titles per slot, selection overrides per slot */
    pb_title titles[PB_TITLES];
    int ntitles;
    struct { int slot, sel; } selov[PB_SELOV];
    int nselov;
    bb_plan_row *rows;
    int nrows, skipped;
    /* result of the last application */
    char created[BB_PLAN_APPLY_MAX][37];
    char created_title[BB_PLAN_APPLY_MAX][128];
    int ncreated;
    char msg[600], refusal[48];
    int msg_role;
    /* the message is kept as its parts and composed in the current language on every frame */
    char msg_key[48], msg_a[200], msg_b[64];
    int msg_amode;
    int pend, pend_arg;
    unsigned applies, refusals, saves, approvals;   /* tests */
} pb_view;

static pb_view g_pb;
static pb_view *V(void) {
    if (!g_pb.init) { memset(&g_pb, 0, sizeof g_pb); g_pb.init = 1; }
    return &g_pb;
}
static void drop(pb_view *v) {
    bbf_free(v->board);
    v->board = NULL;
    v->nboard = 0;
    bbf_free(v->rows);
    v->rows = NULL;
    v->nrows = 0;
    bb_plan_head_free(&v->head);
}

/* ---------------------------------------------------------------- text helpers */
static void num(bb_shell *sh, const char *in, char *out, size_t cap) { bb_digits(sh->st->locale, sh->st->digits, in, out, cap); }
static void inum(bb_shell *sh, long long n, char *out, size_t cap) { char t[32]; pb_fmt(t, sizeof t, "%lld", n); num(sh, t, out, cap); }
/* "12 Dec" / "21 Azar" (primary calendar), with the year when asked */
static void day_text(bb_shell *sh, int day, int with_year, char *out, size_t cap) {
    char raw[96], k[32];
    bb_date g = bb_civil_from_days(day);
    int jy, jm, jd;
    bb_to_jalali(g.y, g.m, g.d, &jy, &jm, &jd);
    if (sh->st->calendar_jalali) {
        pb_fmt(k, sizeof k, "cal.jm.%d", jm - 1);
        if (with_year) pb_fmt(raw, sizeof raw, "%d %s %d", jd, bb_t(sh, k), jy); else pb_fmt(raw, sizeof raw, "%d %s", jd, bb_t(sh, k));
    } else {
        pb_fmt(k, sizeof k, "cal2.gms.%d", g.m - 1);
        if (with_year) pb_fmt(raw, sizeof raw, "%d %s %d", g.d, bb_t(sh, k), g.y); else pb_fmt(raw, sizeof raw, "%d %s", g.d, bb_t(sh, k));
    }
    num(sh, raw, out, cap);
}
static void slot_text(bb_shell *sh, int day, char *out, size_t cap) {   /* "Sat 12 Dec" */
    char k[24], d[64];
    pb_fmt(k, sizeof k, "cal.wds.%d", bb_weekday(day));
    day_text(sh, day, 0, d, sizeof d);
    pb_fmt(out, cap, "%s %s", bb_t(sh, k), d);
}
static void range_text(bb_shell *sh, int a, int b, char *out, size_t cap) {
    char x[64], y[64];
    day_text(sh, a, 1, x, sizeof x);
    day_text(sh, b, 1, y, sizeof y);
    tpl2(out, cap, bb_t(sh, "pb.range"), x, y);
}
/* a date field: Gregorian YYYY-MM-DD; Persian / Arabic-Indic digits are accepted (normalized) */
static int parse_date_field(const char *in, int *day) {
    char a[16];
    size_t n = 0;
    const unsigned char *p = (const unsigned char *)in;
    while (p && *p && n + 1 < sizeof a) {
        if (*p == ' ') { p++; continue; }
        if (p[0] == 0xDB && p[1] >= 0xB0 && p[1] <= 0xB9) { a[n++] = (char)('0' + (p[1] - 0xB0)); p += 2; continue; }   /* U+06F0.. */
        if (p[0] == 0xD9 && p[1] >= 0xA0 && p[1] <= 0xA9) { a[n++] = (char)('0' + (p[1] - 0xA0)); p += 2; continue; }   /* U+0660.. */
        a[n++] = (char)*p++;
    }
    a[n] = 0;
    return bb_cal_date_parse(a, day);
}
static const char *blk_label(bb_shell *sh, const bb_blocked *b) {
    static char k[64];
    if (b->kind < 0) return b->kind_raw[0] ? b->kind_raw : "?";
    pb_fmt(k, sizeof k, "pb.blk.%s", bb_blk_kind_name(b->kind));
    return bb_t(sh, k);
}
static void why_text(bb_shell *sh, const char *code, char *out, size_t cap) {
    char key[96];
    const char *t;
    pb_fmt(key, sizeof key, "pb.why.%.80s", code && *code ? code : "other");
    t = bb_t(sh, key);
    if (strcmp(t, key)) { bbf_strlcpy(out, t, cap); return; }
    pb_fmt(key, sizeof key, "cnt.why.%.80s", code && *code ? code : "other");
    t = bb_t(sh, key);
    if (strcmp(t, key)) bbf_strlcpy(out, t, cap);
    else pb_fmt(out, cap, "%s (%s)", bb_t(sh, "cnt.why.other"), code ? code : "");
}
static const char *pv_key(int pv) {
    switch (pv) {
    case BB_PV_RANGE: return "pb.pv.range";
    case BB_PV_TOO_LONG: return "pb.pv.too_long";
    case BB_PV_YEAR: return "pb.pv.year";
    case BB_PV_NO_DAYS: return "pb.pv.no_days";
    case BB_PV_NOTE: return "pb.pv.note";
    case BB_PV_FULL: return "pb.pv.full";
    case BB_PV_ZONE: return "pb.zone_unavailable";
    default: return "pb.pv.kind";
    }
}

/* ---------------------------------------------------------------- state */
static int ws_linked(const pb_view *v) { return v->authz.linked || !strcmp(v->link_state, "linked") || !strcmp(v->link_state, "paused"); }
static int can(const pb_view *v, unsigned a) { return (v->authz.actions & a) == a; }
static int dirty(const pb_view *v) { return !v->head.present || !v->head.has_settings || !bb_plan_settings_equal(&v->set, &v->head.set); }
static int today_day(void) {
    struct tm t;
    bb_localtime(time(NULL), &t);
    return bb_days_from_civil(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
}
static void fields_from_set(pb_view *v) {
    char a[11], b[11];
    bb_cal_date_fmt(v->set.start, a);
    bb_cal_date_fmt(v->set.end, b);
    bbf_strlcpy(v->start_txt, a, sizeof v->start_txt);
    bbf_strlcpy(v->end_txt, b, sizeof v->end_txt);
    v->date_err[0] = 0;
}
static void set_defaults(pb_view *v) {
    memset(&v->set, 0, sizeof v->set);
    v->set.horizon = BB_HZ_30;
    v->set.start = today_day();
    v->set.end = bb_plan_horizon_end(BB_HZ_30, v->set.start, v->set.start);
    v->set.days_mask = (1u << 0) | (1u << 2) | (1u << 3) | (1u << 5);   /* Mon, Wed, Thu, Sat (the approved design) */
    bbf_strlcpy(v->set.format, "reel", sizeof v->set.format);
}
static void scope_check(const bb_content_service *s) {
    pb_view *v = V();
    uint64_t g = bb_services_generation();
    if (v->gen == g && !strcmp(v->ws, s->workspace_id) && !strcmp(v->brand, s->brand_id)) return;
    drop(v);
    v->loaded = v->set_init = 0;
    v->ntitles = v->nselov = v->ncreated = 0;
    v->msg[0] = v->refusal[0] = v->b_err[0] = v->msg_key[0] = 0;
    memset(&v->appr, 0, sizeof v->appr);
    memset(&v->authz, 0, sizeof v->authz);
    v->gen = g;
    bbf_strlcpy(v->ws, s->workspace_id, sizeof v->ws);
    bbf_strlcpy(v->brand, s->brand_id, sizeof v->brand);
}
static void load(bb_shell *sh, const bb_content_service *s) {
    pb_view *v = V();
    bbf_error e;
    int un = 0, cf = 0;
    drop(v);
    v->rc = BBF_OK;
    v->err[0] = 0;
    memset(&e, 0, sizeof e);
    if (bb_content_authz(s, &v->authz, &e) != BBF_OK) bbf_log(BBF_LOG_WARN, "ui", "plan: authority view unavailable (%s): read-only", bbf_status_name(e.code));
    memset(&e, 0, sizeof e);
    if (bb_content_sync_state(s, v->link_state, &un, &cf, &e) != BBF_OK) v->link_state[0] = 0;
    memset(&e, 0, sizeof e);
    v->digest[0] = 0;
    v->heads = 0;
    v->too_large = 0;
    {   /* I02: board rows, the stored plan and the board digest from ONE storage read snapshot */
        bb_plan_snapshot x;
        char code[48];
        if (bb_plan_snapshot_load(s, &x, &e) == BBF_OK) {
            v->board = x.board;
            v->nboard = x.nboard;
            v->head = x.head;   /* ownership moves to the view */
            bbf_strlcpy(v->digest, x.digest, sizeof v->digest);
            v->heads = x.heads;
        } else {
            bb_refusal_code(&e, code, sizeof code);
            if (!strcmp(code, "board_too_large")) v->too_large = 1;   /* shown as its own state, never as a partial board */
            else v->rc = e.code ? e.code : BBF_E_FORMAT;
            bbf_log(BBF_LOG_WARN, "ui", "plan: board snapshot refused: %s %s", bbf_status_name(e.code), e.message);
        }
    }
    if (v->rc != BBF_OK) pb_fmt(v->err, sizeof v->err, "%s %s", bb_t(sh, "pb.load_failed"), bb_status_sentence_s(sh, v->rc));
    memset(&v->appr, 0, sizeof v->appr);
    if (v->head.present) {
        memset(&e, 0, sizeof e);
        if (bb_plan_approval(s, v->head.id, &v->appr, &e) != BBF_OK)
            bbf_log(BBF_LOG_WARN, "ui", "plan: approval state unavailable (%s)", bbf_status_name(e.code));
    }
    v->zone_rc = bb_plan_system_zone(v->zone, v->zone_why);
    memset(&e, 0, sizeof e);
    v->compat_rc = bb_plan_emit_check(s, v->compat_ver, sizeof v->compat_ver, &e);   /* I03 AC-2: shown before any click */
    if (!v->set_init) {
        if (v->head.present && v->head.has_settings) v->set = v->head.set;
        else set_defaults(v);
        fields_from_set(v);
        v->set_init = 1;
    }
    v->loaded = 1;
}

/* ---------------------------------------------------------------- draft titles and selection (per slot) */
static pb_title *title_slot(pb_view *v, int slot, int make) {
    int i;
    for (i = 0; i < v->ntitles; i++) if (v->titles[i].slot == slot) return &v->titles[i];
    if (!make || v->ntitles >= PB_TITLES) return NULL;
    v->titles[v->ntitles].slot = slot;
    v->titles[v->ntitles].user = 0;
    v->titles[v->ntitles].t[0] = 0;
    return &v->titles[v->ntitles++];
}
static bb_shell *g_title_sh;
static const char *title_of(int slot, void *user) {
    pb_view *v = (pb_view *)user;
    pb_title *t = title_slot(v, slot, 0);
    if (t) return t->t;   /* the user's draft, as typed (an emptied title is a conflict, never refilled) */
    if (!(t = title_slot(v, slot, 1))) return NULL;
    if (g_title_sh) {   /* default draft title, made once: "<Format> for <Sat 12 Dec>" (localized, editable) */
        char fk[40], d[64];
        pb_fmt(fk, sizeof fk, "cnt.format.%s", v->set.format[0] ? v->set.format : "reel");
        slot_text(g_title_sh, slot, d, sizeof d);
        tpl2(t->t, sizeof t->t, bb_t(g_title_sh, "pb.default_title"), bb_t(g_title_sh, fk), d);
    }
    return t->t;
}
static int selov_get(const pb_view *v, int slot, int *sel) {
    int i;
    for (i = 0; i < v->nselov; i++) if (v->selov[i].slot == slot) { *sel = v->selov[i].sel; return 1; }
    return 0;
}
static void selov_set(pb_view *v, int slot, int sel) {
    int i;
    for (i = 0; i < v->nselov; i++) if (v->selov[i].slot == slot) { v->selov[i].sel = sel; return; }
    if (v->nselov < PB_SELOV) { v->selov[v->nselov].slot = slot; v->selov[v->nselov].sel = sel; v->nselov++; }
}
static void rebuild_rows(bb_shell *sh) {
    pb_view *v = V();
    int i, sel;
    bbf_free(v->rows);
    v->rows = NULL;
    v->nrows = v->skipped = 0;
    g_title_sh = sh;
    i = bb_plan_build_rows(&v->set, &v->head, v->board, v->nboard, title_of, v, &v->rows, &v->skipped);
    g_title_sh = NULL;
    v->nrows = i > 0 ? i : 0;
    for (i = 0; i < v->nrows; i++)
        if (v->rows[i].selectable && selov_get(v, v->rows[i].slot, &sel)) v->rows[i].selected = sel;
}
static void counts(const pb_view *v, int *nn, int *nu, int *nc, int *ns) {
    int i;
    *nn = *nu = *nc = *ns = 0;
    for (i = 0; i < v->nrows; i++) {
        if (v->rows[i].kind == BB_ROW_NEW) (*nn)++;
        else if (v->rows[i].kind == BB_ROW_UNCHANGED) (*nu)++;
        else (*nc)++;
        if (v->rows[i].selectable && v->rows[i].selected) (*ns)++;
    }
}

/* ---------------------------------------------------------------- actions (run at the frame boundary) */
enum { PB_RAW = 0, PB_KEY = 1, PB_WHY = 2, PB_NUM = 3 };
static void compose_msg(bb_shell *sh) {
    pb_view *v = V();
    char a[400];
    if (!v->msg_key[0]) { v->msg[0] = 0; return; }
    if (v->msg_amode == PB_KEY) bbf_strlcpy(a, bb_t(sh, v->msg_a), sizeof a);
    else if (v->msg_amode == PB_WHY) why_text(sh, v->msg_a, a, sizeof a);
    else if (v->msg_amode == PB_NUM) num(sh, v->msg_a, a, sizeof a);
    else bbf_strlcpy(a, v->msg_a, sizeof a);
    tpl2(v->msg, sizeof v->msg, bb_t(sh, v->msg_key), a, v->msg_b);
}
static void say(bb_shell *sh, int role, const char *key, int amode, const char *a, const char *b) {
    pb_view *v = V();
    bbf_strlcpy(v->msg_key, key, sizeof v->msg_key);
    bbf_strlcpy(v->msg_a, a ? a : "", sizeof v->msg_a);
    bbf_strlcpy(v->msg_b, b ? b : "", sizeof v->msg_b);
    v->msg_amode = amode;
    v->msg_role = role;
    compose_msg(sh);
}
static void refused(bb_shell *sh, const char *key, const bbf_error *e) {
    pb_view *v = V();
    bb_refusal_code(e, v->refusal, sizeof v->refusal);
    if (!v->refusal[0] && e->code == BBF_E_UNAVAILABLE) bbf_strlcpy(v->refusal, "unavailable", sizeof v->refusal);
    say(sh, BB_ROLE_ERROR, key, PB_WHY, v->refusal, NULL);
    bbf_log(BBF_LOG_WARN, "ui", "plan: %s: %s %s", key, bbf_status_name(e->code), e->message);
}
/* I02: the user changed what Apply would write beyond the stored plan settings (a typed draft title or a row selection).
 * A plan approval binds the plan revision's settings only, never these. */
static int payload_edited(const pb_view *v) {
    int i;
    if (v->nselov > 0) return 1;
    for (i = 0; i < v->ntitles; i++) if (v->titles[i].user) return 1;
    return 0;
}
static int usable_approval(const pb_view *v) { return v->head.present && !dirty(v) && v->appr.effective && v->appr.effective_id[0] && !ws_linked(v); }
static char *doc_now(bb_shell *sh, bbf_error *e) {
    pb_view *v = V();
    char a[11], b[11], title[80];
    (void)sh;
    bb_cal_date_fmt(v->set.start, a);
    bb_cal_date_fmt(v->set.end, b);
    pb_fmt(title, sizeof title, "Plan %s to %s", a, b);
    return bb_plan_build_doc(v->head.present ? v->head.data_json : NULL, &v->set, v->zone_rc == BBF_OK ? v->zone : NULL, title, e);
}
static int act_apply(bb_shell *sh) {
    const bb_content_service *s = bb_content_svc();
    pb_view *v = V();
    bbf_error e;
    bb_plan_apply_in in;
    char ids[BB_PLAN_APPLY_MAX][37], plan_id[37], *doc;
    int i, k, n = 0, rc, pv = bb_plan_validate(&v->set);
    int64_t failed = -1;
    long long prev = 0;
    memset(&e, 0, sizeof e);
    v->refusal[0] = 0;
    if (pv != BB_PV_OK) { say(sh, BB_ROLE_ERROR, "pb.refused", PB_KEY, pv_key(pv), NULL); return BBF_E_ARG; }
    if (v->zone_rc != BBF_OK) { bbf_strlcpy(v->refusal, "time_zone_unavailable", sizeof v->refusal); say(sh, BB_ROLE_ERROR, "pb.refused", PB_KEY, "pb.zone_unavailable", NULL); return BBF_E_UNAVAILABLE; }
    if (v->too_large) { bbf_strlcpy(v->refusal, "board_too_large", sizeof v->refusal); say(sh, BB_ROLE_ERROR, "pb.refused", PB_WHY, "board_too_large", NULL); return BBF_E_STATE; }
    if (!(doc = doc_now(sh, &e))) { refused(sh, "pb.refused", &e); return e.code ? e.code : BBF_E_FORMAT; }
    memset(&in, 0, sizeof in);
    in.rows = v->rows;
    in.nrows = v->nrows;
    in.format = v->set.format;
    in.head = &v->head;
    in.doc = doc;
    in.approval_id = usable_approval(v) ? v->appr.effective_id : NULL;
    in.board = v->board;
    in.nboard = v->nboard;
    in.board_digest = v->digest;
    prev = v->head.present ? v->head.rev : 0;
    rc = bb_plan_apply(s, &in, ids, &n, &failed, plan_id, &prev, &e);
    bbf_free(doc);
    v->applies++;
    if (rc != BBF_OK) {
        v->refusals++;
        refused(sh, "pb.refused", &e);
        load(sh, s);   /* the preview is re-read: it shows the state that refused the application */
        return rc;
    }
    v->ncreated = 0;
    for (i = 0, k = 0; i < v->nrows && k < n; i++) {   /* created in row order: pair each id with the title it got */
        if (!(v->rows[i].selectable && v->rows[i].selected)) continue;
        bbf_strlcpy(v->created[k], ids[k], sizeof v->created[k]);
        bbf_strlcpy(v->created_title[k], v->rows[i].title ? v->rows[i].title : "", sizeof v->created_title[k]);
        k++;
    }
    v->ncreated = k;
    for (i = 0; i < v->nrows; i++) {   /* applied slots drop their drafts; every other draft and choice is kept */
        int j;
        if (!(v->rows[i].selectable && v->rows[i].selected)) continue;
        for (j = 0; j < v->ntitles; j++)
            if (v->titles[j].slot == v->rows[i].slot) { v->titles[j] = v->titles[--v->ntitles]; break; }
        for (j = 0; j < v->nselov; j++)
            if (v->selov[j].slot == v->rows[i].slot) { v->selov[j] = v->selov[--v->nselov]; break; }
    }
    {
        char nb[32], rv[32];
        pb_fmt(nb, sizeof nb, "%d", n);
        pb_fmt(rv, sizeof rv, "\xE2\x81\xA6r%lld\xE2\x81\xA9", prev);
        say(sh, BB_ROLE_SUCCESS, "pb.applied", PB_NUM, nb, rv);
    }
    load(sh, s);
    if (v->head.present && v->head.has_settings) v->set = v->head.set;   /* now stored exactly as applied */
    return BBF_OK;
}
static int act_save(bb_shell *sh) {
    const bb_content_service *s = bb_content_svc();
    pb_view *v = V();
    bbf_error e;
    char *doc, id[37], sha[65], rv[32];
    long long rev = 0;
    int rc, pv = bb_plan_validate(&v->set);
    memset(&e, 0, sizeof e);
    v->refusal[0] = 0;
    if (pv != BB_PV_OK) { say(sh, BB_ROLE_ERROR, "pb.save_refused", PB_KEY, pv_key(pv), NULL); return BBF_E_ARG; }
    if (v->zone_rc != BBF_OK) { bbf_strlcpy(v->refusal, "time_zone_unavailable", sizeof v->refusal); say(sh, BB_ROLE_ERROR, "pb.save_refused", PB_KEY, "pb.zone_unavailable", NULL); return BBF_E_UNAVAILABLE; }
    if (!(doc = doc_now(sh, &e))) { refused(sh, "pb.save_refused", &e); return e.code ? e.code : BBF_E_FORMAT; }
    rc = bb_plan_save(s, &v->head, doc, id, &rev, sha, &e);
    bbf_free(doc);
    if (rc != BBF_OK) { refused(sh, "pb.save_refused", &e); load(sh, s); return rc; }
    v->saves++;
    pb_fmt(rv, sizeof rv, "\xE2\x81\xA6r%lld\xE2\x81\xA9", rev);
    say(sh, BB_ROLE_SUCCESS, "pb.saved", PB_RAW, rv, NULL);
    load(sh, s);
    return BBF_OK;
}
static int act_approve(bb_shell *sh) {
    const bb_content_service *s = bb_content_svc();
    pb_view *v = V();
    bbf_error e;
    char id[37], rv[32];
    int rc;
    memset(&e, 0, sizeof e);
    v->refusal[0] = 0;
    if (!v->head.present || dirty(v)) { say(sh, BB_ROLE_ERROR, "pb.approve_refused", PB_KEY, "pb.appr.dirty", NULL); return BBF_E_STATE; }
    rc = bb_plan_approve_head(s, v->head.id, v->head.rev, v->head.sha256, bb_t(sh, "pb.approver_local"), id, &e);
    if (rc != BBF_OK) { refused(sh, "pb.approve_refused", &e); load(sh, s); return rc; }
    v->approvals++;
    pb_fmt(rv, sizeof rv, "\xE2\x81\xA6r%lld\xE2\x81\xA9", v->head.rev);
    say(sh, BB_ROLE_SUCCESS, "pb.approved", PB_RAW, rv, NULL);
    load(sh, s);
    return BBF_OK;
}
static int act_add_block(bb_shell *sh) {
    pb_view *v = V();
    int a, b, pv;
    v->b_err[0] = 0;
    if (parse_date_field(v->b_start, &a)) { bbf_strlcpy(v->b_err, "pb.pv.date", sizeof v->b_err); return BB_PV_RANGE; }
    if (!v->b_end[0]) b = a;
    else if (parse_date_field(v->b_end, &b)) { bbf_strlcpy(v->b_err, "pb.pv.date", sizeof v->b_err); return BB_PV_RANGE; }
    if (v->set.nblocked >= BB_PLAN_BLOCKED_MAX) { bbf_strlcpy(v->b_err, "pb.pv.full", sizeof v->b_err); return BB_PV_FULL; }
    pv = bb_plan_blocked_validate(a, b, v->b_kind, v->b_note);
    if (pv != BB_PV_OK) { bbf_strlcpy(v->b_err, pv_key(pv), sizeof v->b_err); return pv; }
    {
        bb_blocked *x = &v->set.blocked[v->set.nblocked++];
        memset(x, 0, sizeof *x);
        x->start = a;
        x->end = b;
        x->kind = v->b_kind;
        bbf_strlcpy(x->kind_raw, bb_blk_kind_name(v->b_kind), sizeof x->kind_raw);
        bbf_strlcpy(x->note, v->b_note, sizeof x->note);
    }
    v->b_start[0] = v->b_end[0] = v->b_note[0] = 0;
    return BB_PV_OK;
}
static int act_del_block(int i) {
    pb_view *v = V();
    if (i < 0 || i >= v->set.nblocked) return BBF_E_ARG;
    memmove(&v->set.blocked[i], &v->set.blocked[i + 1], sizeof v->set.blocked[0] * (size_t)(v->set.nblocked - i - 1));
    v->set.nblocked--;
    return BBF_OK;
}
static int act_open(bb_shell *sh, int i) {
    pb_view *v = V();
    if (i < 0 || i >= v->ncreated || !bb_uuid_valid(v->created[i])) return BBF_E_ARG;
    bb_content_request(sh, v->created[i], 0);   /* PLAN-04 on the exact canonical UUID (no revision claim) */
    return BBF_OK;
}
static void run_pending(bb_shell *sh) {
    pb_view *v = V();
    int a = v->pend, arg = v->pend_arg;
    v->pend = PB_ACT_NONE;
    switch (a) {
    case PB_ACT_APPLY: act_apply(sh); break;
    case PB_ACT_SAVE: act_save(sh); break;
    case PB_ACT_APPROVE: act_approve(sh); break;
    case PB_ACT_ADD_BLOCK: act_add_block(sh); break;
    case PB_ACT_DEL_BLOCK: act_del_block(arg); break;
    case PB_ACT_OPEN: act_open(sh, arg); break;
    case PB_ACT_RETRY: load(sh, bb_content_svc()); break;
    default: break;
    }
}
static void request(int act, int arg) { V()->pend = act; V()->pend_arg = arg; }

/* ---------------------------------------------------------------- left column */
static void horizon_panel(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    pb_view *v = V();
    const char *hz[BB_HZ_COUNT];
    int sel = v->set.horizon, before = sel, d;
    hz[0] = bb_t(sh, "pb.hz.week");
    hz[1] = bb_t(sh, "pb.hz.30");
    hz[2] = bb_t(sh, "pb.hz.custom");
    bb_panel_begin_id(sh, "pb-horizon", bb_t(sh, "pb.horizon"), NULL);
    cui_segmented(ui, "pb-hz", hz, BB_HZ_COUNT, &sel, .size = CUI_SIZE_SM, .full_width = true);
    bb_a11y(sh, 0, CUI_A11Y_TAB, bb_t(sh, "pb.horizon"), hz[sel], 0u);
    if (sel != before) {
        v->set.horizon = sel;
        v->set.end = bb_plan_horizon_end(sel, v->set.start, v->set.end);
        fields_from_set(v);
    }
    cui_row(ui, .width = CUI_FILL, .gap = 8) {
        cui_column(ui, .width = CUI_FILL, .gap = 4) {
            cui_text(ui, bb_t(sh, "pb.start"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            if (cui_input(ui, "pb-start", v->start_txt, sizeof v->start_txt, .icon = CUI_ICON_CALENDAR, .width = CUI_FILL, .size = CUI_SIZE_SM) & CUI_CHANGED) {
                if (!parse_date_field(v->start_txt, &d)) {
                    v->set.start = d;
                    v->set.end = bb_plan_horizon_end(v->set.horizon, d, v->set.end);
                    if (v->set.horizon != BB_HZ_CUSTOM) { char b[11]; bb_cal_date_fmt(v->set.end, b); bbf_strlcpy(v->end_txt, b, sizeof v->end_txt); }
                    v->date_err[0] = 0;
                } else bbf_strlcpy(v->date_err, "pb.pv.date", sizeof v->date_err);
            }
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "pb.start"), v->start_txt, 0u);
        }
        cui_column(ui, .width = CUI_FILL, .gap = 4) {
            cui_text(ui, bb_t(sh, "pb.end"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            if (cui_input(ui, "pb-end", v->end_txt, sizeof v->end_txt, .icon = CUI_ICON_CALENDAR, .width = CUI_FILL, .size = CUI_SIZE_SM,
                          .read_only = v->set.horizon != BB_HZ_CUSTOM) & CUI_CHANGED) {
                if (!parse_date_field(v->end_txt, &d)) { v->set.end = d; v->date_err[0] = 0; }
                else bbf_strlcpy(v->date_err, "pb.pv.date", sizeof v->date_err);
            }
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "pb.end"), v->end_txt, v->set.horizon != BB_HZ_CUSTOM ? CUI_A11Y_READONLY : 0u);
        }
    }
    {
        char r[160];
        int pv = bb_plan_validate(&v->set);
        range_text(sh, v->set.start, v->set.end, r, sizeof r);
        cui_text(ui, r, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        if (v->date_err[0]) bb_status_line(sh, "circle-alert", BB_ROLE_ERROR, bb_t(sh, v->date_err));
        else if (pv != BB_PV_OK && pv != BB_PV_NO_DAYS) bb_status_line(sh, "circle-alert", BB_ROLE_ERROR, bb_t(sh, pv_key(pv)));
    }
    {   /* OD-PL-01: the system zone, or why there is none (nothing is written without one) */
        char z[160];
        if (v->zone_rc == BBF_OK) { tpl2(z, sizeof z, bb_t(sh, "pb.zone_system"), v->zone, NULL); bb_status_line(sh, "globe", BB_ROLE_TEXT_MUTED, z); }
        else bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, bb_t(sh, "pb.zone_unavailable"));
    }
    bb_panel_end(sh);
}
static void days_panel(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    pb_view *v = V();
    static const int order_en[7] = { 0, 1, 2, 3, 4, 5, 6 }, order_fa[7] = { 5, 6, 0, 1, 2, 3, 4 };   /* FA weeks start on Saturday */
    const int *ord = sh->st->locale == BBF_LOCALE_FA ? order_fa : order_en;
    static const char *fmts[3] = { "reel", "carousel", "image" };
    const char *fl[3];
    int i, f = 0, fb;
    bb_panel_begin_id(sh, "pb-days", bb_t(sh, "pb.days"), NULL);
    cui_row(ui, .gap = 4, .wrap = true, .width = CUI_FILL) {
        for (i = 0; i < 7; i++) {
            char k[24], nm[80];
            int wd = ord[i], on = (v->set.days_mask >> wd) & 1u;
            pb_fmt(k, sizeof k, "cal.wds.%d", wd);
            cui_push_id(ui, k);
            if (cui_button(ui, bb_t(sh, k), .variant = on ? CUI_BUTTON_SECONDARY : CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .selected = on))
                v->set.days_mask ^= 1u << wd;
            pb_fmt(k, sizeof k, "cal.wd.%d", wd);
            pb_fmt(nm, sizeof nm, "%s", bb_t(sh, k));
            bb_a11y(sh, 0, CUI_A11Y_CHECKBOX, nm, on ? "on" : "off", on ? CUI_A11Y_CHECKED : 0u);
            cui_pop_id(ui);
        }
    }
    {
        char a[32], b[32], l[200];
        inum(sh, bb_plan_mask_count(v->set.days_mask), b, sizeof b);
        {
            int nn, nu, nc, ns;
            counts(v, &nn, &nu, &nc, &ns);
            inum(sh, nn + nu, a, sizeof a);
        }
        tpl2(l, sizeof l, bb_t(sh, "pb.volume_n"), a, b);
        cui_row(ui, .width = CUI_FILL, .gap = 8) {
            cui_text(ui, bb_t(sh, "pb.volume"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
            cui_spacer(ui);
            cui_text(ui, l, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
        }
        if (!(v->set.days_mask & 0x7Fu)) bb_status_line(sh, "circle-alert", BB_ROLE_ERROR, bb_t(sh, "pb.pv.no_days"));
    }
    for (i = 0; i < 3; i++) {
        char k[40];
        pb_fmt(k, sizeof k, "cnt.format.%s", fmts[i]);
        fl[i] = bb_t(sh, k);
        if (!strcmp(v->set.format, fmts[i])) f = i;
    }
    fb = f;
    cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
        cui_text(ui, bb_t(sh, "pb.format"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        cui_spacer(ui);
        cui_select(ui, "pb-format", fl, 3, &f, .width = CUI_PX(150));
        bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "pb.format"), fl[f], 0u);
    }
    if (f != fb) { bbf_strlcpy(v->set.format, fmts[f], sizeof v->set.format); v->ntitles = 0; }   /* default titles follow the format */
    bb_panel_end(sh);
}
static void blocked_panel(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    pb_view *v = V();
    const char *kinds[BB_BLK_COUNT];
    int i;
    for (i = 0; i < BB_BLK_COUNT; i++) {
        static char keys[BB_BLK_COUNT][48];
        pb_fmt(keys[i], sizeof keys[i], "pb.blk.%s", bb_blk_kind_name(i));
        kinds[i] = bb_t(sh, keys[i]);
    }
    bb_panel_begin_id(sh, "pb-blocked", bb_t(sh, "pb.blocked"), NULL);
    if (!v->set.nblocked) cui_text(ui, bb_t(sh, "pb.blocked_none"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
    for (i = 0; i < v->set.nblocked; i++) {
        const bb_blocked *b = &v->set.blocked[i];
        char r[160], idk[24], nm[400];
        if (b->start == b->end) day_text(sh, b->start, 1, r, sizeof r); else range_text(sh, b->start, b->end, r, sizeof r);
        pb_fmt(idk, sizeof idk, "blk%d", i);
        cui_push_id(ui, idk);
        cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
            cui_icon(ui, CUI_ICON_CALENDAR, 15, bb_c(sh, BB_ROLE_WARNING));
            cui_column(ui, .width = CUI_FILL, .gap = 2, .id = "blkinfo") {
                cui_text(ui, r, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
                cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER) {
                    cui_badge(ui, blk_label(sh, b), .tone = CUI_TONE_WARNING, .size = CUI_SIZE_SM);
                    if (b->note[0]) cui_text(ui, b->note, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .nowrap = true, .direction = CUI_DIRECTION_AUTO);
                }
            }
            pb_fmt(nm, sizeof nm, "%s: %s", bb_t(sh, "pb.remove"), r);
            if (bb_icon_btn_px(sh, "rm", CUI_ICON_X, 16, nm, NULL, false, false)) request(PB_ACT_DEL_BLOCK, i);
        }
        {
            char val[300];
            pb_fmt(val, sizeof val, "%s %s", blk_label(sh, b), b->note);
            bb_a11y(sh, cui_make_id(ui, "blkinfo"), CUI_A11Y_TEXT, r, val, 0u);
        }
        cui_pop_id(ui);
    }
    cui_separator(ui);
    cui_text(ui, bb_t(sh, "pb.blk_add"), .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
    cui_row(ui, .width = CUI_FILL, .gap = 8) {
        cui_input(ui, "pb-b-start", v->b_start, sizeof v->b_start, .placeholder = bb_t(sh, "pb.start"), .width = CUI_FILL, .size = CUI_SIZE_SM);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "pb.blk_start"), v->b_start, 0u);
        cui_input(ui, "pb-b-end", v->b_end, sizeof v->b_end, .placeholder = bb_t(sh, "pb.end_optional"), .width = CUI_FILL, .size = CUI_SIZE_SM);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "pb.blk_end"), v->b_end, 0u);
    }
    cui_text(ui, bb_t(sh, "pb.date_hint"), .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
    cui_select(ui, "pb-b-kind", kinds, BB_BLK_COUNT, &v->b_kind, .width = CUI_FILL);
    bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "pb.blk_kind"), kinds[v->b_kind], 0u);
    cui_input(ui, "pb-b-note", v->b_note, sizeof v->b_note, .placeholder = bb_t(sh, "pb.blk_note"), .width = CUI_FILL, .size = CUI_SIZE_SM);
    bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "pb.blk_note"), v->b_note, 0u);
    if (v->b_err[0]) bb_status_line(sh, "circle-alert", BB_ROLE_ERROR, bb_t(sh, v->b_err));
    if (cui_button(ui, bb_t(sh, "pb.blk_add_btn"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_PLUS)) request(PB_ACT_ADD_BLOCK, 0);
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pb.blk_add_btn"), "", 0u);
    bb_panel_end(sh);
}

/* ---------------------------------------------------------------- centre: proposed changes */
static const char *rc_key(int rc) {
    switch (rc) {
    case BB_RC_ON_BOARD: return "pb.rc.on_board";
    case BB_RC_BLOCKED: return "pb.rc.blocked";
    case BB_RC_MISSING: return "pb.rc.missing";
    case BB_RC_TITLE_DUP: return "pb.rc.title_dup";
    case BB_RC_TITLE_INVALID: return "pb.rc.title_invalid";
    default: return "pb.rc.new";
    }
}
static const char *fmt_icon(const char *format) {
    static const char *const icons[3] = { "video", "layers", "image" };   /* reel, carousel, image */
    int k = 0;
    if (format && format[0] == 'c') k = 1;
    else if (format && format[0] == 'i') k = 2;
    return icons[k];
}
static void row_view(bb_shell *sh, pb_view *v, int i, int writable) {
    cui_ctx *ui = sh->ui;
    bb_plan_row *r = &v->rows[i];
    char idk[32], when[96], reason[400], badge[120], nm[700];
    const char *title = r->title ? r->title : bb_t(sh, "pb.untitled");
    cui_tone tone = r->kind == BB_ROW_NEW ? CUI_TONE_INFO : r->kind == BB_ROW_UNCHANGED ? CUI_TONE_NEUTRAL : CUI_TONE_WARNING;
    slot_text(sh, r->slot, when, sizeof when);
    {   /* the reason line, with its detail */
        char det[200] = "";
        if (r->reason == BB_RC_ON_BOARD || r->reason == BB_RC_TITLE_DUP) {
            char k[64];
            pb_fmt(k, sizeof k, "cnt.stage.%.40s", r->stage);
            bbf_strlcpy(det, bb_stage_of(r->stage) == BB_STAGE_UNKNOWN ? r->stage : bb_t(sh, k), sizeof det);
        } else if (r->reason == BB_RC_BLOCKED && r->blk >= 0 && r->blk < v->set.nblocked) {
            bbf_strlcpy(det, blk_label(sh, &v->set.blocked[r->blk]), sizeof det);
        }
        tpl2(reason, sizeof reason, bb_t(sh, rc_key(r->reason)), det, NULL);
    }
    pb_fmt(badge, sizeof badge, "%s", bb_t(sh, r->kind == BB_ROW_NEW ? "pb.badge.new" : r->kind == BB_ROW_UNCHANGED ? "pb.badge.unchanged" : "pb.badge.conflict"));
    pb_fmt(idk, sizeof idk, "row%d-%d", r->slot, i);
    cui_push_id(ui, idk);
    cui_row(ui, .width = CUI_FILL, .gap = 10, .align = CUI_ALIGN_CENTER, .pad_y = 6) {
        bool on = r->selected != 0;
        cui_checkbox(ui, "", &on, .disabled = !r->selectable || !writable);
        if ((on ? 1 : 0) != r->selected && r->selectable) { r->selected = on; selov_set(v, r->slot, on); }
        pb_fmt(nm, sizeof nm, "%s %s", when, title);
        bb_a11y(sh, 0, CUI_A11Y_CHECKBOX, nm, badge, (r->selected ? CUI_A11Y_CHECKED : 0u) | (r->selectable && writable ? 0u : CUI_A11Y_DISABLED));
        cui_box(ui, .width = CUI_PX(52), .height = CUI_PX(40), .radius = 8, .bg = bb_c(sh, BB_ROLE_ELEVATED), .align = CUI_ALIGN_CENTER,
                .justify = CUI_JUSTIFY_CENTER) {
            bb_icon(sh, fmt_icon(v->set.format), 18, bb_c(sh, BB_ROLE_TEXT_MUTED));
        }
        cui_column(ui, .width = CUI_FILL, .gap = 3) {
            cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
                if (r->kind == BB_ROW_NEW || r->reason == BB_RC_TITLE_DUP || r->reason == BB_RC_TITLE_INVALID) {
                    pb_title *t = title_slot(v, r->slot, 0);
                    if (t && writable) {
                        if (cui_input(ui, "title", t->t, sizeof t->t, .width = CUI_FILL, .size = CUI_SIZE_SM) & CUI_CHANGED) t->user = 1;
                        tpl2(nm, sizeof nm, bb_t(sh, "pb.title_for"), when, NULL);
                        bb_a11y(sh, 0, CUI_A11Y_EDIT, nm, t->t, 0u);
                    } else cui_text(ui, title, .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true, .width = CUI_FILL,
                                    .direction = CUI_DIRECTION_AUTO);
                } else cui_text(ui, title, .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true, .width = CUI_FILL,
                                .direction = CUI_DIRECTION_AUTO);
                cui_badge(ui, badge, .tone = tone, .size = CUI_SIZE_SM, .icon = r->kind == BB_ROW_UNCHANGED ? CUI_ICON_LOCK : NULL);
            }
            cui_column(ui, .width = CUI_FILL, .id = "reason") {
                cui_text(ui, reason, .size = 12, .color = bb_c(sh, r->kind == BB_ROW_CONFLICT ? BB_ROLE_WARNING : BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
            }
        }
        cui_text(ui, when, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .nowrap = true);
    }
    /* by the reason line's own id: an id-0 note here landed on whatever widget came last (W06 1280 a11y defect) */
    bb_a11y(sh, cui_make_id(ui, "reason"), CUI_A11Y_TEXT, reason, r->content_id[0] ? r->content_id : "", 0u);
    cui_pop_id(ui);
}
static void proposed_panel(bb_shell *sh, int writable) {
    cui_ctx *ui = sh->ui;
    pb_view *v = V();
    int nn, nu, nc, ns, i, week = -1;
    char a[32], l[120];
    counts(v, &nn, &nu, &nc, &ns);
    cui_column_begin(ui, &(cui_box){ .id = "pb-proposed", .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER),
                                     .radius = 12, .pad = 16, .gap = 6, .width = CUI_FILL });
    cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER, .wrap = true, .id = "pb-prop-head") {
        cui_text(ui, bb_t(sh, "pb.proposed"), .font = sh->f_semibold, .size = 16.5f, .color = bb_c(sh, BB_ROLE_TEXT));
        inum(sh, nn, a, sizeof a); tpl2(l, sizeof l, bb_t(sh, "pb.n_new"), a, NULL); cui_badge(ui, l, .tone = CUI_TONE_INFO, .size = CUI_SIZE_SM);
        inum(sh, nu, a, sizeof a); tpl2(l, sizeof l, bb_t(sh, "pb.n_unchanged"), a, NULL); cui_badge(ui, l, .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
        inum(sh, nc, a, sizeof a); tpl2(l, sizeof l, bb_t(sh, "pb.n_conflicts"), a, NULL); cui_badge(ui, l, .tone = CUI_TONE_WARNING, .size = CUI_SIZE_SM);
        if (v->skipped) { inum(sh, v->skipped, a, sizeof a); tpl2(l, sizeof l, bb_t(sh, "pb.n_skipped"), a, NULL); cui_badge(ui, l, .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM, .icon = CUI_ICON_CALENDAR); }
        cui_spacer(ui);
        inum(sh, ns, a, sizeof a);
        tpl2(l, sizeof l, bb_t(sh, "pb.n_selected"), a, NULL);
        cui_text(ui, l, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .nowrap = true);
    }
    {
        char sum[300], b1[32], b2[32], b3[32];
        inum(sh, nn, b1, sizeof b1); inum(sh, nu, b2, sizeof b2); inum(sh, nc, b3, sizeof b3);
        pb_fmt(sum, sizeof sum, "%s %s, %s %s, %s %s", b1, bb_t(sh, "pb.badge.new"), b2, bb_t(sh, "pb.badge.unchanged"), b3, bb_t(sh, "pb.badge.conflict"));
        bb_a11y(sh, cui_make_id(ui, "pb-prop-head"), CUI_A11Y_TEXT, bb_t(sh, "pb.proposed"), sum, 0u);
    }
    if (bb_plan_validate(&v->set) != BB_PV_OK)
        bb_status_line(sh, "circle-alert", BB_ROLE_ERROR, bb_t(sh, pv_key(bb_plan_validate(&v->set))));
    else if (!v->nrows) cui_empty_state(ui, bb_t(sh, "pb.empty"), .icon = CUI_ICON_CALENDAR, .description = bb_t(sh, "pb.empty_body"));
    for (i = 0; i < v->nrows; i++) {
        int w = (v->rows[i].slot - v->set.start) / 7;
        if (w != week) {
            char wn[32], r[160], h[220], wid[24];
            int ws = v->set.start + w * 7, we = ws + 6 > v->set.end ? v->set.end : ws + 6;
            week = w;
            inum(sh, w + 1, wn, sizeof wn);
            {
                char x[64], y[64];
                day_text(sh, ws, 0, x, sizeof x);
                day_text(sh, we, 0, y, sizeof y);
                tpl2(r, sizeof r, bb_t(sh, "pb.range"), x, y);
            }
            tpl2(h, sizeof h, bb_t(sh, "pb.week_n"), wn, r);
            pb_fmt(wid, sizeof wid, "pb-wk%d", w);
            cui_gap(ui, 4);
            cui_row(ui, .width = CUI_FILL, .id = wid) {
                cui_text(ui, h, .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
            }
            bb_a11y(sh, cui_make_id(ui, wid), CUI_A11Y_HEADING, h, "", 0u);
        }
        row_view(sh, v, i, writable);
    }
    cui_box_end(ui);
}

/* ---------------------------------------------------------------- right column: approval, apply, result */
static void apply_panel(bb_shell *sh, int writable) {
    cui_ctx *ui = sh->ui;
    pb_view *v = V();
    int nn, nu, nc, ns, d = dirty(v), linked = ws_linked(v);
    char a[32], l[400], rv[32];
    counts(v, &nn, &nu, &nc, &ns);
    bb_panel_begin_id(sh, "pb-approval", bb_t(sh, "pb.approval"), "badge-check");
    if (linked) bb_status_line(sh, "lock", BB_ROLE_TEXT_MUTED, bb_t(sh, "pb.appr.linked"));
    else if (!v->head.present) bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "pb.appr.no_plan"));
    else if (d) bb_status_line(sh, "info", BB_ROLE_WARNING, bb_t(sh, "pb.appr.dirty"));
    else if (v->appr.effective) {
        pb_fmt(rv, sizeof rv, "\xE2\x81\xA6r%lld\xE2\x81\xA9", v->head.rev);
        tpl2(l, sizeof l, bb_t(sh, "pb.appr.effective"), rv, NULL);
        bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, l);
        bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "pb.appr.scope"));   /* settings only, never titles / rows */
    } else if (v->appr.n > 0) bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, bb_t(sh, "pb.appr.stale"));
    else bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "pb.appr.none"));
    {
        int ok = !linked && v->head.present && !d && !v->appr.effective && can(v, BB_ACT_APPROVE);
        const char *why = linked ? bb_t(sh, "pb.appr.linked") : !can(v, BB_ACT_APPROVE) ? bb_t(sh, "pb.appr.no_role") : !v->head.present ? bb_t(sh, "pb.appr.no_plan")
                        : d ? bb_t(sh, "pb.appr.dirty") : v->appr.effective ? bb_t(sh, "pb.appr.done") : "";
        if (cui_button(ui, bb_t(sh, "pb.approve"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_CHECK, .disabled = !ok,
                       .tooltip = ok ? NULL : why))
            request(PB_ACT_APPROVE, 0);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pb.approve"), ok ? "" : why, ok ? 0u : CUI_A11Y_DISABLED);
    }
    bb_panel_end(sh);

    bb_panel_begin_id(sh, "pb-apply", NULL, NULL);
    inum(sh, ns, a, sizeof a);
    tpl2(l, sizeof l, bb_t(sh, "pb.apply_body"), a, NULL);
    cui_text(ui, l, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
    if (v->head.present) {
        pb_fmt(rv, sizeof rv, "\xE2\x81\xA6r%lld\xE2\x81\xA9", v->head.rev);
        tpl2(l, sizeof l, bb_t(sh, "pb.apply_plan_rev"), rv, NULL);
    } else bbf_strlcpy(l, bb_t(sh, "pb.apply_plan_new"), sizeof l);
    cui_text(ui, l, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
    if (d && v->head.present) bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "pb.unsaved"));
    if (usable_approval(v)) {
        bb_status_line(sh, "badge-check", BB_ROLE_SUCCESS, bb_t(sh, "pb.apply_reuses"));
        if (payload_edited(v)) bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, bb_t(sh, "pb.apply_edits_unapproved"));
    }
    if (v->too_large) bb_status_line(sh, "circle-alert", BB_ROLE_ERROR, bb_t(sh, "pb.board_too_large"));
    if (v->compat_rc != BBF_OK) bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, bb_t(sh, "pb.compat.old_server"));
    if (!writable) {
        const char *k = bb_authz_reason_key(&v->authz);
        bb_status_line(sh, "lock", BB_ROLE_WARNING, bb_t(sh, k ? k : "cnt.auth.unavailable"));
    }
    cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
        int sv = writable && bb_plan_validate(&v->set) == BB_PV_OK && v->zone_rc == BBF_OK && d && v->compat_rc == BBF_OK;
        int ap = writable && ns > 0 && bb_plan_validate(&v->set) == BB_PV_OK && v->zone_rc == BBF_OK && !v->too_large && v->compat_rc == BBF_OK;
        const char *apwhy = !writable ? bb_t(sh, "pb.read_only") : v->too_large ? bb_t(sh, "pb.board_too_large")
                          : v->compat_rc != BBF_OK ? bb_t(sh, "pb.compat.old_server") : v->zone_rc != BBF_OK ? bb_t(sh, "pb.zone_unavailable")
                          : bb_plan_validate(&v->set) != BB_PV_OK ? bb_t(sh, pv_key(bb_plan_validate(&v->set))) : ns == 0 ? bb_t(sh, "pb.nothing_selected") : "";
        if (cui_button(ui, bb_t(sh, "pb.save"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_MD, .disabled = !sv)) request(PB_ACT_SAVE, 0);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pb.save"), "", sv ? 0u : CUI_A11Y_DISABLED);
        cui_spacer(ui);
        inum(sh, ns, a, sizeof a);
        if (cui_button(ui, bb_t(sh, "pb.apply"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_MD, .icon = CUI_ICON_CHECK, .disabled = !ap,
                       .tooltip = ap ? NULL : apwhy))
            request(PB_ACT_APPLY, 0);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pb.apply"), ap ? a : apwhy, ap ? 0u : CUI_A11Y_DISABLED);
    }
    bb_panel_end(sh);
}
static void created_panel(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    pb_view *v = V();
    if (v->ncreated > 0) {
        int i;
        bb_panel_begin_id(sh, "pb-created", bb_t(sh, "pb.created"), "circle-check");
        for (i = 0; i < v->ncreated; i++) {
            char idk[24], nm[300];
            pb_fmt(idk, sizeof idk, "cr%d", i);
            cui_push_id(ui, idk);
            cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
                bb_icon(sh, "file-text", 15, bb_c(sh, BB_ROLE_TEXT_MUTED));
                cui_text(ui, v->created_title[i], .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true, .width = CUI_FILL,
                         .direction = CUI_DIRECTION_AUTO);
                if (cui_button(ui, bb_t(sh, "pb.open"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon_right = bb_dir_icon(sh, BB_SEM_NEXT)))
                    request(PB_ACT_OPEN, i);
                tpl2(nm, sizeof nm, bb_t(sh, "pb.open_item"), v->created_title[i], NULL);
                bb_a11y(sh, 0, CUI_A11Y_LINK, nm, v->created[i], 0u);   /* the exact canonical UUID it opens */
            }
            cui_pop_id(ui);
        }
        if (cui_button(ui, bb_t(sh, "pb.open_board"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
            bbf_error e;
            bb_router_navigate_id(&sh->st->router, "PLAN-01", NULL, 0, &e);
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pb.open_board"), "", 0u);
        bb_panel_end(sh);
    }
}
static void unavailable_regions(bb_shell *sh) {
    bb_notice n;
    memset(&n, 0, sizeof n);
    n.kind = BB_NOTICE_UNAVAILABLE;
    n.title = bb_t(sh, "pb.pillars_unavailable");
    n.body = bb_t(sh, "pb.pillars_body");
    bb_region_unavailable(sh, "pb-pillars", bb_t(sh, "pb.pillars"), "chart-pie", &n, 60.0f);
    n.title = bb_t(sh, "pb.why_unavailable");
    n.body = bb_t(sh, "pb.why_body");
    bb_region_unavailable(sh, "pb-why", bb_t(sh, "pb.why_title"), "sparkles", &n, 60.0f);
}

/* ---------------------------------------------------------------- page */
void bb_view_plan(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    pb_view *v = V();
    cui_rect br;
    float body_w, side_w = 300.0f;
    int cols, writable;
    if (!s->available) {
        bb_panel_begin_id(sh, "pb-unavailable", bb_t(sh, "cnt.unavailable_title"), "database");
        bb_status_line(sh, "circle-alert", BB_ROLE_TEXT_MUTED, bb_t(sh, s->reason_key ? s->reason_key : "cnt.no_workspace"));
        if (cui_button(ui, bb_t(sh, "cnt.choose_workspace"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
            bbf_error e;
            bb_router_navigate_id(&sh->st->router, "AUTH-03", NULL, 0, &e);
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.choose_workspace"), "", 0u);
        bb_panel_end(sh);
        return;
    }
    scope_check(s);
    if (!v->loaded || v->frame + 1 != sh->frame_count) load(sh, s);   /* page (re-)entered: re-read */
    v->frame = sh->frame_count;
    if (s->fixture) cui_badge(ui, s->fixture, .tone = CUI_TONE_WARNING, .icon = CUI_ICON_INFO);
    if (v->rc != BBF_OK) {
        bb_panel_begin_id(sh, "pb-error", bb_t(sh, "pb.load_failed"), "circle-x");
        bb_status_line(sh, "circle-x", BB_ROLE_ERROR, v->err);
        if (cui_button(ui, bb_t(sh, "common.retry"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) request(PB_ACT_RETRY, 0);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.retry"), "", 0u);
        bb_panel_end(sh);
        run_pending(sh);
        return;
    }
    writable = can(v, BB_ACT_WRITE);
    rebuild_rows(sh);
    compose_msg(sh);
    if (v->msg[0])
        bb_status_line(sh, v->msg_role == BB_ROLE_SUCCESS ? "circle-check" : v->msg_role == BB_ROLE_ERROR ? "circle-x" : "info", v->msg_role, v->msg);
    if (!writable) {
        const char *k = bb_authz_reason_key(&v->authz);
        bb_status_line(sh, "lock", BB_ROLE_WARNING, bb_t(sh, k ? k : "cnt.auth.unavailable"));
    }
    /* responsive (BB-UX02 S-07): three columns from 1100 px of body; below, settings | (apply, changes) from 760 px,
     * else one column. The one Apply action is always above the changes it applies */
    br = cui_get_rect(ui, cui_make_id(ui, "pb-body"));
    body_w = br.w > 0.0f ? br.w : (float)sh->width - (sh->st->sidebar_collapsed ? 68.0f : 252.0f) - 52.0f - (sh->dock_open ? 341.0f : 0.0f);
    cols = body_w >= 1100.0f ? 3 : body_w >= 760.0f ? 2 : 1;
    if (cols == 2) side_w = 280.0f;
    cui_box_begin(ui, &(cui_box){ .id = "pb-body", .width = CUI_FILL, .gap = 14, .align = CUI_ALIGN_START, .dir = cols > 1 ? CUI_ROW : CUI_COLUMN });
    cui_column(ui, .width = cols > 1 ? CUI_PX(side_w) : CUI_FILL, .gap = 14, .id = "pb-left") {
        horizon_panel(sh);
        days_panel(sh);
        blocked_panel(sh);
    }
    cui_column(ui, .width = CUI_FILL, .gap = 14, .id = "pb-main") {
        if (cols < 3) apply_panel(sh, writable);   /* the one action stays in view above the changes */
        proposed_panel(sh, writable);
        if (cols < 3) { created_panel(sh); unavailable_regions(sh); }
    }
    if (cols == 3) {
        cui_column(ui, .width = CUI_PX(side_w), .gap = 14, .id = "pb-right") {
            apply_panel(sh, writable);
            created_panel(sh);
            unavailable_regions(sh);
        }
    }
    cui_box_end(ui);
    run_pending(sh);   /* lifetime boundary: no row pointer of this frame is used after this point */
}

int bb_plan_header(bb_shell *sh, int screen, char *sub, size_t cap) {
    const bb_content_service *s = bb_content_svc();
    pb_view *v = V();
    char r[160], rv[48];
    if (screen != bb_router_find_id("PLAN-03") || !s->available || !v->loaded || v->rc != BBF_OK) return 0;
    range_text(sh, v->set.start, v->set.end, r, sizeof r);
    if (v->head.present) {
        char t[48];
        pb_fmt(t, sizeof t, "\xE2\x81\xA6r%lld\xE2\x81\xA9", v->head.rev);
        tpl2(rv, sizeof rv, bb_t(sh, "pb.hdr_rev"), t, NULL);
    } else bbf_strlcpy(rv, bb_t(sh, "pb.hdr_none"), sizeof rv);
    {
        char a[300];
        tpl2(a, sizeof a, bb_t(sh, "pb.hdr"), rv, r);
        if (v->zone_rc == BBF_OK) pb_fmt(sub, cap, "%s \xC2\xB7 %s", a, v->zone);
        else bbf_strlcpy(sub, a, cap);
    }
    return 1;
}

/* ---------------------------------------------------------------- tests */
void bb_plan_t_reset(void) { pb_view *v = V(); drop(v); memset(v, 0, sizeof *v); v->init = 1; }
void bb_plan_t_horizon(int hz, const char *start, const char *end) {
    pb_view *v = V();
    int d;
    if (hz >= 0 && hz < BB_HZ_COUNT) v->set.horizon = hz;
    if (start && !parse_date_field(start, &d)) v->set.start = d;
    if (end && !parse_date_field(end, &d)) v->set.end = d;
    v->set.end = bb_plan_horizon_end(v->set.horizon, v->set.start, v->set.end);
    fields_from_set(v);
}
void bb_plan_t_days(unsigned mask) { V()->set.days_mask = mask & 0x7Fu; }
int bb_plan_t_add_blocked(bb_shell *sh, const char *start, const char *end, int kind, const char *note) {
    pb_view *v = V();
    bbf_strlcpy(v->b_start, start ? start : "", sizeof v->b_start);
    bbf_strlcpy(v->b_end, end ? end : "", sizeof v->b_end);
    bbf_strlcpy(v->b_note, note ? note : "", sizeof v->b_note);
    v->b_kind = kind;
    return act_add_block(sh);
}
int bb_plan_t_remove_blocked(int i) { return act_del_block(i); }
int bb_plan_t_set_title(const char *date, const char *title) {
    pb_view *v = V();
    int d;
    pb_title *t;
    if (parse_date_field(date, &d) || !(t = title_slot(v, d, 1))) return BBF_E_ARG;
    bbf_strlcpy(t->t, title ? title : "", sizeof t->t);
    t->user = 1;
    return BBF_OK;
}
int bb_plan_t_select(const char *date, int sel) {
    pb_view *v = V();
    int d;
    if (parse_date_field(date, &d)) return BBF_E_ARG;
    selov_set(v, d, sel);
    return BBF_OK;
}
void bb_plan_t_counts(int *nn, int *nu, int *nc, int *ns, int *nsk) {
    pb_view *v = V();
    int a, b, c, e;
    counts(v, &a, &b, &c, &e);
    if (nn) *nn = a;
    if (nu) *nu = b;
    if (nc) *nc = c;
    if (ns) *ns = e;
    if (nsk) *nsk = v->skipped;
}
int bb_plan_t_row(const char *date, int *kind, int *reason) {
    pb_view *v = V();
    int d, i;
    if (parse_date_field(date, &d)) return BBF_E_ARG;
    for (i = 0; i < v->nrows; i++)
        if (v->rows[i].slot == d) { if (kind) *kind = v->rows[i].kind; if (reason) *reason = v->rows[i].reason; return 0; }
    return BBF_E_NOT_FOUND;
}
int bb_plan_t_save(bb_shell *sh) { rebuild_rows(sh); return act_save(sh); }
int bb_plan_t_approve(bb_shell *sh) { return act_approve(sh); }
int bb_plan_t_apply(bb_shell *sh) { rebuild_rows(sh); return act_apply(sh); }
int bb_plan_t_created(int i, char id[37]) {
    pb_view *v = V();
    if (i < 0 || i >= v->ncreated) { id[0] = 0; return BBF_E_ARG; }
    bbf_strlcpy(id, v->created[i], 37);
    return BBF_OK;
}
int bb_plan_t_open_created(bb_shell *sh, int i) { return act_open(sh, i); }
const char *bb_plan_t_message(void) { return V()->msg; }
const char *bb_plan_t_refusal(void) { return V()->refusal; }
int bb_plan_t_dirty(void) { return dirty(V()); }
int bb_plan_t_approval_effective(void) { return V()->appr.effective; }
int bb_plan_t_payload_edited(void) { return payload_edited(V()); }
int bb_plan_t_board_too_large(void) { return V()->too_large; }
int bb_plan_t_compat_rc(void) { return V()->compat_rc; }
const char *bb_plan_t_compat_version(void) { return V()->compat_ver; }
const char *bb_plan_t_digest(void) { return V()->digest; }
int bb_plan_t_writable(void) { return can(V(), BB_ACT_WRITE); }
