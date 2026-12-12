/* C-STORAGE canonical research source key (PH04-DISC-I01 / PH04-DISC-INT01 C-2; PROPOSED include/bbf/bbf_storage_research.h).
 * Owner: C-STORAGE. Pure: no store, no SQLite, no network, no allocation. PH04-DISC-I02 (admission point DA-5): this file
 * is compiled in BOTH storage configurations (real SQLite store and BB_FETCH_DEPS=OFF stubs), so
 * bbf_research_source_key answers the same key or the same refusal everywhere. */
#include "bbf/bbf_storage_research.h"
#include <stdio.h>
#include <string.h>

/* Canonical key of a user-provided URL (no network). PH04-DISC-INT01 C-2: only ESTABLISHED equivalences merge two
 * spellings; anything else keeps them apart (two spellings of one page kept as two sources is the safe direction):
 *  RFC 3986 (every host): scheme and host case-insensitive (lower-cased); an empty path is "/"; the scheme's OWN
 *    default port is dropped (https :443, http :80 - never the other scheme's); percent-escapes upper-cased; an
 *    empty fragment "#" and a text-fragment directive ("#:~:text=...", browser-only highlighting) are removed;
 *    universal campaign / click tags utm_*, fbclid, gclid are removed from the query, other parameters kept in order;
 *    the key keeps the scheme ("https://..." / "http://...").
 *  Named platforms only (instagram.com, facebook.com, youtube.com, tiktok.com, x.com, twitter.com, threads.net,
 *    linkedin.com; HTTPS-only services that redirect http, www. and m. to one page): scheme folded to https, a leading
 *    "www." / "m." removed, the fragment removed (in-page UI state such as #comments), one trailing "/" removed, and
 *    their share tags removed (igsh / igshid on instagram.com, si on youtube.com / youtu.be / open.spotify.com).
 *  Every other host keeps its subdomains, its fragment (hash routes such as #/post/1 are different pages), its
 *    trailing slash and every non-tracking parameter (si included).
 * Refused: userinfo, spaces / controls / quotes / angle brackets / backslash, a non-numeric port, no host. A bracketed
 * IPv6 literal host is accepted (lower-cased). No guessing of media identity (/reel/ and /reels/ keep their own keys). */
static const char *const RS_PLATFORMS[] = { "instagram.com", "facebook.com", "youtube.com", "tiktok.com", "x.com", "twitter.com",
                                            "threads.net", "linkedin.com", NULL };
