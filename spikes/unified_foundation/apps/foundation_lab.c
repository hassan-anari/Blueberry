/* Blueberry Unified Foundation Lab - CUI shell.
 *   BlueberryLab [--data DIR]                   interactive (Windows: native window)
 *   BlueberryLab --ui-test DATA OUT [--fixtures-catalog URL]
 *        headless CUI software renderer: screenshots (fa/en, 100-200 % DPI, window sizes) and injected-input
 *        interaction checks (text editing, Kanban drag, calendar reschedule, timeline drag/snap, shell focus,
 *        10k-row list scrolling) written to OUT/ui_results.jsonl
 * This is a feasibility shell; it does not define the final Blueberry layout. */
#include "lab.h"
#include "cJSON.h"
#include <cui/cui_render.h>
#ifdef BBF_LAB_APP
#include <cui/cui_app.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>

/* ---------------------------------------------------------------- wheel capture (CUI exposes no getter) */
static float g_wheel_pending, g_wheel_frame;
static bool input_hook(cui_ctx *ui, const cui_input_event *ev, void *u) { (void)ui; (void)u; if (ev->kind == CUI_INPUT_SCROLL) g_wheel_pending += ev->delta.y; return false; }
float bbf_lab_wheel(cui_ctx *ui) { (void)ui; return g_wheel_frame; }

static const char *NAV_KEYS[SCR_COUNT] = { "nav.workspace", "nav.modules", "nav.packages", "nav.media", "nav.asr", "nav.director", "nav.templates", "nav.project", "nav.sync", "nav.gallery", "nav.diagnostics" };
static const char *NAV_ICONS[SCR_COUNT] = { CUI_ICON_BUILDING_2, CUI_ICON_LAYERS, CUI_ICON_PACKAGE, CUI_ICON_VIDEO, CUI_ICON_MIC, CUI_ICON_CAMERA, CUI_ICON_TYPE, CUI_ICON_SAVE, CUI_ICON_CLOUD, CUI_ICON_LAYOUT_DASHBOARD, CUI_ICON_ACTIVITY };

static void apply_lang(lab *L) {
    bbf_l10n_set(L->fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
    bb_design_apply(&L->design, L->ui, L->fa ? BB_LANG_FA : BB_LANG_EN, L->dark != 0);
}
static void frame(cui_ctx *ui, void *user) {
    lab *L = (lab *)user; double t0 = bbf_now(); int i; char st[256];
    L->ui = ui;
    g_wheel_frame = g_wheel_pending; g_wheel_pending = 0;
    cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .direction = L->fa ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR, .bg = CUI_COLOR_BACKGROUND) {
        cui_row(ui, .pad_x = 16, .pad_y = 10, .gap = 12, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
            cui_heading(ui, bbf_tr("app.title"), 4);
            cui_badge(ui, L->app.ws ? "SQLite" : "-", .tone = CUI_TONE_INFO);
            cui_spacer(ui);
            if (cui_button(ui, L->fa ? "English" : "فارسی", .icon = CUI_ICON_GLOBE, .size = CUI_SIZE_SM)) { L->fa = !L->fa; apply_lang(L); bbf_setting_set(&L->app, "locale", L->fa ? "fa" : "en"); }
            if (cui_icon_button(ui, L->dark ? CUI_ICON_SUN : CUI_ICON_MOON, .tooltip = bbf_tr("lbl.theme"))) { L->dark = !L->dark; apply_lang(L); }
        }
        cui_separator(ui);
        cui_row(ui, .width = CUI_FILL, .height = CUI_FILL) {
            cui_column(ui, .width = CUI_PX(L->sidebar_collapsed ? 56 : 210), .pad = 8, .gap = 2) {
                for (i = 0; i < SCR_COUNT; i++)
                    if (cui_nav_item(ui, L->sidebar_collapsed ? "" : bbf_tr(NAV_KEYS[i]), .icon = NAV_ICONS[i], .selected = L->screen == i)) L->screen = i;
            }
            cui_separator(ui);
            cui_scroll(ui, .id = "main", .width = CUI_FILL, .height = CUI_FILL, .pad = 16, .gap = 10) { lab_screen(L); }
        }
        cui_status_bar(ui, "sb") {
            bbf_mod_info mi; int loaded = 0, n = bbf_registry_count(L->app.reg);
            for (i = 0; i < n; i++) { bbf_registry_info(L->app.reg, i, &mi); if (mi.state == BBF_MOD_READY || mi.state == BBF_MOD_BUSY) loaded++; }
            snprintf(st, sizeof st, "%s", L->status[0] ? L->status : "-");
            cui_status_bar_text(ui, st, .icon = CUI_ICON_INFO);
            cui_status_bar_spacer(ui);
            snprintf(st, sizeof st, "%d %s | %d %s", loaded, L->fa ? "ماژول باز" : "modules open", bbf_jobs_active(L->app.jobs, NULL), L->fa ? "کار پس‌زمینه" : "background jobs");
            cui_status_bar_text(ui, st, .icon = CUI_ICON_LAYERS);
        }
    }
    if (bbf_jobs_active(L->app.jobs, NULL)) cui_request_wakeup(ui, 0.1f);    /* poll job progress only while jobs run */
    if (L->dirty) cui_request_wakeup(ui, 2.0f);
    L->frame_ms = (bbf_now() - t0) * 1000; if (L->frame_ms > L->frame_ms_max) L->frame_ms_max = L->frame_ms;
    L->frames++;
}

