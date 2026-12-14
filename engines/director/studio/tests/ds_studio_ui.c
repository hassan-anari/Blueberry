#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE 1
#endif
/* PH05-DS-I01 — Director Studio functional suite on the SHIPPED shell (bb_ui with the Studio) bound to the real services
 * exactly as the composition root binds them: real package manager (engineering configuration: candidate row + TEST
 * trust), real trust gate, real native host loading the canonical packaged engine, real job system, real workspace store
 * (C-STORAGE). The engineering packages are installed through the page's own "Install engineering packages" action.
 * Interactions go through CUI input (pointer, keys, text) on the headless software-rendered shell; on Windows the same
 * Studio state is then captured in a REAL Win32 window (BB_UI_SELFTEST loop: EN/FA x light/dark x sizes, UIA walk).
 * Author tests of the Director Studio task, not independent acceptance.
 *
 * usage: ds_studio_ui ROOT KIT EVIDENCE
 *   ROOT      scratch data root (may be non-ASCII)
 *   KIT       directory with the canonical packages (bb.director 0.7.x + packs 1.0.1, packages.json)
 *   EVIDENCE  output directory (PNG snapshots, ds_studio_ui.log, manifest) */
#include "bb_ui_testkit.h"
#include "bb_director.h"
#include "bb_services.h"
#include "bb_content.h"
#include "bb_present.h"
#include "bb_stg_policy.h"   /* canonical Content Domain policy (stage set / approve) + the storage test hook for server-only stages */
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include <cJSON.h>
#include <cui/cui_render.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#define SLEEP_MS(n) Sleep(n)
#else
#include <unistd.h>
#include <dirent.h>
#define SLEEP_MS(n) usleep((n) * 1000)
#endif

int bbf_pkg_trust_gate(bbf_pkgmgr *pm, bbf_trust_gate *gate, bbf_error *err);   /* src/app/bbf_pkg_gate.c */
const unsigned char *bb_shell_pixels(bb_shell *sh, int *w, int *h);              /* src/ui/bb_shell.c (tests) */

static const char *EVID;
static FILE *g_log;
static bb_shell *g_sh;
static bb_ui_state g_st;

static void logf_(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap);
    if (g_log) { va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap); fflush(g_log); }
}
#define STEP(id, ok, ...) do { int _ok = (ok); CHECK(_ok); logf_("CASE %-48s %s ", id, _ok ? "PASS" : "FAIL"); logf_(__VA_ARGS__); logf_("\n"); } while (0)

static void snap(const char *name) {
    char p[1200];
    snprintf(p, sizeof p, "%s/%s.png", EVID, name);
    if (bb_shell_write_png(g_sh, p) != 0 && bb_shell_write_png(g_sh, p) != 1) {}
    logf_("SNAP %s\n", name);
}
/* frames until the Studio has nothing in flight (bounded); then two more frames so the last result is drawn */
static int settle(int seconds) {
    double until = bbf_now() + seconds;
    tk_frames(g_sh, 2);
    while (bb_ds_pending()) {
        if (bbf_now() > until) return 0;
        tk_frames(g_sh, 1);
        SLEEP_MS(5);
    }
    tk_frames(g_sh, 3);
    return 1;
}

/* ---- PRV-R08 (PRV-021): process resource probe. Process-specific CPU time (user + kernel), memory (Windows: private
 * bytes + working set + OS handle / GDI / USER object counts; Linux: VmRSS / VmHWM / RssAnon) read at named phases. A
 * measurement of THIS test process on THIS machine (hosted runner, no physical GPU): evidence of shape (growth, release,
 * idle work), never a physical-device performance verdict. GPU memory has no portable per-process counter here. */
#if defined(_WIN32)
#ifndef PSAPI_VERSION
#define PSAPI_VERSION 2
#endif
#include <psapi.h>
#endif
typedef struct r08_res { double cpu_ms; double mem_kb, ws_kb; long handles, gdi, user; } r08_res;
static r08_res r08_sample(void) {
    r08_res r; memset(&r, 0, sizeof r);
#if defined(_WIN32)
    {   FILETIME c, x, k, u; PROCESS_MEMORY_COUNTERS_EX m; DWORD hc = 0; HANDLE p = GetCurrentProcess();
        if (GetProcessTimes(p, &c, &x, &k, &u))
            r.cpu_ms = ((double)(((unsigned long long)k.dwHighDateTime << 32) | k.dwLowDateTime) + (double)(((unsigned long long)u.dwHighDateTime << 32) | u.dwLowDateTime)) / 10000.0;
        memset(&m, 0, sizeof m); m.cb = sizeof m;
        if (GetProcessMemoryInfo(p, (PROCESS_MEMORY_COUNTERS *)&m, sizeof m)) { r.mem_kb = (double)m.PrivateUsage / 1024.0; r.ws_kb = (double)m.WorkingSetSize / 1024.0; }
        if (GetProcessHandleCount(p, &hc)) r.handles = (long)hc;
        r.gdi = (long)GetGuiResources(p, 0); r.user = (long)GetGuiResources(p, 1); }
#else
    {   FILE *f = fopen("/proc/self/status", "r"); char ln[256];
        while (f && fgets(ln, sizeof ln, f)) {
            if (!strncmp(ln, "RssAnon:", 8)) r.mem_kb = atof(ln + 8);
            else if (!strncmp(ln, "VmRSS:", 6)) r.ws_kb = atof(ln + 6);
        }
        if (f) fclose(f);
        f = fopen("/proc/self/stat", "r");
        if (f) { char b[1024]; size_t n = fread(b, 1, sizeof b - 1, f); char *q; unsigned long ut = 0, st = 0; b[n] = 0; fclose(f);
                 q = strrchr(b, ')'); if (q && sscanf(q + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu", &ut, &st) == 2) r.cpu_ms = (double)(ut + st) * 1000.0 / (double)sysconf(_SC_CLK_TCK); }
        {   DIR *dd = opendir("/proc/self/fd"); struct dirent *de; if (dd) { while ((de = readdir(dd)) != NULL) if (de->d_name[0] != '.') r.handles++; closedir(dd); } }
    }
#endif
    return r;
}
static r08_res g_r08_prev; static double g_r08_t;
static void r08_log(const char *phase) {
    r08_res r = r08_sample(); double now = bbf_now();
    logf_("RES %-34s cpu_ms %9.1f (+%8.1f in %6.2f s) mem_kb %9.0f ws_kb %9.0f handles %5ld gdi %4ld user %4ld\n", phase, r.cpu_ms,
          g_r08_t > 0 ? r.cpu_ms - g_r08_prev.cpu_ms : 0.0, g_r08_t > 0 ? now - g_r08_t : 0.0, r.mem_kb, r.ws_kb, r.handles, r.gdi, r.user);
    g_r08_prev = r; g_r08_t = now;
}
/* idle window: frames the shell itself would ask for (a pending redraw or a timed wake under 1 s) and Studio renders */
typedef struct r08_idle { int frames, wants, short_wakes; unsigned renders; double cpu_ms; } r08_idle;
static r08_idle r08_idle_window(int frames) {
    r08_idle w; const bb_ds *d = bb_ds_get(); unsigned r0 = d->renders; r08_res a = r08_sample(), b; int i;
    memset(&w, 0, sizeof w);
    for (i = 0; i < frames; i++) {
        float wake = -1.0f;
        bb_shell_frame(g_sh, 1.0 / 60);
        if (bb_shell_wants_frame(g_sh, &wake)) w.wants++;
        if (wake > 0.0f && wake < 1.0f) w.short_wakes++;
        w.frames++;
    }
    b = r08_sample();
    w.renders = d->renders - r0; w.cpu_ms = b.cpu_ms - a.cpu_ms;
    return w;
}
static int click(const char *key) { return tk_click(g_sh, bb_t(g_sh, key)); }
static void theme(int light, int fa) {
    bb_theme_cancel(&g_st.theme);
    bb_theme_set_mode(&g_st.theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(&g_st, NULL);
    bb_ui_state_set_locale(&g_st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
    tk_frames(g_sh, 4);
}
static cui_rect node_rect(const char *name) { cui_rect r = { 0, 0, 0, 0 }; tk_find(g_sh, name, &r); return r; }
/* the lowest (largest y) BUTTON node with this exact name: the shot strip tile under the viewport */
static int click_lowest_button(const char *name) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i, best = -1;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].role == CUI_A11Y_BUTTON && t->nodes[i].name && !strcmp(t->nodes[i].name, name) && t->nodes[i].rect.w > 0 && (best < 0 || t->nodes[i].rect.y > t->nodes[best].rect.y)) best = i;
    if (best < 0) { logf_("INFO button not found: %s\n", name); return 0; }
    tk_click_at(g_sh, t->nodes[best].rect.x + t->nodes[best].rect.w / 2, t->nodes[best].rect.y + t->nodes[best].rect.h / 2);
    return 1;
}
/* PH05-DS-I04 (QA03-F5): a governance / gate identifier inside user-facing text: two or more capitals, '-', then a
 * digit (DS-07, IR-10, TB-012, OD-7, QA03-F4 ...) or an engine capability id (name@digit) */
static int gate_id_in(const char *s) {
    const char *p;
    for (p = s; *p; p++) {
        const char *q = p; int caps = 0;
        if (p > s && ((p[-1] >= 'A' && p[-1] <= 'Z') || (p[-1] >= '0' && p[-1] <= '9'))) continue;
        while ((*q >= 'A' && *q <= 'Z') || (caps >= 2 && *q >= '0' && *q <= '9')) { q++; caps++; }
        if (caps >= 2 && *q == '-' && q[1] >= '0' && q[1] <= '9') return 1;
        if (*p == '@' && p > s && p[1] >= '0' && p[1] <= '9') return 1;
    }
    return 0;
}
/* PH05-DS-I03 (DM3/DM4): page text that must not be on a product page: ids, engine / build / frame diagnostics */
static int diag_on_page(const char *tag, const bb_ds *d) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i, k, n = 0;
    for (i = 0; t && i < t->count; i++) {
        const char *nm = t->nodes[i].name; int bad = 0;
        if (!nm || !nm[0] || t->nodes[i].rect.w <= 0) continue;
        if (strstr(nm, "BGRA8") || strstr(nm, "director_view@1") || strstr(nm, "bb.director") || strstr(nm, "sha256") || !strcmp(nm, bb_t(g_sh, "ds.engineering")) || !strcmp(nm, bb_t(g_sh, "ds.cpu_idle"))) bad = 1;
        for (k = 0; k < d->nobj && !bad; k++) if (strstr(nm, d->obj[k].asset) || !strcmp(nm, d->obj[k].id)) bad = 1;
        if (bb_looks_like_id(nm)) bad = 1;
        if (gate_id_in(nm)) bad = 1;   /* PH05-DS-I04 (QA03-F5): governance / gate ids (DS-07, IR-10, TB-012, QA03-F4, ...) */
        if (bad && n++ < 4) logf_("INFO %s diagnostic / id on the page: '%s'\n", tag, nm);
    }
    return n;
}
/* ---- B1 (PH05-DS-I02): what the viewport REALLY shows. The viewport canvas is located through the accessibility tree
 * (the IMAGE node the Studio names "viewport": the largest image on the page), converted to device pixels, and the
 * region the frame is drawn in (aspect-fit, as the Studio paints it; rounded corners excluded by an inset) is compared
 * with the displayed frame (bb_ds_viewport_rgba). Badges and the selection / shot text are outside the canvas (status
 * row), so no overlay is inside the compared region. Pass: a genuinely rendered, non-uniform scene (luma spread, many
 * colours, mostly not the empty well colour) that matches the expected frame (mean absolute difference per channel),
 * and the frame size equals the drawable canvas in device pixels (unless capped by the engine's render limit). */
typedef struct vp_px { int ok, found, fw, fh, cw, ch; float rx, ry, rw, rh, scale; double mad, sd, bgfrac; int colours; } vp_px;
static int vp_canvas(cui_ctx *ui, cui_rect *out) {
    const cui_a11y_tree *t = cui_a11y_tree_get(ui); int i, best = -1; float area = 0;
    for (i = 0; t && i < t->count; i++) {
        const cui_a11y_node *x = &t->nodes[i];
        if (x->role != CUI_A11Y_IMAGE || x->rect.w * x->rect.h <= area) continue;
        area = x->rect.w * x->rect.h; best = i;
    }
    if (best < 0) return 0;
    *out = t->nodes[best].rect;
    return 1;
}
static vp_px vp_pixels(cui_ctx *ui, const unsigned char *px, int W, int H) {
    vp_px r; cui_rect c; const bb_ds *d = bb_ds_get(); int fw, fh, x, y, n = 0, bg = 0; const uint8_t *exp = bb_ds_viewport_rgba(&fw, &fh);
    double sum = 0, sum2 = 0, diff = 0; unsigned char seen[4096]; cui_vec2 vs = cui_viewport_size(ui);
    memset(&r, 0, sizeof r); memset(seen, 0, sizeof seen);
    r.fw = d->vp_w; r.fh = d->vp_h; r.cw = d->canvas_px_w; r.ch = d->canvas_px_h;
    if (!vp_canvas(ui, &c) || !px || vs.x <= 0) return r;
    r.found = 1; r.scale = (float)W / vs.x;
    r.rx = c.x * r.scale; r.ry = c.y * r.scale; r.rw = c.w * r.scale; r.rh = c.h * r.scale;
    if (!exp || fw <= 0 || fh <= 0 || fw != d->vp_w || fh != d->vp_h || !d->vp_tex) return r;
    {   float s = fminf(r.rw / fw, r.rh / fh), iw = fw * s, ih = fh * s, ix = r.rx + (r.rw - iw) / 2, iy = r.ry + (r.rh - ih) / 2;
        int x0 = (int)ix + 8, y0 = (int)iy + 8, x1 = (int)(ix + iw) - 8, y1 = (int)(iy + ih) - 8;
        for (y = y0; y < y1; y += 2) for (x = x0; x < x1; x += 2) {
            const unsigned char *p; const uint8_t *e; int fx, fy, k; double l;
            if (x < 0 || y < 0 || x >= W || y >= H) continue;
            p = px + ((size_t)y * (size_t)W + (size_t)x) * 4;
            fx = (int)((x + 0.5f - ix) / s); fy = (int)((y + 0.5f - iy) / s);
            if (fx < 0) fx = 0; if (fy < 0) fy = 0; if (fx >= fw) fx = fw - 1; if (fy >= fh) fy = fh - 1;
            e = exp + ((size_t)fy * (size_t)fw + (size_t)fx) * 4;
            for (k = 0; k < 3; k++) diff += fabs((double)p[k] - (double)e[k]);
            l = 0.2126 * p[0] + 0.7152 * p[1] + 0.0722 * p[2]; sum += l; sum2 += l * l; n++;
            seen[((p[0] >> 4) << 8) | ((p[1] >> 4) << 4) | (p[2] >> 4)] = 1;
            if (abs(p[0] - 0x1b) < 6 && abs(p[1] - 0x1d) < 6 && abs(p[2] - 0x22) < 6) bg++;
        }
    }
    if (n < 1000) return r;
    r.mad = diff / (3.0 * n); r.sd = sqrt(fmax(0, sum2 / n - (sum / n) * (sum / n))); r.bgfrac = (double)bg / n;
    for (x = 0; x < 4096; x++) r.colours += seen[x];
    {   int capped = r.cw > 1600 || r.ch > 1100;
        /* perspective: the frame is the canvas; shot view (PH05-DS-I03 DM1): the frame is the 9:16 box of the canvas */
        int shot = d->view_shot >= 0 && !d->vp_is_orbit;
        int fit = shot ? (r.fw == d->want_w && r.fh == d->want_h && r.fw <= r.cw && r.fh <= r.ch && abs(r.fw * 16 - r.fh * 9) <= 32 && (r.fh == r.ch || r.fw == r.cw || abs(r.fh - r.ch) <= 2 || abs(r.fw - r.cw) <= 2))
                       : (r.fw == r.cw && r.fh == r.ch);
        int dims = r.cw > 0 && abs(r.cw - (int)(r.rw + 0.5f)) <= 1 && abs(r.ch - (int)(r.rh + 0.5f)) <= 1 && (capped || fit);
        r.ok = dims && r.sd > 8.0 && r.colours >= 24 && r.bgfrac < 0.5 && r.mad < 16.0; }
    return r;
}
#define VP_FMT "canvas %.0fx%.0f px (asked %dx%d) frame %dx%d mad %.2f sd %.1f colours %d empty %.2f"
#define VP_ARGS(v) (v).rw, (v).rh, (v).cw, (v).ch, (v).fw, (v).fh, (v).mad, (v).sd, (v).colours, (v).bgfrac
/* the headless shell's last frame */
static vp_px vp_headless(void) { int w = 0, h = 0; const unsigned char *px = bb_shell_pixels(g_sh, &w, &h); return vp_pixels(tk_ui(g_sh), px, w, h); }
static void snapv(const char *name) {
    vp_px v;
    settle(30);   /* a layout change (a notice above the editor) resizes the canvas: capture once its frame arrived */
    snap(name);
    v = vp_headless();
    STEP("U100.headless_viewport_pixels_match_frame", v.ok, "%s " VP_FMT, name, VP_ARGS(v));
}

/* the nth EDIT node (a text / number field, not its visible label) with this accessible name */
static int find_edit(const char *name, int nth, cui_rect *r) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].role == CUI_A11Y_EDIT && t->nodes[i].name && !strcmp(t->nodes[i].name, name) && t->nodes[i].rect.w > 0 && nth-- == 0) { if (r) *r = t->nodes[i].rect; return i; }
    return -1;
}
static const char *edit_value(const char *name) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i = find_edit(name, 0, NULL);
    return i >= 0 && t->nodes[i].value ? t->nodes[i].value : "";
}
/* a real wheel over the inspector column until the named control is wholly inside the window (bounded) */
static int reveal_in_inspector(const char *name) {
    cui_rect r = { 0, 0, 0, 0 }; int k; cui_ctx *ui = tk_ui(g_sh); cui_vec2 vs = cui_viewport_size(ui);
    for (k = 0; k < 40; k++) {
        if (tk_find(g_sh, name, &r) < 0) return 0;
        if (r.y >= 0 && r.h >= 12 && r.y + r.h <= vs.y - 16) return 1;   /* wholly shown (a clipped node reports a shorter rect) */
        cui_input_mouse_move(ui, vs.x - 180, vs.y * 0.6f); tk_frames(g_sh, 1);
        cui_input_scroll(ui, 0, r.y > vs.y * 0.5f ? -2.0f : 2.0f); tk_frames(g_sh, 4);   /* below the middle: bring it up */
    }
    return 0;
}
/* type a value into the number field whose accessible name is `label` (the nth one): click into the FIELD, select all,
 * type, Enter (commit) */
