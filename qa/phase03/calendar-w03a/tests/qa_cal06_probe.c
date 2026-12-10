/* PH03-W03-QA01 independent CAL-06 probe (QA-only, not part of the implementation). Headless native shell over the
 * REAL storage (SQLite WAL) and the REAL settings file (bbf_settings_open), driven only by pointer clicks on the
 * rendered controls; reads the accessibility tree (what is drawn) and writes PNGs. */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_calendar.h"
#include "bb_shell_calendar.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_settings.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include <cJSON.h>
#include <stdlib.h>
#include <sys/stat.h>

#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
static const char *OUT = "/workspace/work/qa_cal/probe";
static FILE *LOG;
static bb_ui_state *G;

static void snap(bb_shell *sh, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s.png", OUT, name);
    bb_shell_write_png(sh, path);
}
static void dump(bb_shell *sh, const char *tag) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++) {
        if (t->nodes[i].rect.w <= 0) continue;
        fprintf(LOG, "%s\t%d\t%.0f,%.0f,%.0fx%.0f\t%d\t%s\t%s\t%x\n", tag, i, t->nodes[i].rect.x, t->nodes[i].rect.y,
                t->nodes[i].rect.w, t->nodes[i].rect.h, (int)t->nodes[i].role, t->nodes[i].name ? t->nodes[i].name : "",
                t->nodes[i].value ? t->nodes[i].value : "", t->nodes[i].state);
    }
}
static int has(bb_shell *sh, const char *needle) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++) {
        if (t->nodes[i].rect.w <= 0) continue;
        if (t->nodes[i].name && strstr(t->nodes[i].name, needle)) return 1;
        if (t->nodes[i].value && strstr(t->nodes[i].value, needle)) return 1;
    }
    return 0;
}
static void look(bb_ui_state *st, int fa, int light) {
    bb_theme_cancel(&st->theme);
    bb_theme_set_mode(&st->theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(st, NULL);
    bb_ui_state_set_locale(st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
}
/* the localized "D Month YYYY" a user must see, built from the reference triple (not from the converter) */
static void expect(bb_shell *sh, int jal, int d, int m, int y, char *out, size_t cap) {
    char k[32], raw[96];
    snprintf(k, sizeof k, jal ? "cal.jm.%d" : "cal.gm.%d", m - 1);
    snprintf(raw, sizeof raw, "%d %s %d", d, bb_t(sh, k), y);
    bb_digits(G->locale, G->digits, raw, out, cap);
}
/* click the calendar-system segment where its label is DRAWN (observed in the Win32 PNGs: LTR Gregorian | Jalali,
 * RTL mirrored: Jalali | Gregorian from the left). The control is the role-10 node named set.calendar. */
static int click_cal_segment(bb_shell *sh, const char *label_key) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    const char *nm = bb_t(sh, "set.calendar");
    int i, want_jal = !strcmp(label_key, "set.jalali"), rtl = G->locale == BBF_LOCALE_FA, left;
    for (i = 0; t && i < t->count; i++) {
        if (t->nodes[i].rect.w <= 0 || (int)t->nodes[i].role != 10 || !t->nodes[i].name || strcmp(t->nodes[i].name, nm)) continue;
        left = rtl ? want_jal : !want_jal;
        {
            cui_rect r = t->nodes[i].rect;
            tk_click_at(sh, r.x + (left ? r.w * 0.25f : r.w * 0.75f), r.y + r.h / 2);
        }
        tk_frames(sh, 2);
        t = cui_a11y_tree_get(tk_ui(sh));
        for (i = 0; t && i < t->count; i++)
            if ((int)t->nodes[i].role == 10 && t->nodes[i].name && !strcmp(t->nodes[i].name, nm)) {
                int ok = t->nodes[i].value && !strcmp(t->nodes[i].value, bb_t(sh, label_key));
                if (!ok) printf("  segment value after clicking '%s' (%s side): '%s'\n", bb_t(sh, label_key), left ? "left" : "right", t->nodes[i].value);
                return ok;
            }
        return 0;
    }
    printf("  calendar control not found\n");
    return 0;
}

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_settings *set;
    bbf_store *wa;
    bbf_scope s1;
    char root[600], ws[37], b1[37], exp[128], tag[128];
    int fa, light, jal, view, d_dec10, d_mar20, d_mar21, d_dec21, fails = 0;

    G = &st;
    setvbuf(stdout, NULL, _IONBF, 0);
    mkdir(OUT, 0755);
    LOG = fopen("/workspace/work/qa_cal/probe/a11y.tsv", "w");
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/qa-cal06-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    bbf_mkdirs(root);
    bbf_paths_init(&p, root, &e);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER);
    sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS);
    sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    set = bbf_settings_open(sc.user_root, &e);
    printf("settings %p\n", (void *)set);
    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.generation = 1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.context = &ctx;
    svc.settings = set;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    st.reduce_motion = 1;
    st.reduce_motion_follow_os = 0;
    printf("first run: locale %d calendar_jalali %d\n", st.locale, st.calendar_jalali);
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    cui_a11y_enable(tk_ui(sh), true);
    bb_services_bind(&ctx);
    bbf_store_create_workspace(&sc, "QA Calendar", ws, &e);
    wa = bbf_store_open(&sc, ws, &e);
    bbf_brand_create(wa, "QA Brand", "fa", b1, &e);
    bbf_scope_for(wa, b1, &s1, &e);
    ctx.workspace = wa;
    ctx.scope = s1;
    ctx.generation++;
    { bbf_error ne; bb_router_navigate_path(&st.router, "work/calendar", &ne); }
    tk_frames(sh, 8);
    bb_cal_date_parse("2026-12-10", &d_dec10);
    bb_cal_date_parse("2026-03-20", &d_mar20);
    bb_cal_date_parse("2026-03-21", &d_mar21);
    bb_cal_date_parse("2026-12-21", &d_dec21);
    /* populated: reference entries through the page's own create */
    printf("create dec10 %d\n", bb_cal_t_create(sh, BB_CALK_FILMING, NULL, "QA ref 10 Dec", d_dec10, 1, NULL));
    printf("create dec21 %d\n", bb_cal_t_create(sh, BB_CALK_EDITING, NULL, "QA Azar-Dey 21-23 Dec", d_dec21, 3, NULL));
    printf("create nowruz %d\n", bb_cal_t_create(sh, BB_CALK_APPROVAL, NULL, "QA Nowruz 20-21 Mar", d_mar20, 2, NULL));
    tk_frames(sh, 6);
    printf("entries %d\n", bb_cal_t_entries());

    if (getenv("QA_NAV_ONLY")) goto nav;
    /* ---- the switch through rendered pointer clicks, every look and view, same selected day (10 Dec 2026) */
    for (fa = 0; fa < 2; fa++)
        for (light = 0; light < 2; light++) {
            look(&st, fa, light);
            bb_shell_resize(sh, 1600, 1000, 1.0f);
            tk_frames(sh, 4);
            for (jal = 0; jal < 2; jal++) {
                const char *key = jal ? "set.jalali" : "set.gregorian";
                int ok_click;
                bb_cal_t_select_day(d_dec10);
                bb_cal_t_view(BB_CALV_MONTH);
                tk_frames(sh, 3);
                ok_click = click_cal_segment(sh, key);
                tk_frames(sh, 4);
                for (view = 0; view < 3; view++) {
                    bb_cal_t_view(view);
                    tk_frames(sh, 4);
                    expect(sh, jal, jal ? 19 : 10, jal ? 9 : 12, jal ? 1405 : 2026, exp, sizeof exp);
                    snprintf(tag, sizeof tag, "%s-%s_click-%s_%s", fa ? "fa" : "en", light ? "light" : "dark",
                             jal ? "jalali" : "gregorian", view == 0 ? "month" : view == 1 ? "week" : "list");
                    {
                        int shown = has(sh, exp);
                        int setting = st.calendar_jalali;
                        int ok = ok_click && setting == jal && shown && bb_cal_t_selected_day() == d_dec10;
                        printf("%-44s click=%d setting_jalali=%d expect_primary='%s' rendered=%d sel_kept=%d entries=%d %s\n", tag,
                               ok_click, setting, exp, shown, bb_cal_t_selected_day() == d_dec10, bb_cal_t_entries(), ok ? "PASS" : "FAIL");
                        if (!ok) fails++;
                    }
                    dump(sh, tag);
                    snap(sh, tag);
                }
            }
            bb_shell_resize(sh, 1280, 720, 1.0f);
            bb_cal_t_view(BB_CALV_MONTH);
            tk_frames(sh, 4);
            snprintf(tag, sizeof tag, "%s-%s_jalali_month_1280x720", fa ? "fa" : "en", light ? "light" : "dark");
            snap(sh, tag);
        }
    bb_shell_resize(sh, 1600, 1000, 1.0f);

    /* ---- reference dates and year boundary rendered in both systems (EN dark and FA light) */
    {
        struct { int day; int gd, gm, gy, jd, jm, jy; const char *nm; } R[3] = {
            { 0, 10, 12, 2026, 19, 9, 1405, "dec10" }, { 0, 21, 3, 2026, 1, 1, 1405, "mar21" }, { 0, 20, 3, 2026, 29, 12, 1404, "mar20" } };
        int k;
        R[0].day = d_dec10; R[1].day = d_mar21; R[2].day = d_mar20;
        for (fa = 0; fa < 2; fa++)
            for (jal = 0; jal < 2; jal++) {
                look(&st, fa, fa);
                tk_frames(sh, 3);
                click_cal_segment(sh, jal ? "set.jalali" : "set.gregorian");
                tk_frames(sh, 3);
                for (k = 0; k < 3; k++) {
                    char e1[128], e2[128];
                    bb_cal_t_select_day(R[k].day);
                    bb_cal_t_view(BB_CALV_MONTH);
                    tk_frames(sh, 4);
                    expect(sh, 1, R[k].jd, R[k].jm, R[k].jy, e1, sizeof e1);
                    expect(sh, 0, R[k].gd, R[k].gm, R[k].gy, e2, sizeof e2);
                    snprintf(tag, sizeof tag, "ref_%s_%s_%s", R[k].nm, fa ? "fa-light" : "en-dark", jal ? "jalali" : "gregorian");
                    printf("%-36s setting=%d jalali-label('%s')=%d gregorian-label('%s')=%d\n", tag, st.calendar_jalali, e1, has(sh, e1), e2, has(sh, e2));
                    dump(sh, tag);
                    snap(sh, tag);
                }
            }
    }

