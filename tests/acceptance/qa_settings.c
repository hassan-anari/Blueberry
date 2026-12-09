/* E-QA settings and theme persistence (SET-01, THEME_AND_BRANDING): defaults (System, Dark fallback), independent
 * Dark/Light palettes, persistence across reopen, corrupt file fallback without overwrite, generic keys.
 * Contract: bbf_settings.h. Theme validation is B's (out of scope here). */
#include "qa.h"
#include "bbf/bbf_settings.h"
#include "bbf/bbf_platform.h"
#include <dirent.h>   /* POSIX; provided by MinGW-w64 */

static int is_hex_color(const char *c) { int i; if (!c || c[0] != '#' || strlen(c) != 7) return 0; for (i = 1; i < 7; i++) if (!strchr("0123456789abcdefABCDEF", c[i])) return 0; return 1; }
static int palette_ok(const bbf_palette *p) {
    return is_hex_color(p->background) && is_hex_color(p->surface) && is_hex_color(p->elevated) && is_hex_color(p->border) &&
           is_hex_color(p->accent) && is_hex_color(p->text_primary) && is_hex_color(p->text_secondary);
}
static bbf_appearance blank(void) {
    bbf_appearance a; memset(&a, 0, sizeof a); a.abi = 1; a.size = (uint32_t)sizeof a;
    a.dark.abi = a.light.abi = 1; a.dark.size = a.light.size = (uint32_t)sizeof(bbf_palette); return a;
}
/* overwrite every regular file in dir (non-recursive) with garbage; returns count */
static int corrupt_dir(const char *dir) {
    DIR *d = opendir(dir); struct dirent *de; int n = 0; char p[1024];
    if (!d) return 0;
    while ((de = readdir(d)) != NULL) {
        FILE *f; if (de->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "%s/%s", dir, de->d_name);
        f = qa_fopen(p, "rb"); if (!f) continue; fclose(f);
        if (qa_write(p, "\x00\xff{{{ not settings", 18) == 0) n++;
    }
    closedir(d); return n;
}

/* E-REQ-A2-02 (contract v1.1.0 r3, F-19): fell_back 0 = stored, 1 = first-run/normal defaults, 2 = corrupt recovery.
 * v1.0.0 text ("missing/corrupt -> 1") on older trees. */
#if BBF_CONTRACT_VERSION_MAJOR == 1 && BBF_CONTRACT_VERSION_MINOR < 1
#define QA_FB_CORRUPT 1
#else
#define QA_FB_CORRUPT 2
#endif