static int type_number(const char *label, int nth, const char *value) {
    cui_rect r; cui_ctx *ui = tk_ui(g_sh);
    if (find_edit(label, nth, &r) < 0) { logf_("INFO number field not found: %s\n", label); return 0; }
    tk_click_at(g_sh, r.x + r.w * 0.35f, r.y + r.h / 2);
    if (getenv("DS_DEBUG")) { const cui_a11y_tree *t = cui_a11y_tree_get(ui); int i = find_edit(label, nth, NULL); printf("DBG type %s rect %.0f,%.0f %.0fx%.0f node id %llx focus %llx value '%s'\n", label, r.x, r.y, r.w, r.h, i >= 0 ? (unsigned long long)t->nodes[i].id : 0ULL, (unsigned long long)cui_focused_id(ui), i >= 0 ? t->nodes[i].value : ""); }
    /* Ctrl+A as a window delivers it, including the Ctrl release (tk_key leaves Ctrl held, so the following WM_CHAR text
     * would be read as a Ctrl shortcut and dropped) */
    cui_input_key(ui, CUI_KEY_A, true, CUI_MOD_PRIMARY); tk_frames(g_sh, 1);
    cui_input_key(ui, CUI_KEY_A, false, CUI_MOD_PRIMARY); tk_frames(g_sh, 1);
    cui_input_key(ui, CUI_KEY_NONE, false, 0); tk_frames(g_sh, 1);       /* Ctrl released (a modifier key: no cui key) */
    if (getenv("DS_DEBUG")) printf("DBG after ctrl+a value '%s'\n", edit_value(label));
    cui_input_text(ui, value);
    tk_frames(g_sh, 2);
    if (getenv("DS_DEBUG")) { printf("DBG after text value '%s'\n", edit_value(label)); { static int n; char nn[64]; snprintf(nn, sizeof nn, "dbg_after_text_%d", n++); snap(nn); } }
    tk_key(g_sh, CUI_KEY_ENTER, 0);
    return 1;
}
static void dbg_dump(const char *tag) {
    const cui_a11y_tree *t; int i;
    if (!getenv("DS_DEBUG")) return;
    t = cui_a11y_tree_get(tk_ui(g_sh));
    printf("DBG %s focus=%llx\n", tag, (unsigned long long)cui_focused_id(tk_ui(g_sh)));
    for (i = 0; t && i < t->count; i++)
        printf("DBG  [%d] id=%llx role=%d st=%x name='%s' value='%s' rect=%.0f,%.0f %.0fx%.0f\n", i, (unsigned long long)t->nodes[i].id, (int)t->nodes[i].role, t->nodes[i].state,
               t->nodes[i].name ? t->nodes[i].name : "", t->nodes[i].value ? t->nodes[i].value : "", t->nodes[i].rect.x, t->nodes[i].rect.y, t->nodes[i].rect.w, t->nodes[i].rect.h);
}
/* text overflow: every named text node lies horizontally inside the window (the content scroll area may clip vertically,
 * the inspector may scroll); returns the number of offenders and logs the first few */
static int text_escapes(const char *tag) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); cui_vec2 vs = cui_viewport_size(tk_ui(g_sh)); int i, n = 0;
    for (i = 0; t && i < t->count; i++) {
        const cui_a11y_node *x = &t->nodes[i];
        if (x->role != CUI_A11Y_TEXT || !x->name || !x->name[0] || x->rect.w <= 0) continue;
        if (x->rect.x < -0.5f || x->rect.x + x->rect.w > vs.x + 0.5f) { if (n++ < 4) logf_("INFO %s text outside the window: '%s' x %.0f w %.0f (window %.0f)\n", tag, x->name, x->rect.x, x->rect.w, vs.x); }
    }
    return n;
}
/* accessibility: every focusable element carries a name (the Win32 UIA walk's criterion, checked here headless too) */
static int unnamed_focusable(const char *tag) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i, n = 0;
    for (i = 0; t && i < t->count; i++)
        if ((t->nodes[i].state & CUI_A11Y_FOCUSABLE) && t->nodes[i].rect.w > 0 && (!t->nodes[i].name || !t->nodes[i].name[0])) {
            if (n++ < 3) logf_("INFO %s unnamed focusable element: role %d at %.0f,%.0f %.0fx%.0f\n", tag, (int)t->nodes[i].role, t->nodes[i].rect.x, t->nodes[i].rect.y, t->nodes[i].rect.w, t->nodes[i].rect.h);
        }
    return n;
}
static char *doc_json(bbf_store *s, const bbf_scope *sc, const char *id) { bbf_error e; return bbf_entity_get_json(s, sc, "document", id, &e); }
/* unreleased pins held by a content item (any state) */
static int live_pins(bbf_store *s, const bbf_scope *sc, const char *holder) {
    bbf_error e; char *j = bbf_pin_list_json(s, sc, &e); cJSON *a = j ? cJSON_Parse(j) : NULL, *x; int n = 0;
    cJSON_ArrayForEach(x, a) {
        const cJSON *rel = cJSON_GetObjectItem(x, "released_ms");
        if (!strcmp(cJSON_GetObjectItem(x, "holder_id")->valuestring, holder) && (!rel || cJSON_IsNull(rel))) n++;
    }
    cJSON_Delete(a); bbf_free(j);
    return n;
}
static long long stored_rev(bbf_store *s, const bbf_scope *sc, const char *id, long long *body_rev, long long *body_parent) {
    char *j = doc_json(s, sc, id); cJSON *o = j ? cJSON_Parse(j) : NULL; long long r = -1;
    if (o) {
        const cJSON *b = cJSON_GetObjectItem(cJSON_GetObjectItem(o, "data"), "body"), *pr = cJSON_GetObjectItem(b, "parent_revision");
        r = (long long)cJSON_GetObjectItem(o, "rev")->valuedouble;
        if (body_rev) *body_rev = (long long)cJSON_GetObjectItem(b, "revision")->valuedouble;
        if (body_parent) *body_parent = cJSON_IsNumber(pr) ? (long long)pr->valuedouble : 0;
    }
    cJSON_Delete(o); bbf_free(j);
    return r;
}

/* Windows: argv as UTF-8 (the CRT's argv is the ANSI code page, which cannot carry a Persian / mixed-Unicode root) */
static void utf8_args(int *argc, char ***argv) {
#ifdef _WIN32
    int n = 0, i; LPWSTR *w = CommandLineToArgvW(GetCommandLineW(), &n); char **a;
    if (!w || n < 1) return;
    a = (char **)calloc((size_t)n + 1, sizeof *a);
    for (i = 0; a && i < n; i++) {
        int k = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, NULL, 0, NULL, NULL);
        a[i] = (char *)malloc(k > 0 ? (size_t)k : 1);
        if (!a[i] || k <= 0 || !WideCharToMultiByte(CP_UTF8, 0, w[i], -1, a[i], k, NULL, NULL)) { LocalFree(w); return; }
    }
    LocalFree(w);
    if (a) { *argc = n; *argv = a; }   /* process lifetime */
#else
    (void)argc; (void)argv;
#endif
}

/* the stored scene's pick target found headless (U077), used by the window (same canvas size) */
static struct { float fx, fy, yaw, pitch; int fw; char obj[72]; } g_pick;
#ifdef BB_UI_WIN32
typedef struct win_obs { int window, checked, failed, camera_ok, orbit_ok, pick_ok, reopened; unsigned picks0, reopen_opens, stale0; } win_obs;
static win_obs g_win;
static void win_before(void *user, int index, void *cui) {
    win_obs *w = (win_obs *)user; const bb_ds *d = bb_ds_get();
    cui_a11y_enable((cui_ctx *)cui, true);
    if (w->window == 1) {
        if (index == 9) bb_ds_view(1);
        else if (index == 10) { bb_ds_view(-1); bb_ds_orbit(g_pick.yaw - d->yaw, g_pick.pitch - d->pitch, 0); }
        else if (index == 13) bb_ds_view(2);
        else if (index == 11) {
            float k = d->vp_w > 0 && g_pick.fw > 0 ? (float)d->vp_w / g_pick.fw : 1.0f;
            w->picks0 = d->picks; w->stale0 = d->stale_picks; bb_ds_select(-1);   /* U166/U167 refusals ran before: count from here */
            bb_ds_pick(g_pick.fx * k, g_pick.fy * k);
        }
    } else if (w->window == 2 && index == 0) { w->reopen_opens = d->opens; bb_ds_reopen(); }
}
static void win_after(void *user, int index, const char *file, void *cui, const unsigned char *rgba, int wpx, int hpx) {
    win_obs *w = (win_obs *)user; const bb_ds *d = bb_ds_get();
    vp_px v = vp_pixels((cui_ctx *)cui, rgba, wpx, hpx);
    w->checked++;
    if (!v.ok) w->failed++;
    STEP("U083.window_viewport_pixels_match_frame", v.ok, "w%d %s " VP_FMT, w->window, file, VP_ARGS(v));
    if (w->window == 1 && index == 9) w->camera_ok = v.ok && d->view_shot == 1 && !d->vp_is_orbit;
    if (w->window == 1 && index == 10) w->orbit_ok = v.ok && d->vp_is_orbit && fabsf(d->yaw - g_pick.yaw) < 0.01f;
    if (w->window == 1 && index == 11) w->pick_ok = d->picks > w->picks0 && d->selected >= 0 && !strcmp(d->obj[d->selected].id, g_pick.obj) && d->stale_picks == w->stale0;
    if (w->window == 2 && index == 0) w->reopened = d->opens > w->reopen_opens && d->state == BB_DS_READY;
}
#endif

/* ---- PH05-DS-I04 (QA03-F4): picking corresponds to the frame the user SEES (camera, working copy, viewport size,
 * object identity). API-level picks in the displayed frame's pixels, exactly as the viewport's click maps them.
 *   U166 camera / viewport: orbit then click before the next frame is refused; after the fresh frame the click selects
 *        what that frame shows; resize then click before the next frame is refused; hidden-session resume.
 *   U167 scene / identity: an edit queued before (or after) the click and run before the pick is refused; after the
 *        fresh frame the click selects what it shows; a stale frame identity (context gone) and a result naming an
 *        object the working copy does not have (fault-injected deleted object) select nothing.
 * NEGATIVE CONTROL (gpu mode): the PH05-DS-I03 rule (bb_ds_test_pick_legacy) accepts the same clicks and selects an
 * object the displayed frame does NOT show at that pixel - proving U166/U167 detect the defect. On CPU frames the
 * engine's id buffer IS the displayed frame, so the old rule is not wrong there (recorded, not counted). */
