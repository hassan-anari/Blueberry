/* subtitle@1 interchange: import_srt (timed text only) and export_srt / export_ass / export_vtt. I-SUBTITLE, PH06-I01.
 *
 * Representational losses are deliberate and documented in SUBTITLE_ENGINE.md §6 (no text format reproduces the
 * native compositor): SRT keeps cue timing (ms) and text lines only; WebVTT adds word timestamps, a highlight class and
 * colours (STYLE block) and the anchor (cue settings); ASS keeps style (font, size, colours, outline/box, shadow offset,
 * bold, alignment, margins), highlight colour and cue lines but not word timing animation, template animation, exact
 * weight, blur or emphasis scaling. Times are truncated to ms (SRT/VTT) or cs (ASS) and kept non-overlapping. */
#include "bbs_internal.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- shared */
static char *xstrdup(const char *s) { size_t n = strlen(s); char *p = (char *)malloc(n + 1); if (p) memcpy(p, s, n + 1); return p; }

static const cJSON *get(const cJSON *o, const char *k) { return cJSON_GetObjectItemCaseSensitive(o, k); }
static double num(const cJSON *o, const char *k) { return get(o, k)->valuedouble; }
static int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c - 'a' + 10; }
static unsigned byte_at(const char *col, int i) { return (unsigned)(hexv(col[1 + 2 * i]) * 16 + hexv(col[2 + 2 * i])); }

static int blank_line(const char *s);
typedef struct tcue { int64_t s, e; } tcue;
/* integer unit times (unit = 1000 us for ms, 10000 us for cs), strictly positive and non-overlapping */
static void unit_times(const cJSON *cues, int64_t unit, tcue *out) {
    int i = 0; int64_t prev_end = 0; const cJSON *c;
    cJSON_ArrayForEach(c, cues) {
        int64_t s = (int64_t)num(c, "start_us") / unit, e = (int64_t)num(c, "end_us") / unit;
        if (s < prev_end) s = prev_end;
        if (e <= s) e = s + 1;
        out[i].s = s; out[i].e = e; prev_end = e; i++;
    }
}
/* cue text as wrapped lines; bidi: a line whose first strong character opposes the cue direction gets a RLM/LRM prefix
 * so players that take the paragraph direction from the first strong character keep the cue's direction */
typedef struct line_set { char *line[3]; int n; } line_set;
static void cue_lines(const cJSON *cue, int max_chars, int highlight_mode, const char *hl_open, const char *hl_close,
                      void (*esc)(bbs_buf *, const char *), line_set *ls) {
    const cJSON *ws = get(cue, "words"), *w;
    int n = cJSON_GetArraySize(ws);
    const char **tx = (const char **)calloc((size_t)n + 1, sizeof(char *)); int *lo = (int *)calloc((size_t)n + 1, sizeof(int));
    int i = 0; cJSON_ArrayForEach(w, ws) tx[i++] = get(w, "text")->valuestring;
    int nl = bbs_wrap(tx, n, max_chars, lo);
    int cap_lines = (int)num(cue, "lines"); if (cap_lines < nl) { /* edited cue longer than its budget: merge the tail */
        for (i = 0; i < n; i++) if (lo[i] >= cap_lines) lo[i] = cap_lines - 1;
        nl = cap_lines; }
    const char *dir = get(cue, "direction")->valuestring;
    ls->n = nl;
    for (int L = 0; L < nl; L++) {
        bbs_buf b = {0}; int first = 1;
        int first_dir = -1;
        for (i = 0; i < n; i++) if (lo[i] == L && first_dir < 0) first_dir = bbs_text_dir(tx[i]);
        if (!strcmp(dir, "rtl") && first_dir == 0) bbs_buf_puts(&b, "\xE2\x80\x8F");        /* U+200F RLM */
        else if (!strcmp(dir, "ltr") && first_dir == 1) bbs_buf_puts(&b, "\xE2\x80\x8E");   /* U+200E LRM */
        i = 0;
        cJSON_ArrayForEach(w, ws) {
            if (lo[i++] != L) continue;
            if (!first) bbs_buf_puts(&b, " ");
            first = 0;
            int hl = highlight_mode && cJSON_IsTrue(get(w, "highlight"));
            if (hl) bbs_buf_puts(&b, hl_open);
            esc(&b, get(w, "text")->valuestring);
            if (hl) bbs_buf_puts(&b, hl_close);
        }
        if (b.p && blank_line(b.p)) { bbs_buf nb = {0}; bbs_buf_puts(&nb, "\xE2\x80\x8B"); bbs_buf_puts(&nb, b.p); bbs_buf_free(&b); b = nb; }
        ls->line[L] = b.p ? b.p : xstrdup("");
    }
    free(tx); free(lo);
}
static void line_set_free(line_set *ls) { for (int i = 0; i < ls->n; i++) free(ls->line[i]); ls->n = 0; }

/* PH06-I02 (F2): length in bytes of a line-structure control at s, else 0: C0 controls except TAB (CR, LF, VT, FF, ...),
 * DEL, C1 controls (U+0080..U+009F, incl. NEL), LINE SEPARATOR / PARAGRAPH SEPARATOR (U+2028/U+2029). Input is valid
 * UTF-8 (request validation). Such characters are written as a space in cue text (a documented loss): they could end a
 * cue, a block or a line in a player. */
