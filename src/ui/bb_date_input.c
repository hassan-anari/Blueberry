/* Calendar-aware date-only input (PRV-R05 / PRV-010). See bb_date_input.h. */
#include "bb_date_input.h"
#include "bb_ui_core.h"
#include <stdio.h>
#include <string.h>

static int greg_leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
static int greg_mlen(int y, int m) {
    static const int md[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    return m == 2 && greg_leap(y) ? 29 : md[m - 1];
}

int bb_date_iso_valid(const char *s) {
    int y, m, d, i;
    if (!s || strlen(s) != 10 || s[4] != '-' || s[7] != '-') return 0;
    for (i = 0; i < 10; i++) if (i != 4 && i != 7 && (s[i] < '0' || s[i] > '9')) return 0;
    y = (s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0');
    m = (s[5] - '0') * 10 + (s[6] - '0');
    d = (s[8] - '0') * 10 + (s[9] - '0');
    if (y < BB_DIN_ISO_YMIN || y > BB_DIN_ISO_YMAX || m < 1 || m > 12 || d < 1) return 0;
    return d <= greg_mlen(y, m);
}

/* one code point of s (UTF-8); returns its length (0 at the end, -1 malformed) */
static int cp_at(const unsigned char *s, unsigned *cp) {
    if (!s[0]) return 0;
    if (s[0] < 0x80) { *cp = s[0]; return 1; }
    if ((s[0] & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) { *cp = ((s[0] & 0x1Fu) << 6) | (s[1] & 0x3Fu); return *cp >= 0x80 ? 2 : -1; }
    if ((s[0] & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        *cp = ((s[0] & 0x0Fu) << 12) | ((s[1] & 0x3Fu) << 6) | (s[2] & 0x3Fu);
        return *cp >= 0x800 ? 3 : -1;
    }
    if ((s[0] & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
        *cp = ((s[0] & 0x07u) << 18) | ((s[1] & 0x3Fu) << 12) | ((s[2] & 0x3Fu) << 6) | (s[3] & 0x3Fu);
        return *cp >= 0x10000 && *cp <= 0x10FFFF ? 4 : -1;
    }
    return -1;
}
static int is_ignorable(unsigned c) {
    return c == ' ' || c == '\t' || c == 0xA0 || c == 0x200E || c == 0x200F || c == 0x061C || (c >= 0x202A && c <= 0x202E) ||
           (c >= 0x2066 && c <= 0x2069) || c == 0xFEFF;
}
static int digit_of(unsigned c) {
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 0x06F0 && c <= 0x06F9) return (int)(c - 0x06F0);   /* Extended Arabic-Indic (Persian) */
    if (c >= 0x0660 && c <= 0x0669) return (int)(c - 0x0660);   /* Arabic-Indic */
    return -1;
}
static int is_sep(unsigned c) { return c == '/' || c == '-' || c == '.' || c == 0x066B || c == 0x2215 || c == 0x2044 || c == 0xFF0F; }

int bb_date_input_parse(const char *text, int calendar, char iso_out[11]) {
    const unsigned char *s = (const unsigned char *)(text ? text : "");
    int field[3] = { 0, 0, 0 }, ndig[3] = { 0, 0, 0 }, f = 0, seen_any = 0, trailing = 0, n;
    unsigned c, sep = 0;
    int y, m, d, gy, gm, gd;
    if (iso_out) iso_out[0] = 0;
    while ((n = cp_at(s, &c)) != 0) {
        int dg;
        if (n < 0) return BB_DIN_FORMAT;
        s += n;
        if (is_ignorable(c)) { if (seen_any) trailing = 1; continue; }
        if (trailing) return BB_DIN_FORMAT;       /* "1406 /12/02": a space inside the date */
        seen_any = 1;
        if ((dg = digit_of(c)) >= 0) {
            if (++ndig[f] > 4) return BB_DIN_FORMAT;
            field[f] = field[f] * 10 + dg;
        } else if (is_sep(c)) {
            if (f >= 2 || !ndig[f]) return BB_DIN_FORMAT;
            if (sep && c != sep) return BB_DIN_FORMAT;   /* one separator kind */
            sep = c;
            f++;
        } else return BB_DIN_FORMAT;
    }
    if (!seen_any) return BB_DIN_EMPTY;
    if (f != 2 || ndig[0] != 4 || ndig[1] < 1 || ndig[1] > 2 || ndig[2] < 1 || ndig[2] > 2) return BB_DIN_FORMAT;
    y = field[0]; m = field[1]; d = field[2];
    if (m < 1 || m > 12 || d < 1 || d > 31) return BB_DIN_INVALID;
    if (calendar == BB_DIN_JALALI && y < BB_DIN_ISO_YMIN) {
        int jy, jm, jd;
        if (y < 1279) return BB_DIN_RANGE;                       /* before Gregorian 1900-03-21 */
        if ((m <= 6 && d > 31) || (m > 6 && m < 12 && d > 30) || (m == 12 && d > 30)) return BB_DIN_INVALID;
        bb_from_jalali(y, m, d, &gy, &gm, &gd);
        if (!gy) return BB_DIN_INVALID;                          /* e.g. 30 Esfand of a common year */
        bb_to_jalali(gy, gm, gd, &jy, &jm, &jd);
        if (jy != y || jm != m || jd != d) return BB_DIN_INVALID;   /* exact round trip or nothing */
    } else {
        gy = y; gm = m; gd = d;
        if (d > greg_mlen(gy, gm)) return BB_DIN_INVALID;
    }
    if (gy < BB_DIN_ISO_YMIN || gy > BB_DIN_ISO_YMAX) return BB_DIN_RANGE;
    if (iso_out) snprintf(iso_out, 11, "%04d-%02d-%02d", gy, gm, gd);
    return BB_DIN_OK;
}

size_t bb_date_input_format(const char *iso, int calendar, int locale, int digits_pref, char *out, size_t cap) {
    char raw[24];
    int y, m, d;
    if (!out || !cap) return 0;
    out[0] = 0;
    if (!iso || !iso[0]) return 0;
    if (!bb_date_iso_valid(iso)) { snprintf(out, cap, "%s", iso); return 0; }
    y = (iso[0] - '0') * 1000 + (iso[1] - '0') * 100 + (iso[2] - '0') * 10 + (iso[3] - '0');
    m = (iso[5] - '0') * 10 + (iso[6] - '0');
    d = (iso[8] - '0') * 10 + (iso[9] - '0');
    if (calendar == BB_DIN_JALALI) {
        int jy, jm, jd;
        bb_to_jalali(y, m, d, &jy, &jm, &jd);
        y = jy; m = jm; d = jd;
    }
    snprintf(raw, sizeof raw, "%04d/%02d/%02d", y, m, d);
    return bb_digits(locale, digits_pref, raw, out, cap);
}

int bb_date_input_same(const char *text, int calendar, const char *iso) {
    char got[11];
    int rc = bb_date_input_parse(text, calendar, got);
    if (rc == BB_DIN_EMPTY) return !iso || !iso[0];
    return rc == BB_DIN_OK && iso && !strcmp(got, iso);
}

void bb_date_ymd(int calendar, int days, int *y, int *m, int *d) {
    bb_date g = bb_civil_from_days(days);
    if (calendar == BB_DIN_JALALI) bb_to_jalali(g.y, g.m, g.d, y, m, d);
    else { *y = g.y; *m = g.m; *d = g.d; }
}

int bb_date_month(int calendar, int y, int m, int *first_day, int *length) {
    *first_day = *length = 0;
    if (m < 1 || m > 12) return -1;
    if (calendar == BB_DIN_JALALI) {
        int gy, gm, gd, ny = m == 12 ? y + 1 : y, nm = m == 12 ? 1 : m + 1, a, b;
        if (y < 1 || y > 9000) return -1;
        bb_from_jalali(y, m, 1, &gy, &gm, &gd);
        if (!gy) return -1;
        a = bb_days_from_civil(gy, gm, gd);
        bb_from_jalali(ny, nm, 1, &gy, &gm, &gd);
        if (!gy) return -1;
        b = bb_days_from_civil(gy, gm, gd);
        if (b - a < 29 || b - a > 31) return -1;
        *first_day = a;
        *length = b - a;
        return 0;
    }
    if (y < 1 || y > 9999) return -1;
    *first_day = bb_days_from_civil(y, m, 1);
    *length = greg_mlen(y, m);
    return 0;
}
