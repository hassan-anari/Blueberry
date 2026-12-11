/* PH03-W03-INT01-R01 Calendar memory-safety regression (owner: B-UI). Headless native shell on the REAL C storage
 * (same binding as test_ui_calendar). Every inspector / create-panel write is pressed with the pointer, exactly as
 * the user presses it, on a frame that keeps drawing the inspector after the control. Before R01 the control wrote
 * and re-read inside inspector(): the re-read freed the entry array while inspector() still read the selected row
 * (heap-use-after-free at bb_shell_calendar.c:956 under ASan, run 48660885968). After R01 a control only records the
 * request and it runs at the frame boundary, once.
 *
 *  CAL-L01 Later         (inspector: act_move after which the old code read x->all_day / x->kind)
 *  CAL-L02 Earlier
 *  CAL-L03 Move to <selected day>
 *  CAL-L04 Move anyway   (dependency warning box, then the old code read x->editable_shape)
 *  CAL-L05 Create with an entry selected (old code: side_panel indexed the re-read array with the pre-write index)
 *  CAL-L06 Delete -> Confirm delete (old code: tombstone re-read while the inspector was drawn)
 * Each press writes exactly once (rev + 1, one request run). Run under ASan + UBSan in phase03-w03a-calendar. */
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
#include <cJSON.h>
#include <stdlib.h>
#include <time.h>

