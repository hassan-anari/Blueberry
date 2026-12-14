/* PRV-R04 (PRV-022): pure tests of the Subtitle Studio import path checks (bb_ss_path.c). Runs everywhere (ctest). */
#include "bb_subtitle.h"
#include <stdio.h>
#include <string.h>

static int g_fail;
#define T(cond, ...) do { if (cond) printf("PASS "); else { printf("FAIL "); g_fail++; } printf(__VA_ARGS__); printf("\n"); } while (0)

static int norm(const char *in, const char *want) {
    char out[256];
    int rc = bb_ss_path_normalize(in, out, sizeof out);
    return rc == BBF_OK && !strcmp(out, want);
}
int main(void) {
    char small[8];
    /* Windows Explorer "Copy as path" and pasted whitespace */
    T(norm("\"C:\\captions\\episode.srt\"", "C:\\captions\\episode.srt"), "P01 double-quoted Windows path unquoted");
    T(norm("  \"C:\\a b\\x.json\"  \r\n", "C:\\a b\\x.json"), "P02 quotes + surrounding whitespace/newline trimmed, inner space kept");
    T(norm("'/home/u/t.srt'", "/home/u/t.srt"), "P03 single quotes");
    T(norm("C:\\plain\\x.srt", "C:\\plain\\x.srt"), "P04 plain path unchanged");
    T(norm("\"C:\\x.srt", "\"C:\\x.srt"), "P05 unmatched quote kept (not guessed)");
    T(norm("\"\"", ""), "P06 empty quotes -> empty");
    T(norm("   ", ""), "P07 blank -> empty");
    T(norm("C:\\\xd9\x81\xd8\xa7\xdb\x8c\xd9\x84.srt", "C:\\\xd9\x81\xd8\xa7\xdb\x8c\xd9\x84.srt"), "P08 UTF-8 (Persian) name byte-preserved");
    T(bb_ss_path_normalize("C:\\very\\long\\name.srt", small, sizeof small) == BBF_E_ARG && small[0] == 0, "P09 too long refused, never truncated");
    T(bb_ss_path_normalize(NULL, small, sizeof small) == BBF_OK && small[0] == 0, "P10 NULL -> empty");
    /* kinds */
    T(bb_ss_file_kind("a.srt") == BB_SS_FILE_SRT && bb_ss_file_kind("A.SRT") == BB_SS_FILE_SRT, "K01 .srt any case");
    T(bb_ss_file_kind("t.json") == BB_SS_FILE_JSON && bb_ss_file_kind("x.transcript.JSON") == BB_SS_FILE_JSON, "K02 .json any case");
    T(bb_ss_file_kind("v.mp4") == BB_SS_FILE_MEDIA && bb_ss_file_kind("V.MOV") == BB_SS_FILE_MEDIA && bb_ss_file_kind("a.wav") == BB_SS_FILE_MEDIA, "K03 media -> Import video route");
    T(bb_ss_file_kind("c.vtt") == BB_SS_FILE_OTHER && bb_ss_file_kind("c.txt") == BB_SS_FILE_OTHER && bb_ss_file_kind("") == BB_SS_FILE_OTHER &&
      bb_ss_file_kind(NULL) == BB_SS_FILE_OTHER, "K04 other / empty unsupported");
    T(bb_ss_file_kind("x.srt\"") == BB_SS_FILE_OTHER, "K05 a still-quoted path is not taken for an SRT (normalise first)");
    printf("%s (%d failed)\n", g_fail ? "FAILED" : "OK", g_fail);
    return g_fail ? 1 : 0;
}