static int ctl_len(const char *s) {
    unsigned char c = (unsigned char)s[0];
    if ((c < 0x20 && c != '\t') || c == 0x7F) return 1;
    if (c == 0xC2 && (unsigned char)s[1] >= 0x80 && (unsigned char)s[1] <= 0x9F) return 2;
    if (c == 0xE2 && (unsigned char)s[1] == 0x80 && ((unsigned char)s[2] == 0xA8 || (unsigned char)s[2] == 0xA9)) return 3;
    return 0;
}
static void esc_plain(bbs_buf *b, const char *s) {   /* SRT: text verbatim except line-structure controls */
    int k;
    for (; *s; s++) {
        if ((k = ctl_len(s))) { bbs_buf_put(b, " ", 1); s += k - 1; }
        else bbs_buf_put(b, s, 1);
    }
}
/* PH06-I02 (F2-R1): SRT has no escape mechanism, so cue text is written literally ("-->" included: it is ordinary text in a
 * text line, the timing line is the line after the index). The structural risk is a text line that a lenient reader
 * (one that resynchronises on any timing-shaped line, e.g. after a missing blank line) would take for a timing line:
 * a line containing "-->" and a digit-separator-digit sequence ("5:0", "0,0", "1.5"; a superset of every SRT/VTT
 * timestamp form). Only in such a line every "-->" is written as "--" U+2060 WORD JOINER ">" (invisible; documented
 * loss). Blank lines cannot occur (controls -> space, whitespace-only lines start with U+200B), so no block can be added. */
static int srt_timing_like(const char *s) {
    if (!strstr(s, "-->")) return 0;
    for (; s[0] && s[1] && s[2]; s++)
        if (s[0] >= '0' && s[0] <= '9' && (s[1] == ':' || s[1] == ',' || s[1] == '.') && s[2] >= '0' && s[2] <= '9') return 1;
    return 0;
}
static void srt_put_line(bbs_buf *b, const char *s) {
    if (!srt_timing_like(s)) { bbs_buf_puts(b, s); return; }
    for (; *s; s++) {
        if (s[0] == '-' && s[1] == '-' && s[2] == '>') { bbs_buf_puts(b, "--\xE2\x81\xA0>"); s += 2; }
        else bbs_buf_put(b, s, 1);
    }
}
static void esc_vtt(bbs_buf *b, const char *s) {   /* "&", "<", ">" as character references, so "-->" and tags cannot occur */
    int k;
    for (; *s; s++) {
        if (*s == '&') bbs_buf_puts(b, "&amp;"); else if (*s == '<') bbs_buf_puts(b, "&lt;"); else if (*s == '>') bbs_buf_puts(b, "&gt;");
        else if ((k = ctl_len(s))) { bbs_buf_put(b, " ", 1); s += k - 1; } else bbs_buf_put(b, s, 1);
    }
}
static void esc_ass(bbs_buf *b, const char *s) {
    /* "{" "}" would open/close override blocks and "\" escapes; they are written as fullwidth brackets / backslash
     * followed by WORD JOINER (U+2060) so they display instead of being interpreted (documented loss) */
    int k;
    for (; *s; s++) {
        if (*s == '{') bbs_buf_puts(b, "\xEF\xBD\x9B"); else if (*s == '}') bbs_buf_puts(b, "\xEF\xBD\x9D");
        else if (*s == '\\') bbs_buf_puts(b, "\\\xE2\x81\xA0");
        else if ((k = ctl_len(s))) { bbs_buf_put(b, " ", 1); s += k - 1; } else bbs_buf_put(b, s, 1);
    }
}
/* a text line made only of spaces/tabs would read as the blank line that ends an SRT/VTT block: prefix U+200B */
static int blank_line(const char *s) { for (; *s; s++) if (*s != ' ' && *s != '\t') return 0; return 1; }
/* WebVTT STYLE block: the family is a CSS string; every character that could end the string, the declaration, the block
 * ("-->", a blank line) or that is a control is written as a CSS hex escape ("\22 " for a quote), so the family keeps its
 * exact value for a CSS parser (Persian and other non-ASCII names are written as UTF-8 unchanged). */
static void css_string(bbs_buf *b, const char *s) {
    bbs_buf_puts(b, "\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s; int k = ctl_len(s);
        if (k == 2 || k == 3) {   /* C1 / U+2028 / U+2029: escape the code point */
            unsigned cp = k == 2 ? (unsigned char)s[1] : 0x2000u | ((unsigned char)s[2] & 0x3F);
            bbs_buf_printf(b, "\\%x ", cp); s += k - 1;
        } else if (c < 0x20 || c == 0x7F || c == '"' || c == '\\' || c == '<' || c == '>' || c == '&' || c == '{' || c == '}' || c == ';')
            bbs_buf_printf(b, "\\%x ", c);
        else bbs_buf_put(b, s, 1);
    }
    bbs_buf_puts(b, "\"");
}
/* ASS Style lines have no escaping: a family is written verbatim only when it cannot change the line's fields, else the
 * export is refused (BBF_E_UNSUPPORTED). Refused: "," (field separator), controls (line breaks), a leading "@" (vertical
 * font in VSFilter/libass) and leading/trailing spaces (trimmed by parsers). Persian and other names are kept as UTF-8. */
static const char *ass_family_problem(const char *f) {
    if (f[0] == '@') return "starts with '@' (ASS vertical-font prefix)";
    if (f[0] == ' ' || f[0] == '\t' || (f[0] && (f[strlen(f) - 1] == ' ' || f[strlen(f) - 1] == '\t'))) return "has leading or trailing whitespace (trimmed by ASS parsers)";
    for (const char *s = f; *s; s++) {
        if (*s == ',') return "contains ',' (the ASS field separator)";
        if (ctl_len(s) || *s == '\t') return "contains a control or line-separator character";
    }
    return NULL;
}
static void ts(bbs_buf *b, int64_t units, int per_sec, char frac_sep, int hour_digits) {
    int64_t secs = units / per_sec, frac = units % per_sec;
    int64_t h = secs / 3600, m = (secs / 60) % 60, s = secs % 60;
    if (per_sec == 1000) bbs_buf_printf(b, "%0*lld:%02lld:%02lld%c%03lld", hour_digits, (long long)h, (long long)m, (long long)s, frac_sep, (long long)frac);
    else bbs_buf_printf(b, "%lld:%02lld:%02lld%c%02lld", (long long)h, (long long)m, (long long)s, frac_sep, (long long)frac);
}