#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif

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
static int count_kind(bbf_store *s, const bbf_scope *sc, const char *kind) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, kind, 0, &e);
    cJSON *a = j ? cJSON_Parse(j) : NULL;
    int n = a ? cJSON_GetArraySize(a) : -1;
    cJSON_Delete(a);
    bbf_free(j);
    return n;
}
/* head revision (-2 tombstone, -1 missing) and the stored start day */
static long long head(bbf_store *s, const bbf_scope *sc, const char *id, int *start_day) {
    bbf_error e;
    char *j = bbf_entity_get_json(s, sc, "calendar_entry", id, &e);
    cJSON *o = j ? cJSON_Parse(j) : NULL;
    long long rev = -1;
    if (start_day) *start_day = -1;
    if (o) {
        cJSON *r = cJSON_GetObjectItem(o, "rev"), *d = cJSON_GetObjectItem(o, "data"), *sd = d ? cJSON_GetObjectItem(d, "start_date") : NULL;
        rev = cJSON_IsNumber(r) ? (long long)r->valuedouble : -1;
        if (cJSON_IsString(cJSON_GetObjectItem(o, "deleted_at"))) rev = -2;
        if (start_day && cJSON_IsString(sd)) bb_cal_date_parse(sd->valuestring, start_day);
    }
    cJSON_Delete(o);
    bbf_free(j);
    return rev;
}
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
static int today(void) {
    struct tm t;
    bb_localtime(time(NULL), &t);
    return bb_days_from_civil(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
}
/* select an entry and draw it so its inspector is on screen */
static void pick(bb_shell *sh, const char *id) {
    CHECK_EQ_INT(bb_cal_t_select_entry(id), 0);
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "cal2.later")));
}

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_store *wa;
    bbf_scope s1;
    char root[600], ws[37], b1[37], c_one[37] = "", e_film[37], e_edit[37], e_appr[37], e_new[37];
    long long rev, rev2;
    unsigned runs;
    int mon, d, n0;

    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-calendar-lifetime-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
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
    if (!sh) return CHECK_DONE("test_ui_calendar_lifetime");
    cui_a11y_enable(tk_ui(sh), true);
    bb_services_bind(&ctx);

    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Lifetime Studio", ws, &e), BBF_OK);
    wa = bbf_store_open(&sc, ws, &e);
    CHECK(wa != NULL);
    if (!wa) return CHECK_DONE("test_ui_calendar_lifetime");
    CHECK_EQ_INT(bbf_brand_create(wa, "Lifetime Brand", "en", b1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, b1, &s1, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s1;
    ctx.generation++;

    go(sh, &st, "work/calendar");
    CHECK(bb_content_svc()->available);
    CHECK_EQ_INT(bb_content_quick_add(sh, "Lifetime content"), BBF_OK);
    {
        char *j = bbf_entity_list_json(wa, &s1, "content_item", 0, &e);
        bb_cnt_row rows[2];
        if (bb_cnt_rows(j, rows, 2) == 1) bbf_strlcpy(c_one, rows[0].id, 37);
        bbf_free(j);
    }
    CHECK(c_one[0] != 0);
    mon = bb_week_first_day(today(), BBF_LOCALE_EN);
    bb_cal_t_select_day(mon);
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_cal_t_create(sh, BB_CALK_FILMING, c_one, "Life film", mon, 2, NULL), BBF_OK);
    entry_by(wa, &s1, "Life film", e_film);
    CHECK_EQ_INT(bb_cal_t_create(sh, BB_CALK_EDITING, c_one, "Life edit", mon + 3, 1, e_film), BBF_OK);
    entry_by(wa, &s1, "Life edit", e_edit);
    CHECK_EQ_INT(bb_cal_t_create(sh, BB_CALK_APPROVAL, c_one, "Life approve", mon + 4, 1, NULL), BBF_OK);
    entry_by(wa, &s1, "Life approve", e_appr);
    CHECK(e_film[0] && e_edit[0] && e_appr[0]);
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_cal_t_entries(), 3);

    /* ---- CAL-L01 Later */
    pick(sh, e_appr);
    rev = head(wa, &s1, e_appr, NULL);
    runs = bb_cal_t_requests_run();
    CHECK(tk_click(sh, bb_t(sh, "cal2.later")));
    tk_frames(sh, 3);
    CHECK_EQ_INT((long long)head(wa, &s1, e_appr, &d), rev + 1);
    CHECK_EQ_INT(d, mon + 5);
    CHECK_EQ_INT((int)(bb_cal_t_requests_run() - runs), 1);
    CHECK(tree_has(sh, bb_t(sh, "cal2.moved")));
    printf("CAL-L01 done\n");

    /* ---- CAL-L02 Earlier */
    rev = head(wa, &s1, e_appr, NULL);
    runs = bb_cal_t_requests_run();
    CHECK(tk_click(sh, bb_t(sh, "cal2.earlier")));
    tk_frames(sh, 3);
    CHECK_EQ_INT((long long)head(wa, &s1, e_appr, &d), rev + 1);
    CHECK_EQ_INT(d, mon + 4);
    CHECK_EQ_INT((int)(bb_cal_t_requests_run() - runs), 1);
    printf("CAL-L02 done\n");

    /* ---- CAL-L03 Move to the selected day */
    bb_cal_t_select_day(mon + 6);
    tk_frames(sh, 3);
    rev = head(wa, &s1, e_appr, NULL);
    runs = bb_cal_t_requests_run();
    CHECK(tk_click_ex(sh, bb_t(sh, "cal2.move_to"), 1));
    tk_frames(sh, 3);
    CHECK_EQ_INT((long long)head(wa, &s1, e_appr, &d), rev + 1);
    CHECK_EQ_INT(d, mon + 6);
    CHECK_EQ_INT((int)(bb_cal_t_requests_run() - runs), 1);
    printf("CAL-L03 done\n");

    /* ---- CAL-L04 Move anyway (editing before its filming ends) */
    pick(sh, e_edit);
    rev = head(wa, &s1, e_edit, NULL);
    CHECK_EQ_INT(bb_cal_t_move(sh, mon, 0), BBF_E_STATE);   /* warning, nothing written */
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "cal2.move_anyway")));
    CHECK_EQ_INT((long long)head(wa, &s1, e_edit, NULL), rev);
    runs = bb_cal_t_requests_run();
    CHECK(tk_click(sh, bb_t(sh, "cal2.move_anyway")));
    tk_frames(sh, 3);
    CHECK_EQ_INT((long long)head(wa, &s1, e_edit, &d), rev + 1);
    CHECK_EQ_INT(d, mon);
    CHECK(!bb_cal_t_warning());
    CHECK_EQ_INT((int)(bb_cal_t_requests_run() - runs), 1);
    printf("CAL-L04 done\n");

    /* ---- CAL-L05 Create from the panel while an entry's inspector is drawn below it */
    pick(sh, e_appr);
    bb_cal_t_select_day(mon + 1);
    tk_frames(sh, 3);
    CHECK(tk_click(sh, bb_t(sh, "cal2.add_entry")));
    tk_frames(sh, 3);
    {
        cui_rect r = { 0, 0, 0, 0 };
        CHECK(tk_find(sh, bb_t(sh, "cal2.title_optional"), &r) >= 0);
        tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
        cui_input_text(tk_ui(sh), "Life created");
        tk_frames(sh, 2);
    }
    n0 = count_kind(wa, &s1, "calendar_entry");
    rev2 = head(wa, &s1, e_appr, NULL);
    runs = bb_cal_t_requests_run();
    CHECK(tk_click(sh, bb_t(sh, "cal2.create")));
    tk_frames(sh, 3);
    CHECK_EQ_INT(count_kind(wa, &s1, "calendar_entry"), n0 + 1);
    CHECK_EQ_INT((long long)head(wa, &s1, e_appr, NULL), rev2);   /* the selected entry is not written */
    CHECK_EQ_INT((int)(bb_cal_t_requests_run() - runs), 1);
    CHECK(tree_has(sh, bb_t(sh, "cal2.created")));
    entry_by(wa, &s1, "Life created", e_new);
    CHECK(e_new[0] != 0);
    CHECK_EQ_INT((int)(head(wa, &s1, e_new, &d) > 0), 1);
    CHECK_EQ_INT(d, mon + 1);
    printf("CAL-L05 done\n");

    /* ---- CAL-L06 Delete -> Confirm delete */
    pick(sh, e_new);
    CHECK(tk_click(sh, bb_t(sh, "cal2.delete")));
    tk_frames(sh, 2);
    runs = bb_cal_t_requests_run();
    CHECK(tk_click(sh, bb_t(sh, "cal2.delete_confirm")));
    tk_frames(sh, 3);
    CHECK_EQ_INT((long long)head(wa, &s1, e_new, NULL), -2LL);
    CHECK_EQ_INT((int)(bb_cal_t_requests_run() - runs), 1);
    CHECK(tree_has(sh, bb_t(sh, "cal2.deleted")));
    CHECK_EQ_INT(bb_cal_t_entries(), 3);
    printf("CAL-L06 done\n");

    bb_services_bind(NULL);
    tk_frames(sh, 2);
    bb_shell_destroy(sh);
    bbf_store_close(wa);
    return CHECK_DONE("test_ui_calendar_lifetime");
}