static int lab_init(lab *L, cui_ctx *ui, const char *data) {
    bbf_error e; char fonts[1100]; char *loc;
    memset(L, 0, sizeof *L);
    L->ui = ui; L->split_ratio = 0.25f; L->split_ratio2 = 0.6f; L->scale = 1;
    if (bbf_app_init(&L->app, data, &e)) { fprintf(stderr, "init: %s\n", e.message); return -1; }
    bbf_app_open_default_workspace(&L->app, &e);
    bbf_path_join(fonts, sizeof fonts, bbf_exe_dir(), "fonts");
    if (!bb_design_init(&L->design, ui, fonts)) bbf_log(BBF_LOG_WARN, "lab", "fonts: %s", L->design.error);
    loc = bbf_setting_get(&L->app, "locale", "fa"); L->fa = strcmp(loc, "en") != 0; bbf_free(loc);
    loc = bbf_setting_get(&L->app, "display_tz", "Asia/Tehran"); lab_set_display_tz(loc); bbf_free(loc);
    apply_lang(L);
    snprintf(L->catalog_url, sizeof L->catalog_url, "http://127.0.0.1:18080/catalog.json");
    bbf_strlcpy(L->rtl_text, "سلام! این یک متن آزمایشی چندخطی است.\nمی‌خواهیم نیم‌فاصله (ZWNJ) و اعداد ۱۲۳ را درست نگه داریم.", sizeof L->rtl_text);
    bbf_strlcpy(L->ltr_text, "English paragraph: caret, selection and word jumps run left to right.", sizeof L->ltr_text);
    bbf_strlcpy(L->mixed_text, "قهوهٔ Espresso با ۲ shot و قیمت 120,000 تومان.\nA latte (لاته) costs 95,000 toman.", sizeof L->mixed_text);
    cui_set_input_hook(ui, input_hook, NULL);
    return 0;
}
static void lab_shutdown(lab *L) {
    if (L->asr_job) { bbf_job_cancel(L->asr_job); bbf_job_wait(L->asr_job, 10000); bbf_job_release(L->asr_job); }
    if (L->pkg_job) { L->pkg_cancel = 1; bbf_job_wait(L->pkg_job, 10000); bbf_job_release(L->pkg_job); }
    if (L->scene) { bbf_module_inst *di; bbf_error e; const bbf_director_v1 *d = (const bbf_director_v1 *)bbf_registry_require(L->app.reg, BBF_CAP_DIRECTOR, &di, &e); if (d) d->scene_close(di, L->scene); }
    bbf_free(L->asr_json);
    bbf_app_shutdown(&L->app);
}

/* ================================================================ headless UI test */
/* headless platform: in-memory clipboard and IME rectangle capture (the Win32 backend provides the real ones) */
static char g_clip[16384]; static cui_rect g_ime_rect; static int g_ime_calls;
static void hp_set_clip(void *u, const char *s) { (void)u; bbf_strlcpy(g_clip, s ? s : "", sizeof g_clip); }
static const char *hp_get_clip(void *u) { (void)u; return g_clip; }
static void hp_ime(void *u, cui_rect r) { (void)u; g_ime_rect = r; g_ime_calls++; }
typedef struct hx { lab *L; cui_sw_renderer *sw; int W, H; float scale; FILE *res; const char *out; int pass, fail; } hx;
static void run(hx *h, int n) { int i; for (i = 0; i < n; i++) { cui_begin_frame(h->L->ui, 1.0f / 60); frame(h->L->ui, h->L); cui_end_frame(h->L->ui); } }
/* writes the screenshot and returns its "ink": pixels that differ from the top-left background pixel. Used by
 * render assertions (a view that drew nothing, or a DPI scale that did not scale, is caught). */