/* ---------------------------------------------------------------- exports */
static void write_srt(const cJSON *doc, bbs_buf *b) {
    const cJSON *cues = get(doc, "cues"), *c;
    int n = cJSON_GetArraySize(cues), i = 0, mc = (int)num(get(doc, "rules"), "max_chars_per_line");
    tcue *t = (tcue *)calloc((size_t)n + 1, sizeof(tcue)); unit_times(cues, 1000, t);
    cJSON_ArrayForEach(c, cues) {
        line_set ls; cue_lines(c, mc, 0, "", "", esc_plain, &ls);
        bbs_buf_printf(b, "%d\r\n", i + 1); ts(b, t[i].s, 1000, ',', 2); bbs_buf_puts(b, " --> "); ts(b, t[i].e, 1000, ',', 2); bbs_buf_puts(b, "\r\n");
        for (int L = 0; L < ls.n; L++) { srt_put_line(b, ls.line[L]); bbs_buf_puts(b, "\r\n"); }
        if (!ls.n) bbs_buf_puts(b, "\xE2\x80\x8B\r\n");   /* empty cue: ZERO WIDTH SPACE keeps the block well-formed */
        bbs_buf_puts(b, "\r\n");
        line_set_free(&ls); i++;
    }
    free(t);
}
static void css_rgba(bbs_buf *b, const char *col) {
    bbs_buf_printf(b, "rgba(%u, %u, %u, %.3f)", byte_at(col, 0), byte_at(col, 1), byte_at(col, 2), byte_at(col, 3) / 255.0);
}
static void write_vtt(const cJSON *doc, bbs_buf *b) {
    const cJSON *st = get(doc, "style"), *cues = get(doc, "cues"), *c, *x;
    bbs_buf_puts(b, "WEBVTT\n\nNOTE generated by Blueberry subtitle@1 (" BBS_MODULE_ID " " BBS_VERSION "); word timing as cue timestamps, "
                    "template animation not represented\n\nSTYLE\n::cue {\n  color: ");
    css_rgba(b, get(st, "fill")->valuestring);
    bbs_buf_puts(b, ";\n  font-family: "); css_string(b, get(st, "font_family")->valuestring);
    bbs_buf_printf(b, ", sans-serif;\n  font-weight: %d;\n", (int)num(st, "weight"));
    if ((x = get(st, "background")) && !cJSON_IsNull(x)) { bbs_buf_puts(b, "  background-color: "); css_rgba(b, x->valuestring); bbs_buf_puts(b, ";\n"); }
    if ((x = get(st, "outline")) && !cJSON_IsNull(x) && num(x, "width_px") > 0) {
        bbs_buf_printf(b, "  text-shadow: 0 0 %.0fpx ", num(x, "width_px")); css_rgba(b, get(x, "color")->valuestring); bbs_buf_puts(b, ";\n"); }
    bbs_buf_puts(b, "}\n");
    if ((x = get(st, "highlight")) && !cJSON_IsNull(x)) { bbs_buf_puts(b, "::cue(.hl) {\n  color: "); css_rgba(b, x->valuestring); bbs_buf_puts(b, ";\n}\n"); }
    bbs_buf_puts(b, "\n");
    const char *anchor = get(st, "anchor")->valuestring; char settings[96] = "";
    if (!strcmp(anchor, "top_center")) snprintf(settings, sizeof settings, " line:0 align:center");
    else if (!strcmp(anchor, "center")) snprintf(settings, sizeof settings, " line:50%% align:center");
    else if (!strcmp(anchor, "custom") && (x = get(st, "position")) && !cJSON_IsNull(x))
        snprintf(settings, sizeof settings, " position:%.2f%% line:%.2f%% align:center", num(x, "x") * 100, num(x, "y") * 100);
    int n = cJSON_GetArraySize(cues), i = 0, mc = (int)num(get(doc, "rules"), "max_chars_per_line");
    tcue *t = (tcue *)calloc((size_t)n + 1, sizeof(tcue)); unit_times(cues, 1000, t);
    cJSON_ArrayForEach(c, cues) {
        bbs_buf_printf(b, "%s\n", get(c, "id")->valuestring);
        ts(b, t[i].s, 1000, '.', 2); bbs_buf_puts(b, " --> "); ts(b, t[i].e, 1000, '.', 2); bbs_buf_printf(b, "%s\n", settings);
        /* lines with inline word timestamps: <hh:mm:ss.mmm> before each word that starts strictly inside the cue, increasing */
        const cJSON *ws = get(c, "words"), *w; int nw = cJSON_GetArraySize(ws);
        const char **tx = (const char **)calloc((size_t)nw + 1, sizeof(char *)); int *lo = (int *)calloc((size_t)nw + 1, sizeof(int));
        int k = 0; cJSON_ArrayForEach(w, ws) tx[k++] = get(w, "text")->valuestring;
        int nl = bbs_wrap(tx, nw, mc, lo), cap_lines = (int)num(c, "lines");
        if (nl > cap_lines) { for (k = 0; k < nw; k++) if (lo[k] >= cap_lines) lo[k] = cap_lines - 1; nl = cap_lines; }
        int64_t last_ts = t[i].s; k = 0; int L = -1;
        const char *dir = get(c, "direction")->valuestring;
        cJSON_ArrayForEach(w, ws) {
            if (lo[k] != L) {
                if (L >= 0) bbs_buf_puts(b, "\n");
                L = lo[k];
                int fd = bbs_text_dir(tx[k]);
                if (!strcmp(dir, "rtl") && fd == 0) bbs_buf_puts(b, "\xE2\x80\x8F"); else if (!strcmp(dir, "ltr") && fd == 1) bbs_buf_puts(b, "\xE2\x80\x8E");
            } else bbs_buf_puts(b, " ");
            if (blank_line(tx[k])) bbs_buf_puts(b, "\xE2\x80\x8B");   /* a word of spaces must not make a blank line */
            int64_t wms = (int64_t)num(w, "start_us") / 1000;
            if (k > 0 && wms > last_ts && wms < t[i].e) { bbs_buf_puts(b, "<"); ts(b, wms, 1000, '.', 2); bbs_buf_puts(b, ">"); last_ts = wms; }
            int hl = cJSON_IsTrue(get(w, "highlight"));
            if (hl) bbs_buf_puts(b, "<c.hl>");
            esc_vtt(b, tx[k]);
            if (hl) bbs_buf_puts(b, "</c>");
            k++;
        }
        if (!nw) bbs_buf_puts(b, "\xE2\x80\x8B");
        bbs_buf_puts(b, "\n\n");
        free(tx); free(lo); i++;
    }
    free(t);
}
static void ass_col(bbs_buf *b, const char *col) {   /* #rrggbbaa -> &HAABBGGRR (ASS alpha 00 = opaque) */
    bbs_buf_printf(b, "&H%02X%02X%02X%02X", 255 - byte_at(col, 3), byte_at(col, 2), byte_at(col, 1), byte_at(col, 0));
}
static void write_ass(const cJSON *doc, bbs_buf *b) {
    const cJSON *st = get(doc, "style"), *media = get(doc, "media"), *cues = get(doc, "cues"), *c, *x;
    double W = num(media, "width"), H = num(media, "height");
    const cJSON *sa = get(st, "safe_area");
    bbs_buf_printf(b, "[Script Info]\n; Generated by Blueberry subtitle@1 (%s %s). Template animation, word timing, exact weight, blur and\n"
                      "; emphasis scaling are not represented. Template: %s@%s\nScriptType: v4.00+\nPlayResX: %.0f\nPlayResY: %.0f\n"
                      "WrapStyle: 2\nScaledBorderAndShadow: yes\nYCbCr Matrix: None\n\n[V4+ Styles]\n"
                      "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, "
                      "StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n",
                    BBS_MODULE_ID, BBS_VERSION, get(get(doc, "style_ref"), "template_id")->valuestring, get(get(doc, "style_ref"), "template_version")->valuestring, W, H);
    const char *fill = get(st, "fill")->valuestring;
    const cJSON *ol = get(st, "outline"), *sh = get(st, "shadow"), *bg = get(st, "background");
    int has_bg = bg && !cJSON_IsNull(bg), has_ol = ol && !cJSON_IsNull(ol), has_sh = sh && !cJSON_IsNull(sh);
    double fs = num(st, "font_size_px");
    bbs_buf_printf(b, "Style: Default,%s,%.2f,", get(st, "font_family")->valuestring, fs);
    ass_col(b, fill); bbs_buf_puts(b, ","); ass_col(b, fill); bbs_buf_puts(b, ",");
    if (has_bg) ass_col(b, bg->valuestring); else if (has_ol) ass_col(b, get(ol, "color")->valuestring); else bbs_buf_puts(b, "&HFF000000");
    bbs_buf_puts(b, ",");
    if (has_sh) ass_col(b, get(sh, "color")->valuestring); else bbs_buf_puts(b, "&HFF000000");
    const char *anchor = get(st, "anchor")->valuestring;
    int an = !strcmp(anchor, "top_center") ? 8 : !strcmp(anchor, "center") ? 5 : !strcmp(anchor, "custom") ? 5 : 2;
    double mv = an == 8 ? num(sa, "top") * H : an == 2 ? num(sa, "bottom") * H : 0;
    double outline = has_bg ? fs * 0.2 : has_ol ? num(ol, "width_px") : 0;
    double shadow = has_sh ? (num(sh, "dx") > num(sh, "dy") ? num(sh, "dx") : num(sh, "dy")) : 0; if (shadow < 0) shadow = 0;
    bbs_buf_printf(b, ",%d,0,0,0,100,100,0,0,%d,%.2f,%.2f,%d,%.0f,%.0f,%.0f,-1\n\n", num(st, "weight") >= 600 ? -1 : 0, has_bg ? 3 : 1, outline, shadow, an,
                   num(sa, "left") * W, num(sa, "right") * W, mv);
    bbs_buf_puts(b, "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n");
    char hl_open[64] = "", prefix[128] = "";
    const cJSON *hl = get(st, "highlight");
    if (hl && !cJSON_IsNull(hl)) { bbs_buf hb = {0}; bbs_buf_puts(&hb, "{\\1c");
        bbs_buf_printf(&hb, "&H%02X%02X%02X&\\1a&H%02X&}", byte_at(hl->valuestring, 2), byte_at(hl->valuestring, 1), byte_at(hl->valuestring, 0), 255 - byte_at(hl->valuestring, 3));
        snprintf(hl_open, sizeof hl_open, "%s", hb.p); bbs_buf_free(&hb); }
    if (!strcmp(anchor, "custom") && (x = get(st, "position")) && !cJSON_IsNull(x)) snprintf(prefix, sizeof prefix, "{\\an5\\pos(%.0f,%.0f)}", num(x, "x") * W, num(x, "y") * H);
    if (has_sh && !has_bg) { size_t l = strlen(prefix); snprintf(prefix + l, sizeof prefix - l, "{\\xshad%.2f\\yshad%.2f}", num(sh, "dx"), num(sh, "dy")); }
    int n = cJSON_GetArraySize(cues), i = 0, mc = (int)num(get(doc, "rules"), "max_chars_per_line");
    tcue *t = (tcue *)calloc((size_t)n + 1, sizeof(tcue)); unit_times(cues, 10000, t);
    cJSON_ArrayForEach(c, cues) {
        line_set ls; cue_lines(c, mc, hl_open[0] != 0, hl_open, "{\\r}", esc_ass, &ls);
        bbs_buf_puts(b, "Dialogue: 0,"); ts(b, t[i].s, 100, '.', 1); bbs_buf_puts(b, ","); ts(b, t[i].e, 100, '.', 1);
        bbs_buf_printf(b, ",Default,,0,0,0,,%s", prefix);
        for (int L = 0; L < ls.n; L++) { if (L) bbs_buf_puts(b, "\\N"); bbs_buf_puts(b, ls.line[L]); }
        bbs_buf_puts(b, "\n");
        line_set_free(&ls); i++;
    }
    free(t);
}