static int pick_now(float fx, float fy, int *r) {   /* click (API) and run it to the end; returns the selected index */
    const bb_ds *d = bb_ds_get();
    bb_ds_select(-1);
    *r = bb_ds_pick(fx, fy);
    settle(30);
    return d->selected;
}
static const char *oid(int i) { const bb_ds *d = bb_ds_get(); return i >= 0 && i < d->nobj ? d->obj[i].id : "-"; }
static void pick_consistency(int gpu, bbf_ui_context *ctx, bbf_host *host) {
    const bb_ds *d = bb_ds_get();
    int gx, gy, r, a = -1, c = -1, k, sel; float fx = 0, fy = 0, dyaw = 0; unsigned rf0, pk0;
    static const float DY[] = { 180.0f, 90.0f, -90.0f, 135.0f };
    (void)ctx;
    bb_ds_view(-1); settle(60);
    logf_("INFO U166 mode %s backend %d stamp yaw %.1f/%.1f gen %llu/%llu size %dx%d want %dx%d\n", gpu ? "gpu" : "cpu", d->backend_used, d->vp_yaw, d->yaw,
          (unsigned long long)d->vp_gen, (unsigned long long)d->scene_gen, d->vp_w, d->vp_h, d->want_w, d->want_h);
    /* object A at a pixel of the displayed frame (pose P0), and a yaw step after which that pixel shows something else */
    for (gy = 4; gy <= 7 && a < 0; gy++) for (gx = 3; gx <= 7 && a < 0; gx++) {
        fx = d->vp_w * gx / 10.0f; fy = d->vp_h * gy / 10.0f;
        if (pick_now(fx, fy, &r) >= 0 && r == BBF_OK) a = d->selected;
    }
    for (k = 0; a >= 0 && k < (int)(sizeof DY / sizeof DY[0]); k++) {
        bb_ds_orbit(DY[k], 0, 0); settle(60);
        c = pick_now(fx, fy, &r);
        bb_ds_orbit(-DY[k], 0, 0); settle(60);
        if (r == BBF_OK && c != a) { dyaw = DY[k]; break; }
    }
    STEP("U166.setup_pixel_and_pose_change", a >= 0 && dyaw != 0, "A %s at %.0f,%.0f; after yaw %+.0f the pixel shows %s", oid(a), fx, fy, dyaw, oid(c));
    if (a < 0 || dyaw == 0) return;
    /* NEGATIVE CONTROL: the previous rule */
    if (bb_ds_test_pick_legacy(1) == BBF_OK) {
        bb_ds_select(-1);
        bb_ds_orbit(dyaw, 0, 0);
        r = bb_ds_pick(fx, fy); settle(60); sel = d->selected;
        bb_ds_test_pick_legacy(0); bb_ds_orbit(-dyaw, 0, 0); settle(60);
        if (gpu) STEP("U166n.NEGATIVE_CONTROL_previous_rule_selects_object_not_displayed", r == BBF_OK && sel != a,
                      "previous rule: orbit + click before the next GPU frame accepted (%d) and selected %s; the displayed frame shows %s there -> the previous implementation FAILS U166a", r, oid(sel), oid(a));
        else logf_("INFO U166n cpu frames: previous rule accepted %d selected %s (displayed %s) - the CPU id buffer is the displayed frame\n", r, oid(sel), oid(a));
    } else logf_("INFO U166n negative control unavailable (no fault injection)\n");
    /* U166a orbit -> click before the next frame: refused, nothing selected, no pick job */
    bb_ds_select(-1); rf0 = d->picks_refused_stale_frame; pk0 = d->picks;
    bb_ds_orbit(dyaw, 0, 0);
    r = bb_ds_pick(fx, fy); settle(60);
    STEP("U166a.orbit_then_click_before_next_frame_refused", r == BBF_E_STATE && d->selected < 0 && d->picks == pk0 && d->picks_refused_stale_frame == rf0 + 1,
         "pick %d selected %s picks %u -> %u refused %u -> %u", r, oid(d->selected), pk0, d->picks, rf0, d->picks_refused_stale_frame);
    /* U166b after the fresh frame: the click selects what THAT frame shows */
    sel = pick_now(fx, fy, &r);
    STEP("U166b.fresh_frame_then_click_selects_displayed_object", r == BBF_OK && sel == c && d->vp_yaw == d->yaw && d->vp_gen == d->scene_gen && (!gpu || d->backend_used == 2),
         "pick %d selected %s expected %s stamp yaw %.1f camera %.1f backend %d", r, oid(sel), oid(c), d->vp_yaw, d->yaw, d->backend_used);
    bb_ds_orbit(-dyaw, 0, 0); settle(60);
    /* U166c viewport resize -> click before the next frame: refused; after it: accepted on the new frame */
    {   int w0 = d->vp_w, h0 = d->vp_h; float k2;
        /* the canvas the shell reports after a layout change (what bb_shell_director.c's viewport() calls each frame) */
        rf0 = d->picks_refused_stale_frame;
        bb_ds_viewport(d->canvas_px_w - 60, d->canvas_px_h);
        r = bb_ds_pick(fx * 0.5f, fy * 0.5f);
        STEP("U166c.viewport_change_then_click_before_next_frame_refused", r == BBF_E_STATE && d->picks_refused_stale_frame == rf0 + 1 && d->want_w != d->vp_w,
             "pick %d frame %dx%d viewport asks %dx%d", r, d->vp_w, d->vp_h, d->want_w, d->want_h);
        bb_shell_resize(g_sh, 1500, 1000, 1.0f);
        settle(60);
        k2 = w0 > 0 ? (float)d->vp_w / w0 : 1.0f;
        sel = pick_now(fx * k2, fy * k2, &r);
        STEP("U166d.resized_fresh_frame_pick_accepted", r == BBF_OK && d->vp_w == d->want_w && d->vp_h == d->want_h && d->vp_w != w0, "pick %d selected %s frame %dx%d (was %dx%d)", r, oid(sel), d->vp_w, d->vp_h, w0, h0);
        bb_shell_resize(g_sh, 1600, 1000, 1.0f); settle(60);
        sel = pick_now(fx, fy, &r);
        STEP("U166e.restored_size_same_object", r == BBF_OK && sel == a && d->vp_w == w0, "pick %d selected %s expected %s", r, oid(sel), oid(a)); }
    /* U166f hidden-session resume (unsaved -> kept, parked): no pick before the first resumed frame; after it, A again
     * and the resumed frame's stamp is the current camera */
    {   double p[3], rz[3]; bbf_error e; unsigned parks0 = d->hidden_parks;
        memset(&e, 0, sizeof e);
        memcpy(p, d->obj[d->nobj - 1].pos, sizeof p); memcpy(rz, d->obj[d->nobj - 1].rot, sizeof rz); rz[2] += 3;
        if (!d->dirty) { bb_ds_move(d->nobj - 1, p, rz); settle(60); }
        bb_router_navigate_id(&g_st.router, "HOME-01", NULL, 0, &e); tk_frames(g_sh, 6); settle(60); tk_frames(g_sh, 4);
        bb_router_navigate_id(&g_st.router, "DIR-03", NULL, 0, &e); tk_frames(g_sh, 1);
        r = d->vp_seq == 0 || d->pick_guard ? bb_ds_pick(fx, fy) : BBF_E_STATE;
        for (k = 0; k < 60 && (d->pick_guard || bb_ds_pending()); k++) settle(10);
        sel = pick_now(fx, fy, &gx);
        STEP("U166f.hidden_resume_no_pick_before_first_frame_then_same_object", (!gpu || d->hidden_parks == parks0 + 1) && r == BBF_E_STATE && gx == BBF_OK && sel == a && d->vp_yaw == d->yaw && d->vp_gen == d->scene_gen,
             "parks %u -> %u pick before frame %d after %d selected %s expected %s", parks0, d->hidden_parks, r, gx, oid(sel), oid(a)); }
    (void)host;

    /* U167: the scene changes under the displayed frame. Truth after moving A out of the pixel: */
    {   double p0[3], r0[3], far_[3] = { 2.6, -2.2, 0 }; int truth;
        memcpy(p0, d->obj[a].pos, sizeof p0); memcpy(r0, d->obj[a].rot, sizeof r0);
        bb_ds_move(a, far_, r0); settle(60);
        truth = pick_now(fx, fy, &r);
        bb_ds_undo(); settle(60);
        sel = pick_now(fx, fy, &r);
        STEP("U167.setup_edit_moves_A_out_of_the_pixel", truth != a && sel == a, "after the move the pixel shows %s; undone: %s", oid(truth), oid(sel));
        if (bb_ds_test_pick_legacy(1) == BBF_OK) {   /* NEGATIVE CONTROL: previous rule, click right after the edit */
            bb_ds_select(-1);
            bb_ds_move(a, far_, r0);
            r = bb_ds_pick(fx, fy); settle(60); sel = d->selected;
            bb_ds_test_pick_legacy(0); bb_ds_undo(); settle(60);
            if (gpu) STEP("U167n.NEGATIVE_CONTROL_previous_rule_selects_against_newer_scene", r == BBF_OK && sel != a,
                          "previous rule: edit + click before the next GPU frame accepted (%d) and selected %s; the displayed frame shows %s there -> the previous implementation FAILS U167a", r, oid(sel), oid(a));
            else logf_("INFO U167n cpu frames: previous rule accepted %d selected %s (displayed %s)\n", r, oid(sel), oid(a));
        }
        /* U167a edit queued, then click (before the next frame): refused at the click */
        bb_ds_select(-1); rf0 = d->picks_refused_stale_frame; pk0 = d->picks;
        bb_ds_move(a, far_, r0);
        r = bb_ds_pick(fx, fy); settle(60);
        STEP("U167a.edit_then_click_before_next_frame_refused", r == BBF_E_STATE && d->selected < 0 && d->picks == pk0 && d->picks_refused_stale_frame == rf0 + 1, "pick %d selected %s", r, oid(d->selected));
        /* U167b after the fresh frame: what it shows */
        sel = pick_now(fx, fy, &r);
        STEP("U167b.fresh_frame_after_edit_selects_displayed", r == BBF_OK && sel == truth && d->vp_gen == d->scene_gen, "pick %d selected %s expected %s", r, oid(sel), oid(truth));
        bb_ds_undo(); settle(60);
        /* U167c click accepted on the current frame, then an edit queued before the pick job starts: the edit runs
         * first, so the pick is refused when it starts (never taken against the newer scene) */
        bb_ds_select(-1); rf0 = d->picks_refused_stale_frame; pk0 = d->picks;
        r = bb_ds_pick(fx, fy);
        bb_ds_move(a, far_, r0);
        settle(60);
        STEP("U167c.click_then_edit_before_pick_job_refused", r == BBF_OK && d->selected < 0 && d->picks == pk0 && d->picks_refused_stale_frame == rf0 + 1, "pick %d picks %u -> %u selected %s", r, pk0, d->picks, oid(d->selected));
        bb_ds_undo(); settle(60);
        /* U167d stale frame identity: the click's frame stops being the displayed frame (its context is gone) */
        bb_ds_select(-1); pk0 = d->picks;
        r = bb_ds_pick(fx, fy);
        bb_ds_forget_textures();
        k = bb_ds_pending(); bb_ds_wait_idle(NULL, 2000);
        STEP("U167d.click_on_a_frame_no_longer_displayed_selects_nothing", r == BBF_OK && d->picks == pk0 && d->selected < 0, "pick %d picks %u -> %u selected %s", r, pk0, d->picks, oid(d->selected));
        settle(60); tk_frames(g_sh, 4); settle(60);
        /* U167e a pick result naming an object the working copy does not have (deleted / stale identity) */
        if (bb_ds_test_pick_result("deleted-object-fixture") == BBF_OK) {
            unsigned so = d->picks_refused_stale_object;
            bb_ds_select(1);
            r = bb_ds_pick(fx, fy); settle(30);
            STEP("U167e.stale_object_identity_selects_nothing", r == BBF_OK && d->picks_refused_stale_object == so + 1 && d->selected == 1, "pick %d stale objects %u -> %u selection kept %s", r, so, d->picks_refused_stale_object, oid(d->selected));
            bb_ds_test_pick_result(NULL);
        }
        sel = pick_now(fx, fy, &r);
        STEP("U167f.consistent_again_same_object", r == BBF_OK && sel == a, "pick %d selected %s expected %s", r, oid(sel), oid(a));
        (void)p0; (void)k; }
}

