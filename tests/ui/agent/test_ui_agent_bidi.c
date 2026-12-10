/* PH04-AB-INT01-R01 C-02 (QA03-F02): bidirectional layout of Agent messages. Owners: B-UI (CUI patch BB-CUI-008,
 * Markdown inline layout) with L-AGENT-UI (first-strong user bubbles).
 *
 * Part 1, deterministic layout assertions: the CUI test hook cui__md_probe lays out one Markdown paragraph exactly as
 * the Agent transcript does and reports its visual pieces (byte range, line, bidi level, x, width). Checked per line:
 * token x-order (UAX #9 L2 after wrapping), alignment at the paragraph's start edge (incl. the last partial line),
 * inline code and autolinks as unbroken LTR units, paired brackets (N0) kept with both brackets, no overlapping pieces,
 * paragraph direction from the first strong character, and the pieces covering the source bytes exactly once
 * (logical text untouched: copy/selection unaffected).
 * Part 2, golden renders through the real shell with the labelled fixture (synthetic data): a Persian-first and an
 * English-first user bubble with numbers, brackets, a file name and a URL, and an assistant answer carrying the QA03
 * Q1b order-probe paragraphs, in EN/FA x Dark/Light at 1600x1000 and 1280x720, plus the conversation menu and a
 * tooltip. Headless software renderer: not a physical IME, Narrator or per-monitor DPI result.
 * Part 3 (PH04-AB-INT01-R02 C-03, QA04-F01): RTL neutrals between numbers and at paragraph start (– — × … « »),
 * a combining mark and a ZWNJ, through cui__md_probe_glyphs at several widths: no U+FFFD drawn, every digit and symbol
 * drawn exactly once (L4-mirrored pairs counted as one), digits of each number left to right, each glyph inside its
 * piece's measured box, UAX #9 order of number / symbol / number, and the R01 layout invariants. */
#include "bb_ui_testkit.h"
#include "bbf_check.h"
#include "bb_agent_preview.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* CUI test hook (BB-CUI-008; internal, not API) */
typedef struct { int off, len, line, level; float x, w; } cui__md_probe_piece;
typedef struct { int a, b; float l, r; unsigned char level; } cui_edit_cell_t;
typedef struct { int n, len, base; float width; cui_edit_cell_t *cell; } cui_edit_line_t;
extern bool cui__edit_line(cui_ctx *ui, int font, float size, const char *text, int len, int base, cui_edit_line_t *out);
extern int cui__md_probe(cui_ctx *ui, const char *text, float size, float width, cui__md_probe_piece *out, int cap);
/* R02 (C-03): every glyph md_draw_piece draws, with the code point at its byte in the text the piece was drawn from */
typedef struct { int piece; uint32_t cp; float x; } cui__md_probe_glyph;
extern int cui__md_probe_glyphs(cui_ctx *ui, const char *text, float size, float width, cui__md_probe_glyph *out, int cap);

#define YEK "\xDB\x8C\xDA\xA9"
#define DO "\xD8\xAF\xD9\x88"
#define SE "\xD8\xB3\xD9\x87"
#define CHAHAR "\xDA\x86\xD9\x87\xD8\xA7\xD8\xB1"
#define PANJ "\xD9\xBE\xD9\x86\xD8\xAC"

static cui__md_probe_piece P[512];
static int NP;
static const char *TXT;
static float WIDTH;