int bbs_op_export(bbs_ctx *c, const char *op, const cJSON *in, const char *path, bbs_out *o) {
    char err[400] = "";
    bbs_v V = {err, sizeof err, 0}, *v = &V;
    const char *schema = !strcmp(op, "export_srt") ? "blueberry.subtitle_export_srt_request.v1" : !strcmp(op, "export_ass") ? "blueberry.subtitle_export_ass_request.v1"
                                                                                               : "blueberry.subtitle_export_vtt_request.v1";
    const char *ext = !strcmp(op, "export_srt") ? ".srt" : !strcmp(op, "export_ass") ? ".ass" : ".vtt";
    const char *mt = !strcmp(op, "export_srt") ? "application/x-subrip" : !strcmp(op, "export_ass") ? "text/x-ass" : "text/vtt";
    static const char *const K[] = {"schema", "document", "output", 0};
    if (bbs_v_keys(v, in, "input", K, NULL)) goto bad;
    const char *sc = bbs_v_str(v, in, "input", "schema", 1, 64, NULL);
    if (sc && strcmp(sc, schema)) bbs_v_fail(v, "input", "schema must be %s", schema);
    const cJSON *out = bbs_v_get(v, in, "input", "output", BJ_OBJ), *doc = bbs_v_get(v, in, "input", "document", BJ_OBJ);
    if (out) bbs_validate_output_ref(v, out, "input.output");
    if (V.bad) goto bad;
    if (bbs_validate_document(doc, err, sizeof err)) goto bad;
    const cJSON *cue;
    /* PH06-I02 (F4): a non-null style_override is refused by every export (was export_ass only), as by render_preview */
    cJSON_ArrayForEach(cue, get(doc, "cues")) {
        const cJSON *so = get(cue, "style_override");
        if (so && !cJSON_IsNull(so)) { snprintf(o->msg, sizeof o->msg, "cue %s: style_override is not supported (no contract-defined override keys)", get(cue, "id")->valuestring); return o->status = BBF_E_UNSUPPORTED; }
    }
    if (!strcmp(op, "export_ass")) {   /* PH06-I02 (F2) */
        const char *why = ass_family_problem(get(get(doc, "style"), "font_family")->valuestring);
        if (why) { snprintf(o->msg, sizeof o->msg, "style.font_family %s: not representable in an ASS Style line", why); return o->status = BBF_E_UNSUPPORTED; }
    }
    int st = bbs_output_path_check(path, ext, err, sizeof err);
    if (st) { snprintf(o->msg, sizeof o->msg, "output path refused: %s", err); return o->status = st; }
    if ((st = bbs_ctx_stop(c))) return o->status = st;
    bbs_buf b = {0};
    if (!strcmp(op, "export_srt")) write_srt(doc, &b); else if (!strcmp(op, "export_ass")) write_ass(doc, &b); else write_vtt(doc, &b);
    if (b.oom) { bbs_buf_free(&b); snprintf(o->msg, sizeof o->msg, "out of memory"); return o->status = BBF_E_INTERNAL; }
    bbs_ctx_progress(c, 0.6, "write");
    char sha[65];
    if (!strcmp(op, "export_srt") || !strcmp(op, "export_ass")) {   /* UTF-8 BOM: SRT/ASS players without encoding sniffing */
        bbs_buf bb = {0}; bbs_buf_puts(&bb, "\xEF\xBB\xBF"); bbs_buf_put(&bb, b.p ? b.p : "", b.n); bbs_buf_free(&b); b = bb; }
    st = bbs_write_verified(c, path, b.p ? b.p : "", b.n, sha, err, sizeof err);
    size_t size = b.n;
    bbs_buf_free(&b);
    if (st) { snprintf(o->msg, sizeof o->msg, "%s", err); return o->status = st; }
    cJSON *r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "schema", "blueberry.subtitle_export_result.v1");
    cJSON *of = cJSON_AddObjectToObject(r, "output");
    cJSON_AddStringToObject(of, "handle", get(out, "handle")->valuestring);
    cJSON_AddStringToObject(of, "sha256", sha);
    cJSON_AddNumberToObject(of, "size", (double)size);
    cJSON_AddStringToObject(of, "media_type", mt);
    cJSON_AddNumberToObject(r, "cue_count", (double)cJSON_GetArraySize(get(doc, "cues")));
    o->output = r;
    return o->status = BBF_OK;
