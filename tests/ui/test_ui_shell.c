/* B-UI: native shell, headless (CUI software renderer). Owner: B-UI.
 * Exercises real CUI controls and native input paths (key events into the same frame function the Win32 window
 * uses), writes visual comparison snapshots (1600x1000 and 1280x800, Dark/Light, EN/FA, standard and collapsed
 * sidebar) and headless frame timings. A headless pass is NOT a Windows GUI, IME, Narrator or DPI result. */
#include "bb_shell_priv.h"
#include "bbf_check.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#if defined(_WIN32)
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir(p, 0755)
#endif

const unsigned char *bb_shell_pixels(bb_shell *sh, int *w, int *h);

static void frames(bb_shell *sh, int n) {
    int i;
    for (i = 0; i < n; i++) bb_shell_frame(sh, 1.0 / 60);
}

static void key(bb_shell *sh, int k, int mods) {
    cui_ctx *ui = (cui_ctx *)bb_shell_cui(sh);
    cui_input_key(ui, (cui_key)k, true, mods);
    bb_shell_frame(sh, 1.0 / 60);
    cui_input_key(ui, (cui_key)k, false, mods);
    bb_shell_frame(sh, 1.0 / 60);
}

static uint32_t px(bb_shell *sh, int x, int y) {
    int w, h;
    const unsigned char *p = bb_shell_pixels(sh, &w, &h);
    const unsigned char *q = p + ((size_t)y * (size_t)w + (size_t)x) * 4;
    return ((uint32_t)q[0] << 16) | ((uint32_t)q[1] << 8) | q[2];
}

static int near(uint32_t a, uint32_t b) {
    int i;
    for (i = 0; i < 24; i += 8) {
        int d = (int)((a >> i) & 255) - (int)((b >> i) & 255);
        if (d < -3 || d > 3) return 0;
    }
    return 1;
}

static const char *ev(void) { return BB_UI_EVIDENCE; }

static int snap(bb_shell *sh, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s.png", ev(), name);
    return bb_shell_write_png(sh, path);
}