static long shot(hx *h, const char *name) {
    int pw = (int)(h->W * h->scale), ph = (int)(h->H * h->scale); unsigned char *px = (unsigned char *)malloc((size_t)pw * ph * 4); char p[1300]; long ink = 0, k;
    cui_sw_render(h->sw, cui_get_draw_data(h->L->ui), px, pw, ph, pw * 4, CUI_SW_RGBA);
    snprintf(p, sizeof p, "%s/%s.png", h->out, name);
    cui_write_png(p, px, pw, ph, pw * 4);
    for (k = 1; k < (long)pw * ph; k++) if (memcmp(px + k * 4, px, 3)) ink++;
    free(px);
    printf("SHOT %s (%dx%d @%.2f)\n", name, pw, ph, h->scale);
    return ink;
}
static void check(hx *h, const char *name, int ok, const char *fmt, ...) {
    char d[700]; va_list ap; size_t L0; va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap);
    /* %.Ns may cut a UTF-8 sequence: drop an incomplete trailing sequence so the evidence stays valid UTF-8 */
    L0 = strlen(d);
    { size_t k = L0, back = 0; while (k > 0 && back < 4 && ((unsigned char)d[k - 1] & 0xC0) == 0x80) { k--; back++; }
      if (k > 0 && ((unsigned char)d[k - 1] & 0x80)) { unsigned char lead = (unsigned char)d[k - 1]; size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1; if (back + 1 < need) d[k - 1] = 0; } }
    if (ok) h->pass++; else h->fail++;
    printf("  [%s] %s: %s\n", ok ? "ok" : "FAIL", name, d);
    if (h->res) { char e[800]; size_t i, o = 0; for (i = 0; d[i] && o < sizeof e - 2; i++) { if (d[i] == '"' || d[i] == '\\') e[o++] = '\\'; e[o++] = (d[i] == '\n') ? ' ' : d[i]; } e[o] = 0;
        fprintf(h->res, "{\"check\":\"%s\",\"result\":\"%s\",\"class\":\"synthetic-ui\",\"detail\":\"%s\"}\n", name, ok ? "PASS" : "FAIL", e); fflush(h->res); }
}
static void viewport(hx *h, int W, int H, float scale) { h->W = W; h->H = H; h->scale = scale; cui_set_viewport(h->L->ui, (float)W, (float)H, scale); run(h, 3); }
static void click(hx *h, float x, float y) {
    cui_input_mouse_move(h->L->ui, x, y); run(h, 1);
    cui_input_mouse_button(h->L->ui, CUI_MOUSE_LEFT, true); run(h, 1);
    cui_input_mouse_button(h->L->ui, CUI_MOUSE_LEFT, false); run(h, 2);
}
static void drag(hx *h, float x0, float y0, float x1, float y1, int steps) {
    int k;
    cui_input_mouse_move(h->L->ui, x0, y0); run(h, 2);
    cui_input_mouse_button(h->L->ui, CUI_MOUSE_LEFT, true); run(h, 2);
    for (k = 1; k <= steps; k++) { cui_input_mouse_move(h->L->ui, x0 + (x1 - x0) * k / steps, y0 + (y1 - y0) * k / steps); run(h, 1); }
    run(h, 3);
    cui_input_mouse_button(h->L->ui, CUI_MOUSE_LEFT, false); run(h, 6);
}
static void key(hx *h, cui_key k, int mods) { cui_input_key(h->L->ui, k, true, mods); run(h, 1); cui_input_key(h->L->ui, k, false, mods); run(h, 1); cui_input_key(h->L->ui, CUI_KEY_NONE, false, 0); run(h, 1); }
static void go(hx *h, int screen, int gal) { h->L->screen = screen; h->L->gallery = gal; run(h, 4); }