bad:
    snprintf(o->msg, sizeof o->msg, "%s", err);
    return o->status = BBF_E_ARG;
}

/* ---------------------------------------------------------------- import_srt */
typedef struct warn_list { cJSON *arr; int n; } warn_list;
static void warn(warn_list *wl, int line, const char *code) {
    if (wl->n >= 1000) return;
    cJSON *w = cJSON_CreateObject(); cJSON_AddNumberToObject(w, "line", line); cJSON_AddStringToObject(w, "code", code);
    cJSON_AddItemToArray(wl->arr, w); wl->n++;
}
/* CP1256 (Windows Arabic, common for legacy Persian SRT) upper half */
static const uint16_t CP1256[128] = {
    0x20AC,0x067E,0x201A,0x0192,0x201E,0x2026,0x2020,0x2021,0x02C6,0x2030,0x0679,0x2039,0x0152,0x0686,0x0698,0x0688,
    0x06AF,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x06A9,0x2122,0x0691,0x203A,0x0153,0x200C,0x200D,0x06BA,
    0x00A0,0x060C,0x00A2,0x00A3,0x00A4,0x00A5,0x00A6,0x00A7,0x00A8,0x00A9,0x06BE,0x00AB,0x00AC,0x00AD,0x00AE,0x00AF,
    0x00B0,0x00B1,0x00B2,0x00B3,0x00B4,0x00B5,0x00B6,0x00B7,0x00B8,0x00B9,0x061B,0x00BB,0x00BC,0x00BD,0x00BE,0x061F,
    0x06C1,0x0621,0x0622,0x0623,0x0624,0x0625,0x0626,0x0627,0x0628,0x0629,0x062A,0x062B,0x062C,0x062D,0x062E,0x062F,
    0x0630,0x0631,0x0632,0x0633,0x0634,0x0635,0x0636,0x00D7,0x0637,0x0638,0x0639,0x063A,0x0640,0x0641,0x0642,0x0643,
    0x00E0,0x0644,0x00E2,0x0645,0x0646,0x0647,0x0648,0x00E7,0x00E8,0x00E9,0x00EA,0x00EB,0x0649,0x064A,0x00EE,0x00EF,
    0x064B,0x064C,0x064D,0x064E,0x00F4,0x064F,0x0650,0x00F7,0x0651,0x00F9,0x0652,0x00FB,0x00FC,0x200E,0x200F,0x06D2};