int main(void) {
    bbf_error e; char root[512]; bbf_settings *s; bbf_appearance a, b; int fb = -1, st; char *v;
    qa_begin("settings");
    bbf_platform_init(&e);
    if (qa_tmpdir(root, sizeof root, "settings") != 0) { qa_fail("SET-00", "temp dir"); return qa_end(); }
    qa_expect("SET-00", bbf_settings_get_appearance(NULL, &a, &fb, &e) != BBF_OK && bbf_settings_set(NULL, "k", "v", &e) != BBF_OK,
              "NULL handle never success");
    s = bbf_settings_open(root, &e);
    if (!s) { qa_gate("SET-01", e.code == BBF_OK ? BBF_E_INTERNAL : e.code, "bbf_settings_open", "SET-02..SET-10 (SET-01 persistence, theme fallback)"); return qa_end(); }
    qa_pass("SET-01", "settings opened on an empty user root");
    a = blank();
    st = bbf_settings_get_appearance(s, &a, &fb, &e);
    qa_expect("SET-02", st == BBF_OK && fb == 1 && a.mode == BBF_THEME_SYSTEM && palette_ok(&a.dark) && palette_ok(&a.light),
              "first run (no settings file): fell_back = 1 (normal defaults), mode System, both palettes valid #RRGGBB (got fell_back %d)", fb);
    qa_expect("SET-03", strcmp(a.dark.background, a.light.background) != 0, "Dark and Light default palettes are independent");
    b = a; b.mode = BBF_THEME_LIGHT; b.locale = BBF_LOCALE_FA; strcpy(b.light.accent, "#3366ff"); strcpy(b.light.preset, "custom");
    qa_expect_status("SET-04", bbf_settings_set_appearance(s, &b, &e), BBF_OK, "save Light + FA + custom accent");
    qa_expect_status("SET-05", bbf_settings_set(s, "qa.key", "\xd8\xb3\xd9\x84\xd8\xa7\xd9\x85", &e), BBF_OK, "generic key with UTF-8 value");
    bbf_settings_close(s);
    s = bbf_settings_open(root, &e);
    a = blank(); fb = -1;
    st = s ? bbf_settings_get_appearance(s, &a, &fb, &e) : e.code;
    qa_expect("SET-06", st == BBF_OK && fb == 0 && a.mode == BBF_THEME_LIGHT && a.locale == BBF_LOCALE_FA &&
              strcmp(a.light.accent, "#3366ff") == 0 && strcmp(a.dark.accent, b.dark.accent) == 0,
              "stored appearance: fell_back = 0, persisted across reopen; dark palette untouched by light edit (got %d)", fb);
    v = s ? bbf_settings_get(s, "qa.key", "def") : NULL;
    qa_expect("SET-07", v && strcmp(v, "\xd8\xb3\xd9\x84\xd8\xa7\xd9\x85") == 0, "generic key persisted"); bbf_free(v);
    v = s ? bbf_settings_get(s, "qa.absent", "fallback") : NULL;
    qa_expect("SET-08", v && strcmp(v, "fallback") == 0, "missing key returns default"); bbf_free(v);
    bbf_settings_close(s);
    {
        int n = corrupt_dir(root); size_t len0 = 0, len1 = 0; char probe[1024]; char *before, *after;
        DIR *d = opendir(root); struct dirent *de; probe[0] = 0;
        while (d && (de = readdir(d)) != NULL) if (de->d_name[0] != '.') { snprintf(probe, sizeof probe, "%s/%s", root, de->d_name); if (qa_file_exists(probe)) break; probe[0] = 0; }
        if (d) closedir(d);
        before = probe[0] ? qa_read(probe, &len0) : NULL;
        s = bbf_settings_open(root, &e);
        a = blank(); fb = -1;
        st = s ? bbf_settings_get_appearance(s, &a, &fb, &e) : e.code;
        if (n == 0) { qa_blocked("SET-09", "no settings file found directly under the user root; corruption test needs C's file layout"); free(before); bbf_settings_close(s); return qa_end(); }
        qa_expect("SET-09", st == BBF_OK && fb == QA_FB_CORRUPT && a.mode == BBF_THEME_SYSTEM && palette_ok(&a.dark),
                  "corrupt settings -> safe defaults, fell_back = %d (corrupt-file recovery) (got %d; files corrupted: %d)", QA_FB_CORRUPT, fb, n);
        after = probe[0] ? qa_read(probe, &len1) : NULL;
        qa_expect("SET-10", before && after && len0 == len1 && memcmp(before, after, len0) == 0,
                  "corrupt user file not overwritten until the user saves");
        if (s) {   /* explicit save after recovery: the next read is "stored" again */
            b = blank(); bbf_settings_get_appearance(s, &b, NULL, &e); b.mode = BBF_THEME_DARK;
            st = bbf_settings_set_appearance(s, &b, &e);
            a = blank(); fb = -1; bbf_settings_get_appearance(s, &a, &fb, &e);
            qa_expect("SET-11", st == BBF_OK && fb == 0 && a.mode == BBF_THEME_DARK, "explicit save after recovery -> fell_back = 0 (got %d)", fb);
        }
        free(before); free(after); bbf_settings_close(s);
    }
    {   /* settings file exists, but no appearance was ever saved: normal defaults (1), never "corrupt" (2) */
        char root2[512];
        if (qa_tmpdir(root2, sizeof root2, "settings2") == 0 && (s = bbf_settings_open(root2, &e)) != NULL) {
            bbf_settings_set(s, "qa.only", "1", &e); bbf_settings_close(s);
            s = bbf_settings_open(root2, &e);
            a = blank(); fb = -1;
            st = s ? bbf_settings_get_appearance(s, &a, &fb, &e) : e.code;
            qa_expect("SET-12", st == BBF_OK && fb == 1 && a.mode == BBF_THEME_SYSTEM, "file with values but no appearance -> fell_back = 1 (got %d)", fb);
            bbf_settings_close(s);
        }
    }
    return qa_end();
}
