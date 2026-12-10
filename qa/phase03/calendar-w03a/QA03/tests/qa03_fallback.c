/* PH03-W03-QA03 independent probe of the R02 D-06 temporary Month -> Week / List fallback (QA-only).
 * Same harness as qa02_cal06_supp.c (real SQLite store, real settings file, pointer clicks on drawn controls).
 *  F1 Month chosen by a pointer click; the saved calendar preference (ui.calendar) set by clicking the toolbar's
 *     calendar-system control. Small windows show Week / List with the reason line; the choice (Month), the in-memory
 *     calendar system, the explicit flag and every byte of the settings directory stay as they were.
 *  F2 the fallback renders the saved calendar system (Jalali labels in Jalali mode, Gregorian otherwise).
 *  F3 Prev / Next during the fallback move by the shown period (week) and never change the choice.
 *  F4 stability: at a fixed size the shown view never changes from frame to frame; a height sweep up and down
 *     records the hysteresis band (informational).
 *  F5 Month returns by itself when the window grows; an explicit Week choice is honoured at every size.
 *  F6 restart in a small window: the saved preference is restored, the fallback shows, nothing is written.
 *  F7 Persian (RTL) the same, and the stored dates of every entry are unchanged. */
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
#include <dirent.h>
#include <stdlib.h>
#include <sys/stat.h>
#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
#define OUTD "/workspace/work/qa3/fallback"
static bb_ui_state st; static bb_shell *sh; static bbf_store *wa; static bbf_scope s1; static bbf_settings *set;
static int fails; static const char *uroot;
#define OK(c, ...) do { int ok_ = !!(c); printf("%s ", ok_ ? "PASS" : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (!ok_) fails++; } while (0)