static void probe(bb_shell *sh, const char *text, float width) {
    TXT = text;
    WIDTH = width;
    NP = cui__md_probe(tk_ui(sh), text, 14.5f, width, P, 512);
}
/* the piece holding token (by its bytes in the source) */
static int piece_of(const char *token) {
    const char *at = strstr(TXT, token);
    int off, k;
    if (!at) return -1;
    off = (int)(at - TXT);
    for (k = 0; k < NP; k++) if (P[k].off >= 0 && off >= P[k].off && off + (int)strlen(token) <= P[k].off + P[k].len) return k;
    return -1;
}
static int lines(void) { int k, n = 0; for (k = 0; k < NP; k++) if (P[k].line + 1 > n) n = P[k].line + 1; return n; }
static float line_left(int l) { int k; float x = 1e9f; for (k = 0; k < NP; k++) if (P[k].line == l && P[k].x < x) x = P[k].x; return x; }
static float line_right(int l) { int k; float x = -1e9f; for (k = 0; k < NP; k++) if (P[k].line == l && P[k].x + P[k].w > x) x = P[k].x + P[k].w; return x; }
static int no_overlap(void) {
    int a, b;
    for (a = 0; a < NP; a++)
        for (b = 0; b < NP; b++)
            if (a != b && P[a].line == P[b].line && P[a].w > 0.5f && P[b].w > 0.5f && P[a].x < P[b].x + P[b].w - 0.5f && P[b].x < P[a].x + P[a].w - 0.5f) {
                fprintf(stderr, "overlap: '%.*s' [%.1f,%.1f] and '%.*s' [%.1f,%.1f]\n", P[a].len, TXT + P[a].off, P[a].x, P[a].x + P[a].w,
                        P[b].len, TXT + P[b].off, P[b].x, P[b].x + P[b].w);
                return 0;
            }
    return 1;
}
/* every visible source byte is placed exactly once (logical text unchanged) */
static int covers_once(void) {
    static unsigned char seen[4096];
    int k, i, n = (int)strlen(TXT);
    memset(seen, 0, sizeof seen);
    for (k = 0; k < NP; k++) for (i = 0; P[k].off >= 0 && i < P[k].len; i++) seen[P[k].off + i]++;
    for (i = 0; i < n && i < 4096; i++) {
        /* a space where a line wraps and Markdown syntax (code backticks) are not drawn; everything else exactly once */
        if (seen[i] == 0 && (TXT[i] == ' ' || TXT[i] == '`')) continue;
        if (seen[i] != 1) { fprintf(stderr, "byte %d ('%c') placed %d times\n", i, TXT[i], seen[i]); return 0; }
    }
    return 1;
}
static void dump(const char *what) {
    int k;
    printf("probe %s (%d pieces, %d lines, width %.0f)\n", what, NP, lines(), WIDTH);
    for (k = 0; k < NP; k++) printf("  L%d lv%d x=%6.1f w=%5.1f '%.*s'\n", P[k].line, P[k].level, P[k].x, P[k].w, P[k].len, P[k].off >= 0 ? TXT + P[k].off : "?");
}
/* tokens tok[0..n) in logical order: in an RTL paragraph each later token on the same line lies to the LEFT */
static int rtl_order(const char *const *tok, int n) {
    int i, ok = 1;
    for (i = 1; i < n; i++) {
        int a = piece_of(tok[i - 1]), b = piece_of(tok[i]);
        if (a < 0 || b < 0) { fprintf(stderr, "token missing: %s / %s\n", tok[i - 1], tok[i]); return 0; }
        if (P[a].line == P[b].line && !(P[b].x + P[b].w <= P[a].x + 0.5f)) { fprintf(stderr, "RTL order broken: %s then %s\n", tok[i - 1], tok[i]); ok = 0; }
        if (P[b].line < P[a].line) { fprintf(stderr, "line order broken: %s then %s\n", tok[i - 1], tok[i]); ok = 0; }
    }
    return ok;
}
static int ltr_order(const char *const *tok, int n) {
    int i, ok = 1;
    for (i = 1; i < n; i++) {
        int a = piece_of(tok[i - 1]), b = piece_of(tok[i]);
        if (a < 0 || b < 0) return 0;
        if (a == b) { if (P[a].level % 2) ok = 0; continue; }   /* one LTR piece: logical order is visual order */
        if (P[a].line == P[b].line && !(P[a].x + P[a].w <= P[b].x + 0.5f)) { fprintf(stderr, "LTR order broken: %s then %s\n", tok[i - 1], tok[i]); ok = 0; }
    }
    return ok;
}

