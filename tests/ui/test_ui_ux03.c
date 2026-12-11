/* BB-UX03 finite shared UI corrections (owner: BB-UX03, shared UX). Headless native shell, EN + FA, Dark + Light.
 *  NAV  a sidebar row that receives keyboard focus is revealed inside the "sidebar-nav" viewport: Packages and Settings
 *       at 1280 x 720 (expanded, collapsed rail, focused-editor rail), 1366 x 768; Shift+Tab back to Overview; a wheel
 *       scroll afterwards is not pulled back; pointer focus never scrolls; the saved sidebar preference is untouched.
 *       Negative control: on the baseline (33631e17) Settings stays below the viewport (Media I05-F1, PH07-PUB-QA01).
 *  NTC  bb_capability_notice / bb_region_unavailable own their accessible element and never rename the control drawn
 *       before them (SET-05 "Export redacted logs", LIB-01 notice action "Retry", HOME-01). Negative control: on the
 *       baseline the notice title renames those buttons (L-1, Director PH05-DS-QA03).
 *  THB  bb_thumb_tile FULL_9_16 presents the whole 9:16 frame (letterboxed in a fixed box when asked) while the default
 *       keeps the BB-UX02 1.2:1 clamp byte-for-byte (L-2).
 * Every check prints a "ux03:" line with the measured values (evidence); snapshots are labelled headless.
 * Negative control: compiled with -DBB_UX03_NEGCTL_BASELINE against the baseline sources (no UX03 API), the NAV and NTC
 * checks are unchanged and must FAIL there; only the parts that need the new API (reveal counter, FULL_9_16) are left out. */
