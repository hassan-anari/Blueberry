/* Shared presentation foundation — see bb_present.h (owner: BB-UX02). Portable C, no CUI. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L   /* localtime_r / gmtime_r */
#endif
#include "bb_present.h"
#include "bb_ui_core.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

/* ------------------------------------------------------------------ statuses */
typedef struct { int code; const char *slug; int tone; } st_row;
static const st_row k_status[] = {
    { BBF_OK, "ok", BB_TONE_SUCCESS },
    { BBF_CANCELLED, "cancelled", BB_TONE_NEUTRAL },
    { BBF_E_ARG, "arg", BB_TONE_ERROR },
    { BBF_E_IO, "io", BB_TONE_ERROR },
    { BBF_E_NOT_FOUND, "not_found", BB_TONE_WARNING },
    { BBF_E_FORMAT, "format", BB_TONE_ERROR },
    { BBF_E_VERIFY, "verify", BB_TONE_ERROR },
    { BBF_E_UNTRUSTED, "untrusted", BB_TONE_ERROR },
    { BBF_E_INCOMPATIBLE, "incompatible", BB_TONE_WARNING },
    { BBF_E_DEPENDENCY, "dependency", BB_TONE_WARNING },
    { BBF_E_UNSAFE, "unsafe", BB_TONE_ERROR },
    { BBF_E_BUSY, "busy", BB_TONE_WARNING },
    { BBF_E_STATE, "state", BB_TONE_WARNING },
    { BBF_E_NETWORK, "network", BB_TONE_WARNING },
    { BBF_E_INTERRUPTED, "interrupted", BB_TONE_WARNING },
    { BBF_E_CONFLICT, "conflict", BB_TONE_WARNING },
    { BBF_E_FORBIDDEN, "forbidden", BB_TONE_ERROR },
    { BBF_E_OFFLINE, "offline", BB_TONE_WARNING },
    { BBF_E_UNKNOWN_OUTCOME, "unknown_outcome", BB_TONE_WARNING },
    { BBF_E_DB, "db", BB_TONE_ERROR },
    { BBF_E_MODULE, "module", BB_TONE_ERROR },
    { BBF_E_UNSUPPORTED, "unsupported", BB_TONE_NEUTRAL },
    { BBF_E_TIMEOUT, "timeout", BB_TONE_WARNING },
    { BBF_E_DISK_FULL, "disk_full", BB_TONE_ERROR },
    { BBF_E_NOT_IMPLEMENTED, "not_implemented", BB_TONE_NEUTRAL },
    { BBF_E_UNAVAILABLE, "unavailable", BB_TONE_NEUTRAL },
    { BBF_E_INTERNAL, "internal", BB_TONE_ERROR },
};

static const st_row *st_find(int code) {
    size_t i;
    for (i = 0; i < sizeof k_status / sizeof k_status[0]; i++) if (k_status[i].code == code) return &k_status[i];
    return &k_status[sizeof k_status / sizeof k_status[0] - 1];   /* unknown values read as "internal" */
}

const char *bb_status_text(int locale, int code) {
    char key[64];
    snprintf(key, sizeof key, "status.%s", st_find(code)->slug);
    return bb_tr(locale, key);
}
const char *bb_status_action(int locale, int code) {
    char key[64];
    if (code == BBF_OK) return "";
    snprintf(key, sizeof key, "status.%s.action", st_find(code)->slug);
    return bb_tr(locale, key);
}
int bb_status_tone(int code) { return st_find(code)->tone; }

size_t bb_status_detail(int code, char *out, size_t cap) {
    char raw[80];
    snprintf(raw, sizeof raw, "%s (%d)", bbf_status_name(code), code);
    return bb_bidi_isolate_ltr(raw, out, cap);
}
size_t bb_status_sentence(int locale, int code, char *out, size_t cap) {
    const char *a = bb_status_action(locale, code);
    int n;
    if (!out || !cap) return 0;
    n = snprintf(out, cap, *a ? "%s. %s" : "%s", bb_status_text(locale, code), a);
    return n < 0 ? 0 : (size_t)n >= cap ? cap - 1 : (size_t)n;
}
const char *bb_health_text(int locale, int code) {
    if (code == BBF_OK) return bb_tr(locale, "health.ok");
    if (code == BBF_E_UNAVAILABLE || code == BBF_E_NOT_IMPLEMENTED || code == BBF_E_UNSUPPORTED)
        return bb_tr(locale, "health.unavailable");
    return bb_tr(locale, "health.problem");
}

