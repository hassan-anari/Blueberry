/* PH04-AB-QA04 (owner: E-QA; QA probe). C-02 independent check of BB-CUI-008: lays out QA-chosen Markdown paragraphs
 * through the CUI hook cui__md_probe (the Agent transcript layout) and prints every visual piece; the comparison with
 * an independent UAX #9 implementation (python-bidi) and the geometry checks run in qa_bidi_oracle.py.
 * Input: file of cases, one per line: <width>\t<markdown with \n escapes>. Output: JSON lines. */
#include "bb_ui_testkit.h"
#include "bb_agent_preview.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { int off, len, line, level; float x, w; } cui__md_probe_piece;
extern int cui__md_probe(cui_ctx *ui, const char *text, float size, float width, cui__md_probe_piece *out, int cap);
static cui__md_probe_piece P[2048];
int main(int argc, char **argv) {
    bb_ui_state st; bbf_error e; bb_shell *sh; FILE *f; static char line[16384]; int ci = 0;
    if (argc < 2 || !(f = fopen(argv[1], "rb"))) { fprintf(stderr, "usage: qa_bidi_oracle cases.tsv\n"); return 2; }
    bb_ui_state_init(&st, NULL, argc > 2 && !strcmp(argv[2], "fa") ? BBF_LOCALE_FA : BBF_LOCALE_EN);
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    if (!sh) return 1;
    tk_frames(sh, 3);
    while (fgets(line, sizeof line, f)) {
        char *tab = strchr(line, '\t'), *src, *d; float w; int n, k;
        if (!tab || line[0] == '#') continue;
        *tab = 0; w = (float)atof(line); src = tab + 1;
        for (d = src; *src; src++) {   /* unescape \n, drop the line end */
            if (*src == '\r' || *src == '\n') break;
            if (src[0] == '\\' && src[1] == 'n') { *d++ = '\n'; src++; } else *d++ = *src;
        }
        *d = 0; src = tab + 1;
        tk_frames(sh, 1);
        n = cui__md_probe(tk_ui(sh), src, 14.5f, w, P, 2048);
        printf("{\"case\":%d,\"width\":%.1f,\"n\":%d,\"pieces\":[", ci, w, n);
        for (k = 0; k < n && k < 2048; k++) printf("%s[%d,%d,%d,%d,%.2f,%.2f]", k ? "," : "", P[k].off, P[k].len, P[k].line, P[k].level, P[k].x, P[k].w);
        printf("]}\n");
        ci++;
    }
    bb_shell_destroy(sh);
    return 0;
}