#include "bb_shell_priv.h"
#include "bb_ui_kit.h"
#include "bbf_check.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static void frames(bb_shell *sh, int n) {
    int i;
    for (i = 0; i < n; i++) bb_shell_frame(sh, 1.0 / 60);
}
static cui_ctx *ui_of(bb_shell *sh) { return (cui_ctx *)bb_shell_cui(sh); }
static const cui_a11y_tree *tree(bb_shell *sh) { return cui_a11y_tree_get(ui_of(sh)); }
static void key(bb_shell *sh, int k, int mods) {
    cui_input_key(ui_of(sh), (cui_key)k, true, mods);
    bb_shell_frame(sh, 1.0 / 60);
    cui_input_key(ui_of(sh), (cui_key)k, false, mods);
    bb_shell_frame(sh, 1.0 / 60);
}
static int find(bb_shell *sh, int role, const char *name, cui_rect *r) {
    const cui_a11y_tree *t = tree(sh);
    int i;
    for (i = 0; t && i < t->count; i++)
        if ((role < 0 || (int)t->nodes[i].role == role) && !strcmp(t->nodes[i].name, name)) {
            if (r) *r = t->nodes[i].rect;
            return i;
        }
    return -1;
}
/* a focusable element named `name` (any role) */
static int find_focusable_named(bb_shell *sh, const char *name) {
    const cui_a11y_tree *t = tree(sh);
    int i;
    for (i = 0; t && i < t->count; i++)
        if ((t->nodes[i].state & CUI_A11Y_FOCUSABLE) && !strcmp(t->nodes[i].name, name)) return i;
    return -1;
}
static int focusable_unnamed(bb_shell *sh, int *focusables) {
    const cui_a11y_tree *t = tree(sh);
    int i, n = 0;
    *focusables = 0;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].state & CUI_A11Y_FOCUSABLE) { (*focusables)++; if (!t->nodes[i].name[0]) n++; }
    return n;
}
static cui_rect focused_rect(bb_shell *sh) {
    const cui_a11y_tree *t = tree(sh);
    cui_rect z = { 0, 0, 0, 0 };
    int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].state & CUI_A11Y_FOCUSED) return t->nodes[i].rect;
    return z;
}
static void go(bb_shell *sh, bb_ui_state *st, const char *id) {
    bbf_error e;
    bb_router_navigate_id(&st->router, id, NULL, 0, &e);
    frames(sh, 16);
}
static void shot(bb_shell *sh, const char *name) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s.png", BB_UI_EVIDENCE, name);
    if (bb_shell_write_png(sh, p) != 0) fprintf(stderr, "snapshot failed: %s\n", p);
}
static void theme(bb_shell *sh, bb_ui_state *st, int light) {
    bb_theme_set_mode(&st->theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(st, NULL);
    frames(sh, 10);
}
static int sidebar_is_rail(bb_shell *sh) { return find(sh, CUI_A11Y_BUTTON, bb_t(sh, "shell.expand"), NULL) >= 0; }
static cui_rect nav_view(bb_shell *sh) { return cui_get_rect(ui_of(sh), cui_make_id(ui_of(sh), "sidebar-nav")); }

/* Tab (or Shift+Tab) until the focused element is `label`; at most 80 presses. Returns the number of presses, -1 when
 * never reached. Then lets the smooth scroll settle. */
static int tab_to(bb_shell *sh, const char *label, int mods) {
    int i;
    for (i = 1; i <= 80; i++) {
        key(sh, CUI_KEY_TAB, mods);
        if (!strcmp(bb_shell_focus_name(sh), label)) { frames(sh, 24); return i; }
    }
    return -1;
}
/* the focused row wholly inside the sidebar viewport and the window */
static int in_view(bb_shell *sh, const char *what, const char *cfg) {
    cui_rect r = focused_rect(sh), v = nav_view(sh);
    int ok = r.h > 0 && v.h > 0 && r.y >= v.y - 0.5f && r.y + r.h <= v.y + v.h + 0.5f && r.y + r.h <= (float)sh->height + 0.5f;
    printf("ux03: NAV %-34s %-9s focus=\"%s\" row y=%.1f..%.1f viewport y=%.1f..%.1f window_h=%d %s\n", cfg, what,
           bb_shell_focus_name(sh), r.y, r.y + r.h, v.y, v.y + v.h, sh->height, ok ? "IN-VIEW" : "OUT-OF-VIEW");
    return ok;
}

static void nav_checks(bb_shell *sh, bb_ui_state *st, const char *L, const char *T) {
    const char *pk = bb_t(sh, "nav.packages"), *se = bb_t(sh, "nav.settings"), *ov = bb_t(sh, "nav.home");
    char cfg[96], nm[128];
    int n, before;

    /* expanded sidebar at the 1280 x 720 minimum */
    st->sidebar_collapsed = 0;
    bb_shell_resize(sh, 1280, 720, 1.0f);
    go(sh, st, "HOME-01");
    cui_scroll_to(ui_of(sh), "sidebar-nav", 0.0f);
    frames(sh, 30);
    snprintf(cfg, sizeof cfg, "%s-%s 1280x720 expanded", L, T);
    n = tab_to(sh, pk, 0);
    CHECK(n > 0);
    CHECK(in_view(sh, "Packages", cfg));
    n = tab_to(sh, se, 0);
    CHECK(n > 0);
    CHECK(in_view(sh, "Settings", cfg));
    snprintf(nm, sizeof nm, "UX03-NAV-settings_%s-%s_1280x720_headless", L, T);
    shot(sh, nm);
    /* Shift+Tab back up the list: Overview is revealed again at the top */
    n = tab_to(sh, ov, CUI_MOD_SHIFT);
    CHECK(n > 0);
    CHECK(in_view(sh, "Overview", cfg));
    /* mouse: a wheel scroll after the reveal is not pulled back while the focus stays on the row */
    n = tab_to(sh, se, 0);
    CHECK(n > 0 && in_view(sh, "Settings", cfg));
    {
        cui_rect v = nav_view(sh), r0 = focused_rect(sh), r1;
        cui_input_mouse_move(ui_of(sh), v.x + v.w / 2, v.y + 40);
        frames(sh, 2);
        cui_input_scroll(ui_of(sh), 0, 30.0f);   /* +dy scrolls up */
        frames(sh, 60);
        r1 = focused_rect(sh);
        printf("ux03: NAV %-34s wheel-up  focus=\"%s\" row y %.1f -> %.1f (must move down, not snap back)\n", cfg,
               bb_shell_focus_name(sh), r0.y, r1.y);
        CHECK(!strcmp(bb_shell_focus_name(sh), se));
        CHECK(r1.y > r0.y + 20.0f);
    }
    /* pointer focus never reveals: a click on a visible row navigates and leaves the scroll and the counter alone */
    {
        cui_rect r = { 0, 0, 0, 0 };
        float y0;
        cui_scroll_to(ui_of(sh), "sidebar-nav", 0.0f);
        frames(sh, 30);
#ifndef BB_UX03_NEGCTL_BASELINE
        before = sh->nav_reveal_count;
#else
        before = 0;
#endif
        CHECK(find(sh, CUI_A11Y_LIST_ITEM, bb_t(sh, "nav.calendar"), &r) >= 0);
        y0 = r.y;
        cui_input_mouse_move(ui_of(sh), r.x + r.w / 2, r.y + r.h / 2);
        frames(sh, 2);
        cui_input_mouse_button(ui_of(sh), CUI_MOUSE_LEFT, true);
        frames(sh, 1);
        cui_input_mouse_button(ui_of(sh), CUI_MOUSE_LEFT, false);
        frames(sh, 30);
        CHECK(find(sh, CUI_A11Y_LIST_ITEM, bb_t(sh, "nav.calendar"), &r) >= 0);
#ifndef BB_UX03_NEGCTL_BASELINE
        printf("ux03: NAV %-34s click     Calendar row y %.1f -> %.1f, reveals %d -> %d\n", cfg, y0, r.y, before, sh->nav_reveal_count);
        CHECK(sh->nav_reveal_count == before);
#else
        (void)before;
        printf("ux03: NAV %-34s click     Calendar row y %.1f -> %.1f\n", cfg, y0, r.y);
#endif
        CHECK(fabsf(r.y - y0) < 0.5f);
        CHECK(st->sidebar_collapsed == 0);
    }

    /* collapsed rail (saved preference) */
    st->sidebar_collapsed = 1;
    go(sh, st, "HOME-01");
    frames(sh, 20);
    CHECK(sidebar_is_rail(sh));
    cui_scroll_to(ui_of(sh), "sidebar-nav", 0.0f);
    frames(sh, 30);
    snprintf(cfg, sizeof cfg, "%s-%s 1280x720 collapsed-rail", L, T);
    CHECK(tab_to(sh, se, 0) > 0);
    CHECK(in_view(sh, "Settings", cfg));
    CHECK(sidebar_is_rail(sh) && st->sidebar_collapsed == 1);   /* still the rail, preference unchanged */
    snprintf(nm, sizeof nm, "UX03-NAV-rail-settings_%s-%s_1280x720_headless", L, T);
    shot(sh, nm);
    st->sidebar_collapsed = 0;

    /* focused editor (DIR-03): the automatic rail below 1600 px is kept, the preference is never written */
    go(sh, st, "DIR-03");
    frames(sh, 20);
    CHECK(sidebar_is_rail(sh));
    cui_scroll_to(ui_of(sh), "sidebar-nav", 0.0f);
    frames(sh, 30);
    snprintf(cfg, sizeof cfg, "%s-%s 1280x720 DIR-03-rail", L, T);
    CHECK(tab_to(sh, pk, 0) > 0);
    CHECK(in_view(sh, "Packages", cfg));
    CHECK(tab_to(sh, se, 0) > 0);
    CHECK(in_view(sh, "Settings", cfg));
    CHECK(sidebar_is_rail(sh) && st->sidebar_collapsed == 0);

    /* 1366 x 768 expanded */
    bb_shell_resize(sh, 1366, 768, 1.0f);
    go(sh, st, "HOME-01");
    cui_scroll_to(ui_of(sh), "sidebar-nav", 0.0f);
    frames(sh, 30);
    snprintf(cfg, sizeof cfg, "%s-%s 1366x768 expanded", L, T);
    CHECK(tab_to(sh, pk, 0) > 0);
    CHECK(in_view(sh, "Packages", cfg));
    CHECK(tab_to(sh, se, 0) > 0);
    CHECK(in_view(sh, "Settings", cfg));
}

/* L-1 kit probe: the exact Director pattern (a control, then a notice) built in one frame of the shell's own context,
 * in every notice form: compact, framed, framed with an action, and a region. The control drawn before each keeps the
 * name of its own text. */
static void probe_frame(bb_shell *sh) {
    cui_ctx *ui = ui_of(sh);
    bb_notice a = { .kind = BB_NOTICE_UNAVAILABLE, .title = "Probe notice compact", .body = "Probe sentence one.", .compact = true };
    bb_notice b = { .kind = BB_NOTICE_LIMITATION, .title = "Probe notice framed", .body = "Probe sentence two." };
    bb_notice c = { .kind = BB_NOTICE_PROBLEM, .title = "Probe notice action", .body = "Probe sentence three.", .action = "Probe retry" };
    bb_notice d = { .kind = BB_NOTICE_UNAVAILABLE, .title = "Probe region notice", .body = "Probe sentence four." };
    bb_notice e = { .kind = BB_NOTICE_UNAVAILABLE, .title = "Probe region two notice", .body = "Probe sentence five." };
    cui_begin_frame(ui, 1.0f / 60);
    cui_column(ui, .width = CUI_FILL, .gap = 8, .pad = 16) {
        cui_button(ui, "Probe save");
        bb_capability_notice(sh, "probe-a", &a);
        cui_button(ui, "Probe next");
        bb_capability_notice(sh, "probe-b", &b);
        cui_button(ui, "Probe apply");
        bb_capability_notice(sh, "probe-c", &c);
        cui_button(ui, "Probe open");
        bb_region_unavailable(sh, "probe-d", "Probe region", "package", &d, 60.0f);
        /* a region without a header icon: on the baseline nothing id'd sits between it and the control before it */
        cui_button(ui, "Probe close");
        bb_region_unavailable(sh, "probe-e", "Probe region two", NULL, &e, 60.0f);
    }
    cui_end_frame(ui);
}
static void notice_probe(bb_shell *sh, const char *L) {
    static const char *const ctl[5] = { "Probe save", "Probe next", "Probe apply", "Probe open", "Probe close" };
    static const char *const ttl[5] = { "Probe notice compact", "Probe notice framed", "Probe notice action", "Probe region notice",
                                        "Probe region two notice" };
    int i;
    probe_frame(sh);
    probe_frame(sh);   /* the tree describes the last finished frame */
    for (i = 0; i < 5; i++) {
        int b = find(sh, CUI_A11Y_BUTTON, ctl[i], NULL), r = find_focusable_named(sh, ttl[i]);
        int own = find(sh, i == 2 ? CUI_A11Y_GROUP : CUI_A11Y_TEXT, ttl[i], NULL);
        printf("ux03: NTC %s probe control \"%s\" %s; control named \"%s\": %s; own %s element: %s\n", L, ctl[i],
               b >= 0 ? "keeps its name" : "RENAMED", ttl[i], r >= 0 ? "YES (defect)" : "none", i == 2 ? "group" : "text", own >= 0 ? "yes" : "NO");
        CHECK(b >= 0);
        CHECK(r < 0);
        CHECK(own >= 0);
    }
    CHECK(find(sh, CUI_A11Y_BUTTON, "Probe retry", NULL) >= 0);       /* the notice's own action keeps its name */
    CHECK(find(sh, CUI_A11Y_GROUP, "Probe region", NULL) >= 0);       /* the region is a named group */
    CHECK(find(sh, CUI_A11Y_GROUP, "Probe region two", NULL) >= 0);
    frames(sh, 4);                                                     /* back to the shell */
}

/* L-1: the control before a notice keeps its name; the notice is its own, non-focusable element */
static void notice_checks(bb_shell *sh, bb_ui_state *st, const char *L, const char *T) {
    const char *exp = bb_t(sh, "diag.export"), *t1 = bb_t(sh, "upd.notes_none"), *t2 = bb_t(sh, "upd.history_na");
    char nm[128];
    int i, foc, unnamed;
    cui_rect rg = { 0, 0, 0, 0 }, rn = { 0, 0, 0, 0 };

    bb_shell_resize(sh, 1600, 1000, 1.0f);
    go(sh, st, "SET-05");
    frames(sh, 10);
    i = find(sh, CUI_A11Y_BUTTON, exp, NULL);
    printf("ux03: NTC %s-%s SET-05 button \"%s\" %s; focusable named \"%s\": %s; \"%s\": %s\n", L, T, exp, i >= 0 ? "present" : "MISSING (renamed)",
           t1, find_focusable_named(sh, t1) >= 0 ? "YES (defect)" : "none", t2, find_focusable_named(sh, t2) >= 0 ? "YES (defect)" : "none");
    CHECK(i >= 0);                                      /* the preceding control keeps its own name */
    CHECK(find_focusable_named(sh, t1) < 0);            /* no control carries a notice title */
    CHECK(find_focusable_named(sh, t2) < 0);
    CHECK(find(sh, CUI_A11Y_TEXT, t1, &rn) >= 0);       /* the notice is its own text element */
    CHECK(find(sh, CUI_A11Y_TEXT, t2, NULL) >= 0);
    CHECK(find(sh, CUI_A11Y_GROUP, bb_t(sh, "upd.notes_title"), &rg) >= 0);   /* inside its region */
    CHECK(rn.w > 0 && rg.w > 0 && rn.y >= rg.y && rn.y + rn.h <= rg.y + rg.h + 0.5f);
    {
        const cui_a11y_tree *t = tree(sh);
        int k = find(sh, CUI_A11Y_TEXT, t1, NULL);
        CHECK(k >= 0 && t && !strcmp(t->nodes[k].value, bb_t(sh, "upd.notes_none_desc")));   /* value = its sentence */
        CHECK(k >= 0 && t && !(t->nodes[k].state & CUI_A11Y_FOCUSABLE));
    }
    unnamed = focusable_unnamed(sh, &foc);
    printf("ux03: NTC %s-%s SET-05 focusable=%d unnamed=%d\n", L, T, foc, unnamed);
    CHECK(foc > 0 && unnamed == 0);
    snprintf(nm, sizeof nm, "UX03-NTC-SET-05_%s-%s_1600x1000_headless", L, T);
    shot(sh, nm);

    /* LIB-01 kit specimens: a notice with an action keeps the action's own name (group, action inside) */
    go(sh, st, "LIB-01");
    cui_scroll_to(ui_of(sh), "content", 1350.0f);
    frames(sh, 16);
    i = find(sh, CUI_A11Y_BUTTON, bb_t(sh, "kit.retry"), NULL);
    printf("ux03: NTC %s-%s LIB-01 action \"%s\" %s; group \"%s\" %s\n", L, T, bb_t(sh, "kit.retry"), i >= 0 ? "present" : "MISSING (renamed)",
           bb_t(sh, "status.interrupted"), find(sh, CUI_A11Y_GROUP, bb_t(sh, "status.interrupted"), NULL) >= 0 ? "present" : "missing");
    CHECK(i >= 0);
    CHECK(find_focusable_named(sh, bb_t(sh, "status.interrupted")) < 0);
    CHECK(find_focusable_named(sh, bb_t(sh, "status.not_implemented")) < 0);
    CHECK(find(sh, CUI_A11Y_GROUP, bb_t(sh, "status.interrupted"), NULL) >= 0);
    CHECK(find(sh, CUI_A11Y_GROUP, bb_t(sh, "status.not_implemented"), NULL) >= 0);
    unnamed = focusable_unnamed(sh, &foc);
    CHECK(foc > 0 && unnamed == 0);

    /* HOME-01 regions: no control carries a region notice's title */
    go(sh, st, "HOME-01");
    frames(sh, 10);
    i = find_focusable_named(sh, bb_t(sh, "home.plan_unavailable")) >= 0 || find_focusable_named(sh, bb_t(sh, "home.published_unavailable")) >= 0;
    printf("ux03: NTC %s-%s HOME-01 control renamed by a region notice: %s\n", L, T, i ? "YES (defect)" : "none");
    CHECK(!i);
    CHECK(find(sh, CUI_A11Y_TEXT, bb_t(sh, "home.plan_unavailable"), NULL) >= 0);
    CHECK(find(sh, CUI_A11Y_GROUP, bb_t(sh, "home.month_plan"), NULL) >= 0);
}

#ifndef BB_UX03_NEGCTL_BASELINE
/* L-2: geometry of the frame box (pure) and the LIB-01 specimen row */
static void thumb_checks(bb_shell *sh, bb_ui_state *st) {
    bb_thumb t;
    bb_thumb_geom g;
    float fw;
    memset(&t, 0, sizeof t);
    t.aspect = BB_ASPECT_9_16;
    t.width = 200;
    fw = 184.0f;
    g = bb_thumb_frame_geom(&t);   /* default: the BB-UX02 clamp, unchanged */
    printf("ux03: THB default 9:16 w200 box %.2fx%.2f img %.2fx%.2f (img h/w %.4f)\n", g.box_w, g.box_h, g.img_w, g.img_h, g.img_h / g.img_w);
    CHECK(g.box_w == fw && g.box_h == fw * 1.2f && g.img_w == fw && g.img_h == fw * 1.2f);
    t.frame = BB_THUMB_FRAME_FULL_9_16;
    g = bb_thumb_frame_geom(&t);
    printf("ux03: THB full    9:16 w200 box %.2fx%.2f img %.2fx%.2f (img h/w %.4f)\n", g.box_w, g.box_h, g.img_w, g.img_h, g.img_h / g.img_w);
    CHECK(fabsf(g.img_h / g.img_w - 16.0f / 9.0f) < 1e-4f && g.img_w == fw && g.box_h == g.img_h);
    t.frame_height = fw * 1.2f;    /* aligned with default tiles in the same row */
    g = bb_thumb_frame_geom(&t);
    printf("ux03: THB full+fixed 9:16 w200 h%.2f box %.2fx%.2f img %.2fx%.2f (img h/w %.4f)\n", t.frame_height, g.box_w, g.box_h, g.img_w,
           g.img_h, g.img_h / g.img_w);
    CHECK(g.box_w == fw && g.box_h == fw * 1.2f && fabsf(g.img_h / g.img_w - 16.0f / 9.0f) < 1e-4f && g.img_h == g.box_h && g.img_w < fw);
    t.frame_height = 1000.0f;      /* taller than the tile allows at 9:16: the frame stays 9:16, width capped */
    g = bb_thumb_frame_geom(&t);
    CHECK(g.img_w == fw && fabsf(g.img_h / g.img_w - 16.0f / 9.0f) < 1e-4f && g.box_h == 1000.0f);
    t.aspect = BB_ASPECT_16_9;     /* the option applies to 9:16 only: other aspects unchanged */
    t.frame_height = 0;
    g = bb_thumb_frame_geom(&t);
    CHECK(g.box_w == fw && fabsf(g.box_h - fw * 9.0f / 16.0f) < 1e-4f);

    /* LIB-01: the FULL_9_16 specimen sits in the same row as the default tiles, same tile height */
    {
        cui_rect a = { 0, 0, 0, 0 }, b = { 0, 0, 0, 0 };
        bb_shell_resize(sh, 1600, 1000, 1.0f);
        go(sh, st, "LIB-01");
        cui_scroll_to(ui_of(sh), "content", 1350.0f);
        frames(sh, 16);
        CHECK(find(sh, CUI_A11Y_BUTTON, "Voice-over take 3.wav", &a) >= 0);
        CHECK(find(sh, CUI_A11Y_BUTTON, "Shot 2 \xC2\xB7 9:16", &b) >= 0);
        printf("ux03: THB LIB-01 default tile %.1fx%.1f at y %.1f, full 9:16 tile %.1fx%.1f at y %.1f\n", a.w, a.h, a.y, b.w, b.h, b.y);
        CHECK(a.h > 0 && fabsf(a.h - b.h) < 0.5f && fabsf(a.y - b.y) < 0.5f);
    }
}

#endif

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    int loc, light;

    memset(&svc, 0, sizeof svc);
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    st.sidebar_collapsed = 0;
    sh = bb_shell_create_headless(&st, 1280, 720, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_ux03");
    cui_a11y_enable(ui_of(sh), true);
    frames(sh, 5);
    for (loc = 0; loc < 2; loc++)
        for (light = 0; light < 2; light++) {
            const char *L = loc ? "fa" : "en", *T = light ? "light" : "dark";
            bb_ui_state_set_locale(&st, loc ? BBF_LOCALE_FA : BBF_LOCALE_EN);
            theme(sh, &st, light);
            nav_checks(sh, &st, L, T);
            notice_checks(sh, &st, L, T);
            if (!light) notice_probe(sh, L);
        }
#ifndef BB_UX03_NEGCTL_BASELINE
    thumb_checks(sh, &st);
#endif
    bb_shell_destroy(sh);
    return CHECK_DONE("test_ui_ux03");
}