/* ------------------------------------------------------------------ display names */
static const char *const k_untitled[BB_NAME_KIND_COUNT] = {
    "name.untitled.workspace", "name.untitled.brand", "name.untitled.content", "name.untitled.asset",
    "name.untitled.template", "name.untitled.object", "name.untitled.scene", "name.untitled.project",
    "name.untitled.conversation", "name.untitled.scope" };

static size_t copy_out(const char *s, char *out, size_t cap) {
    size_t n;
    if (!out || !cap) return 0;
    n = strlen(s);
    if (n >= cap) {   /* never cut inside a UTF-8 sequence */
        n = cap - 1;
        while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    }
    memcpy(out, s, n);
    out[n] = 0;
    return n;
}

size_t bb_display_name(int locale, int kind, const char *name, char *out, size_t cap) {
    const char *p = name;
    while (p && (*p == ' ' || *p == '\t')) p++;
    if (p && *p) return copy_out(name, out, cap);
    if (kind < 0 || kind >= BB_NAME_KIND_COUNT) kind = BB_NAME_CONTENT;
    return copy_out(bb_tr(locale, k_untitled[kind]), out, cap);
}

size_t bb_humanize_key(const char *key, char *out, size_t cap) {
    size_t n = 0;
    int first = 1;
    const char *k0 = key;
    if (!out || !cap) return 0;
    for (; key && *key; key++) if ((unsigned char)*key >= 0x80) return copy_out(k0, out, cap);   /* not ASCII: as-is */
    for (key = k0; key && *key && n + 1 < cap; key++) {
        char c = *key;
        if (c == '_' || c == '-' || c == '.') c = ' ';
        else if (first && c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if (c != ' ' || (n && out[n - 1] != ' ')) out[n++] = c;
        first = 0;
    }
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
    return n;
}

static int is_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
int bb_looks_like_id(const char *s) {
    size_t i, run = 0, best = 0, digits = 0, len;
    if (!s || !*s) return 0;
    len = strlen(s);
    if (strchr(s, ' ')) return 0;
    for (i = 0; i < len; i++) {
        if (is_hex(s[i])) { run++; if (run > best) best = run; } else run = 0;
        if (s[i] >= '0' && s[i] <= '9') digits++;
    }
    if (best >= 8 && digits >= 2) return 1;                          /* UUID / hash / short id */
    if (len >= 4 && s[0] >= 'a' && s[0] <= 'z' && digits >= 3 && digits + 1 >= len) return 1;   /* w000008 */
    if (strchr(s, '@') && strchr(s, '.')) return 1;                   /* bb.pkg@1.0.0 */
    return 0;
}

/* ------------------------------------------------------------------ date / time */
static int num(const char *s, int n, int *v) {
    int i, r = 0;
    for (i = 0; i < n; i++) { if (s[i] < '0' || s[i] > '9') return -1; r = r * 10 + (s[i] - '0'); }
    *v = r;
    return 0;
}

int bb_parse_iso(const char *iso, long long *unix_s) {
    int y, mo, d, h, mi, se = 0, off = 0;
    const char *p;
    if (!iso || strlen(iso) < 16 || !unix_s) return -1;
    if (num(iso, 4, &y) || iso[4] != '-' || num(iso + 5, 2, &mo) || iso[7] != '-' || num(iso + 8, 2, &d) ||
        (iso[10] != 'T' && iso[10] != ' ') || num(iso + 11, 2, &h) || iso[13] != ':' || num(iso + 14, 2, &mi))
        return -1;
    p = iso + 16;
    if (*p == ':') { if (num(p + 1, 2, &se)) return -1; p += 3; }
    if (*p == '.') { p++; while (*p >= '0' && *p <= '9') p++; }
    if (*p == '+' || *p == '-') {
        int oh, om;
        if (num(p + 1, 2, &oh) || p[3] != ':' || num(p + 4, 2, &om)) return -1;
        off = (oh * 60 + om) * (*p == '-' ? -1 : 1);
    } else if (*p && *p != 'Z' && *p != 'z') return -1;
    if (mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || se > 60) return -1;
    *unix_s = (long long)bb_days_from_civil(y, mo, d) * 86400LL + h * 3600LL + mi * 60LL + se - off * 60LL;
    return 0;
}

int bb_local_offset_min(long long unix_s) {
    time_t t = (time_t)unix_s;
    struct tm lt, gt;
#ifdef _WIN32
    if (localtime_s(&lt, &t) || gmtime_s(&gt, &t)) return 0;
#else
    if (!localtime_r(&t, &lt) || !gmtime_r(&t, &gt)) return 0;
#endif
    {
        long long l = (long long)bb_days_from_civil(lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday) * 1440 + lt.tm_hour * 60 + lt.tm_min;
        long long g = (long long)bb_days_from_civil(gt.tm_year + 1900, gt.tm_mon + 1, gt.tm_mday) * 1440 + gt.tm_hour * 60 + gt.tm_min;
        return (int)(l - g);
    }
}

/* "{n} min ago" -> "5 min ago" (catalog strings are never used as format strings) */
static void subst_n(const char *tpl, int n, char *out, size_t cap) {
    const char *p = strstr(tpl, "{n}");
    if (!p) { snprintf(out, cap, "%s", tpl); return; }
    snprintf(out, cap, "%.*s%d%s", (int)(p - tpl), tpl, n, p + 3);
}

static size_t loc_digits(int locale, int pref, const char *in, char *out, size_t cap) {
    return bb_digits(locale, pref, in, out, cap);
}

static void date_words(int locale, int calendar, int days, char *out, size_t cap) {
    bb_date g = bb_civil_from_days(days);
    char key[24];
    if (calendar == BB_CAL_FOLLOW_LOCALE) calendar = locale == BBF_LOCALE_FA ? BB_CAL_JALALI : BB_CAL_GREGORIAN;
    if (calendar == BB_CAL_JALALI) {
        int jy, jm, jd;
        bb_to_jalali(g.y, g.m, g.d, &jy, &jm, &jd);
        snprintf(key, sizeof key, "cal.jm.%d", jm - 1);
        snprintf(out, cap, "%d %s %d", jd, bb_tr(locale, key), jy);
    } else {
        snprintf(key, sizeof key, "cal.gm.%d", g.m - 1);
        snprintf(out, cap, "%d %s %d", g.d, bb_tr(locale, key), g.y);
    }
}

size_t bb_fmt_datetime(int locale, int digits_pref, int calendar, long long unix_s, long long now_s, int offset_min,
                       int flags, char *out, size_t cap) {
    char raw[160], date[96], hm[16];
    long long local = unix_s + offset_min * 60LL, lnow = now_s + offset_min * 60LL;
    int days = (int)((local >= 0 ? local : local - 86399) / 86400), ndays = (int)((lnow >= 0 ? lnow : lnow - 86399) / 86400);
    int sec = (int)(local - (long long)days * 86400), diff = (int)(now_s - unix_s);
    if (!out || !cap) return 0;
    snprintf(hm, sizeof hm, "%02d:%02d", sec / 3600, (sec / 60) % 60);
    date_words(locale, calendar, days, date, sizeof date);
    if (flags & BB_DT_DATE_ONLY) snprintf(raw, sizeof raw, "%s", date);
    else if ((flags & BB_DT_RELATIVE) && diff >= 0 && diff < 60) snprintf(raw, sizeof raw, "%s", bb_tr(locale, "time.just_now"));
    else if ((flags & BB_DT_RELATIVE) && diff >= 0 && diff < 3600)
        subst_n(bb_tr(locale, "time.min_ago"), diff / 60, raw, sizeof raw);
    else if ((flags & BB_DT_RELATIVE) && days == ndays) snprintf(raw, sizeof raw, "%s %s", bb_tr(locale, "time.today"), hm);
    else if ((flags & BB_DT_RELATIVE) && days == ndays - 1) snprintf(raw, sizeof raw, "%s %s", bb_tr(locale, "time.yesterday"), hm);
    else snprintf(raw, sizeof raw, "%s, %s", date, hm);
    if (flags & BB_DT_WITH_ZONE) {
        size_t n = strlen(raw);
        int a = offset_min < 0 ? -offset_min : offset_min;
        snprintf(raw + n, sizeof raw - n, " (UTC%c%02d:%02d)", offset_min < 0 ? '-' : '+', a / 60, a % 60);
    }
    return loc_digits(locale, digits_pref, raw, out, cap);
}

size_t bb_fmt_when(int locale, int digits_pref, const char *iso, char *out, size_t cap) {
    long long t;
    long long now = (long long)time(NULL);
    if (bb_parse_iso(iso, &t)) return copy_out(iso ? iso : "", out, cap);
    return bb_fmt_datetime(locale, digits_pref, BB_CAL_FOLLOW_LOCALE, t, now, bb_local_offset_min(t), BB_DT_RELATIVE, out, cap);
}

/* ------------------------------------------------------------------ numbers and durations */
size_t bb_fmt_number(int locale, int digits_pref, long long v, char *out, size_t cap) {
    char d[32], g[48];
    int n, i, j = 0, neg = v < 0;
    unsigned long long u = neg ? (unsigned long long)(-(v + 1)) + 1 : (unsigned long long)v;
    n = snprintf(d, sizeof d, "%llu", u);
    if (neg) g[j++] = '-';
    for (i = 0; i < n; i++) {
        g[j++] = d[i];
        if ((n - i - 1) > 0 && (n - i - 1) % 3 == 0) g[j++] = ',';
    }
    g[j] = 0;
    return loc_digits(locale, digits_pref, g, out, cap);
}

size_t bb_fmt_bytes(int locale, int digits_pref, unsigned long long b, char *out, size_t cap) {
    static const char *const unit[] = { "unit.b", "unit.kb", "unit.mb", "unit.gb", "unit.tb" };
    char raw[48];
    double v = (double)b;
    int u = 0;
    while (v >= 1000.0 && u < 4) { v /= 1000.0; u++; }
    if (u == 0) snprintf(raw, sizeof raw, "%llu %s", b, bb_tr(locale, unit[0]));
    else snprintf(raw, sizeof raw, v < 10 ? "%.1f %s" : "%.0f %s", v, bb_tr(locale, unit[u]));
    return loc_digits(locale, digits_pref, raw, out, cap);
}

size_t bb_fmt_duration(int locale, int digits_pref, long long ms, int style, char *out, size_t cap) {
    char raw[40];
    long long a = ms < 0 ? -ms : ms;
    long long h = a / 3600000, m = (a / 60000) % 60, s = (a / 1000) % 60, f = a % 1000;
    const char *sign = ms < 0 ? "-" : "";
    if (style == BB_DUR_PRECISE) {
        if (h) snprintf(raw, sizeof raw, "%s%lld:%02lld:%02lld.%03lld", sign, h, m, s, f);
        else snprintf(raw, sizeof raw, "%s%02lld:%02lld.%03lld", sign, m, s, f);
    } else {
        if (h) snprintf(raw, sizeof raw, "%s%lld:%02lld:%02lld", sign, h, m, s);
        else snprintf(raw, sizeof raw, "%s%lld:%02lld", sign, m, s);
    }
    return loc_digits(locale, digits_pref, raw, out, cap);
}

/* ------------------------------------------------------------------ user text */
static size_t wrap(const char *open, const char *s, char *out, size_t cap) {
    size_t len = s ? strlen(s) : 0;
    if (!out || cap < len + 7) { if (out && cap) out[0] = 0; return 0; }
    memcpy(out, open, 3);
    memcpy(out + 3, s ? s : "", len);
    memcpy(out + 3 + len, "\xE2\x81\xA9", 3);   /* U+2069 PDI */
    out[len + 6] = 0;
    return len + 6;
}
size_t bb_fmt_path(const char *path, char *out, size_t cap) { return wrap("\xE2\x81\xA6", path, out, cap); }        /* LRI */
size_t bb_fmt_user_name(const char *name, char *out, size_t cap) { return wrap("\xE2\x81\xA8", name, out, cap); }   /* FSI */

int bb_text_auto_dir(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    while (p && *p) {
        unsigned cp;
        if (*p < 0x80) {
            if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) return 0;
            p++;
            continue;
        }
        if ((*p & 0xE0) == 0xC0 && p[1]) { cp = ((p[0] & 0x1Fu) << 6) | (p[1] & 0x3Fu); p += 2; }
        else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) { cp = ((p[0] & 0x0Fu) << 12) | ((p[1] & 0x3Fu) << 6) | (p[2] & 0x3Fu); p += 3; }
        else if ((*p & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) { p += 4; continue; }
        else { p++; continue; }
        if ((cp >= 0x0590 && cp <= 0x08FF) || (cp >= 0xFB1D && cp <= 0xFDFF) || (cp >= 0xFE70 && cp <= 0xFEFF)) return 1;
        if ((cp >= 0x00C0 && cp <= 0x024F) || (cp >= 0x0370 && cp <= 0x052F)) return 0;   /* Latin ext., Greek, Cyrillic */
    }
    return -1;
}