static const cui_a11y_node *node(const char *nm) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh)); int i;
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
/* click segment `idx` of `n` drawn segments (visual order, 0 = leftmost) */
static int click_seg(const char *name, int idx, int n) {
    const cui_a11y_node *x = node(name); cui_rect r;
    if (!x) return -1;
    r = x->rect; tk_click_at(sh, r.x + r.w * (idx + 0.5f) / (float)n, r.y + r.h / 2); tk_frames(sh, 4);
    return 0;
}
/* the view segment for `view` sits at index view in LTR and 2 - view in RTL */
static void click_view(int view) { click_seg(bb_t(sh, "cal2.view"), st.locale == BBF_LOCALE_FA ? 2 - view : view, 3); }
/* Gregorian is left in LTR, right in RTL (QA02 S1, learned by clicks) */
static void click_system(int jal) { click_seg(bb_t(sh, "set.calendar"), st.locale == BBF_LOCALE_FA ? jal == 0 : jal == 1, 2); }
static int click_named(const char *nm) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh)); int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].rect.w > 0 && t->nodes[i].name && !strcmp(t->nodes[i].name, nm)) {
            cui_rect r = t->nodes[i].rect; tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2); tk_frames(sh, 4); return 0; }
    return -1;
}
static void go_cal(void) { bbf_error e; bb_router_navigate_path(&st.router, "work/calendar", &e); tk_frames(sh, 6); }
static void loc(int fa) { bb_ui_state_set_locale(&st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN); tk_frames(sh, 4); }
static void size(int w, int h, int collapsed) { st.sidebar_collapsed = collapsed; bb_shell_resize(sh, w, h, 1.0f); tk_frames(sh, 6); }
/* "10 December 2026" / "19 Azar 1405" in the current locale's digits */
static int shows(int jal) {
    char k[32], raw[96], out[128];
    snprintf(k, sizeof k, jal ? "cal.jm.%d" : "cal.gm.%d", jal ? 8 : 11);
    snprintf(raw, sizeof raw, "%d %s %d", jal ? 19 : 10, bb_t(sh, k), jal ? 1405 : 2026);
    bb_digits(st.locale, st.digits, raw, out, sizeof out);
    return tree_has(out);
}
/* FNV-1a over every file (name + bytes) under the settings root: proves nothing was written */
static unsigned long long fnv(unsigned long long h, const unsigned char *p, size_t n) { size_t i; for (i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ULL; } return h; }
static unsigned long long tree_hash(const char *dir, unsigned long long h, int *files) {
    DIR *d = opendir(dir); struct dirent *de; char *names[256]; int n = 0, i, j;
    if (!d) return h;
    while ((de = readdir(d)) && n < 256) if (strcmp(de->d_name, ".") && strcmp(de->d_name, "..")) { size_t L_ = strlen(de->d_name) + 1; names[n] = malloc(L_); memcpy(names[n++], de->d_name, L_); }
    closedir(d);
    for (i = 1; i < n; i++) for (j = i; j > 0 && strcmp(names[j - 1], names[j]) > 0; j--) { char *t = names[j]; names[j] = names[j - 1]; names[j - 1] = t; }
    for (i = 0; i < n; i++) {
        char p[1024]; struct stat sb; snprintf(p, sizeof p, "%s/%s", dir, names[i]);
        if (stat(p, &sb) == 0) {
            if (S_ISDIR(sb.st_mode)) { if (strcmp(names[i], "workspaces") && strcmp(names[i], "ws")) h = tree_hash(p, fnv(h, (const unsigned char *)names[i], strlen(names[i])), files); }
            else if (strstr(names[i], "settings") || strstr(names[i], ".json") || strstr(names[i], ".ini")) {
                FILE *f = fopen(p, "rb"); unsigned char b[4096]; size_t k;
                h = fnv(h, (const unsigned char *)names[i], strlen(names[i])); (*files)++;
                if (f) { while ((k = fread(b, 1, sizeof b, f)) > 0) h = fnv(h, b, k); fclose(f); }
            }
        }
        free(names[i]);
    }
    return h;
}
static unsigned long long settings_hash(int *files) { *files = 0; return tree_hash(uroot, 1469598103934665603ULL, files); }
static void cal_value(char *v, size_t cap) { char *s = bbf_settings_get(set, "ui.calendar", ""); v[0] = 0; if (s) { snprintf(v, cap, "%s", s); bbf_free(s); } }
static void dates(char *out, size_t cap) {
    bbf_error e; char *j = bbf_entity_list_json(wa, &s1, "calendar_entry", 0, &e); bb_cal_entry *x = NULL;
    int n = bb_cal_rows_all(j, &x), i; out[0] = 0;
    for (i = 0; i < n; i++) { char a[11], b[11], line[200];
        bb_cal_date_fmt(x[i].start_day, a); bb_cal_date_fmt(x[i].end_day, b);
        snprintf(line, sizeof line, "%s:%s..%s;", x[i].has_title ? x[i].title : "?", a, b); strncat(out, line, cap - strlen(out) - 1); }
    bb_cal_entries_free(x, n > 0 ? n : 0); bbf_free(j);
}
static void snap(const char *nm) { char p[512]; snprintf(p, sizeof p, OUTD "/%s.png", nm); bb_shell_write_png(sh, p); }
static const char *vn(int v) { return v == BB_CALV_MONTH ? "Month" : v == BB_CALV_WEEK ? "Week" : v == BB_CALV_LIST ? "List" : "?"; }
static void state(const char *tag) {
    cui_rect m, s; float cw, ch; bb_cal_t_layout(&m, &s, &cw, &ch);
    printf("  [%s] chosen=%s shown=%s reason=%d cell=%.0fx%.0f grid=%.0f..%.0f side=%.0f jalali=%d explicit=%d\n", tag,
           vn(bb_cal_t_view_chosen()), vn(bb_cal_t_view_shown()), bb_cal_t_auto_reason(), cw, ch, m.y, m.y + m.h, s.w,
           st.calendar_jalali, st.calendar_explicit);
}
static int stable(int frames) { int v0 = bb_cal_t_view_shown(), i, flips = 0; for (i = 0; i < frames; i++) { tk_frames(sh, 1); if (bb_cal_t_view_shown() != v0) { flips++; v0 = bb_cal_t_view_shown(); } } return flips; }

