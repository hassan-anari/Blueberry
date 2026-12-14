/* PH03-W03-A PLAN-02 Calendar acceptance (owner: B-UI). Headless native shell on the REAL C storage (SQLite WAL store,
 * bbf_storage_sync 1.4.0) bound through bbf_ui_context exactly as the composition root binds it: no fixture, no
 * adapter, no mock. Setup writes that a user could not make on this page (a concurrent edit from a second handle, a
 * timed publication entry, an entry written on a linked workspace) go through the same public storage API and are
 * labelled "setup".
 *
 *  CAL-T01 date conversion: strict Gregorian dates and leap years, Jalali month lengths and leap Esfand, round trip of
 *          every day 1990..2060, known anchors (Nowruz 1403 / 1404 / 1405, 16 Azar 1405 = 7 Dec 2026)
 *  CAL-T02 no context / no workspace: honest unavailable state
 *  CAL-T03 loading state then the empty calendar of a real brand scope; unavailable panels state their reason
 *  CAL-T04 create all-day filming / editing / approval entries (page control and shared action); stored data shape
 *  CAL-T05 brand and workspace isolation; scope switch drops what was loaded
 *  CAL-T06 move bound to the exact base: only start_date / end_date change, rev + 1; content_item untouched
 *  CAL-T07 depends_on: warning before / after, unresolved reference, explicit "Move anyway"
 *  CAL-T08 exact-base conflict: a second-handle edit makes the page's move and delete refusals; storage head untouched
 *  CAL-T09 delete (confirmed) writes a tombstone
 *  CAL-T10 timed publication (setup): shown with its stored local time and zone, read only, never re-resolved; the
 *          page cannot create publication or timed entries
 *  CAL-T11 content navigation: Open content -> PLAN-04 on the exact content id (head); unknown content is unavailable
 *  CAL-T12 close / reopen persistence (new store handle)
 *  CAL-T13 Month / Week / List, Previous / Next / Today, Jalali / Gregorian; keyboard focus; EN/FA x dark/light at
 *          1600x1000 and 1280x720; 125 % and 150 % scale
 *  CAL-T14 linked workspace: read only (writes refused by the model, nothing written), pending-sync badge
 *  CAL-T15 R02 design delta (QA #102 D-01..D-11): grid geometry and fill, page controls in the sub-nav row, 22 px chips,
 *          Month -> Week / List below 120 x 96 cells without changing the user's choice, 1280 x 800 collapsed Month,
 *          Show labels, FA "shamsi" label (runs before CAL-T14, which links the workspace) */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_calendar.h"
#include "bb_shell_calendar.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "../../src/storage/bb_stg_policy.h"   /* R02 baseline merge: PH03-W02-I02 linked writes need the composition root's role */
#include <cJSON.h>
#include <stdlib.h>
#include <time.h>
#if defined(_WIN32)
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir(p, 0755)
#endif

#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
#ifndef BB_UI_EVIDENCE
#define BB_UI_EVIDENCE "."
#endif