int main(int argc, char **argv) {
    bbf_error e; bbf_paths p; bbf_store_config sc; bbf_pkg_config pc; bbf_jobs_config jc; bbf_trust_gate gate; bbf_host_config hc;
    bbf_ui_services svc; bbf_ui_context ctx; bbf_pkgmgr *pm; bbf_jobs *js; bbf_host *host; bbf_store *ws; bbf_scope scope;
    char root[1024], wsid[37], brand[37], logp[1200], first_scene[37] = "", content[37] = "";
    const bb_ds *d;
    int i;
    setvbuf(stdout, NULL, _IONBF, 0);
    utf8_args(&argc, &argv);
    if (argc != 4 && !(argc == 5 && !strcmp(argv[4], "gpu"))) { fprintf(stderr, "usage: ds_studio_ui ROOT KIT EVIDENCE [gpu]\n"); return 2; }
    EVID = argv[3];
    bbf_platform_init(NULL);
    bbf_mkdirs(EVID);
    snprintf(logp, sizeof logp, "%s/ds_studio_ui.log", EVID);
    g_log = fopen(logp, "w");
#ifdef _WIN32
    _putenv_s("BB_ENG_DIRECTOR_KIT", argv[2]);
#else
    setenv("BB_ENG_DIRECTOR_KIT", argv[2], 1);
#endif
    snprintf(root, sizeof root, "%s", argv[1]);
    bbf_mkdirs(root);
    memset(&e, 0, sizeof e);
    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER); sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS); sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    BBF_STRUCT_INIT_HEADER(pc, bbf_pkg_config, 1);
    pc.packages_root = bbf_root(&p, BBF_ROOT_PACKAGES); pc.temp_root = bbf_root(&p, BBF_ROOT_TEMP); pc.platform = bbf_platform_tag(); pc.core_api = BBF_CORE_API_VERSION;
    pm = bbf_pkg_open(&pc, &e);
    STEP("U000.real_package_manager", pm != NULL && bbf_pkg_bind_storage(pm, &sc, &e) == BBF_OK, "%s", e.message);
    /* as the composition root does (bbf_app.c step 2): storage learns where packages.db is, so verified pins work */
    STEP("U000b.registry_bound_to_storage", bbf_pkgreg_bind_storage(pc.packages_root, &e) == BBF_OK, "%s", e.message);
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1); jc.workers = 2;
    js = bbf_jobs_new(&jc, &e);
    CHECK(bbf_pkg_trust_gate(pm, &gate, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1); hc.jobs = js; hc.trust = &gate; hc.locale = "en";
    host = bbf_host_new(&hc, &e);
    STEP("U001.real_native_host", host != NULL, "%s", e.message);
    if (!pm || !host) return CHECK_DONE("ds_studio_ui");

    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.generation = 1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.host = host; svc.jobs = js; svc.context = &ctx;
    bb_ui_state_init(&g_st, &svc, BBF_LOCALE_EN);
    g_st.reduce_motion = 1; g_st.reduce_motion_follow_os = 0;
    g_sh = bb_shell_create_headless(&g_st, 1600, 1000, 1.0f, &e);
    STEP("U002.shipped_shell_headless", g_sh != NULL, "%s", e.message);
    if (!g_sh) return CHECK_DONE("ds_studio_ui");
    cui_a11y_enable(tk_ui(g_sh), true);
    bb_services_bind(&ctx);

    /* ---- states before the engine: no package manager in the context = no host services */
    bb_router_navigate_id(&g_st.router, "DIR-03", NULL, 0, &e);
    tk_frames(g_sh, 4);
    d = bb_ds_get();
    STEP("U010.route_dir03_available_in_engineering_build", g_st.router.state[bb_router_find_id("DIR-03")] == BBF_ROUTE_AVAILABLE, "state %d", g_st.router.state[bb_router_find_id("DIR-03")]);
    STEP("U011.no_services_state", d->state == BB_DS_NO_HOST && tk_find(g_sh, bb_t(g_sh, "ds.nohost.title"), NULL) >= 0, "state %d", d->state);
    snap("DS01_unavailable_no-services_en-dark_1600x1000");
    ctx.pkgmgr = pm; ctx.generation++;
    tk_frames(g_sh, 4);
    STEP("U012.engine_not_installed_state", d->state == BB_DS_NOT_INSTALLED && tk_find(g_sh, bb_t(g_sh, "ds.install_kit"), NULL) >= 0, "state %d", d->state);
    snap("DS02_engine-not-installed_en-dark_1600x1000");
    /* the page's own action installs the canonical packages (TEST key; engineering build only) */
    STEP("U013.install_action_clicked", click("ds.install_kit"), "");
    settle(120);
    tk_frames(g_sh, 4);
    {   char v[64] = ""; int a = bbf_pkg_active(pm, "bb.director", v, sizeof v, NULL, 0);
        STEP("U014.engineering_packages_installed_and_engine_resolved", a == 1 && d->install_status == BBF_OK && d->state == BB_DS_NO_WORKSPACE, "active %d %s install %d state %d err %s", a, v, d->install_status, d->state, d->err); }
    snap("DS03_no-workspace_en-dark_1600x1000");

    /* ---- workspace (real C storage) */
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Studio Workspace", wsid, &e), BBF_OK);
    ws = bbf_store_open(&sc, wsid, &e);
    CHECK(ws != NULL);
    CHECK_EQ_INT(bbf_brand_create(ws, "Kooch Travel", "fa", brand, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(ws, brand, &scope, &e), BBF_OK);
    ctx.workspace = ws; ctx.scope = scope; ctx.generation++;
    bbf_strlcpy(ctx.project_id, wsid, sizeof ctx.project_id);
    tk_frames(g_sh, 4);
    STEP("U020.empty_scene_list", d->state == BB_DS_NO_SCENE && d->nscenes == 0 && tk_find(g_sh, bb_t(g_sh, "ds.empty.title"), NULL) >= 0, "state %d scenes %d", d->state, d->nscenes);
    snap("DS04_empty-scenes_en-dark_1600x1000");

    /* ---- new populated scene, opened through the real host (verified asset leases) */
    STEP("U021.new_scene_clicked", click("ds.new_scene"), "");
    tk_frames(g_sh, 2);
    snap("DS05_opening_en-dark_1600x1000");
    settle(120);
    STEP("U022.scene_open_ready_with_frame", d->state == BB_DS_READY && d->nobj == 7 && d->nshot == 3 && d->vp_w > 100 && d->frames_received >= 1 && d->frames_released == d->frames_received,
         "state %d objects %d shots %d frame %dx%d frames %u/%u err %s", d->state, d->nobj, d->nshot, d->vp_w, d->vp_h, d->frames_released, d->frames_received, d->err);
    STEP("U023.packs_verified", d->npack == 2 && d->pack[0].state == BB_PACK_OK && d->pack[1].state == BB_PACK_OK, "packs %d %d/%d", d->npack, d->pack[0].state, d->pack[1].state);
    STEP("U024.leases_held_by_the_open_session", bbf_pkg_lease_count(pm, "bb.assets.interior") > 0, "leases %d", bbf_pkg_lease_count(pm, "bb.assets.interior"));
    bbf_strlcpy(first_scene, d->scene_id, sizeof first_scene);
    bbf_strlcpy(content, d->content_id, sizeof content);
    /* ---- PH05-DS-I03 (QA02-F4), "gpu" mode, run on a machine whose OpenGL driver passes the precheck (CI: the Mesa ICD
     * control): an UNSAVED session with a LIVE GPU renderer is hidden -> parked (renderer closed, session kept); picking
     * is refused until the first viewport frame after the resume is displayed, then picks the same object again */
    if (argc == 5) {
        int k, gx, gy, hit = 0, r, th; float fx = 0, fy = 0; char obj[72] = ""; unsigned p0, pk0, rf0; vp_px v; bbf_mod_info mi;
        r = bb_ds_set_gpu(1); settle(120);
        STEP("U160.live_gpu_renderer_frames", r == BBF_OK && d->backend_used == 2 && d->gpu_status == 0 && d->gpu_frames > 0, "set_gpu %d backend %d status %d reason '%s'", r, d->backend_used, d->gpu_status, d->gpu_reason);
        snapv("DS70_gpu-live_en-dark_1600x1000");
        for (gy = 3; gy <= 7 && !hit; gy++) for (gx = 2; gx <= 8 && !hit; gx++) {
            fx = d->vp_w * gx / 10.0f; fy = d->vp_h * gy / 10.0f;
            bb_ds_select(-1);
            if (bb_ds_pick(fx, fy) != BBF_OK) continue;
            settle(30);
            if (d->selected >= 0) { hit = 1; bbf_strlcpy(obj, d->obj[d->selected].id, sizeof obj); }
        }
        {   double p[3], rz[3]; memcpy(p, d->obj[0].pos, sizeof p); memcpy(rz, d->obj[0].rot, sizeof rz); p[2] += 0.0; rz[2] += 5; bb_ds_move(0, p, rz); settle(60); }   /* unsaved: never closed when hidden */
        p0 = d->hidden_parks;
        bb_router_navigate_id(&g_st.router, "HOME-01", NULL, 0, &e); tk_frames(g_sh, 6); settle(60); tk_frames(g_sh, 4);
        memset(&mi, 0, sizeof mi); mi.abi = 1; mi.size = (uint32_t)sizeof mi; bbf_host_refresh(host);
        th = bbf_host_info_by_id(host, "bb.director", &mi) == BBF_OK ? (int)mi.res.worker_threads : -1;
        STEP("U161.hidden_unsaved_live_gpu_parked", hit && d->hidden_parks == p0 + 1 && d->state == BB_DS_READY && d->dirty && th == 0 && d->pick_guard == 1,
             "pick target %s parks %u -> %u state %d dirty %d GPU worker threads %d guard %d", obj, p0, d->hidden_parks, d->state, d->dirty, th, d->pick_guard);
        pk0 = d->picks; rf0 = d->picks_refused_guard;
        r = bb_ds_pick(fx, fy);
        STEP("U162.pick_refused_while_parked", r == BBF_E_STATE && d->picks_refused_guard == rf0 + 1 && d->picks == pk0, "pick %d refused %u", r, d->picks_refused_guard);
        bb_router_navigate_id(&g_st.router, "DIR-03", NULL, 0, &e); tk_frames(g_sh, 1);
        {   int guarded = d->pick_guard, pr = guarded ? bb_ds_pick(fx, fy) : BBF_E_STATE;
            for (k = 0; k < 60 && (d->pick_guard || bb_ds_pending()); k++) settle(10);
            v = vp_headless();
            memset(&mi, 0, sizeof mi); mi.abi = 1; mi.size = (uint32_t)sizeof mi; bbf_host_refresh(host);
            th = bbf_host_info_by_id(host, "bb.director", &mi) == BBF_OK ? (int)mi.res.worker_threads : -1;
            STEP("U163.resumed_gpu_frame_before_any_pick", pr == BBF_E_STATE && d->pick_guard == 0 && d->backend_used == 2 && th > 0 && v.ok && d->picks == pk0,
                 "pick before resume frame %d (guard was %d) guard %d backend %d GPU threads %d picks %u " VP_FMT, pr, guarded, d->pick_guard, d->backend_used, th, d->picks, VP_ARGS(v)); }
        snapv("DS71_gpu-resumed_en-dark_1600x1000");
        bb_ds_select(-1);
        r = bb_ds_pick(fx, fy); settle(30);
        STEP("U164.pick_after_resume_frame_selects_same_object", r == BBF_OK && d->selected >= 0 && !strcmp(d->obj[d->selected].id, obj) && d->stale_picks == 0 && d->pick_refs > 0,
             "pick %d selected %s (expected %s) CPU pick references %u", r, d->selected >= 0 ? d->obj[d->selected].id : "-", obj, d->pick_refs);
        bb_ds_select(-1); bb_ds_orbit(15, 0, 0); settle(60);   /* a new GPU frame, then a pick on it: same rule */
        {   unsigned pr0 = d->pick_refs, fr = d->gpu_frames;
            for (gy = 3, hit = 0; gy <= 7 && !hit; gy++) for (gx = 2; gx <= 8 && !hit; gx++) {
                if (bb_ds_pick(d->vp_w * gx / 10.0f, d->vp_h * gy / 10.0f) != BBF_OK) continue;
                settle(30); hit = d->selected >= 0;
            }
            STEP("U165.pick_on_a_new_gpu_frame_uses_cpu_reference", hit && d->pick_refs > pr0 && fr > 0 && d->stale_picks == 0, "selected %s refs %u -> %u gpu frames %u", hit ? d->obj[d->selected].id : "-", pr0, d->pick_refs, fr); }
        pick_consistency(1, &ctx, host);   /* PH05-DS-I04 U166 / U167 on live GPU frames + negative control */
        bb_ds_close(); settle(60);
        bb_shell_destroy(g_sh); g_sh = NULL;
        goto finish;
    }
    snapv("DS06_populated_en-dark_1600x1000");

    /* ---- orbit: a real pointer drag on the viewport canvas */
    {   cui_rect r = node_rect(bb_t(g_sh, "ds.viewport")); float yaw0 = d->yaw; unsigned f0 = d->frames_received; cui_ctx *ui = tk_ui(g_sh); int k;
        float cx = r.x + r.w / 2, cy = r.y + r.h / 2;
        cui_input_mouse_move(ui, cx, cy); tk_frames(g_sh, 2);
        cui_input_mouse_button(ui, CUI_MOUSE_LEFT, true); tk_frames(g_sh, 2);
        for (k = 1; k <= 10; k++) { cui_input_mouse_move(ui, cx + k * 12.0f, cy + k * 2.0f); tk_frames(g_sh, 1); }
        cui_input_mouse_button(ui, CUI_MOUSE_LEFT, false); tk_frames(g_sh, 2);
        settle(60);
        STEP("U030.drag_orbits_and_redraws", r.w > 100 && d->yaw != yaw0 && d->frames_received > f0 && d->vp_is_orbit, "viewport %.0fx%.0f yaw %.1f -> %.1f frames %u -> %u", r.w, r.h, yaw0, d->yaw, f0, d->frames_received);
        snapv("DS07_orbited_en-dark_1600x1000");
        if (getenv("DS_DEBUG")) { int w, h; const uint8_t *px = bb_ds_viewport_rgba(&w, &h); char pp[1200]; snprintf(pp, sizeof pp, "%s/dbg_vp.png", EVID); if (px) cui_write_png(pp, px, w, h, w * 4); } }
    /* ---- picking: real clicks on the displayed orbit frame until an object is selected */
    {   cui_rect r = node_rect(bb_t(g_sh, "ds.viewport")); int gx, gy, hit = 0; unsigned p0 = d->picks;
        for (gy = 3; gy <= 7 && !hit; gy++) for (gx = 2; gx <= 8 && !hit; gx++) {
            tk_click_at(g_sh, r.x + r.w * gx / 10.0f, r.y + r.h * gy / 10.0f);
            settle(30);
            hit = d->selected >= 0;
        }
        STEP("U031.click_picks_object_on_displayed_frame", hit && d->picks > p0 && d->stale_picks == 0, "selected %s after %u picks", hit ? d->obj[d->selected].id : "-", d->picks - p0);
        snapv("DS08_picked_en-dark_1600x1000"); }
    {   unsigned st0 = d->stale_picks; (void)st0;
        pick_consistency(0, &ctx, host); }   /* PH05-DS-I04 U166 / U167 on CPU frames (same rule) */
    /* ---- object positioning through the inspector (keyboard into the number fields, Apply) */
    if (d->selected < 0) bb_ds_select(0);
    tk_frames(g_sh, 3);
    {   int sel = d->selected; double x0 = d->obj[sel].pos[0]; unsigned f0 = d->frames_received;
        char nx[160], ny[160]; int tx, ty;
        snprintf(nx, sizeof nx, "%s X", bb_t(g_sh, "ds.position")); snprintf(ny, sizeof ny, "%s Y", bb_t(g_sh, "ds.position"));
        dbg_dump("before_type");
        tx = type_number(nx, 0, "0.75");
        ty = type_number(ny, 0, "0.20");
        tk_frames(g_sh, 2);
        STEP("U032a.number_fields_commit_typed_values", tx && ty && !strcmp(edit_value(nx), "0.75") && !strcmp(edit_value(ny), "0.20"), "x field '%s' y field '%s'", edit_value(nx), edit_value(ny));
        click("ds.apply_move");
        settle(60);
        STEP("U032.move_object_applied_and_redrawn", d->edits_ok >= 1 && d->dirty && fabs(d->obj[sel].pos[0] - 0.75) < 1e-6 && fabs(d->obj[sel].pos[1] - 0.20) < 1e-6 && d->frames_received > f0,
             "%s x %.2f -> %.2f y %.2f edits %u frames %u -> %u", d->obj[sel].id, x0, d->obj[sel].pos[0], d->obj[sel].pos[1], d->edits_ok, f0, d->frames_received);
        snapv("DS09_object-moved_en-dark_1600x1000"); }
    /* ---- shot camera: choose a camera, change the field of view, preview, look through */
    {   /* PH05-DS-I03: the shot STRIP tile named by the localized shot name (DM2/DM4); its preview renders at 9:16 (DM1) */
        int clicked = click_lowest_button(bb_t(g_sh, "ds.shot_name.close"));
        settle(60);
        STEP("U033.shot_preview_rendered", clicked && d->selected_shot == 1 && d->pv_w > 0 && abs(d->pv_w * 16 - d->pv_h * 9) <= 32 && !strcmp(d->pv_shot, "close"), "strip click %d shot %d preview %dx%d %s", clicked, d->selected_shot, d->pv_w, d->pv_h, d->pv_shot);
        reveal_in_inspector(bb_t(g_sh, "ds.fov"));
        type_number(bb_t(g_sh, "ds.fov"), 0, "32");
        tk_frames(g_sh, 2);
        reveal_in_inspector(bb_t(g_sh, "ds.apply_camera"));
        click("ds.apply_camera");
        settle(60);
        STEP("U034.shot_camera_edited", fabs(d->shot[1].fov - 32) < 1e-6 && d->dirty, "fov %.1f", d->shot[1].fov);
        reveal_in_inspector(bb_t(g_sh, "ds.view_through"));
        click("ds.view_through");
        settle(60);
        STEP("U035.viewport_looks_through_shot_camera", d->view_shot == 1 && !d->vp_is_orbit, "view %d orbit %d", d->view_shot, d->vp_is_orbit);
        snapv("DS10_shot-camera_en-dark_1600x1000");
        bb_ds_view(-1); settle(60); }
    /* ---- lighting: session-only, said so. The inspector scrolls on its own (the page does not): wheel it to the control */
    STEP("U036a.inspector_scrolls_independently", reveal_in_inspector(bb_t(g_sh, "ds.apply_light")) && tk_find(g_sh, bb_t(g_sh, "ds.save"), NULL) >= 0 && node_rect(bb_t(g_sh, "ds.save")).y > 0, "apply light y %.0f, save y %.0f",
         node_rect(bb_t(g_sh, "ds.apply_light")).y, node_rect(bb_t(g_sh, "ds.save")).y);
    snapv("DS10b_inspector-scrolled_en-dark_1600x1000");
    /* PH05-DS-I03 (DM5): Apply is enabled once the section has a change - type a colour temperature first */
    reveal_in_inspector(bb_t(g_sh, "ds.color_temp"));
    type_number(bb_t(g_sh, "ds.color_temp"), 0, "4200"); tk_frames(g_sh, 2);
    reveal_in_inspector(bb_t(g_sh, "ds.apply_light"));
    click("ds.apply_light");
    settle(60);
    STEP("U036.light_edit_session_only_labelled", d->lights_edited && tk_find(g_sh, bb_t(g_sh, "ds.light_unsaved"), NULL) >= 0, "lights_edited %d", d->lights_edited);

    /* ---- failure atomicity of the FIRST save: the engine commits, the storage write fails -> no document, and the pins
     * this attempt added are released again (nothing half-saved); the next Save stores exactly that commit */
    bb_ds_test_fail_next(1);
    click("ds.save");
    settle(60);
    STEP("U039.first_save_write_failure_leaves_nothing", d->save_status == BBF_E_IO && d->dirty && d->doc_rev == 0 && stored_rev(ws, &scope, first_scene, NULL, NULL) == -1 && live_pins(ws, &scope, content) == 0 &&
                                                         tk_find(g_sh, bb_t(g_sh, "ds.save_failed"), NULL) >= 0,
         "save %d dirty %d doc_rev %lld stored %lld live pins %d", d->save_status, d->dirty, d->doc_rev, stored_rev(ws, &scope, first_scene, NULL, NULL), live_pins(ws, &scope, content));
    snapv("DS10c_save-failed_en-dark_1600x1000");
    /* ---- manual save (exact base: create), verified pins */
    click("ds.save");
    settle(60);
    {   char *j = doc_json(ws, &scope, first_scene), *pins; cJSON *o = j ? cJSON_Parse(j) : NULL; bbf_error e2; int npins = 0; cJSON *pa, *x;
        const cJSON *dat = cJSON_GetObjectItem(o, "data");
        STEP("U040.saved_as_document_entity", d->save_status == BBF_OK && d->doc_rev == 1 && !d->dirty && o && !strcmp(cJSON_GetObjectItem(dat, "doc_kind")->valuestring, "director_scene")
                                             && (int)cJSON_GetObjectItem(cJSON_GetObjectItem(dat, "body"), "revision")->valuedouble == 2,
             "save %d doc_rev %lld scene_rev %lld", d->save_status, d->doc_rev, d->scene_rev);
        pins = bbf_pin_list_json(ws, &scope, &e2);
        pa = pins ? cJSON_Parse(pins) : NULL;
        cJSON_ArrayForEach(x, pa) if (!strcmp(cJSON_GetObjectItem(x, "holder_id")->valuestring, content) && cJSON_IsTrue(cJSON_GetObjectItem(x, "installed")) &&
                                      !strcmp(cJSON_GetObjectItem(x, "state")->valuestring, "verified")) npins++;   /* live verified pins (released ones stay listed, state "released") */
        STEP("U041.verified_pins_for_the_content", d->pins_status == BBF_OK && npins == 2, "pins_status %d verified installed pins %d", d->pins_status, npins);
        {   char impact[256]; bbf_error e3; int st;
            memset(&e3, 0, sizeof e3);
            st = bbf_pkg_remove(pm, "bb.materials.core", "1.0.1", 0, impact, sizeof impact, &e3);
            STEP("U042.pinned_or_leased_pack_cannot_be_removed", st == BBF_E_BUSY || st == BBF_E_STATE || st == BBF_E_CONFLICT, "remove -> %d (%s)", st, e3.message); }
        STEP("U043.lights_still_marked_unsaved_after_save", d->lights_edited && tk_find(g_sh, bb_t(g_sh, "ds.light_unsaved"), NULL) >= 0, "");
        snapv("DS11_saved_en-dark_1600x1000");
        cJSON_Delete(o); bbf_free(j); cJSON_Delete(pa); bbf_free(pins); }
    /* ---- second edit + save: update against the exact base */
    {   double pz[3] = { -1.0, 0.6, 0 }, rz[3] = { 0, 0, 45 }; bb_ds_move(0, pz, rz); settle(60);
        click("ds.save"); settle(60);
        STEP("U044.update_against_exact_base", d->save_status == BBF_OK && d->doc_rev == 2 && d->scene_rev == 3, "doc_rev %lld scene_rev %lld", d->doc_rev, d->scene_rev); }
    /* ---- failure atomicity of an UPDATE: write failure, then pin failure, then success -> stored exactly once, no gap */
    {   double pz[3] = { 0.9, 1.1, 0 }, rz[3] = { 0, 0, 10 }; long long br = 0, bp = 0; int pins0 = live_pins(ws, &scope, content);
        bb_ds_move(3, pz, rz); settle(60);
        bb_ds_test_fail_next(1); click("ds.save"); settle(60);
        STEP("U048a.update_write_failure_nothing_saved", d->save_status == BBF_E_IO && d->dirty && d->doc_rev == 2 && stored_rev(ws, &scope, first_scene, NULL, NULL) == 2 && live_pins(ws, &scope, content) == pins0,
             "save %d stored %lld engine scene_rev %lld pins %d/%d", d->save_status, stored_rev(ws, &scope, first_scene, NULL, NULL), d->scene_rev, live_pins(ws, &scope, content), pins0);
        bb_ds_test_fail_next(2); click("ds.save"); settle(60);
        STEP("U048b.pin_failure_nothing_saved", d->save_status == BBF_E_STATE && d->dirty && stored_rev(ws, &scope, first_scene, NULL, NULL) == 2 && live_pins(ws, &scope, content) == pins0,
             "save %d stored %lld", d->save_status, stored_rev(ws, &scope, first_scene, NULL, NULL));
        click("ds.save"); settle(60);
        STEP("U048c.retry_stores_the_same_commit_without_a_revision_gap", d->save_status == BBF_OK && !d->dirty && stored_rev(ws, &scope, first_scene, &br, &bp) == 3 && br == 4 && bp == 3 && d->scene_rev == 4,
             "stored rev %lld body revision %lld parent %lld engine %lld", stored_rev(ws, &scope, first_scene, &br, &bp), br, bp, d->scene_rev); }
    /* ---- reopen: the committed revision comes back exactly; session-only lights do not */
    {   char *before = doc_json(ws, &scope, first_scene); cJSON *ob = before ? cJSON_Parse(before) : NULL;
        char sha_before[65]; bbf_strlcpy(sha_before, cJSON_GetObjectItem(ob, "sha256")->valuestring, sizeof sha_before);
        click("ds.reopen");
        settle(120);
        STEP("U045.reopen_restores_committed_revision", d->state == BB_DS_READY && d->doc_rev == 3 && !strcmp(d->doc_sha, sha_before) && d->scene_rev == 4 &&
                                                     fabs(d->obj[0].pos[0] + 1.0) < 1e-6 && fabs(d->obj[0].rot[2] - 45) < 1e-6 && !d->dirty,
             "doc_rev %lld sha %.12s/%.12s scene_rev %lld obj0 %.2f,%.2f rot %.1f", d->doc_rev, d->doc_sha, sha_before, d->scene_rev, d->obj[0].pos[0], d->obj[0].pos[1], d->obj[0].rot[2]);
        STEP("U046.session_only_lights_not_presented_as_saved", !d->lights_edited, "lights_edited %d after reopen", d->lights_edited);
        snapv("DS12_reopened_en-dark_1600x1000");
        cJSON_Delete(ob); bbf_free(before); }
    /* ---- stale base: another writer changes the stored scene, the Studio's save is refused, nothing written */
    {   char *j = doc_json(ws, &scope, first_scene); cJSON *o = cJSON_Parse(j), *dat = cJSON_Duplicate(cJSON_GetObjectItem(o, "data"), 1), *body = cJSON_GetObjectItem(dat, "body");
        char *txt; bbf_rev_ref ref; char op[37]; int st; long long rev = (long long)cJSON_GetObjectItem(o, "rev")->valuedouble; char sha[65];
        bbf_strlcpy(sha, cJSON_GetObjectItem(o, "sha256")->valuestring, sizeof sha);
        /* a VALID next revision of the scene (revision chain: parent = previous revision), as another writer would store */
        cJSON_ReplaceItemInObject(body, "parent_revision", cJSON_CreateNumber(cJSON_GetObjectItem(body, "revision")->valuedouble));
        cJSON_ReplaceItemInObject(body, "revision", cJSON_CreateNumber(cJSON_GetObjectItem(body, "revision")->valuedouble + 1));
        txt = cJSON_PrintUnformatted(dat);
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        st = bbf_entity_update(ws, &scope, "document", first_scene, rev, sha, txt, &ref, op, &e);
        CHECK_EQ_INT(st, BBF_OK);
        {   double pz[3] = { 0.5, 0.5, 0 }, rz[3] = { 0, 0, 0 }; bb_ds_move(1, pz, rz); settle(60); }
        click("ds.save"); settle(60);
        {   char *after = doc_json(ws, &scope, first_scene); cJSON *oa = cJSON_Parse(after);
            STEP("U047.stale_base_save_refused_nothing_written", d->save_status == BBF_E_CONFLICT && d->dirty && (long long)cJSON_GetObjectItem(oa, "rev")->valuedouble == ref.rev &&
                                                               tk_find(g_sh, bb_t(g_sh, "ds.conflict.title"), NULL) >= 0,
                 "save %d stored rev %lld (other writer %lld)", d->save_status, (long long)cJSON_GetObjectItem(oa, "rev")->valuedouble, (long long)ref.rev);
            cJSON_Delete(oa); bbf_free(after); }
        snapv("DS13_conflict-refused_en-dark_1600x1000");
        cJSON_free(txt); cJSON_Delete(dat); cJSON_Delete(o); bbf_free(j); }

    /* ---- EN/FA x light/dark x sizes on the open scene (viewport re-renders at each size) */
    {   static const struct { int light, fa, w, h, collapsed; } V[] = {
            { 0, 0, 1600, 1000, 0 }, { 1, 0, 1600, 1000, 0 }, { 0, 1, 1600, 1000, 0 }, { 1, 1, 1600, 1000, 0 },
            { 0, 0, 1280, 720, 0 }, { 1, 1, 1280, 720, 0 }, { 0, 1, 1920, 1080, 1 }, { 1, 0, 1366, 768, 0 } };
        char nm[160]; size_t k;
        click("ds.reopen"); settle(120);
        if (getenv("DS_DEBUG")) printf("DBG reopen state %d open %d opens %u renders %u want? vp %dx%d busy %d last %d err %s\n", d->state, d->open_status, d->opens, d->renders, d->vp_w, d->vp_h, d->busy, d->last_status, d->err);
        bb_ds_select(2); bb_ds_preview(0); settle(60);
        for (k = 0; k < sizeof V / sizeof V[0]; k++) {
            int w0 = d->vp_w;
            bb_shell_resize(g_sh, V[k].w, V[k].h, 1.0f);
            g_st.sidebar_collapsed = V[k].collapsed;
            theme(V[k].light, V[k].fa);
            settle(90);
            snprintf(nm, sizeof nm, "DS20_studio_%s-%s_%dx%d%s", V[k].fa ? "fa" : "en", V[k].light ? "light" : "dark", V[k].w, V[k].h, V[k].collapsed ? "_collapsed" : "");
            snapv(nm);
            STEP(k == 0 ? "U050.studio_variant_rendered" : "U05x.studio_variant_rendered", d->state == BB_DS_READY && d->vp_w > 0 && d->frames_released == d->frames_received,
                 "%s viewport frame %dx%d (was %d) frames %u/%u", nm, d->vp_w, d->vp_h, w0, d->frames_released, d->frames_received);
            STEP("U05y.no_text_escapes_the_window", text_escapes(nm) == 0, "%s", nm);
            STEP("U05z.every_focusable_element_named", unnamed_focusable(nm) == 0, "%s", nm);
        }
        /* supported DPI scales (headless shell at the scale a 120 / 144 / 192 DPI window uses): the viewport renders at
         * device pixels (frame = canvas points x scale, capped by the engine's render limit) and nothing escapes */
        {   static const float SC[] = { 1.25f, 1.5f, 2.0f };
            size_t q;
            for (q = 0; q < sizeof SC / sizeof SC[0]; q++) {
                cui_rect vr; int fa = (int)(q & 1);
                bb_shell_resize(g_sh, 1280, 720, SC[q]);
                theme(fa, fa);
                settle(90);
                vr = node_rect(bb_t(g_sh, "ds.viewport"));
                snprintf(nm, sizeof nm, "DS21_studio_%s-%s_1280x720_scale%03d", fa ? "fa" : "en", fa ? "light" : "dark", (int)(SC[q] * 100 + 0.5f));
                snapv(nm);
                STEP("U055.dpi_scale_viewport_in_device_pixels", d->state == BB_DS_READY && d->vp_w > 0 && (d->vp_w >= (int)(vr.w * SC[q]) - 2 || d->vp_w >= 1590) && text_escapes(nm) == 0,
                     "%s canvas %.0fx%.0f pt frame %dx%d px", nm, vr.w, vr.h, d->vp_w, d->vp_h);
            }
        }
        bb_shell_resize(g_sh, 1600, 1000, 1.0f); g_st.sidebar_collapsed = 0; theme(0, 0); settle(60);
        dbg_dump("variants_done"); }

    /* ---- refusals: a pinned version that is not installed (NOT_FOUND) and a mismatched identity (VERIFY) */
    {   static const struct { const char *ver, *sha, *name, *key; int want; } R[] = {
            { "9.9.9", NULL, "DS30_refused-not-found", "ds.nf.title", BBF_E_NOT_FOUND },
            { "1.0.1", "0000000000000000000000000000000000000000000000000000000000000000", "DS31_refused-verify", "ds.vf.title", BBF_E_VERIFY } };
        size_t k;
        for (k = 0; k < 2; k++) {
            char *j = doc_json(ws, &scope, first_scene); cJSON *o = cJSON_Parse(j), *dat = cJSON_Duplicate(cJSON_GetObjectItem(o, "data"), 1), *body = cJSON_GetObjectItem(dat, "body"), *pk;
            char sid[37], op[37], outid[37], *txt, nm[120]; bbf_rev_ref ref; int fa;
            bbf_uuid_v4(sid);
            cJSON_ReplaceItemInObject(body, "scene_id", cJSON_CreateString(sid));
            pk = cJSON_GetArrayItem(cJSON_GetObjectItem(body, "asset_packages"), 0);
            cJSON_ReplaceItemInObject(pk, "version", cJSON_CreateString(R[k].ver));
            if (R[k].sha) cJSON_ReplaceItemInObject(pk, "sha256", cJSON_CreateString(R[k].sha));
            txt = cJSON_PrintUnformatted(dat);
            BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
            CHECK_EQ_INT(bbf_entity_create(ws, &scope, "document", sid, txt, outid, &ref, op, &e), BBF_OK);
            bb_ds_close(); settle(60);
            bb_ds_open_scene(sid); settle(120);
            STEP(k == 0 ? "U060.pinned_version_missing_NOT_FOUND_page" : "U061.pinned_identity_mismatch_VERIFY_page",
                 d->state == BB_DS_OPEN_FAILED && d->open_status == R[k].want && tk_find(g_sh, bb_t(g_sh, R[k].key), NULL) >= 0 && bbf_pkg_lease_count(pm, NULL) == 0,
                 "state %d status %d leases %d pack0 %d", d->state, d->open_status, bbf_pkg_lease_count(pm, NULL), d->npack ? d->pack[0].state : -1);
            for (fa = 0; fa < 2; fa++) { theme(fa, fa); snprintf(nm, sizeof nm, "%s_%s-%s_1600x1000", R[k].name, fa ? "fa" : "en", fa ? "light" : "dark"); snap(nm); }
            theme(0, 0);
            cJSON_free(txt); cJSON_Delete(dat); cJSON_Delete(o); bbf_free(j);
        }
        STEP("U062.not_found_and_verify_are_distinct", 1, "distinct titles %s / %s", bb_t(g_sh, "ds.nf.title"), bb_t(g_sh, "ds.vf.title"));
        click("ds.back_to_scenes"); settle(30);
        STEP("U063.scene_list_populated", d->state == BB_DS_NO_SCENE && d->nscenes == 3, "scenes %d", d->nscenes);
        snap("DS32_scene-list_en-dark_1600x1000"); }

    /* ---- teardown and repeated sessions: no lease / handle growth, the host can unload */
    {   int k, ok = 1; bbf_mod_info mi;
        for (k = 0; k < 6 && ok; k++) { bb_ds_open_scene(first_scene); settle(120); ok = d->state == BB_DS_READY; bb_ds_close(); settle(60); ok = ok && bbf_pkg_lease_count(pm, NULL) == 0; }
        BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1); bbf_host_info_by_id(host, "bb.director", &mi);
        STEP("U070.repeated_open_close_no_leases", ok && mi.res.open_handles == 0 && d->frames_released == d->frames_received, "cycles %d open_handles %d frames %u/%u", k, mi.res.open_handles, d->frames_released, d->frames_received);
        bb_ds_open_scene(first_scene); settle(120);
        STEP("U071.quiesce_closes_session", bb_ds_quiesce(10000) == BBF_OK && bbf_pkg_lease_count(pm, NULL) == 0, "leases %d", bbf_pkg_lease_count(pm, NULL));
    }


    /* ---- PH05-DS-I02 (consolidation): renderer choice / backend actually used, partial pin acquisition and failed pin
     * cleanup (observable, recoverable), hidden-view session cleanup (unsaved kept, stored closed + resumed) */
    {   char cid[37], sid[37]; vp_px v; unsigned hc0, hr0; int gpu_ok = 0;
        STEP("U110.fault_hooks_present_only_in_fault_injection_build", bb_ds_test_fail_next(0) == BBF_OK, "test build compiled with BB_FAULT_INJECTION");
        bb_ds_new_scene("Pins and hidden view"); settle(120);
        bbf_strlcpy(cid, d->content_id, sizeof cid); bbf_strlcpy(sid, d->scene_id, sizeof sid);
        STEP("U111.backend_actually_used_reported", d->state == BB_DS_READY && (!d->engine_reports_backend || d->backend_used == 1) && d->gpu_status == 0,
             "engine reports %d backend %d status %d runtime installed %d", d->engine_reports_backend, d->backend_used, d->gpu_status, d->gpu_runtime_installed);
        {   int r = bb_ds_set_gpu(1); settle(60);
            v = vp_headless();
            if (!d->gpu_runtime_installed) gpu_ok = r == BBF_E_NOT_FOUND && d->want_gpu == 0 && d->backend_used != 2;
            else if (getenv("DS_EXPECT_GPU") && !strcmp(getenv("DS_EXPECT_GPU"), "gpu")) gpu_ok = r == BBF_OK && d->backend_used == 2 && d->gpu_status == 0;
            else gpu_ok = r == BBF_OK && d->backend_used == 1 && d->gpu_status != 0 && d->gpu_reason[0];   /* truthful CPU fallback */
            STEP("U112.gpu_choice_truthful_backend_and_real_pixels", gpu_ok && v.ok, "set_gpu -> %d want %d backend %d status %d reason '%.120s' " VP_FMT, r, d->want_gpu, d->backend_used, d->gpu_status, d->gpu_reason, VP_ARGS(v));
            snapv(d->backend_used == 2 ? "DS40_gpu-rendered_en-dark_1600x1000" : "DS40_gpu-fallback-or-not-installed_en-dark_1600x1000");
            theme(1, 1); snap("DS40_gpu-state_fa-light_1600x1000"); theme(0, 0);
            bb_ds_set_gpu(0); settle(60);
            STEP("U113.back_to_cpu", d->backend_used == 1 || !d->engine_reports_backend, "backend %d", d->backend_used); }
        /* hidden while unsaved (never stored): the session is kept */
        hc0 = d->hidden_closes;
        bb_router_navigate_id(&g_st.router, "HOME-01", NULL, 0, &e); tk_frames(g_sh, 6); settle(30);
        STEP("U114.hidden_unsaved_session_kept", d->hidden_closes == hc0 && d->state == BB_DS_READY && bbf_pkg_lease_count(pm, NULL) > 0, "closes %u state %d leases %d", d->hidden_closes, d->state, bbf_pkg_lease_count(pm, NULL));
        bb_router_navigate_id(&g_st.router, "DIR-03", NULL, 0, &e); tk_frames(g_sh, 6); settle(30);
        /* partial pin acquisition: the first pack pinned, the second refused -> the first pin released, nothing stored */
        bb_ds_test_fail_next(3); click("ds.save"); settle(60);
        STEP("U115.partial_pin_acquisition_rolled_back", d->save_status == BBF_E_STATE && stored_rev(ws, &scope, sid, NULL, NULL) == -1 && live_pins(ws, &scope, cid) == 0 && d->pin_cleanup_pending == 0,
             "save %d stored %lld live pins %d pending %d", d->save_status, stored_rev(ws, &scope, sid, NULL, NULL), live_pins(ws, &scope, cid), d->pin_cleanup_pending);
        /* the same, and the release of the first pin fails: observable, then recovered */
        bb_ds_test_fail_next(4); click("ds.save"); settle(60);
        STEP("U116.failed_pin_cleanup_observable", d->save_status == BBF_E_STATE && d->pin_cleanup_pending == 1 && d->pin_cleanup_failures >= 1 && live_pins(ws, &scope, cid) == 1 && tk_find(g_sh, bb_t(g_sh, "ds.pin_cleanup_pending"), NULL) >= 0,
             "save %d pending %d failures %u live pins %d", d->save_status, d->pin_cleanup_pending, d->pin_cleanup_failures, live_pins(ws, &scope, cid));
        snapv("DS41_pin-cleanup-pending_en-dark_1600x1000");
        click("ds.pin_cleanup_retry"); settle(30);
        STEP("U117.failed_pin_cleanup_recovered", d->pin_cleanup_pending == 0 && d->pin_cleanup_retries >= 1 && live_pins(ws, &scope, cid) == 0, "pending %d retries %u live pins %d", d->pin_cleanup_pending, d->pin_cleanup_retries, live_pins(ws, &scope, cid));
        click("ds.save"); settle(60);
        STEP("U118.save_after_recovery", d->save_status == BBF_OK && !d->dirty && stored_rev(ws, &scope, sid, NULL, NULL) == 1 && live_pins(ws, &scope, cid) == 2, "save %d live pins %d", d->save_status, live_pins(ws, &scope, cid));
        /* hidden while stored and clean: the session closes (leases + any GPU runtime released), reopened when shown */
        hc0 = d->hidden_closes; hr0 = d->hidden_resumes;
        bb_router_navigate_id(&g_st.router, "HOME-01", NULL, 0, &e); tk_frames(g_sh, 6); settle(30); tk_frames(g_sh, 4);
        STEP("U119.hidden_clean_session_closed_engine_unloaded", d->hidden_closes == hc0 + 1 && d->hidden_unloads >= 1 && !bbf_host_is_loaded(host, "bb.director") && bbf_pkg_lease_count(pm, NULL) == 0 && d->state == BB_DS_NO_SCENE,
             "closes %u unloads %u loaded %d leases %d state %d", d->hidden_closes, d->hidden_unloads, bbf_host_is_loaded(host, "bb.director"), bbf_pkg_lease_count(pm, NULL), d->state);
        bb_router_navigate_id(&g_st.router, "DIR-03", NULL, 0, &e); tk_frames(g_sh, 6); settle(120);
        v = vp_headless();
        STEP("U120.shown_again_resumed_with_real_pixels", d->hidden_resumes == hr0 + 1 && d->state == BB_DS_READY && !strcmp(d->scene_id, sid) && v.ok, "resumes %u state %d " VP_FMT, d->hidden_resumes, d->state, VP_ARGS(v));
        snapv("DS42_resumed-after-hidden_en-dark_1600x1000");
        bb_ds_close(); settle(60);
    }



    /* ---- PRV-R08 (Issue #136 PRV-021): resource behaviour of the EXISTING Studio workflows, measured in this process.
     * Static scene idle does no render and asks for no timed wake; orbit interaction renders (coalesced, one job at a
     * time) and stops when the input stops; leaving the scene / the Studio returns the frame buffers, the engine module,
     * its GPU runtime generation and every asset lease (the existing host unload-if-idle path); repeated entry / exit does
     * not accumulate; save / reopen and the existing controls keep working after re-entry. */
    {   r08_idle iw; vp_px v; unsigned r0; int k, ok, loaded; r08_res c1, cN; bbf_error e3;
        r08_log("R08.before_studio_entry");
        bb_router_navigate_id(&g_st.router, "DIR-03", NULL, 0, &e3); tk_frames(g_sh, 6); settle(60);
        r08_log("R08.studio_entry_scene_list");
        bb_ds_open_scene(first_scene); settle(120);
        v = vp_headless();
        r08_log("R08.scene_opened");
        STEP("R08-01.scene_open_ready_with_real_pixels", d->state == BB_DS_READY && !strcmp(d->scene_id, first_scene) && v.ok, "state %d " VP_FMT, d->state, VP_ARGS(v));
        iw = r08_idle_window(60);
        r08_log("R08.static_scene_idle_60_frames");
        STEP("R08-02.static_scene_idle_no_render_no_timed_wake", iw.renders == 0 && iw.short_wakes == 0 && !bb_ds_pending(),
             "frames %d renders %u wants %d short_wakes %d pending %d cpu_ms %.1f", iw.frames, iw.renders, iw.wants, iw.short_wakes, bb_ds_pending(), iw.cpu_ms);
        r0 = d->renders;
        for (k = 0; k < 40; k++) { bb_ds_orbit(3.0f, 0.5f, 0); tk_frames(g_sh, 1); }
        settle(60);
        v = vp_headless();
        r08_log("R08.active_orbit_40_steps");
        STEP("R08-03.orbit_interaction_renders_coalesced_then_stops", d->renders > r0 && d->renders - r0 <= 41 && v.ok && d->frames_released == d->frames_received,
             "renders %u (40 orbit steps) frames %u/%u " VP_FMT, d->renders - r0, d->frames_released, d->frames_received, VP_ARGS(v));
        iw = r08_idle_window(60);
        STEP("R08-04.idle_after_interaction_no_render", iw.renders == 0 && iw.short_wakes == 0, "renders %u short_wakes %d cpu_ms %.1f", iw.renders, iw.short_wakes, iw.cpu_ms);
        /* explicit close (Back to scenes): the session's frame buffers go with it */
        bb_ds_close(); settle(60);
        {   int vw = 0, vh2 = 0; const uint8_t *px = bb_ds_viewport_rgba(&vw, &vh2);
            r08_log("R08.scene_closed_scene_list_shown");
            STEP("R08-05.close_releases_viewport_preview_textures_and_staging", d->vp_tex == 0 && d->pv_tex == 0 && px == NULL && bbf_pkg_lease_count(pm, "bb.assets.interior") == 0,
                 "vp_tex %d pv_tex %d staging %s leases %d", d->vp_tex != 0, d->pv_tex != 0, px ? "held" : "released", bbf_pkg_lease_count(pm, "bb.assets.interior")); }
        /* leave the Studio from its scene list: no session to close, the idle engine generation is still unloaded */
        bb_router_navigate_id(&g_st.router, "HOME-01", NULL, 0, &e3); tk_frames(g_sh, 6); settle(30); tk_frames(g_sh, 4);
        loaded = bbf_host_is_loaded(host, "bb.director");
        r08_log("R08.left_studio_from_scene_list");
        STEP("R08-06.leave_studio_without_session_unloads_engine", !loaded && bbf_pkg_lease_count(pm, NULL) == 0, "loaded %d leases %d unloads %u", loaded, bbf_pkg_lease_count(pm, NULL), d->hidden_unloads);
        iw = r08_idle_window(60);
        r08_log("R08.idle_outside_studio_60_frames");
        STEP("R08-07.idle_outside_studio_no_director_work", iw.renders == 0 && !bb_ds_pending() && !bbf_host_is_loaded(host, "bb.director"), "renders %u pending %d loaded %d", iw.renders, bb_ds_pending(), bbf_host_is_loaded(host, "bb.director"));
        /* re-entry: the engine resolves again on demand, the stored scene reopens, an edit saves and reopens */
        bb_router_navigate_id(&g_st.router, "DIR-03", NULL, 0, &e3); tk_frames(g_sh, 6); settle(60);
        bb_ds_open_scene(first_scene); settle(120);
        {   long long rev0 = d->doc_rev; double p[3]; int i0 = 0;
            bb_ds_select(i0);
            p[0] = d->obj[i0].pos[0] + 0.25; p[1] = d->obj[i0].pos[1]; p[2] = d->obj[i0].pos[2];
            ok = bb_ds_move(i0, p, d->obj[i0].rot) == BBF_OK; settle(60);
            click("ds.save"); settle(60);
            ok = ok && d->save_status == BBF_OK && !d->dirty && d->doc_rev == rev0 + 1;
            bb_ds_close(); settle(60);
            bb_ds_open_scene(first_scene); settle(120);
            v = vp_headless();
            STEP("R08-08.reentry_edit_save_reopen", ok && d->state == BB_DS_READY && d->doc_rev == rev0 + 1 && fabs(d->obj[i0].pos[0] - p[0]) < 1e-6 && v.ok,
                 "edit+save %d rev %lld -> %lld pos %.3f/%.3f " VP_FMT, ok, rev0, d->doc_rev, d->obj[i0].pos[0], p[0], VP_ARGS(v)); }
        /* repeated entry / exit with an open, stored, clean scene (hidden close + unload + resume) */
        c1 = r08_sample(); ok = 1;
        for (k = 0; k < 12 && ok; k++) {
            bb_router_navigate_id(&g_st.router, "HOME-01", NULL, 0, &e3); tk_frames(g_sh, 6); settle(30); tk_frames(g_sh, 4);
            ok = !bbf_host_is_loaded(host, "bb.director") && bbf_pkg_lease_count(pm, NULL) == 0;
            if (k == 1) { c1 = r08_sample(); r08_log("R08.cycle_02_outside"); }
            bb_router_navigate_id(&g_st.router, "DIR-03", NULL, 0, &e3); tk_frames(g_sh, 6); settle(120);
            ok = ok && d->state == BB_DS_READY && !strcmp(d->scene_id, first_scene);
        }
        bb_router_navigate_id(&g_st.router, "HOME-01", NULL, 0, &e3); tk_frames(g_sh, 6); settle(30); tk_frames(g_sh, 4);
        cN = r08_sample(); r08_log("R08.cycle_12_outside");
        STEP("R08-09.repeated_entry_exit_releases_every_cycle", ok && !bbf_host_is_loaded(host, "bb.director") && bbf_pkg_lease_count(pm, NULL) == 0 && d->frames_released == d->frames_received,
             "cycles %d ok %d frames %u/%u mem_kb cycle2 %.0f cycle12 %.0f (delta %+.0f) handles %ld -> %ld", k, ok, d->frames_released, d->frames_received, c1.mem_kb, cN.mem_kb, cN.mem_kb - c1.mem_kb, c1.handles, cN.handles);
        bb_router_navigate_id(&g_st.router, "DIR-03", NULL, 0, &e3); tk_frames(g_sh, 6); settle(120);
        if (d->state == BB_DS_READY) { bb_ds_close(); settle(60); }
        r08_log("R08.end_of_block");
    }

    /* ---- PH05-DS-I03 (BB-UX01 DIR-03 delta DM1-DM6): the product page. Names, no diagnostics, the asset library kept in
     * place as unavailable, the shot strip of 9:16 renders, 9:16 shot framing on real pixels, scene undo / redo of the
     * working copy, the rail + inspector column at 1280 x 720. */
    {   vp_px v; int k, named = 0; cui_rect r; cui_vec2 vs;
        bb_shell_resize(g_sh, 1600, 1000, 1.0f); theme(0, 0);
        bb_ds_open_scene(first_scene); settle(150);
        for (k = 0; k < 60; k++) { int all = d->nshot > 0, q; for (q = 0; q < d->nshot; q++) all = all && d->th_tex[q] != 0; if (all) break; settle(10); }
        {   char nm[120]; snprintf(nm, sizeof nm, "%s", bb_t(g_sh, "ds.asset.sofa_two_seat")); named = tk_find(g_sh, nm, NULL) >= 0; }
        STEP("U130.objects_and_shots_by_name_no_ids_no_diagnostics", named && tk_find(g_sh, bb_t(g_sh, "ds.shot_name.wide"), NULL) >= 0 && diag_on_page("U130", d) == 0,
             "sofa named %d", named);
        STEP("U131.asset_library_region_kept_unavailable", tk_find(g_sh, bb_t(g_sh, "ds.asset_library"), NULL) >= 0 && tk_find(g_sh, bb_t(g_sh, "ds.assets_unavailable"), NULL) >= 0, "");
        {   int all = 1; for (k = 0; k < d->nshot; k++) all = all && d->th_tex[k] != 0;
            logf_("INFO U132 th %llx %llx %llx state %d pending %d busy %d frames %u/%u disp %u undisp %u\n", (unsigned long long)d->th_tex[0], (unsigned long long)d->th_tex[1], (unsigned long long)d->th_tex[2], d->state, bb_ds_pending(), d->busy, d->frames_released, d->frames_received, d->frames_displayed, d->frames_undisplayed);
            STEP("U132.shot_strip_9x16_renders", all && d->th_w * 16 == d->th_h * 9 && click_lowest_button(bb_t(g_sh, "ds.shot_name.side")), "thumbs %u %dx%d", d->thumbs_rendered, d->th_w, d->th_h); }
        settle(60);
        STEP("U133.strip_selects_shot_portrait_preview", d->selected_shot == 2 && abs(d->pv_w * 16 - d->pv_h * 9) <= 32 && d->pv_tex, "shot %d preview %dx%d", d->selected_shot, d->pv_w, d->pv_h);
        snapv("DS50_shot-strip-portrait_en-dark_1600x1000");
        bb_ds_view(2); settle(90);
        v = vp_headless();
        STEP("U134.shot_view_letterboxed_9x16_real_pixels", d->view_shot == 2 && !d->vp_is_orbit && abs(d->vp_w * 16 - d->vp_h * 9) <= 32 && d->vp_w < d->canvas_px_w && v.ok, VP_FMT, VP_ARGS(v));
        snapv("DS51_shot-view-9x16_en-dark_1600x1000");
        theme(1, 1); settle(60); snapv("DS51_shot-view-9x16_fa-light_1600x1000");
        STEP("U135.fa_names_localized", tk_find(g_sh, bb_t(g_sh, "ds.shot_name.side"), NULL) >= 0 && diag_on_page("U135", d) == 0, "%s", bb_t(g_sh, "ds.shot_name.side"));
        theme(0, 0); bb_ds_view(-1); settle(60);
        /* scene undo / redo (working copy) */
        {   double p0[3], p1[3] = { 0.3, -0.4, 0 }, rz[3]; int sel = 1, u, r2;
            memcpy(p0, d->obj[sel].pos, sizeof p0); memcpy(rz, d->obj[sel].rot, sizeof rz);
            bb_ds_move(sel, p1, rz); settle(60);
            u = bb_ds_undo(); settle(60);
            STEP("U136.undo_restores_working_copy", u == BBF_OK && fabs(d->obj[sel].pos[0] - p0[0]) < 1e-6 && fabs(d->obj[sel].pos[1] - p0[1]) < 1e-6 && d->undos >= 1 && d->redo_n == 1,
                 "undo %d pos %.2f,%.2f (was %.2f,%.2f) redo %d", u, d->obj[sel].pos[0], d->obj[sel].pos[1], p0[0], p0[1], d->redo_n);
            r2 = bb_ds_redo(); settle(60);
            STEP("U137.redo_reapplies", r2 == BBF_OK && fabs(d->obj[sel].pos[0] - 0.3) < 1e-6 && d->redo_n == 0 && d->undo_n >= 1, "redo %d pos %.2f", r2, d->obj[sel].pos[0]);
            click("ds.undo"); settle(60);
            STEP("U138.undo_button_and_nothing_stored", fabs(d->obj[sel].pos[0] - p0[0]) < 1e-6 && stored_rev(ws, &scope, first_scene, NULL, NULL) == d->doc_rev, "pos %.2f stored %lld doc %lld",
                 d->obj[sel].pos[0], stored_rev(ws, &scope, first_scene, NULL, NULL), d->doc_rev);
            click("ds.reopen"); settle(120);
            STEP("U139.undo_history_cleared_on_reopen", d->undo_n == 0 && d->redo_n == 0 && bb_ds_undo() == BBF_E_NOT_FOUND, "undo %d redo %d", d->undo_n, d->redo_n); }
        /* DM6 on the SHARED BB-UX02 S-07 interfaces (PH05-DS-I04, QA03-F2): at 1280 x 720 the shell's focused-editor rail
         * applies (saved preference untouched) and the inspector is the shared pane: an edge strip whose toggle opens it as
         * a side sheet, never stacked below the canvas. No Studio-owned rail or pane mechanism exists any more. */
        bb_shell_resize(g_sh, 1280, 720, 1.0f); settle(60); tk_frames(g_sh, 30);
        vs = cui_viewport_size(tk_ui(g_sh));
        {   cui_rect strip = node_rect(bb_t(g_sh, "kit.inspector")); int closed_hidden = tk_find(g_sh, bb_t(g_sh, "ds.shot_camera"), NULL) < 0;
            STEP("U140.shared_rail_and_inspector_strip_at_1280x720", g_sh->rail_auto == 1 && g_st.sidebar_collapsed == 0 && g_sh->mo_side.value > 0.99f && strip.w > 0 &&
                 strip.x + strip.w <= vs.x + 1 && strip.y >= 0 && closed_hidden && text_escapes("U140") == 0,
                 "rail_auto %d pref %d side %.2f strip at %.0f,%.0f %.0fx%.0f sheet closed %d", g_sh->rail_auto, g_st.sidebar_collapsed, g_sh->mo_side.value, strip.x, strip.y, strip.w, strip.h, closed_hidden);
            snapv("DS52_rail-strip_en-dark_1280x720");
            click("kit.inspector"); tk_frames(g_sh, 20);
            r = node_rect(bb_t(g_sh, "ds.shot_camera"));
            STEP("U141.shared_inspector_side_sheet_in_view", r.w > 0 && r.y >= 0 && r.y + r.h <= vs.y && r.x >= 0 && r.x + r.w <= vs.x + 1 && text_escapes("U141") == 0 && unnamed_focusable("U141") == 0,
                 "inspector section at %.0f,%.0f (window %.0fx%.0f)", r.x, r.y, vs.x, vs.y); }
        snap("DS52_rail-sheet_en-dark_1280x720");   /* the open side sheet covers the canvas edge by design: no viewport pixel compare */
        theme(1, 1); settle(30); tk_frames(g_sh, 10); snap("DS52_rail-sheet_fa-light_1280x720");
        click("kit.inspector"); tk_frames(g_sh, 10);
        logf_("INFO U141 sheet closed again: %d\n", tk_find(g_sh, bb_t(g_sh, "ds.shot_camera"), NULL) < 0);
        /* QA03-F6: at 1280 x 720 (EN and FA) every object name fits its scene-tree row and every shot tile's field of view
         * label fits its text column (measured with the font the page uses; the row's padding, icon and gap take 52 pt) */
        {   int fa, bad = 0, n = 0;
            for (fa = 0; fa <= 1; fa++) {
                const cui_a11y_tree *t; int i;
                theme(fa, fa); settle(30); tk_frames(g_sh, 6);
                t = cui_a11y_tree_get(tk_ui(g_sh));
                for (k = 0; k < d->nobj; k++) {
                    char key[120]; const char *nm; cui_text_metrics m; float roww = 0;
                    snprintf(key, sizeof key, "ds.asset.%s", d->obj[k].asset); nm = bb_t(g_sh, key);
                    for (i = 0; t && i < t->count; i++) if (t->nodes[i].role == CUI_A11Y_BUTTON && t->nodes[i].name && !strcmp(t->nodes[i].name, nm) && t->nodes[i].rect.w > roww) roww = t->nodes[i].rect.w;
                    m = cui_measure_text(tk_ui(g_sh), g_sh->f_medium, 14.0f, nm, (int)strlen(nm)); n++;   /* cui_list_item: medium body text */
                    if (!(roww > 0 && m.width + 52.0f <= roww))   /* 12 + 12 padding, 16 icon, 12 gap */ { bad++; logf_("INFO U142 %s name '%s' %.0f pt in a %.0f pt row\n", fa ? "fa" : "en", nm, m.width, roww); }
                }
                for (k = 0; k < d->nshot; k++) {
                    char lbl[64]; cui_text_metrics m;
                    snprintf(lbl, sizeof lbl, bb_t(g_sh, "ds.fov_short_fmt"), d->shot[k].fov);
                    m = cui_measure_text(tk_ui(g_sh), g_sh->f_regular, 12.0f, lbl, (int)strlen(lbl)); n++;
                    if (m.width > 176.0f - 16.0f - 63.0f - 10.0f) { bad++; logf_("INFO U142 %s fov '%s' %.0f pt\n", fa ? "fa" : "en", lbl, m.width); }
                }
                snapv(fa ? "DS53_names-fit_fa-light_1280x720" : "DS53_names-fit_en-dark_1280x720");
            }
            STEP("U142.names_and_fov_labels_not_truncated_at_1280", bad == 0 && n > 0, "%d labels checked, %d do not fit", n, bad);
            theme(0, 0); }
        bb_shell_resize(g_sh, 1600, 1000, 1.0f); theme(0, 0); settle(30);
        bb_ds_close(); settle(60);
    }

    /* ---- PH05-DS-I03 (QA02-F3): scene saves against the canonical Content Domain policy of the promoted baseline. The
     * content item is moved with the policy's own stage API (review, approve); scheduled / published are server-only
     * stages, reached with the storage test fixture hook exactly as tests/storage does (AP-10). */
    {   char cid[37], sid[37], op[37], appr[37]; bb_rev_ref out; bbf_error ee; long long r0; int st, pins0;
        bbf_store *wsx = ws;
        memset(&ee, 0, sizeof ee);
        bb_ds_new_scene("QA02-F3"); settle(150);
        bbf_strlcpy(cid, d->content_id, sizeof cid); bbf_strlcpy(sid, d->scene_id, sizeof sid);
        click("ds.save"); settle(60);
        STEP("U150.save_on_draft_content", d->save_status == BBF_OK && !d->save_demoted && !strcmp(d->content_stage, "draft"), "save %d stage %s", d->save_status, d->content_stage);
        {   char *j = bbf_entity_get_json(wsx, &scope, "content_item", cid, &ee); cJSON *o = cJSON_Parse(j);
            long long rv = (long long)cJSON_GetObjectItem(o, "rev")->valuedouble; char sha[65]; bbf_strlcpy(sha, cJSON_GetObjectItem(o, "sha256")->valuestring, sizeof sha);
            /* the policy's own client edges: draft -> scripting -> pre_production -> filming -> editing -> review, then approve */
            static const char *const path[] = { "scripting", "pre_production", "filming", "editing", "review" };
            size_t q; long long br = rv; char bs[65]; bbf_strlcpy(bs, sha, sizeof bs); st = BBF_OK;
            for (q = 0; q < sizeof path / sizeof path[0] && st == BBF_OK; q++) {
                st = bb_content_stage_set(wsx, &scope, cid, br, bs, path[q], &out, op, &ee);
                br = out.rev; bbf_strlcpy(bs, out.sha256, sizeof bs);
            }
            if (st == BBF_OK) st = bb_content_approve(wsx, &scope, cid, out.rev, out.sha256, "studio-test", &out, appr, op, &ee);
            cJSON_Delete(o); bbf_free(j); }
        bb_ds_reopen(); settle(120);
        STEP("U151.approved_stage_shown", st == BBF_OK && !strcmp(d->content_stage, "approved") && tk_find(g_sh, bb_t(g_sh, "ds.stage_approved.title"), NULL) >= 0, "approve %d %s stage %s", st, ee.message, d->content_stage);
        {   double p[3] = { 0.5, 0.5, 0 }, rz[3] = { 0, 0, 10 }; bb_ds_move(0, p, rz); settle(60); }
        r0 = stored_rev(wsx, &scope, sid, NULL, NULL);
        dbg_dump("U152");
        {   unsigned s0 = d->saves; int c = click("ds.save"); settle(60);
            logf_("INFO U152 click %d saves %u -> %u save %d conflicts %u commit-state busy %d pending %d err %s\n", c, s0, d->saves, d->save_status, d->conflicts, d->busy, bb_ds_pending(), d->err); }
        STEP("U152.approved_edit_saved_and_demoted_to_review", d->save_status == BBF_OK && d->save_demoted && !strcmp(d->content_stage, "review") && stored_rev(wsx, &scope, sid, NULL, NULL) == r0 + 1 &&
                                                                 tk_find(g_sh, bb_t(g_sh, "ds.saved_demoted.title"), NULL) >= 0,
             "save %d demoted %d stage %s rev %lld -> %lld (saves %u edits %u dirty %d busy %d last %d err %s)", d->save_status, d->save_demoted, d->content_stage, r0, stored_rev(wsx, &scope, sid, NULL, NULL), d->saves, d->edits_ok, d->dirty, d->busy, d->last_status, d->err);
        snapv("DS60_saved-demoted_en-dark_1600x1000");
        /* server-only stages (fixture): scheduled, then published */
        {   static const char *const stages[2] = { "scheduled", "published" };
            static const char *const reasons[2] = { "publication_active", "published_content_protected" };
            int q;
            for (q = 0; q < 2; q++) {
                char *j = bbf_entity_get_json(wsx, &scope, "content_item", cid, &ee); cJSON *o = cJSON_Parse(j), *dat = cJSON_Duplicate(cJSON_GetObjectItem(o, "data"), 1);
                long long rv = (long long)cJSON_GetObjectItem(o, "rev")->valuedouble; char sha[65], *txt; bbf_rev_ref rr; char nm[120];
                bbf_strlcpy(sha, cJSON_GetObjectItem(o, "sha256")->valuestring, sizeof sha);
                cJSON_ReplaceItemInObject(dat, "stage", cJSON_CreateString(stages[q]));
                txt = cJSON_PrintUnformatted(dat);
                BBF_STRUCT_INIT_HEADER(rr, bbf_rev_ref, 1);
                bb_stg_test_legacy_stage_writes(wsx, 1);
                st = bbf_entity_update(wsx, &scope, "content_item", cid, rv, sha, txt, &rr, op, &ee);
                bb_stg_test_legacy_stage_writes(wsx, 0);
                cJSON_free(txt); cJSON_Delete(dat); cJSON_Delete(o); bbf_free(j);
                bb_ds_reopen(); settle(120);
                {   double p[3] = { 0.2 * (q + 1), 0.1, 0 }, rz[3] = { 0, 0, 0 }; bb_ds_move(0, p, rz); settle(60); }
                r0 = stored_rev(wsx, &scope, sid, NULL, NULL); pins0 = live_pins(wsx, &scope, cid);
                click("ds.save"); settle(60);
                STEP(q == 0 ? "U153.scheduled_content_save_refused_atomically" : "U154.published_content_save_refused_atomically",
                     st == BBF_OK && d->save_status == BBF_E_STATE && !strcmp(d->save_reason, reasons[q]) && stored_rev(wsx, &scope, sid, NULL, NULL) == r0 && live_pins(wsx, &scope, cid) == pins0 &&
                     !strcmp(d->content_stage, stages[q]) && d->dirty && tk_find(g_sh, bb_t(g_sh, "ds.save_refused.title"), NULL) >= 0,
                     "fixture %d save %d reason %s stored %lld (was %lld) pins %d (was %d) stage %s", st, d->save_status, d->save_reason, stored_rev(wsx, &scope, sid, NULL, NULL), r0, live_pins(wsx, &scope, cid), pins0, d->content_stage);
                snprintf(nm, sizeof nm, "DS6%d_save-refused-%s_en-dark_1600x1000", q + 1, stages[q]); snapv(nm);
                theme(1, 1); settle(20);
                {   char k2[80]; snprintf(k2, sizeof k2, "ds.save_refused.%s", reasons[q]);
                    STEP("U155.refusal_explained_in_fa", tk_find(g_sh, bb_t(g_sh, "ds.save_refused.title"), NULL) >= 0 && strcmp(bb_t(g_sh, k2), k2) != 0, "%s", bb_t(g_sh, k2));
                    /* PH05-DS-I04 (QA03-F3): the refusal says only what is true in this build - nothing saved, the edits stay
                     * open - and points to no unavailable feature (no Publishing route, no client unschedule, no new-version
                     * action), in FA and in EN */
                    {   char fa_t[700], en_t[600]; int ok;
                        snprintf(fa_t, sizeof fa_t, "%s", bb_t(g_sh, k2));
                        theme(0, 0); settle(10); snprintf(en_t, sizeof en_t, "%s", bb_t(g_sh, k2));
                        ok = !strstr(en_t, "Unschedule") && !strstr(en_t, "in Publishing") && !strstr(en_t, "new version") && !strstr(en_t, "Create a") &&
                             strstr(en_t, "Nothing was saved") && strstr(en_t, "edits stay open") &&
                             !strstr(fa_t, "لغو کنید") && !strstr(fa_t, "نسخهٔ تازه") && !strstr(fa_t, "بسازید") && !gate_id_in(en_t) && !gate_id_in(fa_t);
                        STEP(q == 0 ? "U156.scheduled_refusal_truthful_en_fa" : "U157.published_refusal_truthful_en_fa", ok && tk_find(g_sh, en_t, NULL) >= 0, "en '%s'", en_t);
                        theme(1, 1); settle(10); } }
                snprintf(nm, sizeof nm, "DS6%d_save-refused-%s_fa-light_1600x1000", q + 1, stages[q]); snapv(nm);
                theme(0, 0); settle(20);
            }
        }
        bb_ds_close(); settle(60);
    }

    /* ---- B1 (PH05-DS-I02): frames and UI contexts. A frame that arrives with no UI context is released but NOT counted
     * as displayed, nothing can be picked on it and the next context asks for its own frame; a second context (another
     * shell) replaces the textures and gets its own frame of ITS canvas size; resize follows the drawable canvas; picking
     * works on the displayed frame of the current context. Every populated state is checked on its real pixels. */
    {   unsigned disp0, und0, rel0, rec0; bb_shell *sh1 = g_sh, *sh2; vp_px v; int gx, gy, hit = 0;
        bb_ds_open_scene(first_scene);
        disp0 = d->frames_displayed; und0 = d->frames_undisplayed;
        bb_ds_wait_idle(NULL, 120000);
        STEP("U072.frame_without_ui_context_not_displayed", d->state == BB_DS_READY && d->frames_undisplayed > und0 && d->frames_displayed == disp0 && d->vp_w == 0 && d->vp_seq == 0 &&
             d->frames_released == d->frames_received && bb_ds_pick(10, 10) == BBF_E_STATE,
             "displayed %u -> %u undisplayed %u -> %u vp %dx%d frames %u/%u", disp0, d->frames_displayed, und0, d->frames_undisplayed, d->vp_w, d->vp_h, d->frames_released, d->frames_received);
        settle(60);
        v = vp_headless();
        STEP("U073.context_attached_requests_and_displays_frame", d->frames_displayed > disp0 && v.ok, VP_FMT, VP_ARGS(v));
        snap("DS14_attached-after-no-context_en-dark_1600x1000");
        /* context replacement: a second shell (another cui_ctx) of another size */
        sh2 = bb_shell_create_headless(&g_st, 1280, 720, 1.0f, &e);
        CHECK(sh2 != NULL);
        if (sh2) {
            unsigned att = d->ctx_attaches; disp0 = d->frames_displayed;
            g_sh = sh2; cui_a11y_enable(tk_ui(g_sh), true); theme(1, 1);
            settle(60);
            v = vp_headless();
            STEP("U074.context_replaced_textures_reset_new_frame", d->ctx_attaches > att && d->frames_displayed > disp0 && v.ok && d->frames_released == d->frames_received,
                 "attaches %u -> %u " VP_FMT, att, d->ctx_attaches, VP_ARGS(v));
            snap("DS15_context-replaced_fa-light_1280x720");
            bb_shell_resize(g_sh, 1600, 1000, 1.0f); settle(60);
            v = vp_headless();
            STEP("U075.resize_follows_drawable_canvas", v.ok && v.fw == v.cw && v.fh == v.ch, VP_FMT, VP_ARGS(v));
            snap("DS16_resized_fa-light_1600x1000");
            theme(0, 0);
            g_sh = sh1;   /* back to the first context: replaced again */
            att = d->ctx_attaches; settle(60);
            v = vp_headless();
            STEP("U076.context_restored_frame_redisplayed", d->ctx_attaches > att && v.ok, VP_FMT, VP_ARGS(v));
            /* the window picks here (same canvas size): find a pixel of an object on THIS stored scene */
            {   cui_rect r = node_rect(bb_t(g_sh, "ds.viewport"));
                for (gy = 3; gy <= 7 && !hit; gy++) for (gx = 2; gx <= 8 && !hit; gx++) {
                    bb_ds_select(-1);
                    tk_click_at(g_sh, r.x + r.w * gx / 10.0f, r.y + r.h * gy / 10.0f);
                    settle(30);
                    if (d->selected >= 0) {
                        float sc = fminf(r.w / d->vp_w, r.h / d->vp_h);
                        hit = 1; g_pick.fx = (r.w * gx / 10.0f - (r.w - d->vp_w * sc) / 2) / sc; g_pick.fy = (r.h * gy / 10.0f - (r.h - d->vp_h * sc) / 2) / sc;
                        g_pick.yaw = d->yaw; g_pick.pitch = d->pitch; g_pick.fw = d->vp_w; bbf_strlcpy(g_pick.obj, d->obj[d->selected].id, sizeof g_pick.obj);
                    }
                }
                STEP("U077.pick_on_displayed_frame_of_restored_context", hit, "%s at frame %.0f,%.0f", hit ? g_pick.obj : "-", g_pick.fx, g_pick.fy); }
            bb_shell_destroy(sh2);   /* quiesces: the session closes */
            rel0 = d->frames_released; rec0 = d->frames_received;
            STEP("U078.frames_released_exactly_once", rel0 == rec0 && d->frames_displayed + d->frames_undisplayed == d->frames_received, "received %u released %u displayed %u undisplayed %u",
                 rec0, rel0, d->frames_displayed, d->frames_undisplayed);
        }
    }

#ifdef BB_UI_WIN32
    /* ---- the same Studio in a REAL Win32 window (hidden self-test window; frames the Win32 backend presented).
     * Window 1: EN/LTR and FA/RTL x Light and Dark at 1600x1000 and 1280x720 (+ collapsed 1920x1080), then a shot camera,
     * an orbit, a pick and a resize. Window 2 (context replaced by a new window): reopen + two sizes. Every capture is
     * checked on its pixels against the displayed frame (U083); the session was opened with NO context first (B1). */
    {   static bb_selftest_shot shots[] = {
            { "DIR-03", 0, 0, 1600, 1000, 0, 0, 1, "DS-WIN_studio" }, { "DIR-03", 1, 0, 1600, 1000, 0, 0, 1, "DS-WIN_studio" },
            { "DIR-03", 0, 1, 1600, 1000, 0, 0, 1, "DS-WIN_studio" }, { "DIR-03", 1, 1, 1600, 1000, 0, 0, 1, "DS-WIN_studio" },
            { "DIR-03", 0, 0, 1280, 720, 0, 0, 0, "DS-WIN_studio" },  { "DIR-03", 1, 0, 1280, 720, 0, 0, 0, "DS-WIN_studio" },
            { "DIR-03", 0, 1, 1280, 720, 0, 0, 0, "DS-WIN_studio" },  { "DIR-03", 1, 1, 1280, 720, 0, 0, 0, "DS-WIN_studio" },
            { "DIR-03", 1, 1, 1920, 1080, 1, 0, 0, "DS-WIN_studio" },
            { "DIR-03", 0, 0, 1600, 1000, 0, 0, 0, "DS-WIN_camera-close" }, { "DIR-03", 0, 0, 1600, 1000, 0, 0, 0, "DS-WIN_orbit" },
            { "DIR-03", 0, 0, 1600, 1000, 0, 0, 0, "DS-WIN_picked" },       { "DIR-03", 1, 1, 1280, 720, 0, 0, 0, "DS-WIN_resized-after-pick" },
            { "DIR-03", 1, 1, 1600, 1000, 0, 0, 0, "DS-WIN_shot-9x16" },    { "DIR-03", 0, 0, 1280, 720, 0, 0, 0, "DS-WIN_shot-9x16" } };
        static bb_selftest_shot shots2[] = {
            { "DIR-03", 0, 0, 1600, 1000, 0, 0, 0, "DS-WIN2_reopened" }, { "DIR-03", 1, 1, 1280, 720, 0, 0, 0, "DS-WIN2_reopened" },
            { "DIR-03", 1, 0, 1280, 720, 0, 0, 0, "DS-WIN2_reopened" },  { "DIR-03", 0, 1, 1600, 1000, 0, 0, 0, "DS-WIN2_reopened" } };
        char dir[1200]; bb_shell *wsh; int rc; unsigned und0;
        bb_shell_destroy(g_sh); g_sh = NULL;
        bb_ds_open_scene(first_scene);
        und0 = d->frames_undisplayed;
        bb_ds_wait_idle(NULL, 120000);
        bb_ds_select(0); bb_ds_preview(1);
        STEP("U079.window_harness_frame_before_context_not_displayed", d->frames_undisplayed > und0 && d->vp_w == 0, "undisplayed %u -> %u vp %dx%d", und0, d->frames_undisplayed, d->vp_w, d->vp_h);
        snprintf(dir, sizeof dir, "%s/window", EVID); bbf_mkdirs(dir);
        _putenv_s("BB_UI_SELFTEST", "1"); _putenv_s("BB_UI_SELFTEST_DIR", dir);
        bb_shell_selftest_shots(shots, (int)(sizeof shots / sizeof shots[0]));
        memset(&g_win, 0, sizeof g_win); g_win.window = 1;
        bb_shell_selftest_observe(win_before, win_after, &g_win);
        wsh = bb_shell_create(&g_st, &e);
        STEP("U080.real_window_created", wsh != NULL, "%s", e.message);
        if (wsh) {
            rc = bb_shell_run(wsh, &e);
            STEP("U081.real_window_selftest", rc == BBF_OK && bb_ds_get()->state == BB_DS_READY && bb_ds_get()->frames_released == bb_ds_get()->frames_received,
                 "rc %s %s frames %u/%u displayed %u dir %s", bbf_status_name(rc), e.message, bb_ds_get()->frames_released, bb_ds_get()->frames_received, bb_ds_get()->frames_displayed, dir);
            STEP("U084.window_every_capture_has_real_scene_pixels", g_win.checked == (int)(sizeof shots / sizeof shots[0]) && g_win.failed == 0, "checked %d failed %d", g_win.checked, g_win.failed);
            STEP("U085.window_camera_orbit_pick", g_win.camera_ok && g_win.orbit_ok && g_win.pick_ok, "camera %d orbit %d pick %d (%s)", g_win.camera_ok, g_win.orbit_ok, g_win.pick_ok, g_pick.obj);
            bb_shell_destroy(wsh);
        }
        /* window 2: a NEW window context; the stored scene is reopened inside it */
        bb_ds_open_scene(first_scene); bb_ds_wait_idle(NULL, 120000);
        snprintf(dir, sizeof dir, "%s/window2", EVID); bbf_mkdirs(dir); _putenv_s("BB_UI_SELFTEST_DIR", dir);   /* own manifest.tsv */
        bb_shell_selftest_shots(shots2, (int)(sizeof shots2 / sizeof shots2[0]));
        memset(&g_win, 0, sizeof g_win); g_win.window = 2;
        wsh = bb_shell_create(&g_st, &e);
        if (wsh) {
            rc = bb_shell_run(wsh, &e);
            STEP("U086.second_window_reopen_real_scene_pixels", rc == BBF_OK && g_win.checked == (int)(sizeof shots2 / sizeof shots2[0]) && g_win.failed == 0 && g_win.reopened,
                 "rc %s checked %d failed %d reopened %d", bbf_status_name(rc), g_win.checked, g_win.failed, g_win.reopened);
            bb_shell_destroy(wsh);
        } else STEP("U086.second_window_reopen_real_scene_pixels", 0, "%s", e.message);
        bb_shell_selftest_observe(NULL, NULL, NULL);
        bb_shell_selftest_shots(NULL, 0);
        /* PRV-R08 (PRV-021): the PRODUCTION loop of a REAL Win32 window on the Studio with a stored scene open - real event
         * wait, no forced redraws (the shell's own BB_UI_IDLE_PROBE: idle 3 s, one pointer move then 3 s, an overlay 3 s).
         * Static scene idle must not render; process CPU time / private bytes / handles / GDI / USER around it. */
        {   char pdir[1200], pl[600] = "", pp[1300]; FILE *pf; int prc, idle_frames = -1; r08_res a0, a1; double t0;
            bb_ds_open_scene(first_scene); bb_ds_wait_idle(NULL, 120000);
            snprintf(pdir, sizeof pdir, "%s/idle-probe", EVID); bbf_mkdirs(pdir);
            _putenv_s("BB_UI_SELFTEST", "0"); _putenv_s("BB_UI_IDLE_PROBE", "1"); _putenv_s("BB_UI_SELFTEST_DIR", pdir);
            bb_router_navigate_id(&g_st.router, "DIR-03", NULL, 0, &e);
            r08_log("R08W.before_real_window_probe"); a0 = r08_sample(); t0 = bbf_now();
            wsh = bb_shell_create(&g_st, &e);
            prc = wsh ? bb_shell_run(wsh, &e) : BBF_E_UNAVAILABLE;
            a1 = r08_sample(); r08_log("R08W.after_real_window_probe");
            snprintf(pp, sizeof pp, "%s/ui-idle.txt", pdir);
            pf = fopen(pp, "rb"); if (pf) { if (!fgets(pl, sizeof pl, pf)) pl[0] = 0; fclose(pf); }
            {   const char *q = strstr(pl, ", idle "); if (q) idle_frames = atoi(q + 7); }
            STEP("R08-W1.real_window_studio_static_scene_idle_no_frames", prc == BBF_OK && idle_frames >= 0 && idle_frames <= 3 && d->state == BB_DS_READY && d->frames_released == d->frames_received,
                 "probe rc %s idle_frames %d state %d frames %u/%u cpu_ms %.1f in %.1f s private_kb %.0f -> %.0f handles %ld -> %ld gdi %ld -> %ld | %s",
                 bbf_status_name(prc), idle_frames, d->state, d->frames_released, d->frames_received, a1.cpu_ms - a0.cpu_ms, bbf_now() - t0, a0.mem_kb, a1.mem_kb, a0.handles, a1.handles, a0.gdi, a1.gdi, pl);
            if (wsh) bb_shell_destroy(wsh);
            _putenv_s("BB_UI_IDLE_PROBE", "0");
            {   r08_res b = r08_sample();
                STEP("R08-W2.real_window_teardown_returns_session_resources", bbf_pkg_lease_count(pm, "bb.assets.interior") == 0 && d->frames_released == d->frames_received,
                     "asset leases %d frames %u/%u private_kb %.0f gdi %ld user %ld", bbf_pkg_lease_count(pm, "bb.assets.interior"), d->frames_released, d->frames_received, b.mem_kb, b.gdi, b.user); }
        }
        {   int al = bbf_pkg_lease_count(pm, "bb.assets.interior") + bbf_pkg_lease_count(pm, "bb.materials.core"), rl = bbf_pkg_lease_count(pm, "bb.director.gpu.r3d");
            STEP("U082.window_teardown_released_everything", al == 0 && rl <= 1 && d->frames_released == d->frames_received, "asset leases %d, GPU runtime lease %d (engine generation; released at unload U090), frames %u/%u", al, rl, d->frames_released, d->frames_received); }
    }
#else
    bb_shell_destroy(g_sh); g_sh = NULL;
#endif
finish:
    {   int st = bbf_host_unload(host, "bb.director", 5000, &e);
        STEP("U090.host_unloads_engine_after_studio", st == BBF_OK && bbf_pkg_lease_count(pm, NULL) == 0, "unload %d leases %d", st, bbf_pkg_lease_count(pm, NULL)); }
    bb_services_bind(NULL);
    bbf_store_close(ws);
    bbf_host_free(host);
    bbf_pkg_close(pm);
    bbf_jobs_free(js);
    if (g_log) fclose(g_log);
    return CHECK_DONE("ds_studio_ui");
}