int main(void) {
    bbf_error e; bbf_ui_services svc; bbf_ui_context ctx; bbf_paths p; bbf_store_config sc; char root[600], ws[37], b1[37];
    char d0[2048], d1[2048], v[32]; int d10, d21, fa, files0, files1, h; unsigned long long h0, h1;
    setvbuf(stdout, NULL, _IONBF, 0); mkdir("/workspace/work/qa3", 0755); mkdir(OUTD, 0755);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/qa03-fallback-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms()); bbf_mkdirs(root);
    bbf_paths_init(&p, root, &e);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER); sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS); sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    uroot = sc.user_root;
    set = bbf_settings_open(sc.user_root, &e);
    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1); ctx.generation = 1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1); svc.context = &ctx; svc.settings = set;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN); st.reduce_motion = 1; st.reduce_motion_follow_os = 0;
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e); cui_a11y_enable(tk_ui(sh), true); bb_services_bind(&ctx);
    bbf_store_create_workspace(&sc, "QA Calendar", ws, &e); wa = bbf_store_open(&sc, ws, &e);
    bbf_brand_create(wa, "QA Brand", "fa", b1, &e); bbf_scope_for(wa, b1, &s1, &e);
    ctx.workspace = wa; ctx.scope = s1; ctx.generation++;
    go_cal();
    bb_cal_date_parse("2026-12-10", &d10); bb_cal_date_parse("2026-12-21", &d21);
    bb_cal_t_create(sh, BB_CALK_FILMING, NULL, "QA ref 10 Dec", d10, 1, NULL);
    bb_cal_t_create(sh, BB_CALK_EDITING, NULL, "QA Azar-Dey 21-23 Dec", d21, 3, NULL);
    tk_frames(sh, 4); dates(d0, sizeof d0); printf("stored before: %s\n", d0);

    for (fa = 0; fa < 2; fa++) {
        int jal = fa ? 0 : 1;   /* EN keeps Jalali, FA keeps Gregorian: the non-default system in each language */
        printf("== %s, saved calendar = %s\n", fa ? "FA (RTL)" : "EN (LTR)", jal ? "Jalali" : "Gregorian");
        loc(fa); size(1600, 1000, 0); go_cal(); bb_cal_t_select_day(d10); tk_frames(sh, 4);
        click_view(BB_CALV_MONTH); click_system(jal);
        cal_value(v, sizeof v); state("1600x1000");
        OK(bb_cal_t_view_chosen() == BB_CALV_MONTH && bb_cal_t_view_shown() == BB_CALV_MONTH && st.calendar_jalali == jal &&
           st.calendar_explicit && !strcmp(v, jal ? "jalali" : "gregorian"), "F1 setup by clicks: Month chosen and shown, ui.calendar=%s", v);
        h0 = settings_hash(&files0);
        /* F1/F2 small windows */
        {
            static const int sz[][3] = { {1280, 720, 0}, {1280, 800, 0}, {1100, 700, 0}, {960, 640, 0}, {1280, 800, 1} };
            int i;
            for (i = 0; i < 5; i++) {
                char tag[64]; int want_fb = !(sz[i][0] == 1280 && sz[i][1] == 800 && sz[i][2]);
                size(sz[i][0], sz[i][1], sz[i][2]); bb_cal_t_select_day(d10); tk_frames(sh, 4);
                snprintf(tag, sizeof tag, "%dx%d%s", sz[i][0], sz[i][1], sz[i][2] ? " collapsed" : "");
                state(tag);
                cal_value(v, sizeof v);
                OK(bb_cal_t_view_chosen() == BB_CALV_MONTH && (want_fb ? bb_cal_t_view_shown() != BB_CALV_MONTH && bb_cal_t_auto_reason() != 0
                                                                     : bb_cal_t_view_shown() == BB_CALV_MONTH && bb_cal_t_auto_reason() == 0),
                   "F1 %s: %s shown, choice Month kept", tag, vn(bb_cal_t_view_shown()));
                OK(st.calendar_jalali == jal && st.calendar_explicit && !strcmp(v, jal ? "jalali" : "gregorian") && shows(jal) && !shows(!jal),
                   "F2 %s: saved %s preference kept and rendered", tag, jal ? "Jalali" : "Gregorian");
                OK(!want_fb || tree_has(bb_t(sh, bb_cal_t_auto_reason() == 1 ? "cal2.auto_week" : "cal2.auto_list")), "F1 %s: reason line present", tag);
                { const cui_a11y_node *x = node(bb_t(sh, "cal2.view"));
                  printf("  view control announces value=\"%s\"\n", x && x->value ? x->value : "?"); }
                h = stable(12); OK(h == 0, "F4 %s: shown view stable over 12 frames (%d flips)", tag, h);
                snprintf(tag, sizeof tag, "%s_%dx%d%s", fa ? "fa" : "en", sz[i][0], sz[i][1], sz[i][2] ? "_collapsed" : ""); snap(tag);
            }
        }
        /* F3 Prev / Next during the fallback */
        size(1280, 720, 0); bb_cal_t_select_day(d10); tk_frames(sh, 4);
        { int s0 = bb_cal_t_selected_day(), s1d, s2d;
          click_named(bb_t(sh, "cal2.next")); s1d = bb_cal_t_selected_day();
          click_named(bb_t(sh, "cal2.previous")); s2d = bb_cal_t_selected_day();
          OK(s1d == s0 + 7 && s2d == s0 && bb_cal_t_view_chosen() == BB_CALV_MONTH, "F3 Next/Previous during fallback: %+d / %+d days, choice Month", s1d - s0, s2d - s0); }
        /* F5 grow back; explicit Week honoured */
        size(1600, 1000, 0); tk_frames(sh, 4); state("grow 1600x1000");
        OK(bb_cal_t_view_shown() == BB_CALV_MONTH && bb_cal_t_auto_reason() == 0, "F5 Month returns by itself at 1600x1000");
        h1 = settings_hash(&files1);
        OK(h0 == h1 && files0 == files1 && files0 > 0, "F1 settings directory unchanged by the fallback (%d files, %016llx)", files1, h1);
        click_view(BB_CALV_WEEK);
        size(1280, 720, 0); OK(bb_cal_t_view_chosen() == BB_CALV_WEEK && bb_cal_t_view_shown() == BB_CALV_WEEK && bb_cal_t_auto_reason() == 0, "F5 explicit Week kept at 1280x720");
        size(1600, 1000, 0); OK(bb_cal_t_view_shown() == BB_CALV_WEEK, "F5 explicit Week kept at 1600x1000");
        click_view(BB_CALV_MONTH);
        /* F4 sweep: hysteresis band (informational) */
        { int hh, prev = -1, up_at = -1, down_at = -1;
          for (hh = 700; hh <= 1000; hh += 4) { size(1280, hh, 1); if (prev == BB_CALV_WEEK && bb_cal_t_view_shown() == BB_CALV_MONTH && up_at < 0) up_at = hh; prev = bb_cal_t_view_shown(); }
          for (hh = 1000; hh >= 700; hh -= 4) { size(1280, hh, 1); if (prev == BB_CALV_MONTH && bb_cal_t_view_shown() != BB_CALV_MONTH && down_at < 0) down_at = hh; prev = bb_cal_t_view_shown(); }
          printf("  F4 sweep 1280 collapsed: Week->Month growing at h=%d, Month->Week shrinking at h=%d (band %d px)\n", up_at, down_at, up_at - down_at);
          OK(up_at > 0 && down_at > 0 && up_at - down_at >= 0 && up_at - down_at <= 60, "F4 one switch each way, band <= 60 px"); }
        size(1600, 1000, 0);
    }
    /* F6 restart in a small window */
    loc(0); size(1600, 1000, 0); go_cal(); click_system(1); tk_frames(sh, 2);
    h0 = settings_hash(&files0);
    bb_shell_destroy(sh); bbf_settings_close(set);
    set = bbf_settings_open(sc.user_root, &e); svc.settings = set;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN); st.reduce_motion = 1; st.reduce_motion_follow_os = 0;
    sh = bb_shell_create_headless(&st, 1280, 720, 1.0f, &e); cui_a11y_enable(tk_ui(sh), true);
    bb_cal_t_reset(); go_cal(); bb_cal_t_select_day(d10); tk_frames(sh, 8); state("restart 1280x720");
    cal_value(v, sizeof v);
    OK(st.calendar_jalali == 1 && st.calendar_explicit && !strcmp(v, "jalali") && bb_cal_t_view_shown() != BB_CALV_MONTH &&
       bb_cal_t_view_chosen() == BB_CALV_MONTH && shows(1), "F6 restart small: saved Jalali restored and rendered, fallback shown, choice Month");
    tk_frames(sh, 10); h1 = settings_hash(&files1);
    OK(h0 == h1, "F6 restart small: nothing written to settings");
    snap("en_restart_1280x720");
    /* F8 (informational) path dependence at the boundary: Jalali Azar 1405 has 6 Month rows in EN; 1280x800 collapsed
     * reached fresh versus reached from a smaller window */
    {
        int fresh, from_small;
        bb_shell_destroy(sh); st.sidebar_collapsed = 1;
        sh = bb_shell_create_headless(&st, 1280, 800, 1.0f, &e); cui_a11y_enable(tk_ui(sh), true);
        bb_cal_t_reset(); go_cal(); bb_cal_t_select_day(d10); tk_frames(sh, 8); state("fresh 1280x800 collapsed EN Jalali"); fresh = bb_cal_t_view_shown();
        size(1280, 720, 1); size(1280, 800, 1); bb_cal_t_select_day(d10); tk_frames(sh, 8); state("1280x720 -> 1280x800 collapsed"); from_small = bb_cal_t_view_shown();
        printf("  F8 1280x800 collapsed, 6-row Jalali month: fresh=%s, after a smaller window=%s (%s)\n", vn(fresh), vn(from_small),
               fresh == from_small ? "same" : "path-dependent");
        snap("en_jalali_1280x800_collapsed_after_small");
    }
    dates(d1, sizeof d1);
    OK(!strcmp(d0, d1), "F7 stored dates unchanged: %s", d1);
    printf("fallback fails=%d\n", fails);
    bb_shell_destroy(sh);
    return fails ? 1 : 0;
}