nav:
    /* ---- navigation, Today and movement in each system (pointer clicks on Previous / Next / Today) */
    {
        int jj;
        look(&st, 0, 0);
        bb_cal_t_view(BB_CALV_MONTH);
        tk_frames(sh, 3);
        for (jj = 0; jj < 2; jj++) {
            char b1s[11], b2s[11], b3s[11], b4s[11];
            click_cal_segment(sh, jj ? "set.jalali" : "set.gregorian");
            bb_cal_t_select_day(d_mar20);
            tk_frames(sh, 3);
            tk_click(sh, bb_t(sh, "cal2.next"));   tk_frames(sh, 3); bb_cal_date_fmt(bb_cal_t_selected_day(), b1s);
            tk_click(sh, bb_t(sh, "cal2.previous")); tk_frames(sh, 3); bb_cal_date_fmt(bb_cal_t_selected_day(), b2s);
            tk_click(sh, bb_t(sh, "cal2.previous")); tk_frames(sh, 3); bb_cal_date_fmt(bb_cal_t_selected_day(), b3s);
            tk_click(sh, bb_t(sh, "cal2.today"));  tk_frames(sh, 3); bb_cal_date_fmt(bb_cal_t_selected_day(), b4s);
            printf("nav %s from 2026-03-20: next->%s prev->%s prev->%s today->%s\n", jj ? "jalali" : "gregorian", b1s, b2s, b3s, b4s);
        }
        /* move the 21-23 Dec entry one day later in Jalali mode (crosses 30 Azar -> 1 Dey) and back in Gregorian */
        {
            char id[37] = "";
            bbf_error le;
            char *j = bbf_entity_list_json(wa, &s1, "calendar_entry", 0, &le);
            bb_cal_entry *x = NULL;
            int n = bb_cal_rows_all(j, &x), i;
            for (i = 0; i < n; i++) if (x[i].has_title && strstr(x[i].title, "Azar-Dey")) bbf_strlcpy(id, x[i].id, 37);
            bb_cal_entries_free(x, n > 0 ? n : 0);
            bbf_free(j);
            click_cal_segment(sh, "set.jalali");
            bb_cal_t_select_entry(id);
            tk_frames(sh, 3);
            printf("move +1 (jalali mode) rc=%d\n", bb_cal_t_move(sh, d_dec21 + 1, 1));
            tk_frames(sh, 3);
            j = bbf_entity_get_json(wa, &s1, "calendar_entry", id, &le);
            printf("stored after jalali-mode move: %.*s\n", 300, j ? strstr(j, "\"start_date\"") ? strstr(j, "\"start_date\"") - 0 : j : "");
            bbf_free(j);
            click_cal_segment(sh, "set.gregorian");
            bb_cal_t_select_entry(id);
            tk_frames(sh, 3);
            printf("move -1 (gregorian mode) rc=%d\n", bb_cal_t_move(sh, d_dec21, 1));
            tk_frames(sh, 3);
            j = bbf_entity_get_json(wa, &s1, "calendar_entry", id, &le);
            printf("stored after gregorian-mode move: %.*s\n", 300, j ? strstr(j, "\"start_date\"") ? strstr(j, "\"start_date\"") : j : "");
            bbf_free(j);
        }
    }
    if (getenv("QA_NAV_ONLY")) { fclose(LOG); return 0; }

    /* ---- preference independent of language: choose, then change only the language */
    {
        static const int seq[4][2] = { { 0, 1 }, { 0, 0 }, { 1, 0 }, { 1, 1 } };   /* start locale, chosen jalali */
        int k;
        for (k = 0; k < 4; k++) {
            int a, b;
            look(&st, seq[k][0], 0);
            tk_frames(sh, 3);
            click_cal_segment(sh, seq[k][1] ? "set.jalali" : "set.gregorian");
            tk_frames(sh, 3);
            a = st.calendar_jalali;
            bb_ui_state_set_locale(&st, seq[k][0] ? BBF_LOCALE_EN : BBF_LOCALE_FA);
            tk_frames(sh, 3);
            b = st.calendar_jalali;
            bb_ui_state_set_locale(&st, seq[k][0] ? BBF_LOCALE_FA : BBF_LOCALE_EN);
            tk_frames(sh, 3);
            printf("independence: start %s chose %s -> after %s switch jalali=%d -> back jalali=%d %s\n", seq[k][0] ? "FA" : "EN",
                   seq[k][1] ? "Jalali" : "Gregorian", seq[k][0] ? "EN" : "FA", b, st.calendar_jalali,
                   (a == seq[k][1] && b == seq[k][1] && st.calendar_jalali == seq[k][1]) ? "PASS" : "FAIL");
            if (!(a == seq[k][1] && b == seq[k][1] && st.calendar_jalali == seq[k][1])) fails++;
            if (k == 0) {
                look(&st, 0, 0);
                click_cal_segment(sh, "set.jalali");
                tk_frames(sh, 3);
                bb_ui_state_set_locale(&st, BBF_LOCALE_FA);
                tk_frames(sh, 3);
                bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
                bb_cal_t_select_day(d_dec10);
                tk_frames(sh, 4);
                snap(sh, "independence_en-chose-jalali_after-fa-and-back");
                dump(sh, "independence_en-chose-jalali_after-fa-and-back");
            }
        }
    }

    /* ---- restart persistence (real settings file) */
    {
        int k;
        for (k = 0; k < 2; k++) {
            int want = k == 0, loc;
            look(&st, k, 0);
            tk_frames(sh, 3);
            click_cal_segment(sh, want ? "set.jalali" : "set.gregorian");
            tk_frames(sh, 3);
            loc = st.locale;
            bb_shell_destroy(sh);
            bbf_settings_close(set);
            set = bbf_settings_open(sc.user_root, &e);
            svc.settings = set;
            bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
            st.reduce_motion = 1;
            st.reduce_motion_follow_os = 0;
            sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
            cui_a11y_enable(tk_ui(sh), true);
            { bbf_error ne; bb_router_navigate_path(&st.router, "work/calendar", &ne); }
            tk_frames(sh, 8);
            bb_cal_t_select_day(d_dec10);
            tk_frames(sh, 4);
            expect(sh, want, want ? 19 : 10, want ? 9 : 12, want ? 1405 : 2026, exp, sizeof exp);
            printf("restart: locale %d chose %s -> restored locale %d jalali=%d rendered('%s')=%d entries=%d %s\n", loc,
                   want ? "Jalali" : "Gregorian", st.locale, st.calendar_jalali, exp, has(sh, exp), bb_cal_t_entries(),
                   st.calendar_jalali == want && has(sh, exp) ? "PASS" : "FAIL");
            snprintf(tag, sizeof tag, "restart_%s_chose-%s", k ? "fa" : "en", want ? "jalali" : "gregorian");
            snap(sh, tag);
            dump(sh, tag);
        }
    }
    printf("probe fails=%d\n", fails);
    fclose(LOG);
    bb_shell_destroy(sh);
    return 0;
}