static void put_cp(bbs_buf *b, uint32_t c) {
    char o[4]; int k;
    if (c < 0x80) { o[0] = (char)c; k = 1; }
    else if (c < 0x800) { o[0] = (char)(0xC0 | (c >> 6)); o[1] = (char)(0x80 | (c & 0x3F)); k = 2; }
    else if (c < 0x10000) { o[0] = (char)(0xE0 | (c >> 12)); o[1] = (char)(0x80 | ((c >> 6) & 0x3F)); o[2] = (char)(0x80 | (c & 0x3F)); k = 3; }
    else { o[0] = (char)(0xF0 | (c >> 18)); o[1] = (char)(0x80 | ((c >> 12) & 0x3F)); o[2] = (char)(0x80 | ((c >> 6) & 0x3F)); o[3] = (char)(0x80 | (c & 0x3F)); k = 4; }
    bbs_buf_put(b, o, (size_t)k);
}
static int mark_bad(unsigned char **bad, int *cap, int line) {
    if (line >= *cap) {
        int nc = (line + 64) * 2;
        unsigned char *nb = (unsigned char *)realloc(*bad, (size_t)nc);
        if (!nb) return -1;
        memset(nb + *cap, 0, (size_t)(nc - *cap)); *bad = nb; *cap = nc;
    }
    (*bad)[line] = 1;
    return 0;
}
/* decodes to UTF-8 lines; *replaced_line = first line with a replaced byte sequence (0 none) per line via flags */
static int decode(const unsigned char *s, size_t n, const char *enc, bbs_buf *out, unsigned char **bad_lines, int *nlines_bad) {
    size_t i = 0; int line = 1; int cap = 0; *bad_lines = NULL; *nlines_bad = 0;
    int utf16 = 0;   /* 1 LE, 2 BE */
    if (n >= 3 && s[0] == 0xEF && s[1] == 0xBB && s[2] == 0xBF) i = 3;
    else if (!strcmp(enc, "auto") && n >= 2 && s[0] == 0xFF && s[1] == 0xFE) { utf16 = 1; i = 2; }
    else if (!strcmp(enc, "auto") && n >= 2 && s[0] == 0xFE && s[1] == 0xFF) { utf16 = 2; i = 2; }
    int cp1256 = 0;
    if (!utf16 && !strcmp(enc, "auto")) {   /* auto: valid UTF-8 -> UTF-8, otherwise Windows-1256 */
        char *tmp = (char *)malloc(n - i + 1); if (!tmp) return -1;
        memcpy(tmp, s + i, n - i); tmp[n - i] = 0;
        int nul = memchr(s + i, 0, n - i) != NULL;
        cp1256 = !bbs_utf8_valid(tmp) && !nul; free(tmp);
    }
    while (i < n) {
        uint32_t c;
        if (utf16) {
            if (i + 1 >= n) { put_cp(out, 0xFFFD); if (mark_bad(bad_lines, &cap, line)) return -1; break; }
            c = utf16 == 1 ? (uint32_t)(s[i] | (s[i + 1] << 8)) : (uint32_t)((s[i] << 8) | s[i + 1]); i += 2;
            if (c >= 0xD800 && c <= 0xDBFF && i + 1 < n) {
                uint32_t d = utf16 == 1 ? (uint32_t)(s[i] | (s[i + 1] << 8)) : (uint32_t)((s[i] << 8) | s[i + 1]);
                if (d >= 0xDC00 && d <= 0xDFFF) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); i += 2; } else { c = 0xFFFD; if (mark_bad(bad_lines, &cap, line)) return -1; }
            } else if (c >= 0xD800 && c <= 0xDFFF) { c = 0xFFFD; if (mark_bad(bad_lines, &cap, line)) return -1; }
        } else if (cp1256) {
            c = s[i] < 0x80 ? s[i] : CP1256[s[i] - 0x80]; i++;
        } else {
            unsigned char u = s[i];
            int k = u < 0x80 ? 1 : (u & 0xE0) == 0xC0 ? 2 : (u & 0xF0) == 0xE0 ? 3 : (u & 0xF8) == 0xF0 ? 4 : 0;
            int ok = k > 0 && i + (size_t)k <= n;
            c = k == 1 ? u : k ? (uint32_t)(u & (k == 2 ? 0x1F : k == 3 ? 0x0F : 0x07)) : 0;
            for (int j = 1; ok && j < k; j++) { if ((s[i + (size_t)j] & 0xC0) != 0x80) ok = 0; else c = (c << 6) | (s[i + (size_t)j] & 0x3F); }
            if (ok && ((k == 2 && c < 0x80) || (k == 3 && c < 0x800) || (k == 4 && (c < 0x10000 || c > 0x10FFFF)) || (c >= 0xD800 && c <= 0xDFFF))) ok = 0;
            if (!ok) { c = 0xFFFD; if (mark_bad(bad_lines, &cap, line)) return -1; i++; } else i += (size_t)k;
        }
        if (c == 0) { c = 0xFFFD; if (mark_bad(bad_lines, &cap, line)) return -1; }
        if (c == '\n') line++;
        put_cp(out, c);
    }
    *nlines_bad = cap;
    return 0;
}
static int parse_ts(const char *p, int64_t *us, const char **end) {
    /* H+:MM:SS[,.]mmm (1-3 fraction digits) */
    long long h = 0; int m, s, nd = 0; long long frac = 0; const char *q = p;
    if (!isdigit((unsigned char)*q)) return -1;
    while (isdigit((unsigned char)*q)) { h = h * 10 + (*q - '0'); q++; if (h > 100000) return -1; }
    if (*q++ != ':' || !isdigit((unsigned char)q[0]) || !isdigit((unsigned char)q[1])) return -1;
    m = (q[0] - '0') * 10 + (q[1] - '0'); q += 2;
    if (*q++ != ':' || !isdigit((unsigned char)q[0]) || !isdigit((unsigned char)q[1])) return -1;
    s = (q[0] - '0') * 10 + (q[1] - '0'); q += 2;
    if (m > 59 || s > 59) return -1;
    if (*q != ',' && *q != '.') return -1;
    q++;
    while (isdigit((unsigned char)*q) && nd < 3) { frac = frac * 10 + (*q - '0'); q++; nd++; }
    if (!nd || isdigit((unsigned char)*q)) return -1;
    while (nd < 3) { frac *= 10; nd++; }
    *us = ((h * 3600 + m * 60 + s) * 1000 + frac) * 1000; *end = q;
    return 0;
}
static int blank(const char *s) { for (; *s; s++) if (!isspace((unsigned char)*s)) return 0; return 1; }
/* strips SRT formatting markup (<i> </i> <b> <u> <font ...> {\...}) and trims; returns malloc'd text truncated to 500
 * code points (documented) */
