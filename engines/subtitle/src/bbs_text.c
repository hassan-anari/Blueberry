/* Text measures shared by compose, the text exports and the harness: display length (code points that occupy a cell),
 * strong direction, greedy word wrap. I-SUBTITLE, PH06-I01. */
#include "bbs_internal.h"
#include <string.h>

static int next_cp(const char **s, uint32_t *cp) {
    const unsigned char *u = (const unsigned char *)*s;
    if (!u[0]) return 0;
    int n = u[0] < 0x80 ? 1 : (u[0] & 0xE0) == 0xC0 ? 2 : (u[0] & 0xF0) == 0xE0 ? 3 : 4;
    uint32_t c = n == 1 ? u[0] : u[0] & (n == 2 ? 0x1F : n == 3 ? 0x0F : 0x07);
    for (int i = 1; i < n; i++) { if (!u[i]) { n = i; break; } c = (c << 6) | (u[i] & 0x3F); }
    *s += n; *cp = c; return 1;
}
static int zero_width(uint32_t c) {
    return c == 0x200B || c == 0x200C || c == 0x200D || c == 0x200E || c == 0x200F || (c >= 0x202A && c <= 0x202E) ||
           (c >= 0x2066 && c <= 0x2069) || c == 0xFEFF || (c >= 0x064B && c <= 0x065F) || c == 0x0670 || (c >= 0x0300 && c <= 0x036F) ||
           (c >= 0xFE00 && c <= 0xFE0F) || (c >= 0x06D6 && c <= 0x06ED && c != 0x06DE && c != 0x06E9);
}
int bbs_display_len(const char *s) { uint32_t c; int n = 0; while (next_cp(&s, &c)) if (!zero_width(c)) n++; return n; }
static int strong_dir(uint32_t c) {
    if ((c >= 0x0590 && c <= 0x08FF) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFC)) {
        if ((c >= 0x0660 && c <= 0x0669) || (c >= 0x06F0 && c <= 0x06F9) || (c >= 0x064B && c <= 0x065F) || c == 0x0670 || c == 0x060C || c == 0x061F || c == 0x061B) return -1;
        return 1;
    }
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= 0xC0 && c <= 0x24F && c != 0xD7 && c != 0xF7) || (c >= 0x370 && c <= 0x52F)) return 0;
    return -1;
}
int bbs_text_dir(const char *s) { uint32_t c; while (next_cp(&s, &c)) { int d = strong_dir(c); if (d >= 0) return d; } return -1; }
int bbs_has_dir(const char *s, int want) { uint32_t c; while (next_cp(&s, &c)) if (strong_dir(c) == want) return 1; return 0; }

int bbs_wrap(const char *const *words, int n, int max_chars, int *line_of) {
    int line = 0, used = 0;
    for (int i = 0; i < n; i++) {
        int len = bbs_display_len(words[i]);
        if (i > 0 && used > 0 && used + 1 + len > max_chars) { line++; used = 0; }
        used += (used ? 1 : 0) + len;
        if (line_of) line_of[i] = line;
    }
    return n ? line + 1 : 0;
}