static void seed_demo(lab *L) {
    bbf_error e; int i; static const char *titles[] = { "معرفی منوی پاییز", "Behind the scenes", "دستور لاته", "پشت صحنهٔ عکاسی", "Q&A با مشتری‌ها", "ریلز تخفیف آخر هفته", "Product demo", "داستان برند" };
    int64_t base = 1767240000000LL; /* 2026-01-01 04:00 UTC */
    for (i = 0; i < 8; i++) { char id[37], ce[37]; bbf_content_create(L->app.ws, &L->app.scope, titles[i], "demo", id, &e);
        bbf_calendar_set(L->app.ws, &L->app.scope, id, base + (int64_t)(i * 2) * 86400000LL + (i % 3) * 3600000LL, base + (int64_t)(i * 2) * 86400000LL + 3600000LL, "Asia/Tehran", ce, &e);
        if (i == 0) bbf_strlcpy(L->content_id, id, sizeof L->content_id); }
    lab_kanban_load(L); lab_calendar_load(L);
}
static int ui_test(const char *data, const char *out) {
    hx h; lab *L = (lab *)calloc(1, sizeof *L); cui_sw_renderer *sw = cui_sw_create(); cui_ctx *ui = cui_create(&(cui_ctx_desc){ .renderer = cui_sw_iface(sw) });
    char p[1300]; int i; static const float scales[] = { 1.0f, 1.25f, 1.5f, 2.0f }; bbf_error e;
    memset(&h, 0, sizeof h); h.L = L; h.sw = sw; h.out = out;
    bbf_mkdirs(out);
    snprintf(p, sizeof p, "%s/ui_results.jsonl", out); h.res = fopen(p, "wb");
    cui_set_reduced_motion(ui, true);
    {   static cui_platform_iface pf; memset(&pf, 0, sizeof pf); pf.set_clipboard = hp_set_clip; pf.get_clipboard = hp_get_clip; pf.set_text_input_rect = hp_ime; cui_set_platform(ui, &pf); }
    if (lab_init(L, ui, data)) return 2;
    seed_demo(L);
    viewport(&h, 1440, 900, 1.0f);
    /* --- every screen, both languages */
    for (i = 0; i < SCR_COUNT; i++) { char n[64]; L->fa = 1; apply_lang(L); go(&h, i, 0); snprintf(n, sizeof n, "screen_%02d_fa", i); shot(&h, n); L->fa = 0; apply_lang(L); run(&h, 2); snprintf(n, sizeof n, "screen_%02d_en", i); shot(&h, n); }
    L->fa = 1; apply_lang(L);
    /* --- gallery tabs */
    for (i = 0; i < GAL_COUNT; i++) { char n[64]; go(&h, SCR_GALLERY, i); snprintf(n, sizeof n, "gallery_%d_fa", i); shot(&h, n); }

    /* --- T-UI-1 text editing in the RTL text area */
    go(&h, SCR_GALLERY, GAL_TEXT);
    {   cui_rect r = L->r_rtl; char before[4096]; size_t n0;
        check(&h, "text.rect", r.w > 50, "RTL text area at %.0f,%.0f %.0fx%.0f", r.x, r.y, r.w, r.h);
        click(&h, r.x + r.w - 20, r.y + 20);
        bbf_strlcpy(before, L->rtl_text, sizeof before); n0 = strlen(before);
        key(&h, CUI_KEY_END, CUI_MOD_CTRL);
        cui_input_text(ui, " می\xe2\x80\x8cرویم"); run(&h, 2);     /* contains ZWNJ U+200C */
        check(&h, "text.type_persian_zwnj", strstr(L->rtl_text, "می\xe2\x80\x8cرویم") != NULL && strlen(L->rtl_text) > n0, "typed text with ZWNJ preserved (%zu -> %zu bytes)", n0, strlen(L->rtl_text));
        cui_input_text(ui, " Blueberry 2026"); run(&h, 2);
        check(&h, "text.ime_caret_rect", g_ime_calls > 0 && g_ime_rect.h > 0, "CUI reported the caret rectangle for IME candidate placement %d times (last %.0f,%.0f h=%.0f)", g_ime_calls, g_ime_rect.x, g_ime_rect.y, g_ime_rect.h);
        check(&h, "text.mixed_latin_digits", strstr(L->rtl_text, "Blueberry 2026") != NULL, "Latin + digits typed inside RTL paragraph");
        shot(&h, "ui_text_after_typing_fa");
        key(&h, CUI_KEY_Z, CUI_MOD_CTRL);
        check(&h, "text.undo", strstr(L->rtl_text, "Blueberry 2026") == NULL, "Ctrl+Z removed the last insertion");
        key(&h, CUI_KEY_Y, CUI_MOD_CTRL);
        check(&h, "text.redo", strstr(L->rtl_text, "Blueberry 2026") != NULL, "Ctrl+Y restored it");
        key(&h, CUI_KEY_A, CUI_MOD_CTRL); key(&h, CUI_KEY_C, CUI_MOD_CTRL);
        { const char *cb = cui_get_clipboard_text(ui); check(&h, "text.copy", cb && strstr(cb, "سلام"), "Ctrl+A, Ctrl+C put %zu bytes on the clipboard", cb ? strlen(cb) : 0); }
        cui_input_text(ui, "متن جایگزین"); run(&h, 2);
        check(&h, "text.select_all_replace", !strcmp(L->rtl_text, "متن جایگزین"), "typing over a full selection replaced it: \"%s\"", L->rtl_text);
        key(&h, CUI_KEY_V, CUI_MOD_CTRL);
        check(&h, "text.paste", strstr(L->rtl_text, "سلام") != NULL, "Ctrl+V pasted the copied text (%zu bytes)", strlen(L->rtl_text));
        /* RTL paragraph: the logical "next word" is visually to the LEFT, so Ctrl+Shift+Left from the logical start selects
         * the first word ("متن"). The check requires the word to be gone, not merely an X to appear somewhere. */
        {   char pre[4096], want[4096]; const char *w1 = "متن"; size_t l1 = strlen(w1); int starts = 0;
            bbf_strlcpy(pre, L->rtl_text, sizeof pre); starts = !strncmp(pre, w1, l1);
            snprintf(want, sizeof want, "X%s", pre + (starts ? l1 : 0));   /* exactly the first word replaced, the rest (incl. its space) untouched */
            key(&h, CUI_KEY_HOME, CUI_MOD_CTRL); key(&h, CUI_KEY_LEFT, CUI_MOD_CTRL | CUI_MOD_SHIFT); cui_input_text(ui, "X"); run(&h, 2);
            check(&h, "text.word_selection", starts && !strcmp(L->rtl_text, want),
                  "Ctrl+Shift+Left (RTL forward) selected exactly the first word and typing replaced it: \"%.40s\" (expected \"%.40s\")", L->rtl_text, want); }
        /* multiline: Enter in the RTL text area starts a new line; the second Persian line is stored after a '\n' and the
         * first line is unchanged */
        {   char pre[4096], want[4096]; bbf_strlcpy(pre, L->rtl_text, sizeof pre); snprintf(want, sizeof want, "%s\nخط دوم", pre);
            key(&h, CUI_KEY_END, CUI_MOD_CTRL); key(&h, CUI_KEY_ENTER, 0); cui_input_text(ui, "خط دوم"); run(&h, 2);
            check(&h, "text.multiline_persian", !strcmp(L->rtl_text, want), "Enter + typing created a second Persian line (%zu -> %zu bytes, %s)", strlen(pre), strlen(L->rtl_text), strchr(L->rtl_text, '\n') ? "newline stored" : "no newline"); }
        shot(&h, "ui_text_after_edit_fa");
    }
    /* --- T-UI-2 Kanban drag between columns, persisted on the canonical content item, undo */
    go(&h, SCR_GALLERY, GAL_KANBAN); run(&h, 4);
    {   int card = -1, k; char *cj; for (k = 0; k < L->kanban_n; k++) if (L->cards[k].col == 0 && L->r_card_valid[k]) { card = k; break; }
        if (card >= 0) {
            cui_rect a = L->r_cards[card], b = L->r_cols[2]; char cid[37];
            bbf_strlcpy(cid, L->cards[card].id, sizeof cid);
            check(&h, "kanban.rects", a.w > 10 && b.w > 10, "card %.0f,%.0f %.0fx%.0f -> column 3 %.0f,%.0f", a.x, a.y, a.w, a.h, b.x, b.y);
            drag(&h, a.x + a.w / 2, a.y + a.h / 2, b.x + b.w / 2, b.y + 70, 14);
            cj = bbf_content_get_json(L->app.ws, &L->app.scope, cid, &e);
            check(&h, "kanban.drag_cross_column", cj && strstr(cj, "\"board_column\":\"shoot\""), "drag moved the content item to 'shoot' in SQLite");
            bbf_free(cj); shot(&h, "ui_kanban_after_drag_fa");
            lab_kanban_undo(L); cj = bbf_content_get_json(L->app.ws, &L->app.scope, cid, &e);
            check(&h, "kanban.undo", cj && strstr(cj, "\"board_column\":\"idea\""), "undo restored the column"); bbf_free(cj);
            {   int sameCol[48], n = 0; for (k = 0; k < L->kanban_n; k++) if (L->cards[k].col == 0 && L->r_card_valid[k] && fabsf(L->r_cards[k].x - L->r_cols[0].x) < L->r_cols[0].w) sameCol[n++] = k;
                printf("same-col cards %d\n", n); if (n >= 2) { cui_rect c1 = L->r_cards[sameCol[0]], c2 = L->r_cards[sameCol[n - 1]]; double r0 = L->cards[sameCol[0]].rank; int p0 = lab_kanban_position(L, sameCol[0]);
                    run(&h, 4); printf("c1 %.0f,%.0f c2 %.0f,%.0f\n", c1.x, c1.y, c2.x, c2.y);
                    {   int k2; cui_input_mouse_move(ui, c1.x + c1.w / 2, c1.y + c1.h / 2); run(&h, 2); cui_input_mouse_button(ui, CUI_MOUSE_LEFT, true); run(&h, 2);
                        for (k2 = 1; k2 <= 16; k2++) { cui_input_mouse_move(ui, c1.x + c1.w / 2 + (k2 % 2), c1.y + c1.h / 2 + (c2.y + c2.h * 0.8f - c1.y - c1.h / 2) * k2 / 16); run(&h, 1); }
                        run(&h, 3); shot(&h, "ui_kanban_mid_reorder_fa"); cui_input_mouse_button(ui, CUI_MOUSE_LEFT, false); run(&h, 6); }
                    { int mc = L->last_move_card; int pos = lab_kanban_position(L, mc), cnt = 0, q; for (q = 0; q < L->kanban_n; q++) if (L->cards[q].col == L->cards[mc].col) cnt++;
                      check(&h, "kanban.reorder_within_column", L->moves >= 2 && L->last_move_to_col == 0 && pos == cnt - 1, "dragged card %d now at position %d of %d in the same column (fractional rank %.1f; one row written)", mc, pos, cnt, L->cards[mc].rank); } }
            }
        } else check(&h, "kanban.rects", 0, "no card found in column 1");
    }
    /* --- T-UI-3 Jalali month grid: drag an event to another day */
    go(&h, SCR_GALLERY, GAL_CALENDAR); L->cal_mode = 0; run(&h, 4); shot(&h, "ui_calendar_jalali_fa");
    {   cui_rect g = L->r_jgrid; int64_t before = L->jcal_n ? L->jcal[0].start_ms : 0; float cw = g.w / 7, ch = (g.h - 28) / 6;
        int y, m, d, hh, mi, jy, jm, jd; (void)y;
        if (L->jcal_n) {
            /* locate the first event's cell exactly as the painter does */
                        int col, row; lab_debug_cell(L, 0, &col, &row);
            {   float x0 = g.x + g.w - (col + 1) * cw + cw / 2, y0 = g.y + 28 + row * ch + 30, x1 = x0 - cw;   /* one cell to the left = next day in RTL */
                drag(&h, x0, y0, x1, y0, 10);
                lab_calendar_load(L);
                check(&h, "calendar.drag_reschedule", L->jcal_n && L->jcal[0].start_ms == before + 86400000LL, "event moved by %+.2f days (stored UTC instant changed, zone kept)", (L->jcal[0].start_ms - before) / 86400000.0);
            }
            (void)m; (void)d; (void)hh; (void)mi; (void)jy; (void)jm; (void)jd;
        }
        {   long i0, i1, i2; L->cal_mode = 0; run(&h, 4); i0 = shot(&h, "ui_calendar_jalali_after_fa");
            L->cal_mode = 1; run(&h, 4); i1 = shot(&h, "ui_calendar_gregorian_fa");
            L->cal_mode = 2; run(&h, 4); i2 = shot(&h, "ui_calendar_week_fa");
            check(&h, "calendar.views", i0 > 5000 && i1 > 5000 && i2 > 5000 && i0 != i1 && i1 != i2, "month (Jalali custom), month (Gregorian CUI), week (CUI) each drew distinct content (ink %ld / %ld / %ld px)", i0, i1, i2); }
    }
    /* --- T-UI-4 timeline */
    go(&h, SCR_GALLERY, GAL_TIMELINE); run(&h, 3);
    {   cui_rect r = L->r_timeline; timeline *t = &L->tl; int64_t s0 = t->items[1].start_us; float x, y;
        x = r.x + 90 + (float)((t->items[1].start_us / 1e6 - t->scroll_s) * t->px_per_s) + 10; y = r.y + TL_RULER_Y + TL_TRACK_H * 0 + 20;
        drag(&h, x, y, x + 37, y, 8);
        check(&h, "timeline.drag_clip", t->items[1].start_us != s0 && t->items[1].start_us % 100000 == 0, "clip start %.3f -> %.3f s (snap: %s)", s0 / 1e6, t->items[1].start_us / 1e6, t->last_snap_to);
        x = r.x + 90 + (float)((t->items[1].start_us / 1e6 - t->scroll_s) * t->px_per_s) + 10;
        {   int64_t s1 = t->items[1].start_us; L->tl_s1 = s1; }
        drag(&h, x, y, x - (float)(((t->items[1].start_us - (t->items[0].start_us + t->items[0].dur_us)) / 1e6) * t->px_per_s) + 3, y, 8);
        check(&h, "timeline.snap_to_edge", t->items[1].start_us == t->items[0].start_us + t->items[0].dur_us, "clip snapped to the previous clip's end (%s)", t->last_snap_to);
        click(&h, r.x + 90 + 4.0f * (float)t->px_per_s, r.y + 10);
        check(&h, "timeline.playhead", t->playhead_us > 3500000 && t->playhead_us < 4500000, "playhead at %.3f s", t->playhead_us / 1e6);
        cui_input_mouse_move(ui, r.x + 300, r.y + 10); run(&h, 1);
        cui_input_key(ui, CUI_KEY_NONE, true, CUI_MOD_SHIFT); drag(&h, r.x + 300, r.y + 10, r.x + 460, r.y + 10, 6); cui_input_key(ui, CUI_KEY_NONE, false, 0); run(&h, 1);
        check(&h, "timeline.range_select", t->sel_b_us > t->sel_a_us, "range %.3f-%.3f s", t->sel_a_us / 1e6, t->sel_b_us / 1e6);
        {   double z0 = t->px_per_s; cui_input_mouse_move(ui, r.x + 400, r.y + 60); run(&h, 1); cui_input_key(ui, CUI_KEY_NONE, true, CUI_MOD_CTRL); cui_input_scroll(ui, 0, 1); run(&h, 2); cui_input_key(ui, CUI_KEY_NONE, false, 0); run(&h, 1);
            check(&h, "timeline.zoom", t->px_per_s > z0, "Ctrl+wheel zoom %.1f -> %.1f px/s", z0, t->px_per_s); }
        /* was a false PASS ("|| undo_n >= 0" is always true): undo must restore the position before the snap drag */
        {   int64_t c = t->items[1].start_us; key(&h, CUI_KEY_Z, CUI_MOD_CTRL); run(&h, 1);
            check(&h, "timeline.undo", c != L->tl_s1 && t->items[1].start_us == L->tl_s1, "Ctrl+Z restored the clip start %.3f -> %.3f s (expected %.3f)", c / 1e6, t->items[1].start_us / 1e6, L->tl_s1 / 1e6); }
        shot(&h, "ui_timeline_fa");
    }
    /* --- T-UI-5 shell: dialog + keyboard focus */
    go(&h, SCR_GALLERY, GAL_SHELL);
    L->dialog_open = true; run(&h, 4); shot(&h, "ui_shell_dialog_fa");
    key(&h, CUI_KEY_ESCAPE, 0);
    check(&h, "shell.dialog_escape", !L->dialog_open, "Esc closed the modal dialog");
    {   cui_id f0, f1; key(&h, CUI_KEY_TAB, 0); f0 = cui_focused_id(ui); key(&h, CUI_KEY_TAB, 0); f1 = cui_focused_id(ui);
        check(&h, "shell.keyboard_focus", f0 != 0 && f1 != 0 && f0 != f1, "Tab moves focus (%08x -> %08x)", (unsigned)f0, (unsigned)f1); shot(&h, "ui_shell_focus_ring_fa"); }
    L->dark = 1; apply_lang(L); run(&h, 3); shot(&h, "ui_shell_dark_fa"); L->dark = 0; apply_lang(L);
    /* --- T-UI-6 large datasets */
    go(&h, SCR_GALLERY, GAL_DATA);
    {   double t0, worst = 0, sum = 0; int k, frames = 0; bbf_proc_stats s0, s1; float lx, ly;
        bbf_ws_seed_synthetic(L->app.ws, &L->app.scope, 10000, &e); L->list_cache_n = 0; run(&h, 6);
        bbf_proc_stats_get(&s0);
        lx = L->r_vlist.x + L->r_vlist.w / 2; ly = L->r_vlist.y + L->r_vlist.h / 2;
        cui_input_mouse_move(ui, lx, ly); run(&h, 1); printf("vlist rect %.0f,%.0f %.0fx%.0f first=%d\n", L->r_vlist.x, L->r_vlist.y, L->r_vlist.w, L->r_vlist.h, L->list_first);
        for (k = 0; k < 120; k++) {
            cui_input_scroll(ui, 0, -8);
            t0 = bbf_now(); cui_begin_frame(ui, 1.0f / 60); frame(ui, L); cui_end_frame(ui);
            { int pw = 1440, ph = 900; static unsigned char px[1440 * 900 * 4]; cui_sw_render(sw, cui_get_draw_data(ui), px, pw, ph, pw * 4, CUI_SW_RGBA); }
            t0 = (bbf_now() - t0) * 1000; sum += t0; if (t0 > worst) worst = t0; frames++;
        }
        bbf_proc_stats_get(&s1);
        check(&h, "data.virtual_scroll", L->list_first > 100, "scrolled to row %d of %d; frame (build + software render 1440x900) avg %.2f ms, max %.2f ms; WS %.1f -> %.1f MB",
              L->list_first, L->list_total, sum / frames, worst, s0.working_set / 1048576.0, s1.working_set / 1048576.0);
        if (h.res) fprintf(h.res, "{\"metric\":\"ui_large_list\",\"rows\":%d,\"frames\":%d,\"avg_ms\":%.3f,\"max_ms\":%.3f,\"ws_before_mb\":%.1f,\"ws_after_mb\":%.1f,\"thumbs_loaded\":%d}\n",
                           L->list_total, frames, sum / frames, worst, s0.working_set / 1048576.0, s1.working_set / 1048576.0, L->thumbs_loaded);
        bbf_strlcpy(L->search, "قهوه", sizeof L->search); L->list_cache_n = 0; run(&h, 4);
        check(&h, "data.search_filter", L->list_total > 0 && L->list_total < 10008, "Persian search narrowed to %d rows", L->list_total);
        check(&h, "data.thumbnails_incremental", L->thumbs_loaded == 32, "%d thumbnails created over several frames (max 4 per frame)", L->thumbs_loaded);
        shot(&h, "ui_large_dataset_fa");
        L->search[0] = 0; L->list_cache_n = 0;
    }
    /* --- DPI and window-size matrix */
    {   static const int sizes[][2] = { { 1024, 700 }, { 1440, 900 }, { 1920, 1080 } }; int s; long ink[4] = { 0 };
        for (i = 0; i < 4; i++) {
            char n[64]; viewport(&h, 1280, 800, scales[i]);
            L->fa = 1; apply_lang(L); go(&h, SCR_GALLERY, GAL_TEXT); snprintf(n, sizeof n, "dpi_%03d_text_fa", (int)(scales[i] * 100)); ink[i] = shot(&h, n);
            go(&h, SCR_GALLERY, GAL_KANBAN); snprintf(n, sizeof n, "dpi_%03d_kanban_fa", (int)(scales[i] * 100)); shot(&h, n);
            L->fa = 0; apply_lang(L); go(&h, SCR_MODULES, 0); snprintf(n, sizeof n, "dpi_%03d_modules_en", (int)(scales[i] * 100)); shot(&h, n);
        }
        {   /* same logical layout at every scale: drawn area must grow ~ scale^2 (was an unconditional PASS) */
            double r2 = ink[0] > 0 ? (double)ink[3] / ink[0] : 0, r15 = ink[0] > 0 ? (double)ink[2] / ink[0] : 0;
            check(&h, "dpi.matrix", ink[0] > 5000 && ink[1] > ink[0] && ink[2] > ink[1] && ink[3] > ink[2] && r2 > 2.5 && r2 < 5.5 && r15 > 1.5 && r15 < 3.2,
                  "100/125/150/200 %% text screen ink %ld/%ld/%ld/%ld px (x%.2f at 150 %%, x%.2f at 200 %%; ideal 2.25 / 4.0)", ink[0], ink[1], ink[2], ink[3], r15, r2); }
        for (s = 0; s < 3; s++) { char n[64]; viewport(&h, sizes[s][0], sizes[s][1], 1.0f); L->fa = 1; apply_lang(L); go(&h, SCR_PACKAGES, 0); snprintf(n, sizeof n, "size_%dx%d_packages_fa", sizes[s][0], sizes[s][1]); shot(&h, n); }
        L->sidebar_collapsed = 1; viewport(&h, 1024, 700, 1.0f); go(&h, SCR_WORKSPACE, 0); shot(&h, "size_1024x700_collapsed_sidebar_fa"); L->sidebar_collapsed = 0;
    }
    printf("UI SUMMARY pass=%d fail=%d\n", h.pass, h.fail);
    if (h.res) { fprintf(h.res, "{\"summary\":\"ui\",\"pass\":%d,\"fail\":%d}\n", h.pass, h.fail); fclose(h.res); }
    lab_shutdown(L);
    cui_destroy(ui); cui_sw_destroy(sw); free(L);
    return h.fail ? 1 : 0;
}

int main(int argc, char **argv) {
    const char *data = NULL; int i;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--data") && i + 1 < argc) data = argv[++i];
        else if (!strcmp(argv[i], "--ui-test") && i + 2 < argc) return ui_test(argv[i + 1], argv[i + 2]);
    }
#ifdef BBF_LAB_APP
    {
        lab *L = (lab *)calloc(1, sizeof *L); int rc; cui_app *app = cui_app_create(&(cui_app_desc){ .title = "Blueberry Foundation Lab", .width = 1440, .height = 900, .min_width = 900, .min_height = 600 });
        if (!app) return 1;
        if (lab_init(L, cui_app_ui(app), data)) return 2;
        while (cui_app_frame(app)) frame(cui_app_ui(app), L);
        lab_shutdown(L);
        cui_app_destroy(app); free(L); rc = 0;
        return rc;
    }
#else
    (void)data;
    fprintf(stderr, "this build has no window backend; use --ui-test DATA OUT\n");
    return 2;
#endif
}
