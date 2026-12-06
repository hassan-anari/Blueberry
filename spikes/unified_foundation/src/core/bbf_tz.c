/* Time-zone presentation boundary - see include/bbf/bbf_tz.h. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_tz.h"
#include "bbf/bbf_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <wchar.h>
#else
#include <unistd.h>
#endif

/* days from civil (proleptic Gregorian), H. Hinnant's algorithm */
static int64_t days_from_civil(int64_t y, int m, int d) {
    int64_t era, yoe, doy, doe;
    y -= m <= 2; era = (y >= 0 ? y : y - 399) / 400; yoe = y - era * 400;
    doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}
static void civil_from_days(int64_t z, int *y, int *m, int *d) {
    int64_t era, doe, yoe, doy, mp;
    z += 719468; era = (z >= 0 ? z : z - 146096) / 146097; doe = z - era * 146097;
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365; doy = doe - (365 * yoe + yoe / 4 - yoe / 100); mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1); *m = (int)(mp < 10 ? mp + 3 : mp - 9); *y = (int)(yoe + era * 400 + (*m <= 2));
}
static int64_t floordiv(int64_t a, int64_t b) { return a / b - ((a % b != 0) && ((a < 0) != (b < 0))); }

#ifdef _WIN32
/* ---------------------------------------------------------------- Windows: CLDR windowsZones subset (IANA -> key) */
static const char *const MAP[][2] = {
    { "Asia/Tehran", "Iran Standard Time" }, { "UTC", "UTC" }, { "Etc/UTC", "UTC" }, { "Etc/GMT", "UTC" },
    { "Asia/Kabul", "Afghanistan Standard Time" }, { "Asia/Dubai", "Arabian Standard Time" }, { "Asia/Baghdad", "Arabic Standard Time" },
    { "Asia/Riyadh", "Arab Standard Time" }, { "Europe/Istanbul", "Turkey Standard Time" }, { "Asia/Baku", "Azerbaijan Standard Time" },
    { "Asia/Yerevan", "Caucasus Standard Time" }, { "Asia/Karachi", "Pakistan Standard Time" }, { "Asia/Kolkata", "India Standard Time" },
    { "Europe/London", "GMT Standard Time" }, { "Europe/Berlin", "W. Europe Standard Time" }, { "Europe/Amsterdam", "W. Europe Standard Time" },
    { "Europe/Stockholm", "W. Europe Standard Time" }, { "Europe/Paris", "Romance Standard Time" }, { "Europe/Moscow", "Russian Standard Time" },
    { "America/New_York", "Eastern Standard Time" }, { "America/Toronto", "Eastern Standard Time" }, { "America/Chicago", "Central Standard Time" },
    { "America/Denver", "Mountain Standard Time" }, { "America/Los_Angeles", "Pacific Standard Time" }, { "America/Vancouver", "Pacific Standard Time" },
    { "Asia/Tokyo", "Tokyo Standard Time" }, { "Australia/Sydney", "AUS Eastern Standard Time" }, { "Asia/Shanghai", "China Standard Time" },
    { NULL, NULL } };