static int lower_ascii(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
static int hexd(int c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
static int is_platform(const char *h) {
    int i;
    for (i = 0; RS_PLATFORMS[i]; i++) if (!strcmp(h, RS_PLATFORMS[i])) return 1;
    return 0;
}
/* 1 = drop this query parameter for this host */
static int tracking_param(const char *host, const char *p, size_t n) {
    static const char *const universal[] = { "fbclid", "gclid", NULL };
    size_t k = 0;
    int i;
    while (k < n && p[k] != '=') k++;
    if (k >= 4 && !strncmp(p, "utm_", 4)) return 1;
    for (i = 0; universal[i]; i++) if (strlen(universal[i]) == k && !strncmp(p, universal[i], k)) return 1;
    if (!strcmp(host, "instagram.com") && ((k == 4 && !strncmp(p, "igsh", 4)) || (k == 6 && !strncmp(p, "igshid", 6)))) return 1;
    if ((!strcmp(host, "youtube.com") || !strcmp(host, "youtu.be") || !strcmp(host, "open.spotify.com")) && k == 2 && !strncmp(p, "si", 2))
        return 1;
    return 0;
}

int bbf_research_source_key(const char *url, char out[BBF_RESEARCH_KEY_MAX], bbf_error *err) {
    const char *p, *end, *host, *host_end, *q, *frag, *pe;
    size_t n, o = 0, i, hl;
    int https = 1, plat;
    char buf[BBF_RESEARCH_KEY_MAX + 16], h[300], port[8];
    if (out) out[0] = 0;
    if (!url || !out) return bbf_err(err, BBF_E_ARG, "storage", "url: NULL argument");
    while (*url == ' ' || *url == '\t') url++;
    n = strlen(url);
    while (n && (url[n - 1] == ' ' || url[n - 1] == '\t')) n--;
    end = url + n;
    if (n == 0) return bbf_err(err, BBF_E_ARG, "storage", "missing: url is empty");
    if (n > 2048) return bbf_err(err, BBF_E_ARG, "storage", "url is longer than 2048 bytes");
    for (p = url; p < end; p++)
        if ((unsigned char)*p <= 0x20 || *p == 0x7F || *p == '\\' || *p == '"' || *p == '<' || *p == '>')
            return bbf_err(err, BBF_E_ARG, "storage", "url contains spaces or characters a link cannot hold");
    {
        char sch[9];
        for (i = 0; i < 8 && i < n; i++) sch[i] = (char)lower_ascii((unsigned char)url[i]);
        sch[i] = 0;
        if (!strncmp(sch, "https://", 8)) p = url + 8;
        else if (!strncmp(sch, "http://", 7)) { p = url + 7; https = 0; }
        else return bbf_err(err, BBF_E_ARG, "storage", "url must start with https:// or http://");
    }
    host = p;
    if (p < end && *p == '[') {   /* IPv6 literal */
        while (p < end && *p != ']') p++;
        if (p >= end) return bbf_err(err, BBF_E_ARG, "storage", "url has an unterminated IPv6 host");
        p++;
    }
    while (p < end && *p != '/' && *p != '?' && *p != '#') p++;
    host_end = p;
    for (q = host; q < host_end; q++) if (*q == '@') return bbf_err(err, BBF_E_ARG, "storage", "url must not carry a user name or password");
    if (host_end == host) return bbf_err(err, BBF_E_ARG, "storage", "url has no host");
    /* host[:port] */
    {
        const char *he = host_end, *colon = NULL, *hs = host;
        port[0] = 0;
        if (*host == '[') {
            const char *rb = host;
            while (rb < host_end && *rb != ']') rb++;
            for (q = host + 1; q < rb; q++)
                if (!hexd((unsigned char)*q) && *q != ':' && *q != '.') return bbf_err(err, BBF_E_ARG, "storage", "url has an invalid IPv6 host");
            if (rb == host + 1) return bbf_err(err, BBF_E_ARG, "storage", "url has no host");
            if (rb + 1 < host_end) {
                if (rb[1] != ':') return bbf_err(err, BBF_E_ARG, "storage", "url has an invalid host");
                colon = rb + 1;
            }
            he = colon ? colon : host_end;
        } else {
            for (q = host; q < host_end; q++) if (*q == ':') colon = q;
            if (colon) he = colon;
        }
        if (colon) {
            const char *pt = colon + 1;
            size_t pl = (size_t)(host_end - pt);
            for (q = pt; q < host_end; q++) if (*q < '0' || *q > '9') return bbf_err(err, BBF_E_ARG, "storage", "url has an invalid port");
            if (pl > 5) return bbf_err(err, BBF_E_ARG, "storage", "url has an invalid port");
            if (pl && !((https && pl == 3 && !strncmp(pt, "443", 3)) || (!https && pl == 2 && !strncmp(pt, "80", 2)))) {
                memcpy(port, pt, pl);
                port[pl] = 0;
            }
        }
        hl = (size_t)(he - hs);
        if (hl == 0 || hl >= sizeof h) return bbf_err(err, BBF_E_ARG, "storage", hl ? "url host is too long" : "url has no host");
        for (i = 0; i < hl; i++) h[i] = (char)lower_ascii((unsigned char)hs[i]);
        h[hl] = 0;
        if (h[0] == '.' || h[hl - 1] == '.') return bbf_err(err, BBF_E_ARG, "storage", "url has no host");
    }
    /* platform aliases: www. / m. of a named platform only */
    {
        const char *bare = h;
        if (!strncmp(h, "www.", 4) && is_platform(h + 4)) bare = h + 4;
        else if (!strncmp(h, "m.", 2) && is_platform(h + 2)) bare = h + 2;
        if (bare != h) memmove(h, bare, strlen(bare) + 1);
        plat = is_platform(h);
    }
    if (plat) https = 1;
    o = (size_t)snprintf(buf, sizeof buf, "%s://%s%s%s", https ? "https" : "http", h, port[0] ? ":" : "", port);
    /* path (up to ? or #), percent escapes upper-cased */
    frag = host_end;
    while (frag < end && *frag != '#') frag++;
    pe = host_end;
    while (pe < frag && *pe != '?') pe++;
    {
        size_t start = o;
        for (q = host_end; q < pe; q++) {
            if (o + 4 >= sizeof buf) return bbf_err(err, BBF_E_ARG, "storage", "url is too long");
            if (*q == '%' && q + 2 < pe && hexd((unsigned char)q[1]) && hexd((unsigned char)q[2])) {
                buf[o++] = '%';
                buf[o++] = (char)((q[1] >= 'a' && q[1] <= 'f') ? q[1] - 32 : q[1]);
                buf[o++] = (char)((q[2] >= 'a' && q[2] <= 'f') ? q[2] - 32 : q[2]);
                q += 2;
            } else buf[o++] = *q;
        }
        if (o == start) buf[o++] = '/';                                            /* RFC 3986: empty path == "/" */
        if (plat && o > start + 1 && buf[o - 1] == '/') o--;                      /* platform: one trailing slash */
    }
    /* query: drop tracking parameters of this host, keep the rest in order */
    if (pe < frag && *pe == '?') {
        const char *a = pe + 1;
        int first = 1;
        while (a < frag) {
            const char *b = a;
            size_t len;
            while (b < frag && *b != '&') b++;
            len = (size_t)(b - a);
            if (len && !tracking_param(h, a, len)) {
                if (o + len + 2 >= sizeof buf) return bbf_err(err, BBF_E_ARG, "storage", "url is too long");
                buf[o++] = first ? '?' : '&';
                memcpy(buf + o, a, len);
                o += len;
                first = 0;
            }
            a = b < frag ? b + 1 : b;
        }
    }
    /* fragment: kept on other hosts (hash routes are pages), less an empty "#" and a text-fragment directive */
    if (!plat && frag < end) {
        const char *f = frag + 1, *fe = end;
        const char *dir = NULL;
        for (q = f; q + 3 <= fe; q++) if (q[0] == ':' && q[1] == '~' && q[2] == ':') { dir = q; break; }
        if (dir) fe = dir;
        if (fe > f) {
            size_t len = (size_t)(fe - f);
            if (o + len + 2 >= sizeof buf) return bbf_err(err, BBF_E_ARG, "storage", "url is too long");
            buf[o++] = '#';
            memcpy(buf + o, f, len);
            o += len;
        }
    }
    if (o == 0 || o >= BBF_RESEARCH_KEY_MAX) return bbf_err(err, BBF_E_ARG, "storage", "url is too long");
    buf[o] = 0;
    memcpy(out, buf, o + 1);
    return BBF_OK;
}