static int snap(bb_shell *sh, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/W03A_%s.png", BB_UI_EVIDENCE, name);
    return bb_shell_write_png(sh, path);
}
static void set_look(bb_ui_state *st, int fa, int light) {
    bb_theme_cancel(&st->theme);
    bb_theme_set_mode(&st->theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(st, NULL);
    bb_ui_state_set_locale(st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
}
static void go(bb_shell *sh, bb_ui_state *st, const char *path) {
    bbf_error e;
    bb_router_navigate_path(&st->router, path, &e);
    tk_frames(sh, 6);
}
static int tree_has(bb_shell *sh, const char *needle) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++) {
        if (t->nodes[i].rect.w <= 0) continue;
        if (t->nodes[i].name && strstr(t->nodes[i].name, needle)) return 1;
        if (t->nodes[i].value && strstr(t->nodes[i].value, needle)) return 1;
    }
    return 0;
}
static unsigned state_of(bb_shell *sh, const char *name) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i = tk_find(sh, name, NULL);
    return i >= 0 ? t->nodes[i].state : 0xFFFFFFFFu;
}
static const char *focused(bb_shell *sh) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++)
        if ((t->nodes[i].state & CUI_A11Y_FOCUSED) && t->nodes[i].name) return t->nodes[i].name;
    return "";
}
static int count_kind(bbf_store *s, const bbf_scope *sc, const char *kind) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, kind, 0, &e);
    cJSON *a = j ? cJSON_Parse(j) : NULL;
    int n = a ? cJSON_GetArraySize(a) : -1;
    cJSON_Delete(a);
    bbf_free(j);
    return n;
}
static long long head(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, char sha[65], char *data_out, size_t cap) {
    bbf_error e;
    char *j = bbf_entity_get_json(s, sc, kind, id, &e);
    cJSON *o = j ? cJSON_Parse(j) : NULL;
    long long rev = -1;
    if (o) {
        cJSON *r = cJSON_GetObjectItem(o, "rev"), *h = cJSON_GetObjectItem(o, "sha256"), *d = cJSON_GetObjectItem(o, "data");
        rev = cJSON_IsNumber(r) ? (long long)r->valuedouble : -1;
        if (cJSON_GetObjectItem(o, "deleted_at") && cJSON_IsString(cJSON_GetObjectItem(o, "deleted_at"))) rev = -2;
        if (sha) bbf_strlcpy(sha, cJSON_IsString(h) ? h->valuestring : "", 65);
        if (data_out && d) { char *t = cJSON_PrintUnformatted(d); bbf_strlcpy(data_out, t ? t : "", cap); cJSON_free(t); }
    }
    cJSON_Delete(o);
    bbf_free(j);
    return rev;
}
/* the calendar entry of the scope whose data contains needle (title), "" none */
static void entry_by(bbf_store *s, const bbf_scope *sc, const char *needle, char out[37]) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, "calendar_entry", 0, &e);
    bb_cal_entry *x = NULL;
    int n = bb_cal_rows_all(j, &x), i;
    out[0] = 0;
    for (i = 0; i < n; i++) if (x[i].has_title && strstr(x[i].title, needle)) { bbf_strlcpy(out, x[i].id, 37); break; }
    bb_cal_entries_free(x, n > 0 ? n : 0);
    bbf_free(j);
}
static void bump(bbf_ui_context *ctx) { ctx->generation++; }
static int today(void) {
    struct tm t;
    bb_localtime(time(NULL), &t);
    return bb_days_from_civil(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
}
static int days_of(const char *s) { int d = 0; bb_cal_date_parse(s, &d); return d; }

static void t01_dates(void) {
    int d, y, m, jy, jm, jd, gy, gm, gd, first, len, bad = 0, checked = 0;
    char buf[11];
    /* strict Gregorian dates, leap years */
    CHECK(bb_cal_date_parse("2024-02-29", &d) == 0);
    CHECK(bb_cal_date_parse("2000-02-29", &d) == 0);
    CHECK(bb_cal_date_parse("2025-02-29", &d) < 0);
    CHECK(bb_cal_date_parse("1900-02-29", &d) < 0);
    CHECK(bb_cal_date_parse("2026-13-01", &d) < 0);
    CHECK(bb_cal_date_parse("2026-04-31", &d) < 0);
    CHECK(bb_cal_date_parse("2026-1-01", &d) < 0);
    CHECK(bb_cal_date_parse("2026-01-01T00:00", &d) < 0);
    CHECK(bb_cal_date_parse("", &d) < 0 && bb_cal_date_parse(NULL, &d) < 0);
    CHECK(bb_cal_date_parse("2026-12-07", &d) == 0);
    bb_cal_date_fmt(d, buf);
    CHECK(!strcmp(buf, "2026-12-07"));
    CHECK_EQ_INT(bb_cal_greg_month_len(2024, 2), 29);
    CHECK_EQ_INT(bb_cal_greg_month_len(2100, 2), 28);
    /* anchors (design layout: Mon 7 Dec = 16 Azar 1405) */
    bb_to_jalali(2026, 12, 7, &jy, &jm, &jd);
    CHECK(jy == 1405 && jm == 9 && jd == 16);
    CHECK_EQ_INT(bb_weekday(days_of("2026-12-07")), 0);   /* Monday */
    bb_from_jalali(1403, 1, 1, &gy, &gm, &gd);
    CHECK(gy == 2024 && gm == 3 && gd == 20);
    bb_from_jalali(1404, 1, 1, &gy, &gm, &gd);
    CHECK(gy == 2025 && gm == 3 && gd == 21);
    bb_from_jalali(1405, 1, 1, &gy, &gm, &gd);
    CHECK(gy == 2026 && gm == 3 && gd == 21);
    /* Jalali month lengths: 31 x 6, 30 x 5, Esfand 30 in a leap year (1399, 1403, 1408) else 29 */
    for (m = 1; m <= 12; m++) {
        CHECK(bb_cal_jalali_month(1405, m, &first, &len) == 0);
        CHECK_EQ_INT(len, m <= 6 ? 31 : m <= 11 ? 30 : 29);
    }
    CHECK(bb_cal_jalali_month(1403, 12, &first, &len) == 0 && len == 30);
    CHECK(bb_cal_jalali_month(1399, 12, &first, &len) == 0 && len == 30);
    CHECK(bb_cal_jalali_month(1408, 12, &first, &len) == 0 && len == 30);
    CHECK(bb_cal_jalali_month(1404, 12, &first, &len) == 0 && len == 29);
    CHECK(bb_cal_jalali_month(1405, 13, &first, &len) < 0);
    bb_from_jalali(1403, 12, 30, &gy, &gm, &gd);
    CHECK(gy == 2025 && gm == 3 && gd == 20);
    bb_from_jalali(1404, 12, 30, &gy, &gm, &gd);   /* not a day: refused, never a neighbouring date */
    CHECK(gy == 0);
    /* round trip of every day 1990-01-01 .. 2060-12-31 and contiguity of Jalali months */
    for (d = days_of("1990-01-01"); d <= days_of("2060-12-31"); d++) {
        bb_date g = bb_civil_from_days(d);
        bb_to_jalali(g.y, g.m, g.d, &jy, &jm, &jd);
        bb_from_jalali(jy, jm, jd, &gy, &gm, &gd);
        if (gy != g.y || gm != g.m || gd != g.d) bad++;
        checked++;
    }
    CHECK_EQ_INT(bad, 0);
    for (y = 1370; y <= 1440; y++) {
        int total = 0, f0 = 0, prev_end = 0;
        for (m = 1; m <= 12; m++) {
            if (bb_cal_jalali_month(y, m, &first, &len) != 0) { bad++; continue; }
            if (m == 1) f0 = first;
            else if (first != prev_end) bad++;
            prev_end = first + len;
            total += len;
        }
        if (bb_cal_jalali_month(y + 1, 1, &first, &len) != 0 || first != f0 + total || (total != 365 && total != 366)) bad++;
    }
    CHECK_EQ_INT(bad, 0);
    printf("CAL-T01 done (%d days round-tripped)\n", checked);
}

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_store *wa = NULL, *wb = NULL, *wa2 = NULL;
    bbf_scope s_a1, s_a2, s_b1;
    char root[600], wsa[37], wsb[37], a1[37], a2[37], b1[37];
    char c_bazaar[37] = "", c_travel[37] = "", c_other_brand[37] = "", c_fa[37] = "";
    char e_film[37] = "", e_edit[37] = "", e_appr[37] = "", e_pub[37] = "", sha[65], sha2[65], data[4096], data2[4096];
    long long rev, crev;
    int i, fa, light, t0 = today(), mon;

    setvbuf(stdout, NULL, _IONBF, 0);
    MKDIR(BB_UI_EVIDENCE);
    bbf_platform_init(NULL);
    t01_dates();
    snprintf(root, sizeof root, "%s/ui-calendar-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    CHECK(bbf_mkdirs(root) == BBF_OK);
    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER);
    sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS);
    sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.generation = 1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.context = &ctx;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    st.reduce_motion = 1;
    st.reduce_motion_follow_os = 0;
    st.calendar_jalali = 0;
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_calendar");
    cui_a11y_enable(tk_ui(sh), true);

    /* ---- CAL-T02 unbound / no workspace */
    bb_services_bind(NULL);
    go(sh, &st, "work/calendar");
    CHECK(!bb_content_svc()->available);
    CHECK(tree_has(sh, bb_t(sh, "cnt.not_connected")));
    bb_services_bind(&ctx);
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "cnt.no_workspace")));
    CHECK(tree_has(sh, bb_t(sh, "cnt.choose_workspace")));
    snap(sh, "PLAN-02_no-workspace_en-dark_1600x1000");
    printf("CAL-T02 done\n");

    /* ---- real stores: workspace A (brands A1, A2), workspace B (brand B1) */
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Kooch Travel Studio", wsa, &e), BBF_OK);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Studio Beta", wsb, &e), BBF_OK);
    wa = bbf_store_open(&sc, wsa, &e);
    wb = bbf_store_open(&sc, wsb, &e);
    CHECK(wa != NULL && wb != NULL);
    if (!wa || !wb) return CHECK_DONE("test_ui_calendar");
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Travel", "fa", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(wa, "Alpha Tea", "en", a2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(wb, "Beta Travel", "fa", b1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a1, &s_a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a2, &s_a2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wb, b1, &s_b1, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s_a1;
    bump(&ctx);

    /* ---- CAL-T03 loading, then the empty calendar; unavailable functions say why */
    {
        unsigned before = (unsigned)bb_cal_t_loading();
        bbf_error ne;
        bb_router_navigate_path(&st.router, "work/calendar", &ne);
        tk_frames(sh, 1);
        CHECK((unsigned)bb_cal_t_loading() == before + 1);
        CHECK(tree_has(sh, bb_t(sh, "cal2.loading")));
        tk_frames(sh, 5);
    }
    CHECK(bb_content_svc()->available);
    CHECK_EQ_INT(bb_cal_t_entries(), 0);
    CHECK(bb_cal_t_writable());
    CHECK(tree_has(sh, bb_t(sh, "cal2.empty")));
    CHECK(tree_has(sh, bb_t(sh, "cal2.today")));
    CHECK(tree_has(sh, bb_t(sh, "cal2.occasions_why")));
    CHECK(state_of(sh, bb_t(sh, "cal2.rebalance")) & CUI_A11Y_DISABLED);
    CHECK(state_of(sh, bb_t(sh, "cal2.occasions")) & CUI_A11Y_DISABLED);
    CHECK(!(state_of(sh, bb_t(sh, "cal2.schedule")) & CUI_A11Y_DISABLED));
    snap(sh, "PLAN-02_empty_en-dark_1600x1000");
    printf("CAL-T03 done\n");

    /* ---- content of the scopes (the Content Workspace's own create) */
    CHECK_EQ_INT(bb_content_quick_add(sh, "Bazaar Story: Tajrish at noon"), BBF_OK);
    CHECK_EQ_INT(bb_content_quick_add(sh, "Travel Promo: the journey"), BBF_OK);
    CHECK_EQ_INT(bb_content_quick_add(sh, "جاده جایی تموم می‌شه که سفر شروع می‌شه (Road trip)"), BBF_OK);
    {
        char *j = bbf_entity_list_json(wa, &s_a1, "content_item", 0, &e);
        bb_cnt_row rows[8];
        int n = bb_cnt_rows(j, rows, 8);
        bbf_free(j);
        CHECK_EQ_INT(n, 3);
        for (i = 0; i < n; i++) {
            if (strstr(rows[i].title, "Bazaar")) bbf_strlcpy(c_bazaar, rows[i].id, 37);
            else if (strstr(rows[i].title, "Travel")) bbf_strlcpy(c_travel, rows[i].id, 37);
            else bbf_strlcpy(c_fa, rows[i].id, 37);
        }
    }
    {   /* content of another brand (A2): its id must never resolve in A1 */
        bbf_rev_ref r;
        char op[37];
        BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_create(wa, &s_a2, "content_item", NULL, "{\"title\":\"Tea of another brand\",\"stage\":\"draft\"}",
                                       c_other_brand, &r, op, &e), BBF_OK);
    }
    crev = head(wa, &s_a1, "content_item", c_bazaar, NULL, NULL, 0);
    CHECK(crev == 1);

    /* ---- CAL-T04 create through the page control and the shared action */
    mon = bb_week_first_day(t0, BBF_LOCALE_EN);
    go(sh, &st, "home");
    go(sh, &st, "work/calendar");
    bb_cal_t_select_day(mon);
    tk_frames(sh, 2);
    CHECK(tk_click(sh, bb_t(sh, "cal2.schedule")));
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "cal2.new_entry")));
    CHECK(tree_has(sh, bb_t(sh, "cal2.timed_unavailable")));
    {   /* type the title and press Create: a real filming entry on the selected day (no content picked) */
        cui_rect r = { 0, 0, 0, 0 };
        CHECK(tk_find(sh, bb_t(sh, "cal2.title_optional"), &r) >= 0);
        tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
        cui_input_text(tk_ui(sh), "Pack list day");
        tk_frames(sh, 2);
        CHECK(tk_click(sh, bb_t(sh, "cal2.create")));
        tk_frames(sh, 3);
    }
    CHECK_EQ_INT(count_kind(wa, &s_a1, "calendar_entry"), 1);
    CHECK(tree_has(sh, bb_t(sh, "cal2.created")));
    CHECK_EQ_INT(bb_cal_t_create(sh, BB_CALK_FILMING, c_bazaar, "Film: Bazaar Story", mon, 2, NULL), BBF_OK);
    entry_by(wa, &s_a1, "Film: Bazaar", e_film);
    CHECK(bb_uuid_valid(e_film));
    CHECK_EQ_INT(bb_cal_t_create(sh, BB_CALK_EDITING, c_bazaar, "Edit due: Bazaar Story", mon + 3, 1, e_film), BBF_OK);
    entry_by(wa, &s_a1, "Edit due", e_edit);
    CHECK_EQ_INT(bb_cal_t_create(sh, BB_CALK_APPROVAL, c_travel, "Approve: Travel Promo", mon + 4, 1, NULL), BBF_OK);
    entry_by(wa, &s_a1, "Approve", e_appr);
    CHECK_EQ_INT(bb_cal_t_create(sh, BB_CALK_FILMING, c_fa, "فیلم‌برداری: جادهٔ کویر (Desert Road)", mon + 5, 1, NULL), BBF_OK);
    CHECK_EQ_INT(bb_cal_t_create(sh, BB_CALK_EDITING, c_travel, NULL, mon + 9, 1, NULL), BBF_OK);   /* named by its content */
    CHECK_EQ_INT(bb_cal_t_create(sh, BB_CALK_PUBLICATION, c_travel, "nope", mon, 1, NULL), BBF_E_ARG);   /* never created here */
    CHECK_EQ_INT(bb_cal_t_create(sh, BB_CALK_FILMING, c_travel, "too long", mon, 40, NULL), BBF_E_ARG);
    CHECK_EQ_INT(count_kind(wa, &s_a1, "calendar_entry"), 6);
    rev = head(wa, &s_a1, "calendar_entry", e_edit, sha, data, sizeof data);
    CHECK(rev == 1);
    CHECK(strstr(data, "\"all_day\":true") && strstr(data, "\"kind\":\"editing\"") && strstr(data, e_film) && strstr(data, c_bazaar));
    {
        char sd[11], q[40];
        bb_cal_date_fmt(mon + 3, sd);
        snprintf(q, sizeof q, "\"start_date\":\"%s\"", sd);
        CHECK(strstr(data, q) != NULL);
        CHECK(!strstr(data, "\"start\":"));   /* all-day: no ScheduledTime, no guessed instant */
    }
    tk_frames(sh, 3);
    CHECK(tree_has(sh, "Film: Bazaar Story"));
    CHECK(tree_has(sh, "Travel Promo: the journey"));   /* the untitled editing entry is named by its content */
    snap(sh, "PLAN-02_populated-month_en-dark_1600x1000");
    printf("CAL-T04 done\n");

    /* ---- CAL-T05 isolation: brand A2 and workspace B never show A1's entries */
    ctx.scope = s_a2;
    bump(&ctx);
    tk_frames(sh, 4);
    CHECK_EQ_INT(bb_cal_t_entries(), 0);
    CHECK(!tree_has(sh, "Film: Bazaar Story"));
    ctx.workspace = wb;
    ctx.scope = s_b1;
    bump(&ctx);
    tk_frames(sh, 4);
    CHECK_EQ_INT(bb_cal_t_entries(), 0);
    CHECK(!tree_has(sh, "Film: Bazaar Story"));
    CHECK_EQ_INT(count_kind(wb, &s_b1, "calendar_entry"), 0);
    CHECK_EQ_INT(bb_cal_t_select_entry(e_film), -1);   /* nothing of another scope is kept */
    ctx.workspace = wa;
    ctx.scope = s_a1;
    bump(&ctx);
    tk_frames(sh, 4);
    CHECK_EQ_INT(bb_cal_t_entries(), 6);
    printf("CAL-T05 done\n");

    /* ---- CAL-T06 move (exact base): only the dates change */
    CHECK_EQ_INT(bb_cal_t_select_entry(e_appr), 0);
    tk_frames(sh, 2);
    CHECK(tree_has(sh, bb_t(sh, "cal2.approval_note")));   /* an approval date is not an approval */
    head(wa, &s_a1, "calendar_entry", e_appr, sha, data, sizeof data);
    CHECK(tk_click(sh, bb_t(sh, "cal2.later")));
    tk_frames(sh, 3);
    rev = head(wa, &s_a1, "calendar_entry", e_appr, sha2, data2, sizeof data2);
    CHECK(rev == 2);
    {
        cJSON *a = cJSON_Parse(data), *b = cJSON_Parse(data2), *x;
        int same = 1;
        char sd[11];
        bb_cal_date_fmt(mon + 5, sd);
        cJSON_ArrayForEach(x, a) {
            cJSON *y = cJSON_GetObjectItem(b, x->string);
            if (!strcmp(x->string, "start_date") || !strcmp(x->string, "end_date")) {
                if (!cJSON_IsString(y) || strcmp(y->valuestring, sd)) same = 0;
            } else if (!y || !cJSON_Compare(x, y, 1)) same = 0;
        }
        CHECK(same && cJSON_GetArraySize(a) == cJSON_GetArraySize(b));
        cJSON_Delete(a);
        cJSON_Delete(b);
    }
    CHECK(tree_has(sh, bb_t(sh, "cal2.moved")));
    CHECK_EQ_INT(head(wa, &s_a1, "content_item", c_travel, NULL, NULL, 0), 1);   /* no content_item write, no stage change */
    printf("CAL-T06 done\n");

    /* ---- CAL-T07 depends_on: editing (depends on filming mon..mon+1) */
    CHECK_EQ_INT(bb_cal_t_select_entry(e_edit), 0);
    tk_frames(sh, 2);
    CHECK(tree_has(sh, bb_t(sh, "cal2.depends_on")));
    rev = head(wa, &s_a1, "calendar_entry", e_edit, sha, NULL, 0);
    CHECK_EQ_INT(bb_cal_t_move(sh, mon, 0), BBF_E_STATE);   /* before filming ends: warning, nothing written */
    CHECK(bb_cal_t_warning());
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "cal2.warn_before")));
    CHECK(tree_has(sh, bb_t(sh, "cal2.move_anyway")));
    snap(sh, "PLAN-02_dependency-warning_en-dark_1600x1000");
    CHECK_EQ_INT(head(wa, &s_a1, "calendar_entry", e_edit, NULL, NULL, 0), rev);
    CHECK(tk_click(sh, bb_t(sh, "common.cancel")));
    tk_frames(sh, 2);
    CHECK(!bb_cal_t_warning());
    CHECK_EQ_INT(bb_cal_t_move(sh, mon + 1, 0), BBF_OK);   /* the day filming ends: allowed without a warning */
    CHECK_EQ_INT(head(wa, &s_a1, "calendar_entry", e_edit, NULL, NULL, 0), rev + 1);
    CHECK_EQ_INT(bb_cal_t_select_entry(e_film), 0);           /* filming later than its dependent editing starts */
    CHECK_EQ_INT(bb_cal_t_move(sh, mon + 1, 0), BBF_E_STATE);
    tk_frames(sh, 2);
    CHECK(tree_has(sh, bb_t(sh, "cal2.warn_dependent")));
    CHECK(tk_click(sh, bb_t(sh, "cal2.move_anyway")));          /* the explicit confirmation writes */
    tk_frames(sh, 3);
    CHECK_EQ_INT(head(wa, &s_a1, "calendar_entry", e_film, NULL, NULL, 0), 2);
    CHECK_EQ_INT(bb_cal_t_move(sh, mon, 1), BBF_OK);            /* back */
    printf("CAL-T07 done\n");

    /* ---- CAL-T08 exact-base conflict (setup: a concurrent edit from a second handle) */
    {
        bbf_store *w2 = bbf_store_open(&sc, wsa, &e);
        bbf_rev_ref r;
        char op[37], nd[4096];
        CHECK(w2 != NULL);
        CHECK_EQ_INT(bb_cal_t_select_entry(e_appr), 0);
        rev = head(w2, &s_a1, "calendar_entry", e_appr, sha, data, sizeof data);
        snprintf(nd, sizeof nd, "%s", data);
        {
            cJSON *d = cJSON_Parse(nd);
            char *t;
            cJSON_ReplaceItemInObject(d, "title", cJSON_CreateString("Approve: Travel Promo (changed elsewhere)"));
            t = cJSON_PrintUnformatted(d);
            BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
            CHECK_EQ_INT(bbf_entity_update(w2, &s_a1, "calendar_entry", e_appr, rev, sha, t, &r, op, &e), BBF_OK);
            cJSON_free(t);
            cJSON_Delete(d);
        }
        CHECK_EQ_INT(bb_cal_t_move(sh, mon + 6, 0), BBF_E_CONFLICT);   /* the page still holds rev, not rev + 1 */
        CHECK_EQ_INT(head(wa, &s_a1, "calendar_entry", e_appr, sha2, data2, sizeof data2), rev + 1);
        CHECK(strstr(data2, "changed elsewhere") != NULL && strcmp(data2, data) != 0);
        tk_frames(sh, 3);
        CHECK(tree_has(sh, bb_t(sh, "cal2.stale")));
        CHECK(tree_has(sh, "changed elsewhere"));                     /* the page re-read the current head */
        snap(sh, "PLAN-02_stale-refused_en-dark_1600x1000");
        /* a delete on a stale base is refused the same way */
        rev = head(w2, &s_a1, "calendar_entry", e_appr, sha, data, sizeof data);
        BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_update(w2, &s_a1, "calendar_entry", e_appr, rev, sha, data, &r, op, &e), BBF_OK);
        CHECK_EQ_INT(bb_cal_t_delete(sh), BBF_E_CONFLICT);
        CHECK(head(wa, &s_a1, "calendar_entry", e_appr, NULL, NULL, 0) > 0);   /* not deleted */
        bbf_store_close(w2);
    }
    printf("CAL-T08 done\n");

    /* ---- CAL-T09 delete through the page (confirmed) */
    {
        char tmp[37];
        CHECK_EQ_INT(bb_cal_t_create(sh, BB_CALK_APPROVAL, NULL, "Temporary hold", mon + 2, 1, NULL), BBF_OK);
        entry_by(wa, &s_a1, "Temporary hold", tmp);
        CHECK_EQ_INT(bb_cal_t_select_entry(tmp), 0);
        tk_frames(sh, 2);
        CHECK(tk_click(sh, bb_t(sh, "cal2.delete")));
        tk_frames(sh, 2);
        CHECK(tk_click(sh, bb_t(sh, "cal2.delete_confirm")));
        tk_frames(sh, 3);
        CHECK_EQ_INT(head(wa, &s_a1, "calendar_entry", tmp, NULL, NULL, 0), -2);   /* tombstone */
        CHECK(tree_has(sh, bb_t(sh, "cal2.deleted")));
        CHECK_EQ_INT(count_kind(wa, &s_a1, "calendar_entry"), 6);
    }
    printf("CAL-T09 done\n");

    /* ---- CAL-T10 timed publication (setup write: another writer's valid timed entry) */
    {
        bbf_rev_ref r;
        char op[37], d[600], ld[11];
        bb_cal_date_fmt(mon + 2, ld);
        snprintf(d, sizeof d, "{\"content_id\":\"%s\",\"kind\":\"publication\",\"title\":\"Publish: Travel Promo\",\"all_day\":false,"
                 "\"start\":{\"utc\":\"%sT15:00:00Z\",\"local\":\"%sT18:30:00\",\"time_zone\":\"Asia/Tehran\"},\"end\":null,"
                 "\"depends_on\":[\"%s\"]}", c_travel, ld, ld, e_appr);
        BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_create(wa, &s_a1, "calendar_entry", NULL, d, e_pub, &r, op, &e), BBF_OK);
        go(sh, &st, "home");
        go(sh, &st, "work/calendar");
        CHECK_EQ_INT(bb_cal_t_select_entry(e_pub), 0);
        tk_frames(sh, 3);
        CHECK(tree_has(sh, "Publish: Travel Promo"));
        CHECK(tree_has(sh, bb_t(sh, "cal2.timed_readonly")));
        CHECK(tree_has(sh, bb_t(sh, "cal2.pub_status_unavailable")));
        CHECK(state_of(sh, bb_t(sh, "cal2.later")) & CUI_A11Y_DISABLED);
        CHECK(state_of(sh, bb_t(sh, "cal2.delete")) & CUI_A11Y_DISABLED);
        rev = head(wa, &s_a1, "calendar_entry", e_pub, sha, data, sizeof data);
        CHECK_EQ_INT(bb_cal_t_move(sh, mon + 3, 1), BBF_E_STATE);
        CHECK_EQ_INT(bb_cal_t_delete(sh), BBF_E_STATE);
        CHECK_EQ_INT(head(wa, &s_a1, "calendar_entry", e_pub, sha2, data2, sizeof data2), rev);
        CHECK(!strcmp(data, data2) && strstr(data2, "T15:00:00Z"));   /* the stored instant is never re-resolved */
        {   /* dependency on a timed entry cannot be checked: said so */
            bb_cal_dep_report rep;
            bb_cal_entry *x = NULL;
            char *j = bbf_entity_list_json(wa, &s_a1, "calendar_entry", 0, &e);
            int n = bb_cal_rows_all(j, &x), k = bb_cal_find(x, n, e_appr);
            bbf_free(j);
            CHECK(k >= 0);
            if (k >= 0) {
                bb_cal_dep_check(x, n, k, x[k].start_day, x[k].end_day, &rep);
                CHECK(rep.unresolved >= 1);
            }
            bb_cal_entries_free(x, n);
        }
        snap(sh, "PLAN-02_timed-publication_en-dark_1600x1000");
    }
    printf("CAL-T10 done\n");

    /* ---- CAL-T11 content navigation on the exact id; unknown content is unavailable */
    CHECK_EQ_INT(bb_cal_t_select_entry(e_film), 0);
    tk_frames(sh, 2);
    {
        char nm[200];
        snprintf(nm, sizeof nm, "%s %s", bb_t(sh, "cnt.open"), "Bazaar Story: Tajrish at noon");
        CHECK(tk_click(sh, nm));
        tk_frames(sh, 6);
        CHECK(!strcmp(bb_router_id(bb_router_current(&st.router)->index), "PLAN-04"));
        CHECK(tree_has(sh, c_bazaar));
    }
    {   /* an entry that names another brand's content (setup): the id never resolves here */
        bbf_rev_ref r;
        char op[37], d[600], sd[11], oid[37];
        bb_cal_date_fmt(mon + 6, sd);
        snprintf(d, sizeof d, "{\"content_id\":\"%s\",\"kind\":\"filming\",\"title\":\"Foreign content day\",\"all_day\":true,"
                 "\"start_date\":\"%s\",\"end_date\":\"%s\",\"depends_on\":[\"0e0e0e0e-0000-4000-8000-00000000dead\"]}", c_other_brand, sd, sd);
        BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_create(wa, &s_a1, "calendar_entry", NULL, d, oid, &r, op, &e), BBF_OK);
        go(sh, &st, "work/calendar");
        CHECK_EQ_INT(bb_cal_t_select_entry(oid), 0);
        tk_frames(sh, 3);
        CHECK(tree_has(sh, bb_t(sh, "cal2.content_unavailable_why")));
        CHECK(state_of(sh, bb_t(sh, "cal2.open_content")) & CUI_A11Y_DISABLED);
        CHECK(tree_has(sh, bb_t(sh, "cal2.dep_unresolved")));        /* unresolved dependency: truthful */
        CHECK(!tree_has(sh, "Tea of another brand"));
        CHECK_EQ_INT(bb_cal_t_move(sh, mon + 7, 0), BBF_E_STATE);    /* unresolved: confirmation required */
        CHECK(bb_cal_t_warning());
        tk_frames(sh, 2);
        CHECK(tree_has(sh, bb_t(sh, "cal2.warn_unresolved")));
        CHECK_EQ_INT(bb_cal_t_move(sh, mon + 7, 1), BBF_OK);
    }
    printf("CAL-T11 done\n");

    /* ---- CAL-T12 close / reopen persistence */
    bbf_store_close(wa);
    ctx.workspace = NULL;
    bump(&ctx);
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "cnt.no_workspace")));
    wa2 = bbf_store_open(&sc, wsa, &e);
    CHECK(wa2 != NULL);
    wa = wa2;
    ctx.workspace = wa;
    bump(&ctx);
    tk_frames(sh, 4);
    CHECK_EQ_INT(bb_cal_t_entries(), 8);
    CHECK(tree_has(sh, "Film: Bazaar Story"));
    printf("CAL-T12 done\n");

    /* ---- CAL-T13 views, navigation, calendars, focus, looks, sizes, scale */
    bb_cal_t_select_day(mon);
    bb_cal_t_view(BB_CALV_WEEK);
    tk_frames(sh, 3);
    CHECK(tree_has(sh, "Edit due: Bazaar Story"));
    snap(sh, "PLAN-02_week_en-dark_1600x1000");
    bb_cal_t_view(BB_CALV_LIST);
    tk_frames(sh, 3);
    CHECK(tree_has(sh, "Film: Bazaar Story"));
    snap(sh, "PLAN-02_list_en-dark_1600x1000");
    bb_cal_t_view(BB_CALV_MONTH);
    tk_frames(sh, 2);
    {
        int d0 = bb_cal_t_selected_day();
        CHECK(tk_click(sh, bb_t(sh, "cal2.next")));
        tk_frames(sh, 2);
        CHECK(bb_cal_t_selected_day() > d0);
        CHECK(tk_click(sh, bb_t(sh, "cal2.previous")));
        tk_frames(sh, 2);
        CHECK(tk_click(sh, bb_t(sh, "cal2.previous")));
        tk_frames(sh, 2);
        CHECK(bb_cal_t_selected_day() < d0);
        CHECK(tk_click(sh, bb_t(sh, "cal2.today")));
        tk_frames(sh, 2);
        CHECK_EQ_INT(bb_cal_t_selected_day(), t0);
    }
    {   /* keyboard: Tab reaches the view control, Today and an entry */
        int r_today = 0, r_entry = 0;
        for (i = 0; i < 120; i++) {
            const char *f;
            tk_key(sh, CUI_KEY_TAB, 0);
            f = focused(sh);
            if (getenv("CAL_FOCUS_TRACE")) printf("focus %d: %s\n", i, f);
            if (f && !strcmp(f, bb_t(sh, "cal2.today"))) r_today = 1;
            if (f && !strncmp(f, bb_t(sh, "cal2.select_entry"), strlen(bb_t(sh, "cal2.select_entry")))) r_entry = 1;
        }
        printf("CAL-T13 focus today=%d entry=%d\n", r_today, r_entry);
        CHECK(r_today);
        CHECK(r_entry);
    }
    bb_cal_t_select_day(mon);
    CHECK_EQ_INT(bb_cal_t_select_entry(e_edit), 0);
    for (fa = 0; fa < 2; fa++)
        for (light = 0; light < 2; light++) {
            char nm[96];
            set_look(&st, fa, light);
            st.calendar_jalali = fa;
            bb_shell_resize(sh, 1600, 1000, 1.0f);
            tk_frames(sh, 4);
            CHECK(tree_has(sh, bb_t(sh, "cal2.month")));
            snprintf(nm, sizeof nm, "PLAN-02_populated_%s-%s_1600x1000", fa ? "fa" : "en", light ? "light" : "dark");
            CHECK(snap(sh, nm) == 0);
            bb_shell_resize(sh, 1280, 720, 1.0f);
            tk_frames(sh, 4);
            snprintf(nm, sizeof nm, "PLAN-02_populated_%s-%s_1280x720", fa ? "fa" : "en", light ? "light" : "dark");
            CHECK(snap(sh, nm) == 0);
        }
    {   /* FA: Persian digits and month names in the period line; directional icons follow the locale */
        char a[64];
        set_look(&st, 1, 0);
        st.calendar_jalali = 1;
        bb_shell_resize(sh, 1600, 1000, 1.0f);
        tk_frames(sh, 4);
        bb_digits(BBF_LOCALE_FA, st.digits, "1405", a, sizeof a);
        printf("CAL-T13 fa digits '%s'\n", a);
        CHECK(tree_has(sh, bb_t(sh, "cal2.previous")) && tree_has(sh, bb_t(sh, "cal2.next")));
        bb_cal_t_view(BB_CALV_WEEK);
        tk_frames(sh, 3);
        snap(sh, "PLAN-02_week_fa-dark_1600x1000");
        bb_cal_t_view(BB_CALV_LIST);
        tk_frames(sh, 3);
        snap(sh, "PLAN-02_list_fa-dark_1600x1000");
        bb_cal_t_view(BB_CALV_MONTH);
    }
    {   /* 125 % and 150 % (headless software renderer: the same layout at a higher pixel density) */
        static const float scales[2] = { 1.25f, 1.5f };
        int k;
        for (k = 0; k < 2; k++) {
            char nm[96];
            set_look(&st, 0, 1);
            st.calendar_jalali = 0;
            bb_shell_resize(sh, 1280, 720, scales[k]);
            tk_frames(sh, 4);
            CHECK(tree_has(sh, bb_t(sh, "cal2.month")));
            snprintf(nm, sizeof nm, "PLAN-02_populated_en-light_1280x720_%dpct", (int)(scales[k] * 100.0f + 0.5f));
            CHECK(snap(sh, nm) == 0);
            set_look(&st, 1, 0);
            st.calendar_jalali = 1;
            tk_frames(sh, 4);
            snprintf(nm, sizeof nm, "PLAN-02_populated_fa-dark_1280x720_%dpct", (int)(scales[k] * 100.0f + 0.5f));
            CHECK(snap(sh, nm) == 0);
        }
        bb_shell_resize(sh, 1600, 1000, 1.0f);
        set_look(&st, 0, 0);
        st.calendar_jalali = 0;
        tk_frames(sh, 3);
    }
    printf("CAL-T13 done\n");

    /* ---- CAL-T15 (R02 design delta, QA #102 D-01..D-11): grid geometry, page controls in the sub-nav row, chip
     *      metrics, minimum-size fallback that keeps the user's choice, Show labels, FA "شمسی" */
    {
        cui_rect m, sd, r;
        float cw, ch;
        int k, chip22 = 0;
        set_look(&st, 0, 0);
        st.calendar_jalali = 0;
        st.sidebar_collapsed = 0;
        bb_cal_t_view(BB_CALV_MONTH);
        bb_cal_t_select_day(t0);
        bb_shell_resize(sh, 1600, 1000, 1.0f);
        tk_frames(sh, 8);
        bb_cal_t_layout(&m, &sd, &cw, &ch);
        printf("CAL-T15 1600x1000 grid y=%.0f..%.0f w=%.0f side w=%.0f gap=%.0f cell %.1fx%.1f\n", m.y, m.y + m.h, m.w, sd.w,
               sd.x > m.x ? sd.x - (m.x + m.w) : m.x - (sd.x + sd.w), cw, ch);
        CHECK_EQ_INT(bb_cal_t_view_shown(), BB_CALV_MONTH);
        CHECK_EQ_INT(bb_cal_t_auto_reason(), 0);
        CHECK(m.y > 100.0f && m.y <= 140.0f);                       /* D-03: no second toolbar row above the grid */
        CHECK(m.y + m.h >= 965.0f && m.y + m.h <= 990.0f);          /* D-04: the grid fills to ~20 px above the bottom */
        CHECK(sd.w >= 319.0f && sd.w <= 321.0f);                     /* D-04: side column 320 */
        CHECK(cw >= 120.0f && ch >= 96.0f);
        CHECK(tk_find(sh, bb_t(sh, "cal2.today"), &r) >= 0);        /* D-03: Today sits in the sub-nav row (y 74..122) */
        printf("CAL-T15 today button y=%.0f h=%.0f\n", r.y, r.h);
        CHECK(r.y > 74.0f && r.y + r.h < 122.0f);
        for (k = 0; k < 40 && !chip22; k++) {                        /* D-05: grid chips are 22 px high */
            if (tk_find_ex(sh, bb_t(sh, "cal2.select_entry"), k, 1, &r) < 0) break;
            if (r.x >= m.x && r.x + r.w <= m.x + m.w && r.h >= 21.0f && r.h <= 23.0f) chip22 = 1;
        }
        CHECK(chip22);
        CHECK(tree_has(sh, "Editing deadlines"));                    /* D-07 approved labels */
        CHECK(tree_has(sh, "Approvals"));
        CHECK(snap(sh, "PLAN-02_r02_month_en-dark_1600x1000") == 0);
        /* D-06: 1280 x 720 with the sidebar expanded: Month cells would be < 120 x 96 -> Week, the choice stays Month */
        bb_shell_resize(sh, 1280, 720, 1.0f);
        tk_frames(sh, 8);
        bb_cal_t_layout(&m, &sd, &cw, &ch);
        printf("CAL-T15 1280x720 shown=%d chosen=%d reason=%d cell %.1fx%.1f\n", bb_cal_t_view_shown(), bb_cal_t_view_chosen(),
               bb_cal_t_auto_reason(), cw, ch);
        CHECK_EQ_INT(bb_cal_t_view_chosen(), BB_CALV_MONTH);
        CHECK(bb_cal_t_view_shown() != BB_CALV_MONTH);
        CHECK(bb_cal_t_auto_reason() != 0);
        CHECK(tree_has(sh, bb_t(sh, "cal2.auto_week")) || tree_has(sh, bb_t(sh, "cal2.auto_list")));
        CHECK(snap(sh, "PLAN-02_r02_auto-week_en-dark_1280x720") == 0);
        /* the design-system minimum frame 1280 x 800, sidebar collapsed: Month fits */
        for (k = 0; k < 4; k++) {
            char nm[96];
            set_look(&st, k >= 2, k & 1);
            st.calendar_jalali = k >= 2;
            st.sidebar_collapsed = 1;
            bb_shell_resize(sh, 1280, 800, 1.0f);
            tk_frames(sh, 10);
            bb_cal_t_layout(&m, &sd, &cw, &ch);
            printf("CAL-T15 1280x800 collapsed %s-%s shown=%d cell %.1fx%.1f\n", k >= 2 ? "fa" : "en", (k & 1) ? "light" : "dark",
                   bb_cal_t_view_shown(), cw, ch);
            CHECK_EQ_INT(bb_cal_t_view_shown(), BB_CALV_MONTH);
            CHECK(cw >= 120.0f && ch >= 96.0f);
            snprintf(nm, sizeof nm, "PLAN-02_r02_month_%s-%s_1280x800_collapsed", k >= 2 ? "fa" : "en", (k & 1) ? "light" : "dark");
            CHECK(snap(sh, nm) == 0);
        }
        /* D-11: the FA calendar system is "شمسی" on the Calendar page (Settings uses the same key) */
        CHECK(tree_has(sh, "\xD8\xB4\xD9\x85\xD8\xB3\xDB\x8C"));
        CHECK(!tree_has(sh, "\xD8\xAC\xD9\x84\xD8\xA7\xD9\x84\xDB\x8C"));
        /* back to a large window: Month returns by itself; an explicit Week stays Week */
        set_look(&st, 0, 0);
        st.calendar_jalali = 0;
        st.sidebar_collapsed = 0;
        bb_shell_resize(sh, 1600, 1000, 1.0f);
        tk_frames(sh, 10);
        CHECK_EQ_INT(bb_cal_t_view_shown(), BB_CALV_MONTH);
        CHECK_EQ_INT(bb_cal_t_auto_reason(), 0);
        bb_cal_t_view(BB_CALV_WEEK);
        bb_shell_resize(sh, 1280, 720, 1.0f);
        tk_frames(sh, 8);
        CHECK_EQ_INT(bb_cal_t_view_chosen(), BB_CALV_WEEK);
        CHECK_EQ_INT(bb_cal_t_view_shown(), BB_CALV_WEEK);
        bb_cal_t_view(BB_CALV_MONTH);
        bb_shell_resize(sh, 1600, 1000, 1.0f);
        tk_frames(sh, 6);
    }
    printf("CAL-T15 done\n");

    /* ---- CAL-T14 linked workspace: read only; a write is refused by the model; pending sync shown */
    CHECK_EQ_INT(bbf_sync_link(wa, "0a0a0a0a-0000-4000-8000-0000000000a1", "0b0b0b0b-0000-4000-8000-0000000000b1",
                               "0d0d0d0d-0000-4000-8000-0000000000d1", &e), BBF_OK);
    go(sh, &st, "home");
    go(sh, &st, "work/calendar");
    CHECK(!bb_cal_t_writable());
    CHECK(tree_has(sh, bb_t(sh, "cal2.readonly_linked")));
    CHECK(state_of(sh, bb_t(sh, "cal2.schedule")) & CUI_A11Y_DISABLED);
    {
        int before = count_kind(wa, &s_a1, "calendar_entry");
        CHECK_EQ_INT(bb_cal_t_create(sh, BB_CALK_FILMING, c_bazaar, "Should not exist", mon, 1, NULL), BBF_E_FORBIDDEN);
        CHECK_EQ_INT(bb_cal_t_select_entry(e_edit), 0);
        rev = head(wa, &s_a1, "calendar_entry", e_edit, NULL, NULL, 0);
        CHECK_EQ_INT(bb_cal_t_move(sh, mon + 2, 1), BBF_E_FORBIDDEN);
        CHECK_EQ_INT(bb_cal_t_delete(sh), BBF_E_FORBIDDEN);
        CHECK_EQ_INT(count_kind(wa, &s_a1, "calendar_entry"), before);
        CHECK_EQ_INT(head(wa, &s_a1, "calendar_entry", e_edit, NULL, NULL, 0), rev);
    }
    {   /* setup: an edit made on this linked device by another writer (storage API) is queued offline */
        bbf_rev_ref r;
        char op[37];
        /* R02 (baseline 3e549f73, PH03-W02-I02 R01 B-2): a link alone is "unknown" until /me; the storage-level writer
         * needs the composition root's role, exactly as test_ui_content W01-T10 sets it. The page stays read only. */
        CHECK_EQ_INT(bb_store_set_authority(wa, "admin", 1, "0a0a0a0a-0000-4000-8000-0000000000a1", 0, &e), BBF_OK);
        rev = head(wa, &s_a1, "calendar_entry", e_film, sha, data, sizeof data);
        BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
        {
            cJSON *d = cJSON_Parse(data);
            char *t;
            cJSON_ReplaceItemInObject(d, "title", cJSON_CreateString("Film: Bazaar Story (crew call 9:00)"));
            t = cJSON_PrintUnformatted(d);
            CHECK_EQ_INT(bbf_entity_update(wa, &s_a1, "calendar_entry", e_film, rev, sha, t, &r, op, &e), BBF_OK);
            cJSON_free(t);
            cJSON_Delete(d);
        }
        go(sh, &st, "home");
        go(sh, &st, "work/calendar");
        CHECK(tree_has(sh, bb_t(sh, "cal2.pending_n")));
        CHECK_EQ_INT(bb_cal_t_select_entry(e_film), 0);
        tk_frames(sh, 3);
        CHECK(tree_has(sh, bb_t(sh, "cnt.pending_badge")));
        CHECK(!bb_cal_t_writable());   /* the storage role does not make the Calendar page a writer (CAL-08 boundary) */
        snap(sh, "PLAN-02_linked-readonly-pending_en-dark_1600x1000");
        set_look(&st, 1, 1);
        st.calendar_jalali = 1;
        tk_frames(sh, 4);
        snap(sh, "PLAN-02_linked-readonly-pending_fa-light_1600x1000");
    }
    printf("CAL-T14 done\n");

    bb_shell_destroy(sh);
    bbf_store_close(wa);
    bbf_store_close(wb);
    return CHECK_DONE("test_ui_calendar");
}
