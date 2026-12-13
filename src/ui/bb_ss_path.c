/* PRV-R04 (PRV-022): Subtitle Studio import path helpers, pure (no storage, no engine, no UI), unit-tested by
 * tests/subtitle_studio/ss_import_path_test.c. See bb_subtitle.h. */
#include "bb_subtitle.h"
#include <string.h>

static int ws(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
/* a pasted path is taken as the user meant it: surrounding whitespace and ONE pair of matching surrounding quotes
 * (Windows Explorer "Copy as path" adds double quotes) are not part of the file name; nothing inside is changed */
int bb_ss_path_normalize(const char *in, char *out, size_t cap) {
    const char *a = in ? in : "", *b;
    size_t n;
    if (!out || !cap) return BBF_E_ARG;
    out[0] = 0;
    while (ws(*a)) a++;
    b = a + strlen(a);
    while (b > a && ws(b[-1])) b--;
    if (b - a >= 2 && ((*a == '"' && b[-1] == '"') || (*a == '\'' && b[-1] == '\''))) {
        a++; b--;
        while (ws(*a) && a < b) a++;
        while (b > a && ws(b[-1])) b--;
    }
    n = (size_t)(b - a);
    if (n >= cap) return BBF_E_ARG;
    memcpy(out, a, n);
    out[n] = 0;
    return BBF_OK;
}
static int ends_ci(const char *s, const char *suf) {
    size_t a = strlen(s), b = strlen(suf), i;
    if (a < b) return 0;
    for (i = 0; i < b; i++) { char c = s[a - b + i]; if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); if (c != suf[i]) return 0; }
    return 1;
}
/* what a path names, by its extension (case-insensitive): BB_SS_FILE_* */
int bb_ss_file_kind(const char *path) {
    static const char *const MEDIA[] = { ".mp4", ".mov", ".mkv", ".webm", ".m4v", ".avi", ".mts", ".wav", ".mp3", ".m4a", ".aac", ".opus", ".ogg",
                                         ".flac", ".wma", NULL };
    int i;
    if (!path || !path[0]) return BB_SS_FILE_OTHER;
    if (ends_ci(path, ".srt")) return BB_SS_FILE_SRT;
    if (ends_ci(path, ".json")) return BB_SS_FILE_JSON;
    for (i = 0; MEDIA[i]; i++) if (ends_ci(path, MEDIA[i])) return BB_SS_FILE_MEDIA;
    return BB_SS_FILE_OTHER;
}