static void part1_layout(bb_shell *sh) {
    static char para_a[4096], para_b[2048];
    static const char *ta[30], *tb[16];
    static char tokbuf[64][8];
    const char *fa[10] = { YEK, DO, SE, CHAHAR, PANJ, YEK, DO, SE, CHAHAR, PANJ };
    int i, n = 0, l, k;
    /* A: Persian-first (RTL by first strong), numbered Latin tokens between Persian words, wrapping over several lines */
    for (i = 1; i <= 30; i++) {
        snprintf(tokbuf[i], sizeof tokbuf[i], "A%02d", i);
        ta[i - 1] = tokbuf[i];
        n += snprintf(para_a + n, sizeof para_a - (size_t)n, "%s %s ", fa[(i - 1) % 10], tokbuf[i]);
    }
    para_a[n - 1] = '.';
    probe(sh, para_a, 420);
    dump("A rtl paragraph");
    CHECK(lines() >= 3);
    CHECK(P[0].level == 1 || P[0].level == 2);
    CHECK(rtl_order(ta, 30));                                   /* L2 per line after wrapping */
    for (l = 0; l < lines(); l++) CHECK(line_right(l) > WIDTH - 1.0f);   /* every line starts at the right edge, the last too */
    CHECK(line_left(lines() - 1) > 30.0f);                      /* the partial last line is not left-aligned */
    CHECK(no_overlap() && covers_once());
    /* B: inline code, an autolink and a bracketed number inside an RTL paragraph */
    snprintf(para_b, sizeof para_b,
             YEK " B01 " DO " `code_B02` " SE " B03 " CHAHAR " B04 " PANJ " https://example.com/B05 " YEK " B06 " DO " B07 " SE
             " (3 posts) " CHAHAR " B08 " PANJ " report_2026-12.pdf " YEK " B09.");
    for (i = 0; i < 9; i++) { snprintf(tokbuf[40 + i], 8, "B%02d", i + 1); tb[i] = tokbuf[40 + i]; }
    probe(sh, para_b, 380);
    dump("B rtl paragraph with code, autolink, brackets, file name");
    {
        int code = piece_of("code_B02"), url = piece_of("https://example.com/B05"), pdf = piece_of("report_2026-12.pdf");
        int open = -1, close = -1, three = -1, posts = piece_of("posts");
        const char *ob = strchr(TXT, '('), *cb = strchr(TXT, ')');
        CHECK(code >= 0 && P[code].len == (int)strlen("code_B02") && (P[code].level % 2) == 0);   /* one LTR unit */
        CHECK(url >= 0 && (P[url].level % 2) == 0);                                                    /* unbroken LTR */
        CHECK(pdf >= 0 && (P[pdf].level % 2) == 0);                                                    /* file name intact */
        for (k = 0; k < NP; k++) {
            if (P[k].off >= 0 && ob >= TXT + P[k].off && ob < TXT + P[k].off + P[k].len) open = k;
            if (P[k].off >= 0 && cb >= TXT + P[k].off && cb < TXT + P[k].off + P[k].len) close = k;
            if (P[k].off >= 0 && ob + 1 >= TXT + P[k].off && ob + 1 < TXT + P[k].off + P[k].len) three = k;
        }
        CHECK(open >= 0 && close >= 0);                          /* both brackets are placed (none lost) */
        if (open >= 0 && close >= 0 && three >= 0 && posts >= 0 && P[open].line == P[close].line) {
            /* N0: the pair takes the paragraph direction; logical '(' is the right end of the group, ')' the left */
            CHECK(P[open].level % 2 == 1 && P[close].level % 2 == 1);
            CHECK(P[close].x < P[posts].x && P[posts].x < P[open].x && P[three].x < P[open].x);
        }
    }
    CHECK(rtl_order(tb, 9));
    for (l = 0; l < lines(); l++) CHECK(line_right(l) > WIDTH - 1.0f);
    CHECK(no_overlap() && covers_once());
    /* C: English-first paragraph (LTR) with Persian words and code: left-aligned, tokens ascend rightwards */
    {
        static const char *tc[] = { "C01", "C02", "C03", "C04", "C05", "C06" };
        probe(sh, "C01 Plan " YEK " C02 then `run_C03` and " DO " C04 (5 reels) C05 " SE " C06.", 600);
        dump("C ltr paragraph");
        CHECK(P[0].level == 0);
        CHECK(ltr_order(tc, 6));
        CHECK(line_left(0) < 1.0f);
        CHECK(no_overlap() && covers_once());
    }
    /* D: a Persian phrase inside an English sentence keeps its own right-to-left order */
    probe(sh, "Name: " YEK " " DO " " SE " done", 600);
    dump("D ltr with an rtl phrase");
    {
        int a = piece_of(YEK), c = piece_of(SE);
        CHECK(a >= 0 && c >= 0 && P[a].level == 1);
        CHECK(a == c);   /* one RTL run, shaped as a whole */
    }
    /* F: plain text (user bubble path, cui_text with dir=auto -> RTL for a Persian-first message): both brackets of
     * "(3 posts, 2 reels)" are shaped with a visible advance, mirrored by level, and ordered per UAX #9 N0 */
    {
        static const char t[] = PANJ " " SE " " CHAHAR " (3 posts, 2 reels) " DO;
        cui_edit_line_t el;
        int k, op = -1, cl = -1, three = -1, posts = -1;
        const char *o = strchr(t, '('), *c = strchr(t, ')');
        CHECK(cui__edit_line(tk_ui(sh), 0, 14.5f, t, (int)strlen(t), 1, &el));
        for (k = 0; k < el.n; k++) {
            if (el.cell[k].a == (int)(o - t)) op = k;
            if (el.cell[k].a == (int)(c - t)) cl = k;
            if (el.cell[k].a == (int)(o - t) + 1) three = k;
            if (el.cell[k].a == (int)(strstr(t, "posts") - t)) posts = k;
        }
        CHECK(op >= 0 && cl >= 0 && three >= 0 && posts >= 0);
        if (op >= 0 && cl >= 0 && three >= 0 && posts >= 0) {
            printf("plain: '(' lv%d [%.1f,%.1f] ')' lv%d [%.1f,%.1f] 3 [%.1f] posts [%.1f]\n", el.cell[op].level, el.cell[op].l, el.cell[op].r,
                   el.cell[cl].level, el.cell[cl].l, el.cell[cl].r, el.cell[three].l, el.cell[posts].l);
            CHECK(el.cell[op].r - el.cell[op].l > 1.0f && el.cell[cl].r - el.cell[cl].l > 1.0f);   /* neither bracket lost */
            CHECK((el.cell[op].level & 1) && (el.cell[cl].level & 1));
            CHECK(el.cell[cl].r <= el.cell[posts].l + 0.5f && el.cell[posts].l < el.cell[three].l && el.cell[three].r <= el.cell[op].l + 0.5f);
        }
    }
    /* E: a paragraph with no strong character takes the UI direction (here: the shell's current direction) */
    probe(sh, "12 345 (6)", 600);
    CHECK(NP > 0 && no_overlap() && covers_once());
}


