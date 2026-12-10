/* PH03-W03-QA02 supplemental CAL-06 probe (QA-only). Same harness as qa_cal06_probe.c (real SQLite store, real
 * settings file, pointer clicks on drawn controls, accessibility tree). Adds what QA01 did not drive:
 *  S1 drawn order of BOTH controls (Settings > Calendar and the Calendar toolbar) in LTR and RTL, learned by clicking
 *     each half and reading the control's value (no assumption about order);
 *  S2 a choice made on SETTINGS, then 3 language switches, then the Calendar page renders the chosen system;
 *  S3 restart after the language switches (real settings file re-opened, state re-initialised): persisted value,
 *     restored locale, rendered label;
 *  S4 absolute stored dates of every entry identical before and after all of the above. */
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
static bb_ui_state st; static bb_shell *sh; static bbf_store *wa; static bbf_scope s1; static bbf_settings *set;
static int fails;
static const cui_a11y_node *seg_node(void) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh)); const char *nm = bb_t(sh, "set.calendar"); int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].rect.w > 0 && (int)t->nodes[i].role == 10 && t->nodes[i].name && !strcmp(t->nodes[i].name, nm)) return &t->nodes[i];
    return NULL;
}
static int tree_has(const char *s) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh)); int i;
    for (i = 0; t && i < t->count; i++) { if (t->nodes[i].rect.w <= 0) continue;
        if ((t->nodes[i].name && strstr(t->nodes[i].name, s)) || (t->nodes[i].value && strstr(t->nodes[i].value, s))) return 1; }
    return 0;
}
/* click one half of the drawn control; return 1 if the value afterwards is Jalali, 0 Gregorian, -1 not found */
static int click_half(int left) {
    const cui_a11y_node *n = seg_node(); cui_rect r;
    if (!n) return -1;
    r = n->rect; tk_click_at(sh, r.x + (left ? r.w * 0.25f : r.w * 0.75f), r.y + r.h / 2); tk_frames(sh, 3);
    n = seg_node(); if (!n || !n->value) return -1;
    if (!strcmp(n->value, bb_t(sh, "set.jalali"))) return 1;
    if (!strcmp(n->value, bb_t(sh, "set.gregorian"))) return 0;
    return -1;
}
static void go_cal(void) { bbf_error e; bb_router_navigate_path(&st.router, "work/calendar", &e); tk_frames(sh, 6); }
static void go_set(void) { bbf_error e; bb_router_navigate_id(&st.router, "SET-01", NULL, 0, &e); tk_frames(sh, 6); }
static void loc(int fa) { bb_ui_state_set_locale(&st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN); tk_frames(sh, 3); }
static int shows(int jal) {
    char k[32], raw[96], out[128];
    snprintf(k, sizeof k, jal ? "cal.jm.%d" : "cal.gm.%d", jal ? 8 : 11);
    snprintf(raw, sizeof raw, "%d %s %d", jal ? 19 : 10, bb_t(sh, k), jal ? 1405 : 2026);
    bb_digits(st.locale, st.digits, raw, out, sizeof out);
    return tree_has(out);
}
static void dates(char *out, size_t cap) {
    bbf_error e; char *j = bbf_entity_list_json(wa, &s1, "calendar_entry", 0, &e); bb_cal_entry *x = NULL;
    int n = bb_cal_rows_all(j, &x), i; out[0] = 0;
    for (i = 0; i < n; i++) { char a[11], b[11], line[200];
        bb_cal_date_fmt(x[i].start_day, a); bb_cal_date_fmt(x[i].end_day, b);
        snprintf(line, sizeof line, "%s:%s..%s;", x[i].has_title ? x[i].title : "?", a, b); strncat(out, line, cap - strlen(out) - 1); }
    bb_cal_entries_free(x, n > 0 ? n : 0); bbf_free(j);
}
static void snap(const char *nm) { char p[512]; snprintf(p, sizeof p, "/workspace/work/qa_cal2/supp/%s.png", nm); bb_shell_write_png(sh, p); }
int main(void) {
    bbf_error e; bbf_ui_services svc; bbf_ui_context ctx; bbf_paths p; bbf_store_config sc; char root[600], ws[37], b1[37];
    char d0[2048], d1[2048]; int fa, k, d10, d21, d20;
    setvbuf(stdout, NULL, _IONBF, 0); mkdir("/workspace/work/qa_cal2/supp", 0755);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/qa02-cal06-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms()); bbf_mkdirs(root);
    bbf_paths_init(&p, root, &e);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER); sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS); sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    set = bbf_settings_open(sc.user_root, &e);
    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1); ctx.generation = 1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1); svc.context = &ctx; svc.settings = set;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN); st.reduce_motion = 1; st.reduce_motion_follow_os = 0;
    printf("first run: locale=%d jalali=%d explicit=%d\n", st.locale, st.calendar_jalali, st.calendar_explicit);
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e); cui_a11y_enable(tk_ui(sh), true); bb_services_bind(&ctx);
    bbf_store_create_workspace(&sc, "QA Calendar", ws, &e); wa = bbf_store_open(&sc, ws, &e);
    bbf_brand_create(wa, "QA Brand", "fa", b1, &e); bbf_scope_for(wa, b1, &s1, &e);
    ctx.workspace = wa; ctx.scope = s1; ctx.generation++;
    go_cal();
    bb_cal_date_parse("2026-12-10", &d10); bb_cal_date_parse("2026-12-21", &d21); bb_cal_date_parse("2026-03-20", &d20);
    bb_cal_t_create(sh, BB_CALK_FILMING, NULL, "QA ref 10 Dec", d10, 1, NULL);
    bb_cal_t_create(sh, BB_CALK_EDITING, NULL, "QA Azar-Dey 21-23 Dec", d21, 3, NULL);
    bb_cal_t_create(sh, BB_CALK_APPROVAL, NULL, "QA Nowruz 20-21 Mar", d20, 2, NULL);
    tk_frames(sh, 4); dates(d0, sizeof d0); printf("S4 stored before: %s\n", d0);
    /* S1 drawn order */
    for (fa = 0; fa < 2; fa++) {
        int cl, cr, sl, sr, ok;
        loc(fa); go_cal(); cl = click_half(1); cr = click_half(0);
        go_set(); sl = click_half(1); sr = click_half(0);
        ok = cl == sl && cr == sr && cl != cr && cl == (fa ? 1 : 0);
        printf("S1 %s: calendar left=%s right=%s | settings left=%s right=%s %s\n", fa ? "FA(rtl)" : "EN(ltr)",
               cl ? "jalali" : "gregorian", cr ? "jalali" : "gregorian", sl ? "jalali" : "gregorian", sr ? "jalali" : "gregorian", ok ? "PASS" : "FAIL");
        if (!ok) fails++;
        snap(fa ? "S1_settings_fa" : "S1_settings_en");
    }
    /* S2 + S3: choose on Settings, switch language 3x, check Calendar, restart */
    for (k = 0; k < 4; k++) {
        int start_fa = k >> 1, want = k & 1, i, okr, oks, ok, endfa, lastfa;
        char v[32] = "";
        loc(start_fa); go_set();
        /* drawn order learned in S1: Gregorian is left in LTR, right in RTL */
        if (click_half(start_fa ? want : !want) != want) { printf("S2 click failed\n"); fails++; }
        for (i = 0; i < 3; i++) loc(i % 2 == 0 ? !start_fa : start_fa);
        endfa = !start_fa;
        go_cal(); bb_cal_t_select_day(d10); tk_frames(sh, 4);
        okr = shows(want) && !shows(!want);
        { char *s = bbf_settings_get(set, "ui.calendar", ""); if (s) { snprintf(v, sizeof v, "%s", s); bbf_free(s); } }
        oks = !strcmp(v, want ? "jalali" : "gregorian");
        ok = okr && oks && st.calendar_jalali == want;
        printf("S2 start=%s chose(settings)=%s after 3 switches locale=%s jalali=%d file=%s rendered=%d %s\n", start_fa ? "FA" : "EN",
               want ? "Jalali" : "Gregorian", endfa ? "FA" : "EN", st.calendar_jalali, v, okr, ok ? "PASS" : "FAIL");
        if (!ok) fails++;
        { char nm[64]; snprintf(nm, sizeof nm, "S2_%s_chose-%s_after3switch", start_fa ? "fa" : "en", want ? "jalali" : "gregorian"); snap(nm); }
        lastfa = st.locale == BBF_LOCALE_FA;
        bb_shell_destroy(sh); bbf_settings_close(set);
        set = bbf_settings_open(sc.user_root, &e); svc.settings = set;
        bb_ui_state_init(&st, &svc, BBF_LOCALE_EN); st.reduce_motion = 1; st.reduce_motion_follow_os = 0;
        sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e); cui_a11y_enable(tk_ui(sh), true);
        go_cal(); bb_cal_t_select_day(d10); tk_frames(sh, 6);
        okr = shows(want) && !shows(!want);
        ok = okr && st.calendar_jalali == want && st.calendar_explicit && (st.locale == BBF_LOCALE_FA) == lastfa;
        printf("S3 restart: locale=%s jalali=%d explicit=%d rendered=%d entries=%d %s\n", st.locale == BBF_LOCALE_FA ? "FA" : "EN",
               st.calendar_jalali, st.calendar_explicit, okr, bb_cal_t_entries(), ok ? "PASS" : "FAIL");
        if (!ok) fails++;
        { char nm[64]; snprintf(nm, sizeof nm, "S3_restart_%s_chose-%s", start_fa ? "fa" : "en", want ? "jalali" : "gregorian"); snap(nm); }
    }
    dates(d1, sizeof d1);
    printf("S4 stored after:  %s %s\n", d1, strcmp(d0, d1) ? "FAIL" : "PASS");
    if (strcmp(d0, d1)) fails++;
    printf("supp fails=%d\n", fails);
    bb_shell_destroy(sh);
    return fails ? 1 : 0;
}
