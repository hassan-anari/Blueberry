/* TB-006 / C2 settings persistence (bbf_settings.h): first-run defaults (System mode, fa locale, DESIGN_TOKENS palettes),
 * independent Dark/Light palettes across restart, corrupt / partially invalid / newer-schema files fall back safely
 * WITHOUT being rewritten on read, preserved copy before the first explicit save, generic keys, disk-full injection
 * leaves the previous file intact, interrupted-save temp cleanup. */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bbf/bbf_settings.h"
#include <string.h>

static char *read_all(const char *p) {
    char *d = NULL;
    size_t n;
    if (bb_stg_read_file(p, &d, &n, 0)) return NULL;
    return d;
}
typedef struct cnt { const char *prefix; int n; } cnt;
static void cb(const char *name, int is_dir, void *u) {
    cnt *c = (cnt *)u;
    if (!is_dir && !strncmp(name, c->prefix, strlen(c->prefix))) c->n++;
}
static int count(const char *dir, const char *prefix) {
    cnt c;
    c.prefix = prefix; c.n = 0;
    bb_stg_list_dir(dir, cb, &c);
    return c.n;
}
static bbf_appearance get(bbf_settings *s, int *fb) {
    bbf_appearance a;
    bbf_error e;
    BBF_STRUCT_INIT_HEADER(a, bbf_appearance, 1);
    CHECK(bbf_settings_get_appearance(s, &a, fb, &e) == BBF_OK);
    return a;
}