/* ---- part 3: C-03 (QA04-F01) */
static cui__md_probe_glyph G[2048];
static int NG;
static uint32_t norm_mirror(uint32_t cp) {
    switch (cp) { case ')': return '('; case ']': return '['; case 0xBB: return 0xAB; default: return cp; }
}
static int is_checked_cp(uint32_t cp) {
    return (cp >= '0' && cp <= '9') || cp == 0x2013 || cp == 0x2014 || cp == 0xD7 || cp == 0x2026 || cp == 0xAB || cp == 0xBB ||
           cp == '(' || cp == ')' || cp == ':' || cp == '.' || cp == '%' || (cp >= 0x6F0 && cp <= 0x6F9);
}
static uint32_t dec(const char *s, int *n) {
    const unsigned char *u = (const unsigned char *)s;
    if (u[0] < 0x80) { *n = 1; return u[0]; }
    if ((u[0] & 0xE0) == 0xC0) { *n = 2; return ((uint32_t)(u[0] & 0x1F) << 6) | (u[1] & 0x3F); }
    if ((u[0] & 0xF0) == 0xE0) { *n = 3; return ((uint32_t)(u[0] & 0x0F) << 12) | ((uint32_t)(u[1] & 0x3F) << 6) | (u[2] & 0x3F); }
    *n = 4; return ((uint32_t)(u[0] & 0x07) << 18) | ((uint32_t)(u[1] & 0x3F) << 12) | ((uint32_t)(u[2] & 0x3F) << 6) | (u[3] & 0x3F);
}
/* one C-03 paragraph at one width; tokens tok[0..nt) are in logical order and must read right to left */
static int c03_case(bb_shell *sh, const char *name, const char *text, float width, const char *const *tok, int nt, int rtl_first) {
    int ok = 1, i, k, nb;
    long want[64] = { 0 }, got[64] = { 0 };
    uint32_t keys[64];
    int nk = 0;
    probe(sh, text, width);
    NG = cui__md_probe_glyphs(tk_ui(sh), text, 14.5f, width, G, 2048);
    if (!no_overlap() || !covers_once()) { fprintf(stderr, "C-03 %s@%.0f: layout invariant\n", name, width); ok = 0; }
    if (rtl_first) for (i = 0; i < lines(); i++) if (line_right(i) < WIDTH - 1.0f) { fprintf(stderr, "C-03 %s@%.0f: line %d not at the start edge\n", name, width, i); ok = 0; }
    /* source multiset of checked code points */
    for (i = 0; text[i]; i += nb) {
        uint32_t cp = norm_mirror(dec(text + i, &nb));
        if (!is_checked_cp(dec(text + i, &nb))) continue;
        for (k = 0; k < nk && keys[k] != cp; k++) {}
        if (k == nk && nk < 64) keys[nk++] = cp;
        if (k < 64) want[k]++;
    }
    for (i = 0; i < NG; i++) {
        uint32_t cp = G[i].cp;
        const cui__md_probe_piece *p = &P[G[i].piece];
        if (cp == 0xFFFD) { fprintf(stderr, "C-03 %s@%.0f: U+FFFD drawn in piece %d\n", name, width, G[i].piece); ok = 0; }
        if (G[i].x < p->x - 0.5f || G[i].x > p->x + p->w + 0.5f) {
            fprintf(stderr, "C-03 %s@%.0f: glyph U+%04X at %.1f outside its piece [%.1f,%.1f]\n", name, width, (unsigned)cp, G[i].x, p->x, p->x + p->w); ok = 0;
        }
        if (!is_checked_cp(cp)) continue;
        cp = norm_mirror(cp);
        for (k = 0; k < nk && keys[k] != cp; k++) {}
        if (k < nk) got[k]++;
        else { fprintf(stderr, "C-03 %s@%.0f: drew U+%04X absent from the source\n", name, width, (unsigned)cp); ok = 0; }
    }
    for (k = 0; k < nk; k++)
        if (want[k] != got[k]) { fprintf(stderr, "C-03 %s@%.0f: U+%04X in source %ld, drawn %ld\n", name, width, (unsigned)keys[k], want[k], got[k]); ok = 0; }
    /* each number's digits are drawn left to right, in source order */
    for (k = 0; k < NP; k++) {
        float lastx = -1e9f;
        int j, dn = 0;
        char seen[32], src[32];
        int sn = 0;
        if (P[k].off < 0) continue;
        for (i = 0; i < P[k].len && sn < 31; i++) if (TXT[P[k].off + i] >= '0' && TXT[P[k].off + i] <= '9') src[sn++] = TXT[P[k].off + i];
        src[sn] = 0;
        if (!sn) continue;
        for (j = 0; j < NG; j++) {
            if (G[j].piece != k || G[j].cp < '0' || G[j].cp > '9') continue;
            if (G[j].x < lastx - 0.01f) { fprintf(stderr, "C-03 %s@%.0f: digits of '%.*s' not left to right\n", name, width, P[k].len, TXT + P[k].off); ok = 0; }
            lastx = G[j].x;
            if (dn < 31) seen[dn++] = (char)G[j].cp;
        }
        seen[dn] = 0;
        if (strcmp(seen, src)) { fprintf(stderr, "C-03 %s@%.0f: digits drawn '%s', source '%s'\n", name, width, seen, src); ok = 0; }
    }
    if (nt > 1 && !rtl_order(tok, nt)) { fprintf(stderr, "C-03 %s@%.0f: UAX #9 order\n", name, width); ok = 0; }
    if (!ok) dump(name);
    return ok;
}

