/* PRV-R05 shared calendar-aware date-only field. See bb_shell_date.h. */
#include "bb_shell_date.h"
#include "bb_date_input.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

int bb_date_field_calendar(const bb_shell *sh) { return sh->st->calendar_jalali ? BB_DIN_JALALI : BB_DIN_GREGORIAN; }

const char *bb_date_field_refusal(bb_shell *sh, int din) {
    int jal = bb_date_field_calendar(sh) == BB_DIN_JALALI;
    switch (din) {
    case BB_DIN_OK: case BB_DIN_EMPTY: return "";
    case BB_DIN_RANGE: return bb_t(sh, jal ? "date.v.range_jalali" : "date.v.range_gregorian");
    default: return bb_t(sh, jal ? "date.v.jalali" : "date.v.gregorian");
    }
}

/* one picker open at a time: which field and which month it shows (in the field's calendar) */
static struct { cui_id owner; int cal, y, m; } g_pick;

static int today_days(void) {
    struct tm tm;
    bb_localtime(time(NULL), &tm);
    return bb_days_from_civil(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
}
/* days since epoch of a canonical ISO date (validated by the caller) */
static int iso_days(const char *iso) {
    int y = (iso[0] - '0') * 1000 + (iso[1] - '0') * 100 + (iso[2] - '0') * 10 + (iso[3] - '0');
    return bb_days_from_civil(y, (iso[5] - '0') * 10 + (iso[6] - '0'), (iso[8] - '0') * 10 + (iso[9] - '0'));
}
static void loc_digits(bb_shell *sh, const char *in, char *out, size_t cap) { bb_digits(sh->st->locale, sh->st->digits, in, out, cap); }

static void set_from_days(bb_shell *sh, int days, char *iso, size_t iso_cap, char *text, size_t text_cap, int *bad) {
    bb_date g = bb_civil_from_days(days);
    char v[16];
    snprintf(v, sizeof v, "%04d-%02d-%02d", g.y, g.m, g.d);
    if (!bb_date_iso_valid(v)) return;
    bbf_strlcpy(iso, v, iso_cap);
    bb_date_input_format(iso, bb_date_field_calendar(sh), sh->st->locale, sh->st->digits, text, text_cap);
    *bad = 0;
}

/* the month grid; returns 1 when a day (or Clear) was chosen */
static int picker(bb_shell *sh, const char *pid, char *iso, size_t iso_cap, char *text, size_t text_cap, int *bad) {
    cui_ctx *ui = sh->ui;
    int cal = g_pick.cal, first = 0, len = 0, i, col, lead, chosen = 0, sel_days = -1, tdy = today_days(), wstart;
    char head[96], num[16], mk[24];
    if (bb_date_month(cal, g_pick.y, g_pick.m, &first, &len)) return 0;
    if (bb_date_iso_valid(iso)) sel_days = iso_days(iso);
    snprintf(mk, sizeof mk, "cal.%s.%d", cal == BB_DIN_JALALI ? "jm" : "gm", g_pick.m - 1);
    snprintf(num, sizeof num, "%d", g_pick.y);
    {
        char yl[32];
        loc_digits(sh, num, yl, sizeof yl);
        snprintf(head, sizeof head, "%s %s", bb_t(sh, mk), yl);
    }
    cui_column(ui, .gap = 6, .id = pid) {
        cui_row(ui, .gap = 6, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            if (cui_button(ui, bb_t(sh, "date.prev_month"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM,
                           .icon = bb_rtl(sh) ? CUI_ICON_CHEVRON_RIGHT : CUI_ICON_CHEVRON_LEFT)) {
                if (--g_pick.m < 1) { g_pick.m = 12; g_pick.y--; }
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "date.prev_month"), "", 0u);
            cui_spacer(ui);
            cui_text(ui, head, .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
            cui_spacer(ui);
            if (cui_button(ui, bb_t(sh, "date.next_month"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM,
                           .icon = bb_rtl(sh) ? CUI_ICON_CHEVRON_LEFT : CUI_ICON_CHEVRON_RIGHT)) {
                if (++g_pick.m > 12) { g_pick.m = 1; g_pick.y++; }
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "date.next_month"), "", 0u);
        }
        bb_a11y(sh, 0, CUI_A11Y_STATUS, bb_t(sh, "date.pick"), head, 0u);
        /* weekday header: FA weeks start on Saturday, EN on Monday (bb_week_start, shared with the Calendar page) */
        wstart = bb_week_start(sh->st->locale);
        cui_row(ui, .gap = 2) {
            for (col = 0; col < 7; col++) {
                char wk[16], one[8];
                const char *w;
                snprintf(wk, sizeof wk, "cal.wds.%d", (wstart + col) % 7);
                w = bb_t(sh, wk);
                if (sh->st->locale == BBF_LOCALE_FA) {   /* FA column heads: the day name's first letter (ش ی د س چ پ ج) */
                    size_t n = 1;
                    while (w[n] && ((unsigned char)w[n] & 0xC0) == 0x80) n++;
                    if (n >= sizeof one) n = 0;
                    memcpy(one, w, n);
                    one[n] = 0;
                    w = one;
                }
                cui_text(ui, w, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_PX(34), .align = CUI_TEXT_CENTER);
            }
        }
        lead = bb_weekday(first) - wstart;
        if (lead < 0) lead += 7;
        for (i = -lead; i < len; i += 7) {
            char rid[24];
            snprintf(rid, sizeof rid, "dp-w%d", i + lead);
            cui_row(ui, .gap = 2, .id = rid) {
                for (col = 0; col < 7; col++) {
                    int dd = i + col, days = first + dd;
                    char lb[48], dl[16], an[128];
                    if (dd < 0 || dd >= len) { cui_box(ui, .width = CUI_PX(34), .height = CUI_PX(30)) {} continue; }
                    snprintf(num, sizeof num, "%d", dd + 1);
                    loc_digits(sh, num, dl, sizeof dl);
                    snprintf(lb, sizeof lb, "%s##dp-d%d", dl, dd + 1);
                    if (cui_button(ui, lb, .variant = days == sel_days ? CUI_BUTTON_PRIMARY : days == tdy ? CUI_BUTTON_SECONDARY : CUI_BUTTON_GHOST,
                                   .size = CUI_SIZE_SM, .width = CUI_PX(34))) {
                        set_from_days(sh, days, iso, iso_cap, text, text_cap, bad);
                        chosen = 1;
                    }
                    snprintf(an, sizeof an, "%s %s", dl, head);
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, an, "", days == sel_days ? CUI_A11Y_SELECTED : 0u);
                }
            }
        }
        cui_row(ui, .gap = 6, .width = CUI_FILL) {
            if (cui_button(ui, bb_t(sh, "date.today"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
                set_from_days(sh, tdy, iso, iso_cap, text, text_cap, bad);
                chosen = 1;
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "date.today"), "", 0u);
            cui_spacer(ui);
            if (cui_button(ui, bb_t(sh, "date.clear"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) {
                iso[0] = 0; text[0] = 0; *bad = 0;
                chosen = 1;
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "date.clear"), "", 0u);
        }
    }
    return chosen;
}

int bb_date_field(bb_shell *sh, const char *id, const char *label, char *iso, size_t iso_cap, char *text, size_t text_cap,
                  int *bad, const char *error) {
    cui_ctx *ui = sh->ui;
    int cal = bb_date_field_calendar(sh), changed = 0, rc;
    /* CUI keeps the label / placeholder / hint pointers until the frame is painted (cui_end_frame): they live in a
     * per-call ring that outlives the frame, never on this stack */
    static struct { char ph[48], lbl[200]; } ring[256];
    static unsigned ring_i;
    char before[16], pid[80], bid[80], nm[304];
    char *ph, *lbl;
    const char *hint;
    cui_id fid;
    ring_i = (ring_i + 1) & 255u;
    ph = ring[ring_i].ph;
    lbl = ring[ring_i].lbl;
    bbf_strlcpy(before, iso, sizeof before);
    cui_push_id(ui, id);
    fid = cui_make_id(ui, "date-text");
    /* not being typed in and holding the value: the text follows the value, the calendar and the digit preference */
    if (cui_focused_id(ui) != fid && !*bad) {
        char want[BB_DIN_TEXT_CAP];
        bb_date_input_format(iso, cal, sh->st->locale, sh->st->digits, want, sizeof want);
        if (strcmp(want, text)) bbf_strlcpy(text, want, text_cap);
    }
    hint = bb_t(sh, cal == BB_DIN_JALALI ? "date.hint.jalali" : "date.hint.gregorian");
    bb_date_input_format("2028-02-21", cal,   /* example: 1406/12/02 or 2028/02/21 */ sh->st->locale, sh->st->digits, ph, sizeof ring[0].ph);
    snprintf(lbl, sizeof ring[0].lbl, "%s", label ? label : "");
    snprintf(pid, sizeof pid, "%s-picker", id);
    snprintf(bid, sizeof bid, "%s-pick", id);
    cui_row(ui, .gap = 4, .width = CUI_FILL, .align = CUI_ALIGN_START) {
        cui_column(ui, .width = CUI_FILL) {
            int f = cui_input(ui, "date-text", text, text_cap, .label = lbl, .placeholder = ph, .hint = error ? NULL : hint, .error = error,
                              .width = CUI_FILL);
            if (f & CUI_CHANGED) {
                char got[11];
                rc = bb_date_input_parse(text, cal, got);
                if (rc == BB_DIN_EMPTY) { iso[0] = 0; *bad = 0; }
                else if (rc == BB_DIN_OK) { bbf_strlcpy(iso, got, iso_cap); *bad = 0; }
                else *bad = rc;   /* the value keeps its last canonical date; validation refuses the save */
            }
        }
        snprintf(nm, sizeof nm, "%s \xC2\xB7 %s", lbl, hint);
        bb_a11y(sh, fid, CUI_A11Y_EDIT, nm, text, 0u);
        cui_column(ui, .pad_top = 22) {   /* level with the text box under its label; the hint / error stays below the box */
            bool open = cui_popover_is_open(ui, pid);
            if (bb_icon_btn(sh, bid, CUI_ICON_CALENDAR, bb_t(sh, "date.pick"), NULL, false, open)) {
                int y, m, d;
                bb_date_ymd(cal, bb_date_iso_valid(iso) ? iso_days(iso) : today_days(), &y, &m, &d);
                g_pick.owner = fid; g_pick.cal = cal; g_pick.y = y; g_pick.m = m;
                cui_popover_toggle(ui, pid);
            }
            if (cui_popover_begin(ui, pid, &(cui_popover_opts){ .placement = bb_rtl(sh) ? CUI_PLACE_BOTTOM_START : CUI_PLACE_BOTTOM_END,
                                                                 .width = 270, .pad = 10, .gap = 6 })) {
                if (g_pick.owner != fid || g_pick.cal != cal) {   /* opened elsewhere or the calendar changed: start on the value */
                    int y, m, d;
                    bb_date_ymd(cal, bb_date_iso_valid(iso) ? iso_days(iso) : today_days(), &y, &m, &d);
                    g_pick.owner = fid; g_pick.cal = cal; g_pick.y = y; g_pick.m = m;
                }
                int picked = picker(sh, "dp-grid", iso, iso_cap, text, text_cap, bad);
                cui_popover_end(ui);
                if (picked) cui_popover_close(ui, pid);   /* after the popover's frame: a pick closes it */
            }
        }
    }
    cui_pop_id(ui);
    changed = strcmp(before, iso) != 0;
    return changed;
}

int bb_date_field_picker_open(void) { return g_pick.owner != 0; }