static char *clean_line(const char *s) {
    bbs_buf b = {0};
    while (*s) {
        if (*s == '<') {
            const char *e = strchr(s, '>');
            const char *t = s + 1; if (*t == '/') t++;
            if (e && (e - t) < 64 && (!strncmp(t, "i>", 2) || !strncmp(t, "b>", 2) || !strncmp(t, "u>", 2) || !strncmp(t, "font", 4) || !strncmp(t, "I>", 2) || !strncmp(t, "B>", 2) || !strncmp(t, "U>", 2))) { s = e + 1; continue; }
        }
        if (s[0] == '{' && s[1] == '\\') { const char *e = strchr(s, '}'); if (e) { s = e + 1; continue; } }
        bbs_buf_put(&b, s, 1); s++;
    }
    char *r = b.p ? b.p : xstrdup("");
    if (!r) return NULL;
    char *a = r; while (*a == ' ' || *a == '\t') a++;
    size_t n = strlen(a); while (n && (a[n - 1] == ' ' || a[n - 1] == '\t' || a[n - 1] == '\r')) a[--n] = 0;
    memmove(r, a, n + 1);
    int cps = 0; for (size_t i = 0; r[i]; i++) if (((unsigned char)r[i] & 0xC0) != 0x80) { if (++cps > 500) { r[i] = 0; break; } }
    return r;
}

typedef struct icue { int64_t s, e; char *l[3]; int nl; int line; } icue;
static int cmp_icue(const void *a, const void *b) {
    const icue *x = (const icue *)a, *y = (const icue *)b;
    if (x->s != y->s) return x->s < y->s ? -1 : 1;
    return x->line < y->line ? -1 : x->line > y->line;   /* stable: file order */
}