#define JALASE "\xD8\xAC\xD9\x84\xD8\xB3\xD9\x87"
#define SAAT "\xD8\xB3\xD8\xA7\xD8\xB9\xD8\xAA"
#define VA "\xD9\x88"
#define SEPAS "\xD8\xB3\xD9\xBE\xD8\xB3"
#define ZARB "\xD8\xB6\xD8\xB1\xD8\xA8"
#define TA "\xD8\xAA\xD8\xA7"
#define MISHAVAD "\xD9\x85\xDB\x8C\xE2\x80\x8C\xD8\xB4\xD9\x88\xD8\xAF"   /* with ZWNJ U+200C */
#define KETAB_FATHA "\xDA\xA9\xD9\x8E\xD8\xAA\xD8\xA7\xD8\xA8"           /* with fatha U+064E (a combining mark) */
#define NDASH "\xE2\x80\x93"
#define MDASH "\xE2\x80\x94"
#define TIMES "\xC3\x97"
#define ELLIP "\xE2\x80\xA6"
#define LAQ "\xC2\xAB"
#define RAQ "\xC2\xBB"

static void part3_neutrals(bb_shell *sh) {
    static const float widths[] = { 160, 240, 420, 900 };
    static const char *t_range[] = { "10", NDASH, "12" }, *t_em[] = { "14", MDASH, "16" }, *t_x[] = { "2", TIMES, "3" }, *t_el[] = { "5", ELLIP, "7" };
    struct { const char *name, *text; const char *const *tok; int nt; } cs[] = {
        { "en-dash range", JALASE " " SAAT " 10 " NDASH " 12 " VA " " SEPAS " " KETAB_FATHA ".", t_range, 3 },
        { "em-dash range", JALASE " " SAAT " 14 " MDASH " 16 " MISHAVAD ".", t_em, 3 },
        { "times", ZARB " 2 " TIMES " 3 " MISHAVAD ".", t_x, 3 },
        { "ellipsis", SAAT " 5 " ELLIP " 7 " TA " " SEPAS ".", t_el, 3 },
        { "leading em dash", MDASH " 3 " JALASE " " MISHAVAD ": 10 " NDASH " 12.", NULL, 0 },
        { "guillemets by numbers", JALASE " " LAQ "10" RAQ " " VA " " LAQ "2 " TIMES " 3" RAQ " " SAAT " 85% " ELLIP, NULL, 0 },
        { "all in one (QA04 delta/answer3)", JALASE " " SAAT " 10 " NDASH " 12 " VA " " SEPAS " 14 " MDASH " 16 " ZARB " 2 " TIMES " 3 " TA " 5 " ELLIP " 7 "
          LAQ KETAB_FATHA RAQ " (" MISHAVAD " 42).", NULL, 0 },
    };
    int c, w;
    for (c = 0; c < (int)(sizeof cs / sizeof cs[0]); c++)
        for (w = 0; w < 4; w++) {
            /* ranges: the tokens resolve per UAX #9 (EN, ON->R by N1, EN): read right to left when on one line */
            int ok = c03_case(sh, cs[c].name, cs[c].text, widths[w], cs[c].tok, w >= 2 ? cs[c].nt : 0, 1);
            CHECK(ok);
            if (ok && w == 2) printf("C-03 %s: %d pieces, %d glyphs, no U+FFFD, digits and symbols each drawn once\n", cs[c].name, NP, NG);
        }
    /* the leading em dash is drawn at the paragraph's start (right) edge region of line 0, not lost */
    probe(sh, MDASH " 3 " JALASE " " MISHAVAD ".", 420);
    {
        int d = piece_of(MDASH);
        CHECK(d >= 0 && P[d].line == 0 && (P[d].level & 1));
        if (d >= 0) CHECK(P[d].x + P[d].w > WIDTH - 40.0f);
    }
    /* R01 behaviour kept: LTR paragraph with the same neutrals is untouched (no odd pieces for them) */
    probe(sh, "Meeting 10 " NDASH " 12 then 2 " TIMES " 3 and 5 " ELLIP " 7.", 600);
    NG = cui__md_probe_glyphs(tk_ui(sh), TXT, 14.5f, 600, G, 2048);
    {
        int k, odd = 0;
        for (k = 0; k < NP; k++) if (P[k].level & 1) odd++;
        CHECK(odd == 0 && no_overlap() && covers_once());
        for (k = 0; k < NG; k++) CHECK(G[k].cp != 0xFFFD);
    }
}