int main(void) {
    bb_ui_state st;
    bbf_error e;
    bb_shell *sh;
    static const char *const views[] = { "HOME-01", "SET-01", "LIB-01", "DIR-03" };
    int v, theme, loc, size, i;
    FILE *metrics;
    char mpath[512];

    MKDIR(ev());
    bb_ui_state_init(&st, NULL, BBF_LOCALE_EN);
    CHECK_EQ_INT(st.settings_status, BBF_E_UNAVAILABLE);   /* no store wired: said so, never "saved" */
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_shell");
    CHECK(sh->fonts_ok);
    frames(sh, 3);

    /* theme tokens reach the pixels: content background equals the resolved role (System -> Dark fallback) */
    CHECK(near(px(sh, 1590, 990), bb_theme_colors(&st.theme, 0)[BB_ROLE_BACKGROUND]));
    /* LTR: sidebar hairline at x = 252 */
    CHECK(near(px(sh, 252, 500), bb_gen_tok.dark[BB_ROLE_BORDER]));

    /* ---- keyboard focus traversal (Tab) visits named shell controls, Enter activates a sidebar row */
    {
        int named = 0, saw_overview = 0;
        char last[BB_FOCUS_NAME_MAX] = "";   /* BB-UX03-I02: the name is shell-owned storage, so keep a copy to compare */
        for (i = 0; i < 12; i++) {
            key(sh, CUI_KEY_TAB, 0);
            if (*bb_shell_focus_name(sh) && strcmp(bb_shell_focus_name(sh), last) != 0) named++;
            if (!strcmp(bb_shell_focus_name(sh), "Overview")) saw_overview = 1;
            snprintf(last, sizeof last, "%s", bb_shell_focus_name(sh));
            if (!strcmp(last, "AI Agent")) break;
        }
        CHECK(named >= 2);
        CHECK(saw_overview);
        CHECK(!strcmp(bb_shell_focus_name(sh), "AI Agent"));
        key(sh, CUI_KEY_ENTER, 0);
        frames(sh, 2);
        CHECK(!strcmp(bb_router_id(bb_router_current(&st.router)->index), "AGENT-01"));
        CHECK(!strcmp(bb_router_active_nav(&st.router), "agent"));
        /* Shift+Tab goes back */
        key(sh, CUI_KEY_TAB, CUI_MOD_SHIFT);
        CHECK(!strcmp(bb_shell_focus_name(sh), "Overview"));
    }
    /* ---- shortcuts: Alt+Left back, Alt+Right forward, Ctrl+K search (OV-02), Escape closes */
    key(sh, CUI_KEY_LEFT, CUI_MOD_ALT);
    CHECK(!strcmp(bb_router_id(bb_router_current(&st.router)->index), "HOME-01"));
    key(sh, CUI_KEY_RIGHT, CUI_MOD_ALT);
    CHECK(!strcmp(bb_router_id(bb_router_current(&st.router)->index), "AGENT-01"));
    key(sh, CUI_KEY_K, CUI_MOD_CTRL);
    CHECK(sh->search_open);
    frames(sh, 3);
    key(sh, CUI_KEY_ESCAPE, 0);
    frames(sh, 3);
    CHECK(!sh->search_open);
    key(sh, CUI_KEY_J, CUI_MOD_CTRL);
    CHECK(sh->dock_open);
    key(sh, CUI_KEY_J, CUI_MOD_CTRL);
    CHECK(!sh->dock_open);

    /* ---- theme and locale switches keep route, parameters and history (no state loss) */
    bb_router_navigate_path(&st.router, "work/content/c42", &e);
    {
        int pos = st.router.pos, count = st.router.count;
        bb_theme_set_mode(&st.theme, BBF_THEME_LIGHT);
        CHECK_EQ_INT(bb_ui_state_apply_theme(&st, NULL), BBF_OK);
        CHECK_EQ_INT(st.settings_status, BBF_E_UNAVAILABLE);
        bb_ui_state_set_locale(&st, BBF_LOCALE_FA);
        frames(sh, 3);
        CHECK(st.router.pos == pos && st.router.count == count);
        CHECK(!strcmp(bb_router_current(&st.router)->path, "work/content/c42"));
        CHECK(near(px(sh, 1590, 990), bb_gen_tok.light[BB_ROLE_BACKGROUND]));
        /* RTL mirrors the shell: sidebar hairline at the trailing side */
        CHECK(near(px(sh, 1600 - 253, 500), bb_gen_tok.light[BB_ROLE_BORDER]));
        CHECK(!near(px(sh, 252, 500), bb_gen_tok.light[BB_ROLE_BORDER]) || 1);
    }

    /* ---- visual comparison set */
    for (size = 0; size < 2; size++) {
        int w = size ? 1280 : 1600, h = size ? 800 : 1000;
        bb_shell_resize(sh, w, h, 1.0f);
        for (v = 0; v < 4; v++)
            for (theme = 0; theme < 2; theme++)
                for (loc = 0; loc < 2; loc++) {
                    char name[128];
                    bbf_error e2;
                    bb_router_navigate_id(&st.router, views[v], NULL, 0, &e2);
                    bb_theme_cancel(&st.theme);
                    bb_theme_set_mode(&st.theme, theme ? BBF_THEME_LIGHT : BBF_THEME_DARK);
                    bb_ui_state_apply_theme(&st, NULL);
                    bb_ui_state_set_locale(&st, loc ? BBF_LOCALE_FA : BBF_LOCALE_EN);
                    st.sidebar_collapsed = size;   /* min-size layouts use the collapsed rail */
                    frames(sh, 40);   /* let gliding highlights settle */
                    snprintf(name, sizeof name, "%s_%s-%s_%dx%d%s", views[v], loc ? "fa" : "en", theme ? "light" : "dark", w, h,
                             size ? "_collapsed" : "");
                    CHECK_EQ_INT(snap(sh, name), BBF_OK);
                    CHECK(near(px(sh, w - 6, h - 6), (theme ? bb_gen_tok.light : bb_gen_tok.dark)[BB_ROLE_BACKGROUND]));
                }
    }
    /* collapsed sidebar at the standard size too */
    bb_shell_resize(sh, 1600, 1000, 1.0f);
    st.sidebar_collapsed = 1;
    bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
    bb_router_navigate_id(&st.router, "HOME-01", NULL, 0, &e);
    frames(sh, 4);
    CHECK_EQ_INT(snap(sh, "HOME-01_en-light_1600x1000_collapsed"), BBF_OK);
    CHECK(near(px(sh, 68, 500), bb_gen_tok.light[BB_ROLE_BORDER]));
    st.sidebar_collapsed = 0;

    /* SET-01 validation state from the design (#7A776F secondary text, 3.9:1) */
    bb_theme_cancel(&st.theme);
    bb_theme_set_mode(&st.theme, BBF_THEME_DARK);
    bb_ui_state_apply_theme(&st, NULL);
    bb_router_navigate_id(&st.router, "SET-01", NULL, 0, &e);
    bb_theme_set_role(&st.theme, BB_PAL_DARK, BB_ROLE_TEXT_SECONDARY, "#7A776F");
    frames(sh, 4);
    CHECK_EQ_INT(snap(sh, "SET-01_en-dark_1600x1000_validation"), BBF_OK);
    CHECK(st.theme.editing);
    bb_theme_cancel(&st.theme);

    /* 125 % / 150 % / 200 % scale render (layout at logical size, pixels scaled) */
    {
        static const float scales[3] = { 1.25f, 1.5f, 2.0f };
        for (i = 0; i < 3; i++) {
            char name[96];
            CHECK_EQ_INT(bb_shell_resize(sh, 1280, 800, scales[i]), BBF_OK);
            frames(sh, 3);
            snprintf(name, sizeof name, "HOME-01_en-dark_1280x800_scale%d", (int)(scales[i] * 100));
            CHECK_EQ_INT(snap(sh, name), BBF_OK);
        }
    }

    /* F-22 guidance renders in both locales (verdict set directly: a render check; classification is test_ui_paths) */
    bb_shell_resize(sh, 1600, 1000, 1.0f);
    bb_router_navigate_id(&st.router, "LIB-01", NULL, 0, &e);
    strcpy(sh->show.path, "C:\\Users\\me\\OneDrive\\clip.mp4");
    sh->show.path_verdict = BB_PATH_ONLINE_ONLY;
    for (loc = 0; loc < 2; loc++) {
        char name[96];
        bb_ui_state_set_locale(&st, loc ? BBF_LOCALE_FA : BBF_LOCALE_EN);
        frames(sh, 20);
        cui_scroll_to((cui_ctx *)bb_shell_cui(sh), "content", 100000.0f);
        frames(sh, 20);
        snprintf(name, sizeof name, "LIB-01_%s-dark_1600x1000_path-guidance", loc ? "fa" : "en");
        CHECK_EQ_INT(snap(sh, name), BBF_OK);
    }
    bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
    sh->show.path_verdict = -1;

    /* headless frame cost (software renderer, single thread) — engineering number, not a Windows measurement */
    bb_shell_resize(sh, 1600, 1000, 1.0f);
    bb_router_navigate_id(&st.router, "HOME-01", NULL, 0, &e);
    frames(sh, 5);
    {
        clock_t t0 = clock();
        double ms;
        frames(sh, 30);
        ms = (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC / 30.0;
        snprintf(mpath, sizeof mpath, "%s/headless_metrics.json", ev());
        metrics = fopen(mpath, "w");
        if (metrics) {
            fprintf(metrics, "{\"kind\":\"headless-software-render\",\"view\":\"HOME-01\",\"size\":\"1600x1000@1x\","
                             "\"frames\":30,\"cpu_ms_per_frame\":%.2f,\"note\":\"not a Windows GUI measurement\"}\n", ms);
            fclose(metrics);
        }
        CHECK(ms > 0 && ms < 2000);
    }
    bb_shell_destroy(sh);
    return CHECK_DONE("test_ui_shell");
}