int main(void) {
    stg_env v;
    bbf_error e;
    bbf_settings *s;
    bbf_appearance a;
    int fb = -1;
    char path[BB_STG_PATH_MAX], tmp[BB_STG_PATH_MAX + 8], *doc, *val;

    stg_env_init(&v, "settings");
    bb_stg_join(path, sizeof path, v.user, "settings.json");
    CHECK(bbf_settings_open(NULL, &e) == NULL && e.code == BBF_E_ARG);
    CHECK(bbf_settings_get_appearance(NULL, &a, &fb, &e) == BBF_E_ARG);

    /* first run: defaults, not a fallback, nothing written */
    s = bbf_settings_open(v.user, &e);
    CHECK(s != NULL);
    if (!s) return CHECK_DONE("test_storage_settings");
    a = get(s, &fb);
    CHECK(fb == 0 && a.mode == BBF_THEME_SYSTEM && a.locale == BBF_LOCALE_FA);
    CHECK(!strcmp(a.dark.background, "#141413") && !strcmp(a.light.background, "#F3F2EF") && !strcmp(a.dark.preset, "default"));
    CHECK(bb_stg_exists(path) == 0);

    /* independent palettes + mode + locale persist across restart */
    a.mode = BBF_THEME_LIGHT;
    a.locale = BBF_LOCALE_EN;
    bbf_strlcpy(a.dark.preset, "custom", sizeof a.dark.preset);
    bbf_strlcpy(a.dark.accent, "#AA5500", 8);
    bbf_strlcpy(a.light.preset, "custom", sizeof a.light.preset);
    bbf_strlcpy(a.light.surface, "#fefefe", 8);
    CHECK(bbf_settings_set_appearance(s, &a, &e) == BBF_OK);
    CHECK(bbf_settings_set(s, "update.check_daily", "1", &e) == BBF_OK);
    CHECK(bbf_settings_set(s, "ui.last_route", "\xd8\xaa\xd9\x86\xd8\xb8\xdb\x8c\xd9\x85\xd8\xa7\xd8\xaa \"quoted\"", &e) == BBF_OK);
    bbf_settings_close(s);
    s = bbf_settings_open(v.user, &e);
    a = get(s, &fb);
    CHECK(fb == 0 && a.mode == BBF_THEME_LIGHT && a.locale == BBF_LOCALE_EN);
    CHECK(!strcmp(a.dark.accent, "#AA5500") && !strcmp(a.dark.background, "#141413"));     /* dark edit kept */
    CHECK(!strcmp(a.light.surface, "#fefefe") && !strcmp(a.light.accent, "#292824"));      /* light independent */
    val = bbf_settings_get(s, "ui.last_route", "x");
    CHECK(val && !strcmp(val, "\xd8\xaa\xd9\x86\xd8\xb8\xdb\x8c\xd9\x85\xd8\xa7\xd8\xaa \"quoted\""));
    bbf_free(val);
    val = bbf_settings_get(s, "missing.key", "fallback");
    CHECK(val && !strcmp(val, "fallback"));
    bbf_free(val);

    /* invalid input is rejected, file unchanged */
    doc = read_all(path);
    bbf_strlcpy(a.dark.accent, "#GG0000", 8);
    CHECK(bbf_settings_set_appearance(s, &a, &e) == BBF_E_ARG);
    bbf_strlcpy(a.dark.accent, "#AA5500", 8);
    a.mode = 7;
    CHECK(bbf_settings_set_appearance(s, &a, &e) == BBF_E_ARG);
    CHECK(bbf_settings_set(s, "Bad Key", "v", &e) == BBF_E_ARG);
    {
        char *now = read_all(path);
        CHECK(doc && now && !strcmp(doc, now));
        bbf_free(now);
    }
    bbf_free(doc);

    /* disk full on save (controlled injection): error, previous file intact, no temp left */
    doc = read_all(path);
    bb_stg_test_fail_writes(1);
    CHECK(bbf_settings_set(s, "update.check_daily", "0", &e) == BBF_E_DISK_FULL);
    {
        char *now = read_all(path);
        CHECK(doc && now && !strcmp(doc, now));
        bbf_free(now);
    }
    bbf_free(doc);
    snprintf(tmp, sizeof tmp, "%s.bbtmp", path);
    CHECK(bb_stg_exists(tmp) == 0);
    val = bbf_settings_get(s, "update.check_daily", "?");
    CHECK(val && !strcmp(val, "1"));
    bbf_free(val);
    bbf_settings_close(s);

    /* interrupted save left a temp: discarded on open, settings intact */
    CHECK(stg_write_text(tmp, "{\"schema\":1,\"appearance\":{\"mode\":\"da") == BBF_OK);
    s = bbf_settings_open(v.user, &e);
    CHECK(bb_stg_exists(tmp) == 0);
    a = get(s, &fb);
    CHECK(fb == 0 && a.mode == BBF_THEME_LIGHT);
    bbf_settings_close(s);

    /* partially invalid values: only bad fields fall back */
    CHECK(stg_write_text(path, "{\"schema\":1,\"appearance\":{\"mode\":\"neon\",\"locale\":\"en\",\"dark\":{\"preset\":\"custom\","
                               "\"background\":\"#000000\",\"surface\":\"red\",\"elevated\":\"#232320\",\"border\":\"#34332F\",\"accent\":\"#C9C3A3\","
                               "\"text_primary\":\"#F2F0EA\",\"text_secondary\":\"#B7B3A8\"},\"light\":42},\"values\":{}}") == BBF_OK);
    s = bbf_settings_open(v.user, &e);
    a = get(s, &fb);
    CHECK(fb == 1 && a.mode == BBF_THEME_SYSTEM && a.locale == BBF_LOCALE_EN);
    CHECK(!strcmp(a.dark.background, "#000000") && !strcmp(a.dark.surface, "#1B1B19") && !strcmp(a.light.background, "#F3F2EF"));
    bbf_settings_close(s);

    /* corrupt file: defaults + fell_back, file NOT rewritten by reads; first explicit save keeps a copy */
    CHECK(stg_write_text(path, "{ this is not json") == BBF_OK);
    s = bbf_settings_open(v.user, &e);
    a = get(s, &fb);
    CHECK(fb == 1 && a.mode == BBF_THEME_SYSTEM && a.locale == BBF_LOCALE_FA);
    val = bbf_settings_get(s, "update.check_daily", "dflt");
    CHECK(val && !strcmp(val, "dflt"));
    bbf_free(val);
    doc = read_all(path);
    CHECK(doc && !strcmp(doc, "{ this is not json"));
    bbf_free(doc);
    CHECK(bbf_settings_set(s, "update.check_daily", "1", &e) == BBF_OK);
    CHECK_EQ_INT(count(v.user, "settings.json.corrupt-"), 1);
    bbf_settings_close(s);

    /* newer schema from a future build: untouched until the user saves, then preserved */
    CHECK(stg_write_text(path, "{\"schema\":7,\"appearance\":{\"mode\":\"dark\"}}") == BBF_OK);
    s = bbf_settings_open(v.user, &e);
    a = get(s, &fb);
    CHECK(fb == 1 && a.mode == BBF_THEME_SYSTEM);
    doc = read_all(path);
    CHECK(doc && stg_contains(doc, "\"schema\":7"));
    bbf_free(doc);
    a.mode = BBF_THEME_DARK;
    CHECK(bbf_settings_set_appearance(s, &a, &e) == BBF_OK);
    CHECK_EQ_INT(count(v.user, "settings.json.schema7-"), 1);
    a = get(s, &fb);
    CHECK(fb == 0 && a.mode == BBF_THEME_DARK);
    bbf_settings_close(s);

    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_settings");
}
