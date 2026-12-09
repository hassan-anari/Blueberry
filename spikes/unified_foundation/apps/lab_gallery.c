/* Complex CUI component gallery: verifies that the interactions the product needs are technically achievable with
 * the pinned CUI (+ BB-CUI-001/002). Kanban and calendar operate on the canonical content items (no copies). */
#include "lab.h"
#include "bbf/bbf_tz.h"
#include "cJSON.h"
#include "sqlite3.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static const char *js(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : ""; }
static const char *COLS[5] = { "idea", "script", "shoot", "edit", "publish" };
static const char *COLS_FA[5] = { "ایده", "متن", "فیلم‌برداری", "تدوین", "انتشار" };

/* ---------------------------------------------------------------- Jalali (display only; storage stays UTC instants) */
void lab_jalali(int gy, int gm, int gd, int *jy, int *jm, int *jd) {
    static const int g_d_m[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    long gy2 = gm > 2 ? gy + 1 : gy, days; int y;
    days = 355666 + 365L * gy + (gy2 + 3) / 4 - (gy2 + 99) / 100 + (gy2 + 399) / 400 + gd + g_d_m[gm - 1];
    y = -1595 + 33 * (int)(days / 12053); days %= 12053;
    y += 4 * (int)(days / 1461); days %= 1461;
    if (days > 365) { y += (int)((days - 1) / 365); days = (days - 1) % 365; }
    *jy = y;
    if (days < 186) { *jm = 1 + (int)(days / 31); *jd = 1 + (int)(days % 31); }
    else { *jm = 7 + (int)((days - 186) / 30); *jd = 1 + (int)((days - 186) % 30); }
}
/* Calendar presentation boundary: stored times are UTC ms; display uses the zone from settings ("display_tz",
 * default Asia/Tehran) through bbf_tz (OS zone rules). An unknown zone falls back to UTC and the calendar says so. */
static char g_disp_tz[64] = "Asia/Tehran";
static int g_disp_fallback;
void lab_set_display_tz(const char *iana) {
    int off; g_disp_fallback = bbf_tz_utc_offset_min(iana && *iana ? iana : "Asia/Tehran", 0, &off) != 0;
    bbf_strlcpy(g_disp_tz, g_disp_fallback ? "UTC" : (iana && *iana ? iana : "Asia/Tehran"), sizeof g_disp_tz);
}
const char *lab_display_tz(int *fallback) { if (fallback) *fallback = g_disp_fallback; return g_disp_tz; }
static void utc_to_tehran_date(int64_t ms, int *y, int *m, int *d, int *hh, int *mi) {   /* name kept: now "display zone" */
    bbf_local_time lt;
    if (bbf_tz_to_local(g_disp_tz, ms, &lt)) bbf_tz_to_local("UTC", ms, &lt);
    *y = lt.year; *m = lt.month; *d = lt.day; *hh = lt.hour; *mi = lt.minute;
}

/* ---------------------------------------------------------------- text editing */
static void gal_text(lab *L) {
    cui_ctx *ui = L->ui; int f;
    cui_text(ui, lab_tr(L, "Persian (RTL) multiline - BB-CUI-001 shaping, caret by reading order, ZWNJ kept", "متن چندخطی فارسی (راست‌به‌چپ) - شکل‌دهی، مکان‌نما به ترتیب خواندن، نیم‌فاصله حفظ می‌شود"), .font = CUI_FONT_MEDIUM);
    cui_box(ui, .direction = CUI_DIRECTION_RTL, .width = CUI_FILL) { f = cui_textarea(ui, "rtl", L->rtl_text, sizeof L->rtl_text, .height = 130); (void)f; L->r_rtl = cui_last_rect(ui); }
    cui_text(ui, "English (LTR) region inside an RTL window", .font = CUI_FONT_MEDIUM);
    cui_box(ui, .direction = CUI_DIRECTION_LTR, .width = CUI_FILL) { cui_textarea(ui, "ltr", L->ltr_text, sizeof L->ltr_text, .height = 80); }
    cui_text(ui, lab_tr(L, "Mixed script, direction per paragraph (dir=auto)", "متن ترکیبی، جهت هر بند خودکار"), .font = CUI_FONT_MEDIUM);
    cui_box(ui, .direction = CUI_DIRECTION_AUTO, .width = CUI_FILL) { cui_textarea(ui, "mix", L->mixed_text, sizeof L->mixed_text, .height = 100); }
    cui_text(ui, lab_tr(L, "Structured rich-text runs (rendered from a run list, not markup)", "تکه‌های متن غنی ساخت‌یافته"), .font = CUI_FONT_MEDIUM);
    cui_box(ui, .direction = CUI_DIRECTION_RTL, .dir = CUI_ROW, .gap = 4, .wrap = true) {
        static const struct { const char *t; int bold; int accent; } runs[] = { { "این", 0, 0 }, { "قهوهٔ", 1, 0 }, { "دمی", 0, 1 }, { "با", 0, 0 }, { "Blueberry", 1, 1 }, { "ساخته شد.", 0, 0 } };
        unsigned i;
        for (i = 0; i < sizeof runs / sizeof runs[0]; i++)
            cui_text(ui, runs[i].t, .font = runs[i].bold ? CUI_FONT_DISPLAY : CUI_FONT_BODY, .color = runs[i].accent ? CUI_COLOR_ACCENT : CUI_COLOR_FOREGROUND, .size = 17);
    }
    cui_text(ui, lab_tr(L, "Keys: Ctrl+A/C/X/V, Ctrl+Z / Ctrl+Y, double-click selects a word, Ctrl+arrows move by word. IME: the candidate window is placed at the caret; inline composition is not drawn by CUI (see report).",
                       "کلیدها: Ctrl+A/C/X/V، Ctrl+Z / Ctrl+Y، دوبار کلیک برای انتخاب واژه. IME: پنجرهٔ پیشنهاد کنار مکان‌نما است؛ نمایش درون‌خطی ترکیب پشتیبانی نمی‌شود."), .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
}

/* ---------------------------------------------------------------- Kanban on canonical content items */
void lab_kanban_load(lab *L) {
    char *lj; cJSON *j, *e; int total = 0;
    L->kanban_n = 0;
    if (!L->app.ws) return;
    lj = bbf_content_list_json(L->app.ws, &L->app.scope, "", 0, 40, &total); j = cJSON_Parse(lj);
    cJSON_ArrayForEach(e, j) {
        int c; if (L->kanban_n >= 48) break;
        for (c = 0; c < 5; c++) if (!strcmp(js(e, "column"), COLS[c])) break;
        if (c == 5) c = 0;
        bbf_strlcpy(L->cards[L->kanban_n].id, js(e, "id"), 37); bbf_strlcpy(L->cards[L->kanban_n].title, js(e, "title"), 160);
        L->cards[L->kanban_n].col = c; L->cards[L->kanban_n].rank = cJSON_GetObjectItemCaseSensitive(e, "rank")->valuedouble;
        L->cards[L->kanban_n].rev = (int64_t)cJSON_GetObjectItemCaseSensitive(e, "rev")->valuedouble; L->kanban_n++;
    }
    cJSON_Delete(j); bbf_free(lj);
}
static int col_order(lab *L, int col, int *idx) { int n = 0, i, k; for (i = 0; i < L->kanban_n; i++) if (L->cards[i].col == col) idx[n++] = i;
    for (i = 1; i < n; i++) for (k = i; k > 0 && L->cards[idx[k]].rank < L->cards[idx[k - 1]].rank; k--) { int t = idx[k]; idx[k] = idx[k - 1]; idx[k - 1] = t; } return n; }
int lab_kanban_position(lab *L, int card) { int idx[48], n = col_order(L, L->cards[card].col, idx), i; for (i = 0; i < n; i++) if (idx[i] == card) return i; return -1; }
int lab_kanban_apply_move(lab *L, int card, int to_col, int to_index) {
    int idx[48], n, k = 0, i; double before, after, rank; bbf_error e; int64_t nr;
    n = col_order(L, to_col, idx);
    { int m = 0; for (i = 0; i < n; i++) if (idx[i] != card) idx[m++] = idx[i]; n = m; }
    if (to_index > n) to_index = n;
    before = to_index > 0 ? L->cards[idx[to_index - 1]].rank : (n ? L->cards[idx[0]].rank - 2 : 0);
    after = to_index < n ? L->cards[idx[to_index]].rank : before + 2;
    rank = (before + after) / 2;          /* fractional ranks: a move rewrites one row, never the whole column */
    if (L->kanban_undo_n < 32) { L->kanban_undo[L->kanban_undo_n].card = card; L->kanban_undo[L->kanban_undo_n].col = L->cards[card].col; L->kanban_undo[L->kanban_undo_n].rank = L->cards[card].rank; L->kanban_undo_n++; }
    if (bbf_content_move(L->app.ws, &L->app.scope, L->cards[card].id, L->cards[card].rev, COLS[to_col], rank, &nr, &e)) { lab_set_status(L, "%s", e.message); lab_kanban_load(L); return -1; }
    L->cards[card].col = to_col; L->cards[card].rank = rank; L->cards[card].rev = nr; (void)k;
    lab_set_status(L, "%s -> %s", L->cards[card].title, COLS[to_col]);
    return 0;
}
int lab_kanban_undo(lab *L) {
    bbf_error e; int64_t nr; int c;
    if (!L->kanban_undo_n) return -1;
    L->kanban_undo_n--; c = L->kanban_undo[L->kanban_undo_n].card;
    if (bbf_content_move(L->app.ws, &L->app.scope, L->cards[c].id, L->cards[c].rev, COLS[L->kanban_undo[L->kanban_undo_n].col], L->kanban_undo[L->kanban_undo_n].rank, &nr, &e)) return -1;
    L->cards[c].col = L->kanban_undo[L->kanban_undo_n].col; L->cards[c].rank = L->kanban_undo[L->kanban_undo_n].rank; L->cards[c].rev = nr;
    return 0;
}
static void gal_kanban(lab *L) {
    cui_ctx *ui = L->ui; int c, idx[48], n, k; cui_kanban_move mv;
    if (!L->kanban_n) lab_kanban_load(L);
    cui_row(ui, .gap = 8) {
        if (cui_button(ui, lab_tr(L, "Undo move", "بازگردانی جابجایی"), .icon = CUI_ICON_UNDO_2, .disabled = !L->kanban_undo_n) || (cui_key_pressed(ui, CUI_KEY_Z) && (cui_key_mods(ui) & CUI_MOD_CTRL))) lab_kanban_undo(L);
        cui_text(ui, lab_tr(L, "Cards are the content items themselves: moving one updates board_column/board_rank of that row.", "کارت‌ها خودِ موارد محتوا هستند؛ جابجایی فقط همان ردیف را به‌روز می‌کند."), .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
    }
    cui_kanban_begin(ui, "board");
    for (c = 0; c < 5; c++) {
        n = col_order(L, c, idx);
        cui_kanban_column_begin(ui, L->fa ? COLS_FA[c] : COLS[c], n, .dot = CUI_COLOR_SERIES(c), .width = 200);
        for (k = 0; k < n; k++) { cui_kanban_card_begin(ui, idx[k]); cui_text(ui, L->cards[idx[k]].title, .size = 13); cui_kanban_card_end(ui); L->r_cards[idx[k]] = cui_last_rect(ui); L->r_card_valid[idx[k]] = 1; }
        cui_kanban_column_end(ui); L->r_cols[c] = cui_last_rect(ui);
    }
    if (cui_kanban_end(ui, &mv)) { if (getenv("BBF_KB_DEBUG")) printf("kanban move card %d col %d->%d idx %d\n", mv.card, mv.from_column, mv.to_column, mv.to_index); L->last_move_card = mv.card; L->last_move_to_col = mv.to_column; L->last_move_to_index = mv.to_index; L->moves++; lab_kanban_apply_move(L, mv.card, mv.to_column, mv.to_index); }
}

/* ---------------------------------------------------------------- calendar */
void lab_calendar_load(lab *L) {
    sqlite3_stmt *st;
    L->jcal_n = 0; L->week_n = 0;
    if (!L->app.ws) return;
    sqlite3_prepare_v2((sqlite3 *)bbf_ws_sqlite(L->app.ws), "SELECT e.id, e.start_utc_ms, c.title, e.rev FROM calendar_entry e JOIN content_item c ON c.id=e.content_id"
                       " WHERE e.brand_id=? AND c.deleted_ms IS NULL ORDER BY e.start_utc_ms LIMIT 64", -1, &st, NULL);
    sqlite3_bind_text(st, 1, L->app.scope.brand_id, -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW && L->jcal_n < 64) {
        bbf_strlcpy(L->jcal[L->jcal_n].entry_id, (const char *)sqlite3_column_text(st, 0), 37);
        L->jcal[L->jcal_n].start_ms = sqlite3_column_int64(st, 1);
        bbf_strlcpy(L->jcal[L->jcal_n].title, (const char *)sqlite3_column_text(st, 2), 96);
        L->jcal[L->jcal_n].rev = sqlite3_column_int64(st, 3);
        L->jcal_n++;
    }
    sqlite3_finalize(st);
}
int lab_calendar_reschedule(lab *L, int i, int day_delta) {
    /* move by calendar days in the DISPLAY zone keeping the wall-clock time (correct across DST changes), store UTC */
    bbf_error e; int64_t s = L->jcal[i].start_ms + (int64_t)day_delta * 86400000LL; bbf_local_time lt;
    if (!bbf_tz_to_local(g_disp_tz, L->jcal[i].start_ms, &lt)) {
        int y, m, d;
        {   /* civil day arithmetic via a UTC noon anchor */
            int64_t anchor; bbf_local_time a;
            bbf_tz_from_local("UTC", lt.year, lt.month, lt.day, 12, 0, &anchor); anchor += (int64_t)day_delta * 86400000LL;
            bbf_tz_to_local("UTC", anchor, &a); y = a.year; m = a.month; d = a.day; }
        bbf_tz_from_local(g_disp_tz, y, m, d, lt.hour, lt.minute, &s);
    }
    if (bbf_calendar_move(L->app.ws, &L->app.scope, L->jcal[i].entry_id, L->jcal[i].rev, s, s + 3600000LL, &e)) { lab_set_status(L, "%s", e.message); lab_calendar_load(L); return -1; }
    L->jcal[i].start_ms = s; L->jcal[i].rev++;
    return 0;
}
typedef struct jgrid { lab *L; int jy, jm, first_wd, days; int64_t month0_ms; } jgrid;
static const char *JM[12] = { "فروردین", "اردیبهشت", "خرداد", "تیر", "مرداد", "شهریور", "مهر", "آبان", "آذر", "دی", "بهمن", "اسفند" };
static const char *JW[7] = { "ش", "ی", "د", "س", "چ", "پ", "ج" };   /* Saturday first, RTL */
static void jgrid_paint(cui_ctx *ui, cui_rect r, void *u) {
    jgrid *g = (jgrid *)u; lab *L = g->L; float cw = r.w / 7, ch = (r.h - 28) / 6; int d, i;
    for (i = 0; i < 7; i++) { cui_vec2 p = { r.x + r.w - (i + 1) * cw + cw / 2 - 6, r.y + 4 }; cui_draw_text(ui, CUI_FONT_MEDIUM, 13, p, CUI_COLOR_TEXT_SECONDARY, JW[i], -1); }
    for (d = 0; d < g->days; d++) {
        int cell = d + g->first_wd, col = cell % 7, row = cell / 7, shown = 0, extra = 0; char num[16], fa[16]; cui_rect c;
        c.x = r.x + r.w - (col + 1) * cw + 2; c.y = r.y + 28 + row * ch + 2; c.w = cw - 4; c.h = ch - 4;
        cui_draw_rect_border(ui, c, CUI_CORNERS(6), CUI_COLOR_SURFACE, CUI_COLOR_BORDER_SUBTLE, 1);
        snprintf(num, sizeof num, "%d", d + 1); bbf_digits_fa(num, fa, sizeof fa);
        { cui_vec2 p = { c.x + c.w - 22, c.y + 4 }; cui_draw_text(ui, CUI_FONT_BODY, 12, p, CUI_COLOR_TEXT_SECONDARY, fa, -1); }
        for (i = 0; i < L->jcal_n; i++) {
            int y, m, dd, hh, mi, jy, jm, jd;
            utc_to_tehran_date(L->jcal[i].start_ms, &y, &m, &dd, &hh, &mi); lab_jalali(y, m, dd, &jy, &jm, &jd);
            if (jy != g->jy || jm != g->jm || jd != d + 1) continue;
            if (shown < 2) {
                cui_rect ev = { c.x + 3, c.y + 22 + shown * 20, c.w - 6, 17 };
                cui_draw_rect(ui, ev, CUI_CORNERS(4), L->jcal_drag == i + 1 ? CUI_COLOR_ACCENT_STRONG : CUI_COLOR_ACCENT_SUBTLE);
                cui_push_clip(ui, ev);
                { cui_vec2 p = { ev.x + 4, ev.y + 1 }; cui_draw_text(ui, CUI_FONT_BODY, 11, p, CUI_COLOR_FOREGROUND, L->jcal[i].title, -1); }
                cui_pop_clip(ui);
                shown++;
            } else extra++;
        }
        if (extra) { char t[24], tf[48]; snprintf(t, sizeof t, "+%d", extra); bbf_digits_fa(t, tf, sizeof tf); { cui_vec2 p = { c.x + 4, c.y + c.h - 16 }; cui_draw_text(ui, CUI_FONT_MEDIUM, 11, p, CUI_COLOR_ACCENT, tf, -1); } }
    }
    if (L->jcal_drag) { cui_rect gh = { L->jdrag_x - 40, L->jdrag_y - 9, 80, 18 }; cui_draw_rect(ui, gh, CUI_CORNERS(4), CUI_COLOR_ACCENT); }
}
static int jgrid_hit_day(jgrid *g, cui_rect r, float x, float y) {
    float cw = r.w / 7, ch = (r.h - 28) / 6; int col, row, cell;
    if (y < r.y + 28 || x < r.x || x > r.x + r.w) return -1;
    col = (int)((r.x + r.w - x) / cw); row = (int)((y - r.y - 28) / ch); cell = row * 7 + col - g->first_wd;
    return cell >= 0 && cell < g->days ? cell : -1;
}
static void jgrid_setup(lab *L, jgrid *g, int64_t *now_out, int *jd_out) {
    int64_t now = L->jcal_n ? L->jcal[0].start_ms : bbf_unix_ms(); int y, m, d, hh, mi, jy, jm, jd;
    utc_to_tehran_date(now, &y, &m, &d, &hh, &mi); lab_jalali(y, m, d, &jy, &jm, &jd);
    g->L = L; g->jy = jy; g->jm = jm; g->days = jm <= 6 ? 31 : jm <= 11 ? 30 : 29;
    {   /* weekday of Jalali day 1 (Saturday = 0): step back jd-1 days in Tehran local time */
        int64_t ms1 = now - (int64_t)(jd - 1) * 86400000LL; bbf_local_time lt; int wd;
        if (bbf_tz_to_local(g_disp_tz, ms1, &lt)) bbf_tz_to_local("UTC", ms1, &lt);
        wd = lt.weekday;   /* 0 = Sunday */
        g->first_wd = (wd + 1) % 7; g->month0_ms = ms1; }
    if (now_out) *now_out = now;
    if (jd_out) *jd_out = jd;
}
void lab_debug_cell(lab *L, int ev, int *col, int *row) {
    jgrid g; int y, m, d, hh, mi, jy, jm, jd, cell;
    jgrid_setup(L, &g, NULL, NULL);
    utc_to_tehran_date(L->jcal[ev].start_ms, &y, &m, &d, &hh, &mi); lab_jalali(y, m, d, &jy, &jm, &jd);
    cell = jd - 1 + g.first_wd; *col = cell % 7; *row = cell / 7;
}
static void gal_calendar(lab *L) {
    cui_ctx *ui = L->ui; static const char *modes[] = { "Month (Jalali)", "Month (Gregorian)", "Week" }; static const char *modes_fa[] = { "ماه (شمسی)", "ماه (میلادی)", "هفته" };
    if (!L->jcal_n) lab_calendar_load(L);
    cui_segmented(ui, "calmode", L->fa ? modes_fa : modes, 3, &L->cal_mode);
    cui_text(ui, lab_tr(L, "Storage keeps UTC instants + IANA zone; Jalali/Gregorian/RTL is presentation only. Drag an event to another day.", "ذخیره به‌صورت لحظهٔ UTC و منطقهٔ زمانی است؛ تقویم شمسی/میلادی فقط نمایش است. رویداد را به روز دیگر بکشید."), .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
    if (L->cal_mode == 0) {
        int64_t now; int jy, jm, jd; jgrid g; cui_canvas_result cr; char title[64];
        jgrid_setup(L, &g, &now, &jd); jy = g.jy; jm = g.jm;
        { char ys[16], yf[32]; snprintf(ys, sizeof ys, "%d", jy); bbf_digits_fa(ys, yf, sizeof yf); snprintf(title, sizeof title, "%s %s", JM[jm - 1], yf); }
        cui_box(ui, .direction = CUI_DIRECTION_RTL) { cui_heading(ui, title, 4); }
        cr = cui_canvas(ui, "jgrid", CUI_FILL, CUI_PX(460), jgrid_paint, &g, sizeof g); L->r_jgrid = cr.rect;
        {   cui_vec2 mp = cui_mouse_pos(ui); int day = jgrid_hit_day(&g, cr.rect, mp.x, mp.y);
            if (cr.pressed && !L->jcal_drag && day >= 0) {
                int i; for (i = 0; i < L->jcal_n; i++) { int y2, m2, d2, h2, mi2, a, b, c2; utc_to_tehran_date(L->jcal[i].start_ms, &y2, &m2, &d2, &h2, &mi2); lab_jalali(y2, m2, d2, &a, &b, &c2);
                    if (a == jy && b == jm && c2 == day + 1) { L->jcal_drag = i + 1; break; } }
            }
            if (L->jcal_drag) { L->jdrag_x = mp.x - cr.rect.x; L->jdrag_y = mp.y - cr.rect.y; L->jdrag_x += cr.rect.x; L->jdrag_y += cr.rect.y; }
            if (L->jcal_drag && !cui_mouse_down(ui, CUI_MOUSE_LEFT)) {
                int i = L->jcal_drag - 1; L->jcal_drag = 0;
                if (day >= 0) { int y2, m2, d2, h2, mi2, a, b, c2; utc_to_tehran_date(L->jcal[i].start_ms, &y2, &m2, &d2, &h2, &mi2); lab_jalali(y2, m2, d2, &a, &b, &c2);
                    if (day + 1 != c2) lab_calendar_reschedule(L, i, day + 1 - c2); }
            }
        }
    } else if (L->cal_mode == 1) {
        static cui_date month, sel; static const char *mfa[12] = { "ژانویه", "فوریه", "مارس", "آوریل", "مه", "ژوئن", "ژوئیه", "اوت", "سپتامبر", "اکتبر", "نوامبر", "دسامبر" };
        cui_month_event ev[64]; int i, n = 0; cui_month_result mr;
        for (i = 0; i < L->jcal_n && n < 64; i++) { int y, m, d, hh, mi; utc_to_tehran_date(L->jcal[i].start_ms, &y, &m, &d, &hh, &mi);
            ev[n].title = L->jcal[i].title; ev[n].start.year = y; ev[n].start.month = m; ev[n].start.day = d; ev[n].end = ev[n].start; ev[n].time = hh + mi / 60.0f; ev[n].all_day = false; ev[n].tone = CUI_TONE_ACCENT; n++;
            if (!month.year) { month.year = y; month.month = m; month.day = 1; } }
        if (!month.year) month = cui_date_today();
        mr = cui_month_calendar(ui, "gmonth", &month, ev, n, .selected = &sel, .month_names = L->fa ? mfa : NULL, .first_weekday = L->fa ? 5 : 0);
        (void)mr;
    } else {
        int i; cui_date ws; int y, m, d, hh, mi; int64_t base;
        base = L->jcal_n ? L->jcal[0].start_ms : bbf_unix_ms();
        utc_to_tehran_date(base, &y, &m, &d, &hh, &mi); ws.year = y; ws.month = m; ws.day = d;
        if (!L->week_n) for (i = 0; i < L->jcal_n && L->week_n < 24; i++) {
            int64_t delta = L->jcal[i].start_ms - base; int day = (int)(delta / 86400000LL);
            if (day < 0 || day > 6) continue;
            utc_to_tehran_date(L->jcal[i].start_ms, &y, &m, &d, &hh, &mi);
            bbf_strlcpy(L->week_titles[L->week_n], L->jcal[i].title, 96);
            L->week_ev[L->week_n].title = L->week_titles[L->week_n]; L->week_ev[L->week_n].detail = NULL; L->week_ev[L->week_n].day = day;
            L->week_ev[L->week_n].start = hh + mi / 60.0f; L->week_ev[L->week_n].end = L->week_ev[L->week_n].start + 1; L->week_ev[L->week_n].tone = CUI_TONE_TEAL;
            L->week_n++;
        }
        cui_week_calendar(ui, "week", ws, L->week_ev, L->week_n, .height = CUI_PX(420), .start_hour = 6, .end_hour = 22);
    }
}

/* ---------------------------------------------------------------- timeline (custom canvas, integer microseconds) */
void lab_timeline_init(timeline *t, const char *caption_json) {
    cJSON *j = caption_json ? cJSON_Parse(caption_json) : NULL, *w; int k = 0;
    memset(t, 0, sizeof *t);
    t->px_per_s = 80; t->selected = -1; t->snap = 1; t->duration_us = 60000000;
    t->items[t->n++] = (tl_item){ 0, 0, 12000000, "take-1 (talking head)", 0 };
    t->items[t->n++] = (tl_item){ 0, 12500000, 7300000, "b-roll cafe", 0 };
    t->items[t->n++] = (tl_item){ 0, 20000000, 15000000, "take-2", 0 };
    t->items[t->n++] = (tl_item){ 2, 0, 35000000, "voice", 2 };
    cJSON_ArrayForEach(w, (j ? cJSON_GetObjectItemCaseSensitive(j, "words") : (cJSON *)NULL)) {
        if (t->n >= TL_MAX || k >= 40) break;
        t->items[t->n].track = 1; t->items[t->n].kind = 1;
        t->items[t->n].start_us = (int64_t)cJSON_GetObjectItemCaseSensitive(w, "start_us")->valuedouble;
        t->items[t->n].dur_us = (int64_t)cJSON_GetObjectItemCaseSensitive(w, "end_us")->valuedouble - t->items[t->n].start_us;
        bbf_strlcpy(t->items[t->n].label, js(w, "text"), sizeof t->items[0].label); t->n++; k++;
    }
    if (!k) { static const char *ws[] = { "سلام", "به", "کافه", "نارنج", "خوش", "آمدید" }; int i;
        for (i = 0; i < 6; i++) { t->items[t->n] = (tl_item){ 1, 600000 + i * 650000, 520000, "", 1 }; bbf_strlcpy(t->items[t->n].label, ws[i], 64); t->n++; } }
    cJSON_Delete(j);
}
static void tl_push_undo(timeline *t) { int s = t->undo_n < 16 ? t->undo_n++ : 15; if (s == 15 && t->undo_n == 16) { memmove(&t->undo[0], &t->undo[1], sizeof t->undo[0] * 15); memmove(&t->undo_count[0], &t->undo_count[1], sizeof(int) * 15); } memcpy(t->undo[s], t->items, sizeof t->items); t->undo_count[s] = t->n; }
int lab_timeline_move(timeline *t, int idx, int64_t ns) {
    int i; int64_t best = INT64_MAX, cand, threshold = (int64_t)(8 / t->px_per_s * 1e6);   /* 8 px in time */
    tl_item *it = &t->items[idx];
    t->last_snap_to[0] = 0;
    if (ns < 0) ns = 0;
    if (t->snap) {
        int64_t edges[2] = { ns, ns + it->dur_us }; int e;
        for (e = 0; e < 2; e++) {
            for (i = 0; i < t->n; i++) {
                int64_t pts[2]; int p;
                if (i == idx) continue;
                pts[0] = t->items[i].start_us; pts[1] = t->items[i].start_us + t->items[i].dur_us;
                for (p = 0; p < 2; p++) { cand = pts[p] - edges[e]; if (llabs(cand) < llabs(best) && llabs(cand) <= threshold) { best = cand; snprintf(t->last_snap_to, sizeof t->last_snap_to, "item %d %s", i, p ? "end" : "start"); } }
            }
            cand = t->playhead_us - edges[e]; if (llabs(cand) < llabs(best) && llabs(cand) <= threshold) { best = cand; bbf_strlcpy(t->last_snap_to, "playhead", sizeof t->last_snap_to); }
        }
        if (best == INT64_MAX) { int64_t g = 100000; cand = (ns + g / 2) / g * g - ns; best = cand; bbf_strlcpy(t->last_snap_to, "0.1 s grid", sizeof t->last_snap_to); }
        ns += best;
    }
    it->start_us = ns; t->last_snap_us = ns;
    return 0;
}
typedef struct tlpaint { timeline *t; int fa; } tlpaint;
#define TL_RULER TL_RULER_Y
#define TL_TRACK TL_TRACK_H
static float tl_x(const timeline *t, cui_rect r, int64_t us) { return r.x + 90 + (float)((us / 1e6 - t->scroll_s) * t->px_per_s); }
static int64_t tl_t(const timeline *t, cui_rect r, float x) { return (int64_t)(((x - r.x - 90) / t->px_per_s + t->scroll_s) * 1e6); }
static void tl_paint(cui_ctx *ui, cui_rect r, void *u) {
    tlpaint *p = (tlpaint *)u; timeline *t = p->t; int i; double step; double s0, s; static const char *tracks[] = { "Video", "Captions", "Audio" }; static const char *tracks_fa[] = { "تصویر", "زیرنویس", "صدا" };
    cui_draw_rect(ui, r, CUI_CORNERS(8), CUI_COLOR_SURFACE_MUTED);
    /* ruler: tick spacing chosen so labels stay ~80 px apart at any zoom */
    step = 0.1; while (step * t->px_per_s < 80) step *= (fmod(log10(step) + 10, 1.0) < 0.2 ? 2 : 2.5);
    s0 = floor(t->scroll_s / step) * step;
    cui_push_clip(ui, (cui_rect){ r.x + 90, r.y, r.w - 90, r.h });
    for (s = s0; tl_x(t, r, (int64_t)(s * 1e6)) < r.x + r.w; s += step) {
        float x = tl_x(t, r, (int64_t)(s * 1e6)); char lb[32]; int mm = (int)(s / 60); double ss = s - mm * 60;
        cui_draw_line(ui, (cui_vec2){ x, r.y + 14 }, (cui_vec2){ x, r.y + TL_RULER }, 1, CUI_COLOR_BORDER_STRONG);
        snprintf(lb, sizeof lb, step < 1 ? "%d:%04.1f" : "%d:%02.0f", mm, ss);
        cui_draw_text(ui, CUI_FONT_MONO, 10, (cui_vec2){ x + 3, r.y + 2 }, CUI_COLOR_TEXT_SECONDARY, lb, -1);
    }
    if (t->sel_b_us > t->sel_a_us) { float a = tl_x(t, r, t->sel_a_us), b = tl_x(t, r, t->sel_b_us); cui_draw_rect(ui, (cui_rect){ a, r.y, b - a, r.h }, CUI_CORNERS(0), CUI_COLOR_ACCENT_SUBTLE); }
    for (i = 0; i < t->n; i++) {
        tl_item *it = &t->items[i]; float x = tl_x(t, r, it->start_us), w = (float)(it->dur_us / 1e6 * t->px_per_s);
        cui_rect c = { x, r.y + TL_RULER + it->track * TL_TRACK + 4, w > 2 ? w : 2, TL_TRACK - 8 };
        cui_draw_rect_border(ui, c, CUI_CORNERS(5), it->kind == 1 ? CUI_COLOR_SERIES(2) : it->kind == 2 ? CUI_COLOR_SERIES(4) : CUI_COLOR_SERIES(0),
                             i == t->selected ? CUI_COLOR_FOREGROUND : CUI_COLOR_BORDER, i == t->selected ? 2 : 1);
        cui_push_clip(ui, c); cui_draw_text(ui, CUI_FONT_BODY, 12, (cui_vec2){ c.x + 4, c.y + 10 }, CUI_COLOR_FOREGROUND, it->label, -1); cui_pop_clip(ui);
    }
    { float x = tl_x(t, r, t->playhead_us); cui_draw_line(ui, (cui_vec2){ x, r.y }, (cui_vec2){ x, r.y + r.h }, 2, CUI_COLOR_DANGER); }
    cui_pop_clip(ui);
    for (i = 0; i < 3; i++) cui_draw_text(ui, CUI_FONT_MEDIUM, 12, (cui_vec2){ r.x + 8, r.y + TL_RULER + i * TL_TRACK + 14 }, CUI_COLOR_TEXT_SECONDARY, p->fa ? tracks_fa[i] : tracks[i], -1);
}
static void gal_timeline(lab *L) {
    cui_ctx *ui = L->ui; timeline *t = &L->tl; tlpaint p; cui_canvas_result cr; cui_vec2 mp; char info[300]; bool snap = t->snap != 0;
    if (!t->n) lab_timeline_init(t, NULL);
    cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
        if (cui_icon_button(ui, CUI_ICON_ZOOM_OUT, .tooltip = "Zoom out")) t->px_per_s = t->px_per_s / 1.5 < 5 ? 5 : t->px_per_s / 1.5;
        if (cui_icon_button(ui, CUI_ICON_ZOOM_IN, .tooltip = "Zoom in")) t->px_per_s = t->px_per_s * 1.5 > 2000 ? 2000 : t->px_per_s * 1.5;
        if (cui_icon_button(ui, CUI_ICON_UNDO_2, .tooltip = "Undo (Ctrl+Z)", .disabled = !t->undo_n) || (cui_key_pressed(ui, CUI_KEY_Z) && (cui_key_mods(ui) & CUI_MOD_CTRL) && t->undo_n)) {
            t->undo_n--; memcpy(t->items, t->undo[t->undo_n], sizeof t->items); t->n = t->undo_count[t->undo_n]; }
        if (cui_checkbox(ui, lab_tr(L, "Snap", "چسبیدن"), &snap)) t->snap = snap;
        snprintf(info, sizeof info, "zoom %.0f px/s  playhead %.3f s  selection %.3f-%.3f s  %s%s", t->px_per_s, t->playhead_us / 1e6, t->sel_a_us / 1e6, t->sel_b_us / 1e6,
                 t->selected >= 0 ? t->items[t->selected].label : "", t->last_snap_to[0] ? "" : "");
        cui_text(ui, info, .size = 12, .font = CUI_FONT_MONO, .direction = CUI_DIRECTION_LTR);
    }
    p.t = t; p.fa = L->fa;
    cui_box(ui, .direction = CUI_DIRECTION_LTR, .width = CUI_FILL) {   /* time flows left-to-right even in the RTL shell */
        cr = cui_canvas_ex(ui, "timeline", CUI_FILL, CUI_PX(TL_RULER + 3 * TL_TRACK + 8), tl_paint, &p, sizeof p, &(cui_canvas_opts){ .focusable = true }); L->r_timeline = cr.rect;
    }
    mp = cui_mouse_pos(ui);
    if (cr.hovered) {   /* wheel scrolls in time, Ctrl+wheel zooms around the pointer */
        extern float bbf_lab_wheel(cui_ctx *); float wy = bbf_lab_wheel(ui);
        if (wy != 0) {
            if (cui_key_mods(ui) & CUI_MOD_CTRL) { int64_t at = tl_t(t, cr.rect, mp.x); t->px_per_s *= wy > 0 ? 1.25 : 0.8; t->scroll_s = at / 1e6 - (mp.x - cr.rect.x - 90) / t->px_per_s; }
            else t->scroll_s -= wy * 40 / t->px_per_s;
            if (t->scroll_s < 0) t->scroll_s = 0;
        }
    }
    if (getenv("BBF_TL_DEBUG")) printf("tl pressed=%d hovered=%d mp=%.0f,%.0f rect=%.0f,%.0f\n", cr.pressed, cr.hovered, mp.x, mp.y, cr.rect.x, cr.rect.y);
    if (cr.pressed && !t->dragging) {
        int i, hit = -1; float ly = mp.y - cr.rect.y;
        if (ly < TL_RULER) {
            t->drag_mode = (cui_key_mods(ui) & CUI_MOD_SHIFT) ? 1 : 2; t->dragging = 1;
            if (t->drag_mode == 1) { t->sel_a_us = t->sel_b_us = tl_t(t, cr.rect, mp.x); }
        } else {
            int track = (int)((ly - TL_RULER) / TL_TRACK);
            for (i = t->n - 1; i >= 0; i--) { tl_item *it = &t->items[i]; float x = tl_x(t, cr.rect, it->start_us), w = (float)(it->dur_us / 1e6 * t->px_per_s);
                if (it->track == track && mp.x >= x && mp.x <= x + (w > 4 ? w : 4)) { hit = i; break; } }
            t->selected = hit;
            if (hit >= 0) { tl_push_undo(t); t->dragging = 1; t->drag_mode = 0; t->drag_x0 = mp.x; t->drag_start0 = t->items[hit].start_us; }
        }
    }
    if (t->dragging) {
        if (t->drag_mode == 0 && t->selected >= 0) lab_timeline_move(t, t->selected, t->drag_start0 + (int64_t)((mp.x - t->drag_x0) / t->px_per_s * 1e6));
        else if (t->drag_mode == 1) { int64_t b = tl_t(t, cr.rect, mp.x); t->sel_b_us = b; }
        else if (t->drag_mode == 2) { t->playhead_us = tl_t(t, cr.rect, mp.x); if (t->playhead_us < 0) t->playhead_us = 0; }
        if (!cui_mouse_down(ui, CUI_MOUSE_LEFT)) {
            t->dragging = 0;
            if (t->drag_mode == 1 && t->sel_b_us < t->sel_a_us) { int64_t x = t->sel_a_us; t->sel_a_us = t->sel_b_us; t->sel_b_us = x; }
        }
    }
    if (cui_focused_id(ui) == cui_make_id(ui, "timeline") && t->selected >= 0) {   /* keyboard nudging with the timeline focused */
        if (cui_key_pressed(ui, CUI_KEY_LEFT)) { tl_push_undo(t); lab_timeline_move(t, t->selected, t->items[t->selected].start_us - 100000); }
        if (cui_key_pressed(ui, CUI_KEY_RIGHT)) { tl_push_undo(t); lab_timeline_move(t, t->selected, t->items[t->selected].start_us + 100000); }
    }
    cui_text(ui, lab_tr(L, "Positions are int64 microseconds (rational source time bases convert at the media boundary). Drag clips/captions (snap to edges, playhead, 0.1 s grid), click the ruler for the playhead, Shift+drag the ruler for a range, Ctrl+wheel zooms.",
                       "موقعیت‌ها عدد صحیح میکروثانیه‌اند. کلیپ/زیرنویس را بکشید، روی خط‌کش برای نشانگر کلیک کنید، با Shift محدوده انتخاب کنید."), .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
}

/* ---------------------------------------------------------------- workspace shell */
static void gal_shell(lab *L) {
    cui_ctx *ui = L->ui; static const char *tabs[] = { "Script", "Shots", "Captions" }; static const char *tabs_fa[] = { "متن", "نماها", "زیرنویس" };
    cui_menu_bar(ui, "mb") {
        if (cui_menu_bar_menu_begin(ui, lab_tr(L, "File", "پرونده"), &(cui_menu_bar_menu_opts){ 0 })) { cui_menu_item(ui, bbf_tr("act.save"), .shortcut = "Ctrl+S", .icon = CUI_ICON_SAVE); cui_menu_item(ui, bbf_tr("act.backup"), .icon = CUI_ICON_ARCHIVE); cui_menu_bar_menu_end(ui); }
        if (cui_menu_bar_menu_begin(ui, lab_tr(L, "Edit", "ویرایش"), &(cui_menu_bar_menu_opts){ 0 })) { cui_menu_item(ui, "Undo", .shortcut = "Ctrl+Z"); cui_menu_item(ui, "Redo", .shortcut = "Ctrl+Y"); cui_menu_bar_menu_end(ui); }
    }
    cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
        if (cui_icon_button(ui, CUI_ICON_PANEL_LEFT, .tooltip = lab_tr(L, "Collapse sidebar", "جمع کردن نوار کناری"))) L->sidebar_collapsed = !L->sidebar_collapsed;
        cui_tabs(ui, "shtabs", L->fa ? tabs_fa : tabs, 3, &L->shell_tab);
        if (cui_button(ui, lab_tr(L, "Dialog", "پنجره"), .icon = CUI_ICON_INFO)) L->dialog_open = true;
        cui_tooltip(ui, lab_tr(L, "Opens a modal dialog (Esc closes)", "پنجرهٔ مودال باز می‌کند"));
        if (cui_button(ui, lab_tr(L, "Popover", "بالون"), .icon = CUI_ICON_CHEVRON_DOWN)) cui_popover_open(ui, "pop");
        cui_popover(ui, "pop", .width = 220) { cui_text(ui, lab_tr(L, "Popover content", "محتوای بالون")); cui_button(ui, "OK"); }
        cui_menu(ui, lab_tr(L, "More", "بیشتر"), .icon = CUI_ICON_ELLIPSIS) { cui_menu_item(ui, lab_tr(L, "Duplicate", "تکثیر"), .icon = CUI_ICON_COPY); cui_menu_item(ui, bbf_tr("act.remove"), .danger = true, .icon = CUI_ICON_TRASH_2); }
    }
    cui_split(ui, "split1", &L->split_ratio, .min_first = 120, .min_second = 200, .height = CUI_PX(300)) {
        if (!L->sidebar_collapsed) { cui_column(ui, .pad = 8, .gap = 4) { cui_nav_item(ui, lab_tr(L, "Brief", "خلاصه"), .icon = CUI_ICON_FILE_TEXT, .selected = true); cui_nav_item(ui, lab_tr(L, "Shot list", "فهرست نما"), .icon = CUI_ICON_LIST); cui_nav_item(ui, lab_tr(L, "Assets", "دارایی‌ها"), .icon = CUI_ICON_IMAGE); } }
        else cui_text(ui, "…");
        cui_split_next(ui);
        cui_split(ui, "split2", &L->split_ratio2, .vertical = true, .min_first = 60, .min_second = 60) {
            cui_column(ui, .pad = 10) { cui_text(ui, lab_tr(L, "Editor pane (tab %d)", "پنل ویرایشگر")); }
            cui_split_next(ui);
            cui_column(ui, .pad = 10) { cui_text(ui, lab_tr(L, "Inspector pane - Tab / Shift+Tab move keyboard focus with a visible ring", "پنل بازرس - کلید Tab تمرکز را با حلقهٔ قابل‌دیدن جابجا می‌کند")); cui_button(ui, "A"); cui_button(ui, "B"); }
        }
    }
    cui_dialog(ui, lab_tr(L, "Modal dialog", "پنجرهٔ مودال"), &L->dialog_open, .description = lab_tr(L, "Keyboard focus is trapped inside; Esc closes.", "تمرکز صفحه‌کلید درون پنجره می‌ماند؛ Esc می‌بندد.")) {
        cui_text(ui, "سلام / Hello");
        cui_dialog_footer(ui) { if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) L->dialog_open = false; }
    }
}

/* ---------------------------------------------------------------- large datasets */
static void ensure_rows(lab *L, int first, int last) {
    char *lj; cJSON *j, *e; int k = 0, want_off = first - 50 < 0 ? 0 : first - 50;
    if (L->list_cache_n && first >= L->list_cache_off && last < L->list_cache_off + L->list_cache_n) return;
    lj = bbf_content_list_json(L->app.ws, &L->app.scope, L->search, want_off, 200, &L->list_total); j = cJSON_Parse(lj);   /* incremental: one page of 200 around the viewport */
    cJSON_ArrayForEach(e, j) { if (k < 200) bbf_strlcpy(L->list_cache[k++], js(e, "title"), 120); }
    L->list_cache_off = want_off; L->list_cache_n = k;
    cJSON_Delete(j); bbf_free(lj);
}
static void gal_data(lab *L) {
    cui_ctx *ui = L->ui; int first = 0, last = -1, i, f; static const cui_table_column cols[] = { { "#", CUI_PX(70) }, { "Title" }, { "Stage", CUI_PX(110) } };
    if (!L->app.ws) return;
    cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
        f = cui_search(ui, "q", L->search, sizeof L->search, .placeholder = lab_tr(L, "Search titles", "جستجوی عنوان"), .width = CUI_PX(280));
        if (f & CUI_CHANGED) L->list_cache_n = 0;
        if (cui_button(ui, lab_tr(L, "Add 10,000 synthetic items", "افزودن ۱۰٬۰۰۰ مورد"), .icon = CUI_ICON_DATABASE)) { bbf_error e; bbf_ws_seed_synthetic(L->app.ws, &L->app.scope, 10000, &e); L->list_cache_n = 0; lab_kanban_load(L); }
        { char t[96]; snprintf(t, sizeof t, "%d items  frame %.2f ms (max %.2f)", L->list_total, L->frame_ms, L->frame_ms_max); cui_text(ui, t, .size = 12, .direction = CUI_DIRECTION_LTR); }
    }
    if (!L->list_cache_n) ensure_rows(L, 0, 0);
    cui_row(ui, .gap = 12, .height = CUI_PX(360)) {
        cui_id vcol = cui_column_begin(ui, &(cui_box){ .id = "vlcol", .width = CUI_PCT(45) }); {
            cui_text(ui, lab_tr(L, "Virtualized list (only visible rows are built)", "فهرست مجازی"), .font = CUI_FONT_MEDIUM);
            cui_virtual_list(ui, "vl", L->list_total, 36, CUI_PX(320), &first, &last) {
                ensure_rows(L, first, last < first ? first : last);
                for (i = first; i <= last; i++) {
                    const char *t = (i >= L->list_cache_off && i < L->list_cache_off + L->list_cache_n) ? L->list_cache[i - L->list_cache_off] : "…";
                    cui_push_id_int(ui, i); cui_list_item(ui, t, .icon = CUI_ICON_FILE_TEXT); cui_pop_id(ui);
                }
            }
            L->list_first = first; L->list_last = last;
        } cui_box_end(ui);
        L->r_vlist = cui_get_rect(ui, vcol);   /* the column holding the list */
        cui_column(ui, .width = CUI_FILL) {
            cui_text(ui, lab_tr(L, "Virtualized table", "جدول مجازی"), .font = CUI_FONT_MEDIUM);
            cui_table(ui, "vt", cols, 3, .compact = true, .height = CUI_PX(150)) {
                int a = L->list_first, b = L->list_first + 10; char n[16];
                for (i = a; i < b && i < L->list_total; i++) { snprintf(n, sizeof n, "%d", i + 1); cui_table_row(ui, false); cui_table_cell_text(ui, n);
                    cui_table_cell_text(ui, (i >= L->list_cache_off && i < L->list_cache_off + L->list_cache_n) ? L->list_cache[i - L->list_cache_off] : "…"); cui_table_cell_text(ui, "—"); }
            }
            cui_text(ui, lab_tr(L, "Thumbnail grid (textures created on demand, a few per frame)", "شبکهٔ تصویرک‌ها"), .font = CUI_FONT_MEDIUM);
            cui_box(ui, .dir = CUI_GRID, .columns = 8, .gap = 4, .width = CUI_FILL) {
                int made = 0;
                for (i = 0; i < 32; i++) {
                    if (!L->thumb_ready[i] && made < 4) {   /* incremental loading: at most 4 new textures per frame */
                        static uint8_t px[48 * 27 * 4]; int x, y;
                        for (y = 0; y < 27; y++) for (x = 0; x < 48; x++) { uint8_t *p = px + (y * 48 + x) * 4; p[0] = (uint8_t)(40 + i * 6 + x); p[1] = (uint8_t)(60 + y * 4); p[2] = (uint8_t)(160 - i * 3); p[3] = 255; }
                        L->thumbs[i] = cui_image_create(ui, 48, 27, px); L->thumb_ready[i] = 1; made++; L->thumbs_loaded++;
                    }
                    if (L->thumb_ready[i]) cui_image(ui, L->thumbs[i], .width = CUI_PX(48), .height = CUI_PX(27), .radius = 3); else cui_skeleton(ui, CUI_PX(48), 27);
                }
                if (made) cui_request_redraw(ui);
            }
        }
    }
}

void lab_gallery(lab *L) {
    cui_ctx *ui = L->ui;
    static const char *tabs[GAL_COUNT] = { "Text editing", "Kanban", "Calendar", "Timeline", "Workspace shell", "Large datasets" };
    static const char *tabs_fa[GAL_COUNT] = { "ویرایش متن", "کانبان", "تقویم", "خط زمان", "پوستهٔ فضای کار", "داده‌های بزرگ" };
    cui_heading(ui, bbf_tr("nav.gallery"), 3);
    cui_tabs(ui, "galtabs", L->fa ? tabs_fa : tabs, GAL_COUNT, &L->gallery);
    switch (L->gallery) {
    case GAL_TEXT: gal_text(L); break;
    case GAL_KANBAN: gal_kanban(L); break;
    case GAL_CALENDAR: gal_calendar(L); break;
    case GAL_TIMELINE: gal_timeline(L); break;
    case GAL_SHELL: gal_shell(L); break;
    default: gal_data(L); break;
    }
}