int bbs_op_import_srt(bbs_ctx *c, const cJSON *in, const char *path, bbs_out *o) {
    char err[400] = "";
    bbs_v V = {err, sizeof err, 0}, *v = &V;
    static const char *const K[] = {"schema", "source", "encoding", "language", 0};
    if (bbs_v_keys(v, in, "input", K, NULL)) goto bad;
    const char *sc = bbs_v_str(v, in, "input", "schema", 1, 64, NULL);
    if (sc && strcmp(sc, "blueberry.subtitle_import_request.v1")) bbs_v_fail(v, "input", "schema must be blueberry.subtitle_import_request.v1");
    const char *enc = bbs_v_str(v, in, "input", "encoding", 1, 8, NULL);
    if (enc && strcmp(enc, "utf-8") && strcmp(enc, "auto")) bbs_v_fail(v, "input", "encoding must be utf-8|auto");
    bbs_v_str(v, in, "input", "language", 2, 12, bbs_pat_lang);
    const cJSON *src = bbs_v_get(v, in, "input", "source", BJ_OBJ);
    if (src) { static const char *const SK[] = {"handle", "display_name", 0};
        if (!bbs_v_keys(v, src, "input.source", SK, NULL)) { bbs_v_str(v, src, "input.source", "handle", 36, 36, bbs_pat_uuid);
            bbs_v_str(v, src, "input.source", "display_name", 1, 255, bbs_pat_safe_name); } }
    if (V.bad) goto bad;
    int st = bbs_input_path_check(path, err, sizeof err);
    if (st) { snprintf(o->msg, sizeof o->msg, "source path refused: %s", err); return o->status = st; }
    size_t n = 0;
    unsigned char *raw = (unsigned char *)bbs_read_all(path, 64u << 20, &n, err, sizeof err);
    if (!raw) { snprintf(o->msg, sizeof o->msg, "%s", err); return o->status = strstr(err, "larger") ? BBF_E_UNSUPPORTED : BBF_E_IO; }
    bbs_buf text = {0}; unsigned char *bad_lines = NULL; int nbad = 0;
    if (decode(raw, n, enc, &text, &bad_lines, &nbad) || text.oom) { free(raw); bbs_buf_free(&text); free(bad_lines); snprintf(o->msg, sizeof o->msg, "out of memory"); return o->status = BBF_E_INTERNAL; }
    free(raw);
    if ((st = bbs_ctx_stop(c))) { bbs_buf_free(&text); free(bad_lines); return o->status = st; }
    warn_list wl; wl.arr = cJSON_CreateArray(); wl.n = 0;
    for (int L = 1; L < nbad; L++) if (bad_lines[L]) warn(&wl, L, "encoding_replaced");
    free(bad_lines);
    /* split lines */
    char *t = text.p ? text.p : (char *)"";
    int ncap = 1024, ncues = 0; icue *cues = (icue *)calloc((size_t)ncap, sizeof(icue));
    char *p = t;
    char **lines = NULL; int nlines = 0, lcap = 0;
    while (*p) {
        char *e = strchr(p, '\n'); size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len && p[len - 1] == '\r') p[len - 1] = 0;
        p[len] = 0;
        if (nlines == lcap) { lcap = lcap ? lcap * 2 : 4096; char **nl = (char **)realloc(lines, sizeof(char *) * (size_t)lcap); if (!nl) break; lines = nl; }
        lines[nlines++] = p;
        if (!e) break;
        p = e + 1;
    }
    int i = 0, too_many = 0;
    while (i < nlines && !too_many) {
        while (i < nlines && blank(lines[i])) i++;
        if (i >= nlines) break;
        int block_line = i + 1;
        /* optional numeric index line */
        int j = i; const char *q = lines[j]; while (*q == ' ') q++;
        int is_index = *q != 0; for (const char *z = q; *z; z++) if (!isdigit((unsigned char)*z) && *z != ' ' && *z != '\r') is_index = 0;
        if (is_index && j + 1 < nlines) j++;
        /* timing line */
        int64_t s = 0, e = 0; const char *r = lines[j], *after;
        while (*r == ' ') r++;
        int ok = !parse_ts(r, &s, &after);
        if (ok) { r = after; while (*r == ' ') r++; ok = !strncmp(r, "-->", 3); if (ok) { r += 3; while (*r == ' ') r++; ok = !parse_ts(r, &e, &after); } }
        if (!ok || e <= s) {
            warn(&wl, j + 1, "bad_timestamp");
            /* skip to the next blank line */
            i = j + 1; while (i < nlines && !blank(lines[i])) i++;
            continue;
        }
        if (s > BBS_MAX_US || e > BBS_MAX_US) { warn(&wl, j + 1, "bad_timestamp"); i = j + 1; while (i < nlines && !blank(lines[i])) i++; continue; }
        /* text lines */
        int k = j + 1; icue cu; memset(&cu, 0, sizeof cu); cu.s = s; cu.e = e; cu.line = block_line;
        bbs_buf extra = {0}; int nraw = 0;
        while (k < nlines && !blank(lines[k])) {
            char *cl = clean_line(lines[k]);
            if (cl && *cl) {
                nraw++;
                if (cu.nl < 2) cu.l[cu.nl++] = cl;
                else { if (extra.n) bbs_buf_puts(&extra, " "); bbs_buf_puts(&extra, cl); free(cl); }
            } else free(cl);
            k++;
        }
        if (extra.n) { cu.l[cu.nl++] = clean_line(extra.p); bbs_buf_free(&extra); }
        if (nraw > 3) warn(&wl, block_line, "too_many_lines");
        i = k;
        if (!cu.nl) { warn(&wl, block_line, "empty_cue"); continue; }
        if (ncues >= 20000) { for (int z = 0; z < cu.nl; z++) free(cu.l[z]); too_many = 1; break; }
        if (ncues == ncap) { ncap *= 2; icue *nc = (icue *)realloc(cues, sizeof(icue) * (size_t)ncap); if (!nc) { too_many = 2; break; } cues = nc; }
        cues[ncues++] = cu;
        if ((ncues & 255) == 0 && (st = bbs_ctx_stop(c))) break;
    }
    free(lines); bbs_buf_free(&text);
    if (st || too_many) {
        for (int z = 0; z < ncues; z++) for (int y = 0; y < cues[z].nl; y++) free(cues[z].l[y]);
        free(cues); cJSON_Delete(wl.arr);
        if (st) return o->status = st;
        snprintf(o->msg, sizeof o->msg, too_many == 2 ? "out of memory" : "the file has more than 20000 cues (import_srt output limit)");
        return o->status = too_many == 2 ? BBF_E_INTERNAL : BBF_E_UNSUPPORTED;
    }
    /* order by start, then trim overlaps (a cue that would lose all of its duration is dropped with the same warning) */
    qsort(cues, (size_t)ncues, sizeof(icue), cmp_icue);
    cJSON *r = cJSON_CreateObject(), *arr;
    cJSON_AddStringToObject(r, "schema", "blueberry.subtitle_import_result.v1");
    arr = cJSON_AddArrayToObject(r, "cues");
    for (int z = 0; z < ncues; z++) {
        icue *cu = &cues[z];
        if (z + 1 < ncues && cu->e > cues[z + 1].s) { cu->e = cues[z + 1].s; warn(&wl, cues[z + 1].line, "overlap_trimmed"); }
        if (cu->e > cu->s) {
            cJSON *x = cJSON_CreateObject();
            cJSON_AddNumberToObject(x, "start_us", (double)cu->s); cJSON_AddNumberToObject(x, "end_us", (double)cu->e);
            cJSON *ls = cJSON_AddArrayToObject(x, "lines");
            for (int y = 0; y < cu->nl; y++) cJSON_AddItemToArray(ls, cJSON_CreateString(cu->l[y] ? cu->l[y] : ""));
            cJSON_AddItemToArray(arr, x);
        }
        for (int y = 0; y < cu->nl; y++) free(cu->l[y]);
    }
    free(cues);
    cJSON_AddItemToObject(r, "warnings", wl.arr);
    o->output = r;
    return o->status = BBF_OK;
bad:
    snprintf(o->msg, sizeof o->msg, "%s", err);
    return o->status = BBF_E_ARG;
}