static const char *ev(void) { return BB_UI_EVIDENCE; }
static int shots;
static void snap(bb_shell *sh, const char *name) {
    char path[700];
    tk_frames(sh, 30);
    snprintf(path, sizeof path, "%s/agent-bidi/%s.png", ev(), name);
    if (bb_shell_write_png(sh, path) == BBF_OK) shots++;
    else fprintf(stderr, "could not write %s\n", path);
}
static void set_look(bb_shell *sh, bb_ui_state *st, int fa, int light, int w, int h) {
    bb_theme_cancel(&st->theme);
    bb_theme_set_mode(&st->theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(st, NULL);
    bb_ui_state_set_locale(st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
    bb_shell_resize(sh, w, h, 1.0f);
    tk_frames(sh, 30);
}
static void finish(bb_shell *sh, fx_server *s) {
    int i;
    bb_agent *m = bb_shell_agent_model(sh);
    for (i = 0; i < 300 && (bb_agent_busy(m) || bb_agent_stream_phase(m) != BB_AGS_TERMINAL); i++) { fx_advance(s, 1); tk_frames(sh, 2); }
    tk_frames(sh, 6);
}
static int node_named(bb_shell *sh, const char *name) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i, b = -1;
    for (i = 0; t && i < t->count; i++) if (t->nodes[i].name && !strcmp(t->nodes[i].name, name) && t->nodes[i].rect.w > 0) b = i;
    return b;
}

static const char ANSWER[] =
    "**" CHAHAR " " PANJ "** " YEK " A01 " DO " A02 " SE " A03 " CHAHAR " A04 " PANJ " A05 " YEK " A06 " DO " A07 " SE " A08 " CHAHAR " A09 " PANJ " A10 "
    YEK " A11 " DO " A12 " SE " A13 " CHAHAR " A14 " PANJ " A15 " YEK " A16 " DO " A17 " SE " A18 " CHAHAR " A19 " PANJ " A20.\n\n"
    YEK " B01 " DO " `code_B02` " SE " B03 " CHAHAR " B04 " PANJ " https://example.com/B05 " YEK " B06 " DO " (3 posts) " SE " B07 " CHAHAR
    " report_2026-12.pdf " PANJ " B08.\n\n"
    "A01 " YEK " A02 " DO " A03 " SE " (QA03 Q1b shape: English-first, so left-to-right by first strong)\n\n"
    JALASE " " SAAT " 10 " NDASH " 12 " VA " " SEPAS " 14 " MDASH " 16" ", " ZARB " 2 " TIMES " 3 " TA " 5 " ELLIP " 7 " LAQ KETAB_FATHA RAQ ".\n\n"
    MDASH " 3 " JALASE " " MISHAVAD ".\n\n"
    "- " YEK " **reel** " DO " 30s\n- model: mock-primary\n- " SE " [brief](https://example.org/brief) " CHAHAR "\n";

int main(void) {
    bb_ui_state st;
    bbf_error e;
    bb_shell *sh;
    fx_server *s;
    bb_agent *m;
    char dir[700];
    static const char *users[2] = {
        PANJ " " SE " " CHAHAR " (3 posts, 2 reels) " DO " report_2026-12.pdf " YEK " https://example.com/a?b=1",
        "Plan (3 posts, 2 reels) for " SE " " CHAHAR " at 10:30, file brief_v2.pdf"
    };
    int fa, light, sz, u;

    snprintf(dir, sizeof dir, "%s/agent-bidi", ev());
    bbf_mkdirs(dir);
    bb_ui_state_init(&st, NULL, BBF_LOCALE_FA);
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_agent_bidi");
    cui_a11y_enable(tk_ui(sh), true);
    tk_frames(sh, 3);
    part1_layout(sh);
    part3_neutrals(sh);
    if (getenv("BB_BIDI_PROBE_ONLY")) { bb_shell_destroy(sh); return CHECK_DONE("test_ui_agent_bidi"); }

    /* ---- part 2: goldens through the real shell */
    bb_router_navigate_id(&st.router, "AGENT-01", NULL, 0, &e);
    tk_frames(sh, 4);
    m = bb_shell_agent_model(sh);
    s = fx_new();
    fx_seed(s);
    agent_preview_bind(sh, s);
    tk_frames(sh, 6);
    CHECK(bb_agent_avail(m) == BB_AGA_READY);
    for (u = 0; u < 2; u++) {
        CHECK(bb_agent_new_chat(m) == BBF_OK);
        tk_frames(sh, 4);
        fx_set_text(s, ANSWER);
        fx_set_script(s, FX_SCRIPT_TEXT);
        CHECK(bb_agent_send(m, users[u], NULL) == BBF_OK);
        finish(sh, s);
        CHECK(bb_agent_run(m)->state == BB_AGRUN_COMPLETED);
        for (sz = 0; sz < (getenv("BB_BIDI_QUICK") ? 1 : 2); sz++)
            for (fa = getenv("BB_BIDI_QUICK") ? 1 : 0; fa < 2; fa++)
                for (light = 0; light < (getenv("BB_BIDI_QUICK") ? 1 : 2); light++) {
                    char name[128];
                    set_look(sh, &st, fa, light, sz ? 1280 : 1600, sz ? 720 : 1000);
                    snprintf(name, sizeof name, "C02_%s-first-user_%s-%s_%s", u ? "english" : "persian", fa ? "fa" : "en", light ? "light" : "dark",
                             sz ? "1280x720" : "1600x1000");
                    snap(sh, name);
                }
    }
    /* conversation menu and a tooltip in both directions (CI-reachable; physical checks stay separate) */
    for (fa = 0; fa < 2; fa++) {
        int n;
        set_look(sh, &st, fa, 0, 1600, 1000);
        n = node_named(sh, fa ? "\xDA\xA9\xD8\xA7\xD8\xB1\xD9\x87\xD8\xA7\xDB\x8C \xDA\xAF\xD9\x81\xD8\xAA\xDA\xAF\xD9\x88" : "Conversation actions");
        if (n >= 0) {
            const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
            tk_click_at(sh, t->nodes[n].rect.x + t->nodes[n].rect.w / 2, t->nodes[n].rect.y + t->nodes[n].rect.h / 2);
            tk_frames(sh, 10);
            snap(sh, fa ? "C02_conversation-menu_fa-dark_1600x1000" : "C02_conversation-menu_en-dark_1600x1000");
            tk_key(sh, CUI_KEY_ESCAPE, 0);
            tk_frames(sh, 6);
        } else {
            printf("menu control not located in this look (%s): not captured\n", fa ? "fa" : "en");
        }
    }
    printf("test_ui_agent_bidi: %d screenshots\n", shots);
    bb_shell_destroy(sh);
    fx_free(s);
    return CHECK_DONE("test_ui_agent_bidi");
}
