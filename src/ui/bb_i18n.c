/* FA/EN catalogs, digits, bidi isolation, product identity and calendar helpers (owner: B-UI).
 * Catalog text is generated from assets/i18n/{en,fa}.json (key parity enforced at build time).
 * Calendar: Jalali conversion is the arithmetic algorithm used by the approved prototype
 * (docs/design/prototype/src/components.mjs toJalali, and PR #9 apps/lab_screens.c lab_jalali @ e078bf7), ported to C;
 * civil-day arithmetic is Howard Hinnant's public-domain days_from_civil. Week start: FA Saturday, EN Monday
 * (DESIGN: "Saturday start in FA"; brief B2 "Saturday FA / Monday EN calendar weeks"). */
#include "bb_ui_core.h"
#include <string.h>

static int g_missing;

const char *bb_tr(int locale, const char *key) {
    int lo = 0, hi = BB_I18N_COUNT - 1;
    if (!key) return "";
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        int c = strcmp(bb_gen_i18n[mid].key, key);
        if (!c) return locale == BBF_LOCALE_FA ? bb_gen_i18n[mid].fa : bb_gen_i18n[mid].en;
        if (c < 0) lo = mid + 1;
        else hi = mid - 1;
    }
    g_missing++;
    return key;
}

int bb_tr_missing_count(void) { return g_missing; }

size_t bb_digits(int locale, int pref, const char *in, char *out, size_t cap) {
    static const char *fa_digit[10] = { "\xDB\xB0", "\xDB\xB1", "\xDB\xB2", "\xDB\xB3", "\xDB\xB4",
                                        "\xDB\xB5", "\xDB\xB6", "\xDB\xB7", "\xDB\xB8", "\xDB\xB9" };
    int persian = pref == BB_DIGITS_PERSIAN || (pref == BB_DIGITS_FOLLOW && locale == BBF_LOCALE_FA);
    size_t n = 0;
    if (!out || !cap) return 0;
    for (; in && *in; in++) {
        const char *rep = NULL;
        char one[2] = { *in, 0 };
        if (persian && *in >= '0' && *in <= '9') rep = fa_digit[*in - '0'];
        else if (persian && *in == '.') rep = "\xD9\xAB";   /* U+066B ARABIC DECIMAL SEPARATOR */
        else if (persian && *in == ',') rep = "\xD9\xAC";   /* U+066C ARABIC THOUSANDS SEPARATOR */
        else if (persian && *in == '%') rep = "\xD9\xAA";   /* U+066A ARABIC PERCENT SIGN */
        else rep = one;
        if (n + strlen(rep) + 1 > cap) break;
        memcpy(out + n, rep, strlen(rep));
        n += strlen(rep);
    }
    out[n] = 0;
    return n;
}

size_t bb_bidi_isolate_ltr(const char *in, char *out, size_t cap) {
    size_t len = in ? strlen(in) : 0;
    if (!out || cap < len + 7) { if (out && cap) out[0] = 0; return 0; }
    memcpy(out, "\xE2\x81\xA6", 3);              /* U+2066 LEFT-TO-RIGHT ISOLATE */
    memcpy(out + 3, in ? in : "", len);
    memcpy(out + 3 + len, "\xE2\x81\xA9", 3);    /* U+2069 POP DIRECTIONAL ISOLATE */
    out[len + 6] = 0;
    return len + 6;
}

int bb_text_has_rtl(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    while (p && *p) {
        unsigned cp;
        if (*p < 0x80) { p++; continue; }
        if ((*p & 0xE0) == 0xC0 && p[1]) { cp = ((p[0] & 0x1Fu) << 6) | (p[1] & 0x3Fu); p += 2; }
        else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) { cp = ((p[0] & 0x0Fu) << 12) | ((p[1] & 0x3Fu) << 6) | (p[2] & 0x3Fu); p += 3; }
        else { p++; continue; }
        if ((cp >= 0x0590 && cp <= 0x08FF) || (cp >= 0xFB1D && cp <= 0xFDFF) || (cp >= 0xFE70 && cp <= 0xFEFF)) return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ identity (assets/ui/identity.json) */
#define PICK(l, a, b) ((l) == BBF_LOCALE_FA ? (b) : (a))
const char *bb_identity_name(int l) { return PICK(l, bb_gen_id.name_en, bb_gen_id.name_fa); }
const char *bb_identity_short(int l) { return PICK(l, bb_gen_id.short_en, bb_gen_id.short_fa); }
const char *bb_identity_tagline(int l) { return PICK(l, bb_gen_id.tagline_en, bb_gen_id.tagline_fa); }
const char *bb_identity_publisher(int l) { return PICK(l, bb_gen_id.publisher_en, bb_gen_id.publisher_fa); }
const char *bb_identity_about(int l) { return PICK(l, bb_gen_id.about_en, bb_gen_id.about_fa); }

/* ------------------------------------------------------------------ calendar */
int bb_days_from_civil(int y, int m, int d) {
    int era, yoe, doy, doe;
    y -= m <= 2;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = y - era * 400;
    doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

bb_date bb_civil_from_days(int z) {
    bb_date r;
    int era, doe, yoe, doy, mp;
    z += 719468;
    era = (z >= 0 ? z : z - 146096) / 146097;
    doe = z - era * 146097;
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    r.y = yoe + era * 400;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    r.d = doy - (153 * mp + 2) / 5 + 1;
    r.m = mp + (mp < 10 ? 3 : -9);
    r.y += r.m <= 2;
    return r;
}

int bb_weekday(int days) {   /* 1970-01-01 was a Thursday (3 with Monday = 0) */
    int w = (days + 3) % 7;
    return w < 0 ? w + 7 : w;
}

void bb_to_jalali(int gy, int gm, int gd, int *jy, int *jm, int *jd) {
    static const int g_d_m[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    int gy2 = gm > 2 ? gy + 1 : gy;
    long days = 355666L + 365L * gy + (gy2 + 3) / 4 - (gy2 + 99) / 100 + (gy2 + 399) / 400 + gd + g_d_m[gm - 1];
    long y = -1595 + 33 * (days / 12053);
    days %= 12053;
    y += 4 * (days / 1461);
    days %= 1461;
    if (days > 365) {
        y += (days - 1) / 365;
        days = (days - 1) % 365;
    }
    *jy = (int)y;
    *jm = days < 186 ? 1 + (int)(days / 31) : 7 + (int)((days - 186) / 30);
    *jd = 1 + (int)(days < 186 ? days % 31 : (days - 186) % 30);
}

void bb_from_jalali(int jy, int jm, int jd, int *gy, int *gm, int *gd) {
    /* inverse by search around the estimate: exact for every date the forward function maps */
    int est = bb_days_from_civil(jy + 621, 3, 21) + (jm <= 6 ? (jm - 1) * 31 : 186 + (jm - 7) * 30) + jd - 1;
    int k;
    for (k = -3; k <= 3; k++) {
        bb_date g = bb_civil_from_days(est + k);
        int y, m, d;
        bb_to_jalali(g.y, g.m, g.d, &y, &m, &d);
        if (y == jy && m == jm && d == jd) { *gy = g.y; *gm = g.m; *gd = g.d; return; }
    }
    *gy = *gm = *gd = 0;
}

int bb_week_start(int locale) { return locale == BBF_LOCALE_FA ? 5 : 0; }

int bb_week_first_day(int days, int locale) {
    int off = bb_weekday(days) - bb_week_start(locale);
    if (off < 0) off += 7;
    return days - off;
}