static const char *win_key(const char *iana) { int i; for (i = 0; MAP[i][0]; i++) if (!strcmp(MAP[i][0], iana)) return MAP[i][1]; return NULL; }
static int find_dtzi(const char *key, DYNAMIC_TIME_ZONE_INFORMATION *out) {
    DWORD i; wchar_t wk[128];
    if (!MultiByteToWideChar(CP_UTF8, 0, key, -1, wk, 128)) return 0;
    for (i = 0;; i++) {
        DYNAMIC_TIME_ZONE_INFORMATION d; DWORD r = EnumDynamicTimeZoneInformation(i, &d);
        if (r == ERROR_NO_MORE_ITEMS) return 0;
        if (r != ERROR_SUCCESS) continue;
        if (!wcscmp(d.TimeZoneKeyName, wk)) { *out = d; return 1; }
    }
}
static int win_offset(const char *iana, int64_t utc_ms, int *off) {
    const char *k = win_key(iana); DYNAMIC_TIME_ZONE_INFORMATION d; SYSTEMTIME u, l; int y, m, dd; int64_t days, sod, lms;
    if (!k || !find_dtzi(k, &d)) return BBF_E_NOT_FOUND;
    days = floordiv(utc_ms, 86400000LL); sod = utc_ms - days * 86400000LL; civil_from_days(days, &y, &m, &dd);
    memset(&u, 0, sizeof u); u.wYear = (WORD)y; u.wMonth = (WORD)m; u.wDay = (WORD)dd; u.wHour = (WORD)(sod / 3600000); u.wMinute = (WORD)(sod / 60000 % 60); u.wSecond = (WORD)(sod / 1000 % 60);
    if (!SystemTimeToTzSpecificLocalTimeEx(&d, &u, &l)) return BBF_E_NOT_FOUND;
    lms = days_from_civil(l.wYear, l.wMonth, l.wDay) * 86400000LL + l.wHour * 3600000LL + l.wMinute * 60000LL + l.wSecond * 1000LL;
    *off = (int)((lms - (utc_ms - utc_ms % 1000)) / 60000);
    return 0;
}
const char *bbf_tz_provider(void) { return "windows-dynamic-tz"; }
const char *bbf_tz_system(char *buf, int cap) {
    DYNAMIC_TIME_ZONE_INFORMATION d; char key[128]; int i;
    bbf_strlcpy(buf, "UTC", (size_t)cap);
    if (GetDynamicTimeZoneInformation(&d) == TIME_ZONE_ID_INVALID) return buf;
    WideCharToMultiByte(CP_UTF8, 0, d.TimeZoneKeyName, -1, key, sizeof key, NULL, NULL);
    for (i = 0; MAP[i][0]; i++) if (!strcmp(MAP[i][1], key)) { bbf_strlcpy(buf, MAP[i][0], (size_t)cap); break; }
    return buf;
}
#define PROVIDER_OFFSET win_offset
#else
/* ---------------------------------------------------------------- POSIX: TZif (RFC 8536) v1/v2+ reader */
static char g_prov[300] = "tzif";
static uint32_t be32(const unsigned char *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static int64_t be64(const unsigned char *p) { return (int64_t)(((uint64_t)be32(p) << 32) | be32(p + 4)); }
static int valid_name(const char *s) {
    if (!s || !*s || *s == '/' || strstr(s, "..")) return 0;
    for (; *s; s++) if (!((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '/' || *s == '_' || *s == '-' || *s == '+')) return 0;
    return 1;
}
/* POSIX TZ footer (RFC 8536 s3.3), used after the last explicit transition (slim TZif files stop early).
 * Supports "STDoff[DST[off][,Mm.w.d[/time],Mm.w.d[/time]]]" which is what tzdata emits; returns 0 when parsed. */
static const char *pname(const char *s) { if (*s == '<') { while (*s && *s != '>') s++; return *s ? s + 1 : s; } while ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z')) s++; return s; }
static const char *phms(const char *s, int *secs) {   /* [+-]hh[:mm[:ss]] -> seconds */
    int sign = 1, h = 0, m = 0, x = 0;
    if (*s == '+' || *s == '-') { if (*s == '-') sign = -1; s++; }
    while (*s >= '0' && *s <= '9') h = h * 10 + (*s++ - '0');
    if (*s == ':') { s++; while (*s >= '0' && *s <= '9') m = m * 10 + (*s++ - '0'); }
    if (*s == ':') { s++; while (*s >= '0' && *s <= '9') x = x * 10 + (*s++ - '0'); }
    *secs = sign * (h * 3600 + m * 60 + x); return s;
}
typedef struct prule { int m, w, d, t; } prule;
static const char *prul(const char *s, prule *r) {
    if (*s != 'M') return NULL;
    r->m = (int)strtol(s + 1, (char **)&s, 10); if (*s != '.') return NULL;
    r->w = (int)strtol(s + 1, (char **)&s, 10); if (*s != '.') return NULL;
    r->d = (int)strtol(s + 1, (char **)&s, 10); r->t = 7200;
    if (*s == '/') s = phms(s + 1, &r->t);
    return s;
}
static int64_t rule_local_secs(int y, const prule *r) {   /* local seconds since epoch of the rule instant in year y */
    int64_t first = days_from_civil(y, r->m, 1); int wd = (int)(((first % 7) + 11) % 7), day, dim;
    static const int mdays[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    dim = mdays[r->m - 1] + (r->m == 2 && ((y % 4 == 0 && y % 100) || y % 400 == 0));
    day = 1 + ((r->d - wd + 7) % 7) + (r->w - 1) * 7;
    while (day > dim) day -= 7;
    return (first + day - 1) * 86400 + r->t;
}
static int footer_offset(const char *ft, int64_t t, int *off) {
    const char *s = pname(ft); int stdo, dsto; prule a, b; int y, m, d; int64_t sa, sb;
    if (s == ft) return -1;
    s = phms(s, &stdo); stdo = -stdo;                     /* POSIX sign is inverted */
    if (!*s || *s == '\n') { *off = stdo / 60; return 0; }
    s = pname(s); dsto = stdo + 3600;
    if (*s && *s != ',') { s = phms(s, &dsto); dsto = -dsto; }
    if (*s != ',' || !(s = prul(s + 1, &a)) || *s != ',' || !(s = prul(s + 1, &b))) return -1;
    civil_from_days(floordiv(t, 86400), &y, &m, &d);
    sa = rule_local_secs(y, &a) - stdo; sb = rule_local_secs(y, &b) - dsto;   /* to UTC */
    if (sa < sb) *off = (t >= sa && t < sb ? dsto : stdo) / 60;              /* northern hemisphere */
    else *off = (t >= sb && t < sa ? stdo : dsto) / 60;                     /* southern */
    return 0;
}
static int posix_offset(const char *iana, int64_t utc_ms, int *off) {
    char path[600]; const char *dir = getenv("TZDIR"); FILE *f; unsigned char *b; long n; int64_t t = floordiv(utc_ms, 1000);
    const unsigned char *p, *h; uint32_t isutc, isstd, leap, timecnt, typecnt, charcnt; int v2, tsz, i, idx = -1; const unsigned char *times, *types, *tt;
    if (!valid_name(iana)) return BBF_E_ARG;
    snprintf(path, sizeof path, "%s/%s", dir && *dir ? dir : "/usr/share/zoneinfo", iana);
    if (!(f = fopen(path, "rb"))) return BBF_E_NOT_FOUND;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n < 44 || n > (1 << 20)) { fclose(f); return BBF_E_NOT_FOUND; }
    b = (unsigned char *)malloc((size_t)n);
    if (fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); return BBF_E_NOT_FOUND; }
    fclose(f);
    if (memcmp(b, "TZif", 4)) { free(b); return BBF_E_NOT_FOUND; }
    h = b; v2 = h[4] >= '2'; tsz = 4;
#define HDR(h) do { isutc = be32(h + 20); isstd = be32(h + 24); leap = be32(h + 28); timecnt = be32(h + 32); typecnt = be32(h + 36); charcnt = be32(h + 40); } while (0)
    HDR(h);
    if (v2) {   /* skip the v1 block, use the 64-bit block */
        long skip = 44 + (long)timecnt * 5 + (long)typecnt * 6 + (long)charcnt + (long)leap * 8 + (long)isstd + (long)isutc;
        if (skip + 44 > n) { free(b); return BBF_E_NOT_FOUND; }
        h = b + skip; HDR(h); tsz = 8;
    }
    p = h + 44; times = p; types = times + (size_t)timecnt * tsz; tt = types + timecnt;
    if ((long)(tt - b) + (long)typecnt * 6 > n || typecnt == 0) { free(b); return BBF_E_NOT_FOUND; }
    for (i = 0; i < (int)timecnt; i++) { int64_t ti = tsz == 8 ? be64(times + (size_t)i * 8) : (int32_t)be32(times + (size_t)i * 4); if (ti <= t) idx = types[i]; else break; }
    if (v2 && i == (int)timecnt) {   /* past the last transition: the footer rule decides (if present and parseable) */
        const unsigned char *ftp = tt + (size_t)typecnt * 6 + charcnt + (size_t)leap * 12 + isstd + isutc;
        if (ftp < b + n && *ftp == '\n') { char ft[128]; int k = 0; ftp++; while (ftp < b + n && *ftp != '\n' && k < 127) ft[k++] = (char)*ftp++; ft[k] = 0;
            if (k && footer_offset(ft, t, off) == 0) { snprintf(g_prov, sizeof g_prov, "tzif-footer:%s", path); free(b); return 0; } }
    }
    if (idx < 0) { idx = 0; for (i = 0; i < (int)typecnt; i++) if (!tt[i * 6 + 4]) { idx = i; break; } }   /* first standard type */
    if (idx >= (int)typecnt) { free(b); return BBF_E_NOT_FOUND; }
    *off = (int32_t)be32(tt + idx * 6) / 60;
    snprintf(g_prov, sizeof g_prov, "tzif:%s", path);
    free(b);
#undef HDR
    return 0;
}
const char *bbf_tz_provider(void) { return g_prov; }
const char *bbf_tz_system(char *buf, int cap) {
    const char *e = getenv("TZ"); char l[600]; long r;
    bbf_strlcpy(buf, "UTC", (size_t)cap);
    if (e && *e && valid_name(e[0] == ':' ? e + 1 : e)) { bbf_strlcpy(buf, e[0] == ':' ? e + 1 : e, (size_t)cap); return buf; }
    {   r = (long)readlink("/etc/localtime", l, sizeof l - 1);
        if (r > 0) { char *z; l[r] = 0; z = strstr(l, "zoneinfo/"); if (z && valid_name(z + 9)) bbf_strlcpy(buf, z + 9, (size_t)cap); } }
    return buf;
}
#define PROVIDER_OFFSET posix_offset
#endif

int bbf_tz_utc_offset_min(const char *iana, int64_t utc_ms, int *off) {
    if (!iana || !off) return BBF_E_ARG;
    if (!strcmp(iana, "UTC") || !strcmp(iana, "Etc/UTC")) { *off = 0; return 0; }
    return PROVIDER_OFFSET(iana, utc_ms, off);
}
int bbf_tz_to_local(const char *iana, int64_t utc_ms, bbf_local_time *o) {
    int off, rc; int64_t l, days, sod;
    if ((rc = bbf_tz_utc_offset_min(iana, utc_ms, &off))) return rc;
    l = utc_ms + (int64_t)off * 60000; days = floordiv(l, 86400000LL); sod = l - days * 86400000LL;
    civil_from_days(days, &o->year, &o->month, &o->day);
    o->hour = (int)(sod / 3600000); o->minute = (int)(sod / 60000 % 60); o->second = (int)(sod / 1000 % 60);
    o->weekday = (int)(((days % 7) + 11) % 7);   /* 1970-01-01 was a Thursday (4) */
    o->utc_offset_min = off;
    return 0;
}
int bbf_tz_from_local(const char *iana, int y, int m, int d, int hh, int mi, int64_t *utc_ms) {
    int64_t wall = days_from_civil(y, m, d) * 86400000LL + hh * 3600000LL + mi * 60000LL, g1, g2; int o1, o2, rc;
    if ((rc = bbf_tz_utc_offset_min(iana, wall, &o1))) return rc;
    g1 = wall - (int64_t)o1 * 60000;
    if ((rc = bbf_tz_utc_offset_min(iana, g1, &o2))) return rc;
    g2 = wall - (int64_t)o2 * 60000;
    if (o2 != o1) {   /* near a transition: prefer a candidate that maps back to the wall time, earliest first */
        int c1, c2; bbf_tz_utc_offset_min(iana, g1, &c1); bbf_tz_utc_offset_min(iana, g2, &c2);
        if (g1 + (int64_t)c1 * 60000 == wall && g2 + (int64_t)c2 * 60000 == wall) *utc_ms = g1 < g2 ? g1 : g2;
        else if (g1 + (int64_t)c1 * 60000 == wall) *utc_ms = g1;
        else if (g2 + (int64_t)c2 * 60000 == wall) *utc_ms = g2;
        else *utc_ms = g1 > g2 ? g1 : g2;   /* gap: the later instant (moved forward) */
    } else *utc_ms = g1;
    return 0;
}
