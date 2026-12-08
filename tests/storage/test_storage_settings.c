/* TB-006 / C2 settings persistence (bbf_settings.h): first-run defaults (System mode, fa locale, DESIGN_TOKENS palettes),
 * independent Dark/Light palettes across restart, corrupt / partially invalid / newer-schema files fall back safely
 * WITHOUT being rewritten on read, preserved copy before the first explicit save, generic keys, disk-full injection
 * leaves the previous file intact, interrupted-save temp cleanup.
 * v1.1.0 (F-19): fell_back 0 stored / 1 first-run defaults / 2 corrupt-file recovery. ui.* schema (B REQ-5).
 * Disk full uses the shared platform injection (bbf_fault_set, BBF_FAULT_INJECTION builds); without it that case is
 * reported "NOT RUN (fault injection compiled out)" and is NOT counted as a pass. */
#include "bbf/bbf_platform.h"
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

/* F-34 helpers: count "settings.json.*.tmp" temps in the user root */
typedef struct tcount { int n; } tcount;
static void tcount_one(const char *name, int is_dir, void *u) {
    size_t l = strlen(name);
    if (!is_dir && !strncmp(name, "settings.json.", 14) && l > 18 && !strcmp(name + l - 4, ".tmp")) ((tcount *)u)->n++;
}
static int count_tmps(const char *dir) {
    tcount c;
    c.n = 0;
    bb_stg_list_dir(dir, tcount_one, &c);
    return c.n;
}

/* child "saver <root>": 300 saves while the parent opens settings (and runs the orphan sweep) concurrently */
static int child_saver(const char *root) {
    stg_env v;
    bbf_error e;
    bbf_settings *s;
    int i, bad = 0;
    char ready[BB_STG_PATH_MAX], val[16];
    if (!root) return 9;
    stg_env_reuse(&v, root);
    s = bbf_settings_open(v.user, &e);
    if (!s) return 3;
    bb_stg_join(ready, sizeof ready, root, "saver-ready");
    stg_write_text(ready, "1");
    for (i = 0; i < 300; i++) {
        snprintf(val, sizeof val, "%d", i);
        if (bbf_settings_set(s, "ui.test_counter", val, &e) != BBF_OK) { bad++; fprintf(stderr, "save %d: %s (%s)\n", i, bbf_status_name(e.code), e.message); }
    }
    bbf_settings_close(s);
    return bad ? 4 : 0;
}

/* child "idle <root>": a live process that does nothing until <root>/idle-stop exists (max 30 s) */
static int child_idle(const char *root) {
    char stop[BB_STG_PATH_MAX];
    if (!root) return 9;
    bb_stg_join(stop, sizeof stop, root, "idle-stop");
    stg_wait_file(stop, 30000);
    return 0;
}

int main(int argc, char **argv) {
    stg_env v;
    bbf_error e;
    bbf_settings *s;
    bbf_appearance a;
    int fb = -1;
    char path[BB_STG_PATH_MAX], tmp[BB_STG_PATH_MAX + 8], *doc, *val;

    const char *self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    if (argc == 3 && !strcmp(argv[1], "saver")) return child_saver(stg_arg(argc, argv, 2));
    if (argc == 3 && !strcmp(argv[1], "idle")) return child_idle(stg_arg(argc, argv, 2));
    stg_env_init(&v, "settings");
    bb_stg_join(path, sizeof path, v.user, "settings.json");
    CHECK(bbf_settings_open(NULL, &e) == NULL && e.code == BBF_E_ARG);
    CHECK(bbf_settings_get_appearance(NULL, &a, &fb, &e) == BBF_E_ARG);

    /* first run: normal defaults (fell_back 1, no recovery notice), nothing written */
    s = bbf_settings_open(v.user, &e);
    CHECK(s != NULL);
    if (!s) return CHECK_DONE("test_storage_settings");
    a = get(s, &fb);
    CHECK(fb == 1 && a.mode == BBF_THEME_SYSTEM && a.locale == BBF_LOCALE_FA);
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
    /* values but no appearance saved yet: still first-run defaults (1) */
    {
        int fb2 = -1;
        bbf_appearance a2 = get(s, &fb2);
        CHECK(fb2 == 0 && a2.mode == BBF_THEME_LIGHT);   /* appearance was saved above */
    }
    CHECK(bbf_settings_set(s, "ui.last_route", "\xd8\xaa\xd9\x86\xd8\xb8\xdb\x8c\xd9\x85\xd8\xa7\xd8\xaa \"quoted\"", &e) == BBF_OK);
    /* ui.* schema: known keys take exactly their values, <= 256 bytes, printable UTF-8; unknown ui.* keys preserved */
    CHECK(bbf_settings_set(s, "ui.digits", "persian", &e) == BBF_OK && bbf_settings_set(s, "ui.digits", "arabic", &e) == BBF_E_ARG);
    CHECK(bbf_settings_set(s, "ui.calendar", "jalali", &e) == BBF_OK && bbf_settings_set(s, "ui.calendar", "hijri", &e) == BBF_E_ARG);
    CHECK(bbf_settings_set(s, "ui.reduce_motion", "1", &e) == BBF_OK && bbf_settings_set(s, "ui.reduce_motion", "yes", &e) == BBF_E_ARG);
    CHECK(bbf_settings_set(s, "ui.sidebar_collapsed", "0", &e) == BBF_OK && bbf_settings_set(s, "ui.sidebar_collapsed", "2", &e) == BBF_E_ARG);
    CHECK(bbf_settings_set(s, "ui.route", "bb-route/1|fa|/home", &e) == BBF_OK);
    CHECK(bbf_settings_set(s, "ui.route", "", &e) == BBF_OK);
    CHECK(bbf_settings_set(s, "ui.route", "bb-route/2|fa|/home", &e) == BBF_E_ARG && bbf_settings_set(s, "ui.route", "bb-route/1|de|/x", &e) == BBF_E_ARG);
    CHECK(bbf_settings_set(s, "ui.route", "bb-route/1|en|/a|b", &e) == BBF_E_ARG && bbf_settings_set(s, "ui.route", "bb-route/1|en|x", &e) == BBF_E_ARG);
    CHECK(bbf_settings_set(s, "ui.route", "bb-route/1|en|/sub/\xd8\xaa", &e) == BBF_OK);
    CHECK(bbf_settings_set(s, "ui.future_key", "tab\tbad", &e) == BBF_E_ARG);   /* control characters */
    CHECK(bbf_settings_set(s, "ui.future_key", "\xc3\x28", &e) == BBF_E_ARG);   /* invalid UTF-8 */
    {
        char big[300];
        memset(big, 'a', 257); big[257] = 0;
        CHECK(bbf_settings_set(s, "ui.future_key", big, &e) == BBF_E_ARG);
        big[256] = 0;
        CHECK(bbf_settings_set(s, "ui.future_key", big, &e) == BBF_OK);
        memset(big, 'b', 1000 > sizeof big - 1 ? sizeof big - 1 : 1000); big[sizeof big - 1] = 0;
        CHECK(bbf_settings_set(s, "other.long", big, &e) == BBF_OK);     /* non-ui keys keep the 4096-byte rule */
    }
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
    val = bbf_settings_get(s, "ui.digits", "follow");
    CHECK(val && !strcmp(val, "persian"));
    bbf_free(val);
    val = bbf_settings_get(s, "ui.route", "none");
    CHECK(val && !strcmp(val, "bb-route/1|en|/sub/\xd8\xaa"));
    bbf_free(val);
    val = bbf_settings_get(s, "ui.future_key", "x");
    CHECK(val && strlen(val) == 256);                                   /* unknown ui.* key preserved */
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

    /* disk full on save (shared platform injection): error, previous file intact, no temp left */
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
#if defined(BBF_FAULT_INJECTION)
    doc = read_all(path);
    CHECK(bbf_fault_set(BBF_FAULT_DISK_FULL, path, 0) == BBF_OK);
    CHECK(bbf_settings_set(s, "update.check_daily", "0", &e) == BBF_E_DISK_FULL);
    bbf_fault_clear_all();
    {
        char *now = read_all(path);
        CHECK(doc && now && !strcmp(doc, now));
        bbf_free(now);
    }
    bbf_free(doc);
    CHECK_EQ_INT(count_tmps(v.user), 0);   /* F-34: no "<path>.<pid>-<n>.tmp" left by the failed save */
    printf("settings_disk_full=checked\n");
#else
    CHECK(bbf_fault_set(BBF_FAULT_DISK_FULL, path, 0) == BBF_E_UNSUPPORTED);   /* production build: hooks compiled out */
    printf("NOT RUN settings disk-full injection (fault injection compiled out in this configuration)\n");
#endif
    val = bbf_settings_get(s, "update.check_daily", "?");
    CHECK(val && !strcmp(val, "1"));
    bbf_free(val);
    bbf_settings_close(s);

    /* F-34: temps of the shared atomic writer are "settings.json.<pid hex>-<n hex>.tmp".
     *  - an orphan of a process that no longer exists is removed on open; settings stay intact;
     *  - a temp of a LIVE writer (another running process, or this process) is never removed;
     *  - a legacy "settings.json.tmp" whose writer cannot be identified is kept until it is old (10 min). */
    {
        char dead[BB_STG_PATH_MAX + 32], mine[BB_STG_PATH_MAX + 32], other[BB_STG_PATH_MAX + 32], idle_stop[BB_STG_PATH_MAX];
        char foreign[BB_STG_PATH_MAX];
        intptr_t ch;
        unsigned long cpid;
        snprintf(dead, sizeof dead, "%s.7ffffff0-1.tmp", path);          /* no such process (above every pid limit) */
        snprintf(mine, sizeof mine, "%s.%lx-99.tmp", path, bb_stg_self_pid());
        bb_stg_join(foreign, sizeof foreign, v.user, "other.json.7ffffff0-2.tmp");   /* not a settings temp: untouched */
        CHECK(stg_write_text(dead, "{\"schema\":1,\"appearance\":{\"mode\":\"da") == BBF_OK);
        CHECK(stg_write_text(mine, "{\"partial\"") == BBF_OK);
        CHECK(stg_write_text(tmp, "{\"legacy\"") == BBF_OK);
        CHECK(stg_write_text(foreign, "x") == BBF_OK);
        bb_stg_join(idle_stop, sizeof idle_stop, v.root, "idle-stop");
        bb_stg_remove(idle_stop);
        ch = stg_spawn(self, "idle", v.root);
        cpid = stg_child_pid(ch);
        CHECK(ch != -1 && cpid != 0);
        snprintf(other, sizeof other, "%s.%lx-1.tmp", path, cpid);
        CHECK(stg_write_text(other, "{\"live\"") == BBF_OK);
        s = bbf_settings_open(v.user, &e);
        CHECK(bb_stg_exists(dead) == 0);       /* orphan recovered */
        CHECK(bb_stg_exists(other) == 1);      /* live writer in another process: kept */
        CHECK(bb_stg_exists(mine) == 1);       /* this process: kept */
        CHECK(bb_stg_exists(tmp) == 1);        /* legacy, fresh: kept */
        CHECK(bb_stg_exists(foreign) == 1);
        a = get(s, &fb);
        CHECK(fb == 0 && a.mode == BBF_THEME_LIGHT);
        bbf_settings_close(s);
        stg_write_text(idle_stop, "1");
        CHECK(ch != -1 && stg_wait(ch) == 0);
        s = bbf_settings_open(v.user, &e);   /* the writer process is gone now: its temp is an orphan */
        CHECK(bb_stg_exists(other) == 0 && bb_stg_exists(mine) == 1);
        bbf_settings_close(s);
        bb_stg_remove(mine); bb_stg_remove(tmp); bb_stg_remove(foreign);
        printf("settings_orphan_temps=checked\n");
    }
    /* F-34 live race: another process saves 300 times while this one opens settings 300 times (each open sweeps);
     * no save of the live writer may lose its temp file */
    {
        char ready[BB_STG_PATH_MAX];
        intptr_t ch;
        int i, code;
        bb_stg_join(ready, sizeof ready, v.root, "saver-ready");
        bb_stg_remove(ready);
        ch = stg_spawn(self, "saver", v.root);
        CHECK(ch != -1 && stg_wait_file(ready, 20000));
        for (i = 0; i < 300; i++) { s = bbf_settings_open(v.user, &e); bbf_settings_close(s); }
        code = ch != -1 ? stg_wait(ch) : -1;
        CHECK_EQ_INT(code, 0);
        CHECK_EQ_INT(count_tmps(v.user), 0);
        s = bbf_settings_open(v.user, &e);
        val = bbf_settings_get(s, "ui.test_counter", "?");
        CHECK(val && !strcmp(val, "299"));
        bbf_free(val);
        a = get(s, &fb);
        CHECK(fb == 0 && a.mode == BBF_THEME_LIGHT);
        bbf_settings_close(s);
        printf("settings_live_writer_race=checked\n");
    }

    /* a hand-edited invalid ui.* value reads as the caller's default; the file is not rewritten */
    CHECK(stg_write_text(path, "{\"schema\":1,\"values\":{\"ui.digits\":\"klingon\",\"ui.unknown\":\"kept\"}}") == BBF_OK);
    s = bbf_settings_open(v.user, &e);
    val = bbf_settings_get(s, "ui.digits", "follow");
    CHECK(val && !strcmp(val, "follow"));
    bbf_free(val);
    val = bbf_settings_get(s, "ui.unknown", "x");
    CHECK(val && !strcmp(val, "kept"));
    bbf_free(val);
    a = get(s, &fb);
    CHECK(fb == 1);                                                     /* values but no appearance: first-run defaults */
    bbf_settings_close(s);

    /* partially invalid values: only bad fields fall back */
    CHECK(stg_write_text(path, "{\"schema\":1,\"appearance\":{\"mode\":\"neon\",\"locale\":\"en\",\"dark\":{\"preset\":\"custom\","
                               "\"background\":\"#000000\",\"surface\":\"red\",\"elevated\":\"#232320\",\"border\":\"#34332F\",\"accent\":\"#C9C3A3\","
                               "\"text_primary\":\"#F2F0EA\",\"text_secondary\":\"#B7B3A8\"},\"light\":42},\"values\":{}}") == BBF_OK);
    s = bbf_settings_open(v.user, &e);
    a = get(s, &fb);
    CHECK(fb == 2 && a.mode == BBF_THEME_SYSTEM && a.locale == BBF_LOCALE_EN);
    CHECK(!strcmp(a.dark.background, "#000000") && !strcmp(a.dark.surface, "#1B1B19") && !strcmp(a.light.background, "#F3F2EF"));
    bbf_settings_close(s);

    /* corrupt file: defaults + fell_back, file NOT rewritten by reads; first explicit save keeps a copy */
    CHECK(stg_write_text(path, "{ this is not json") == BBF_OK);
    s = bbf_settings_open(v.user, &e);
    a = get(s, &fb);
    CHECK(fb == 2 && a.mode == BBF_THEME_SYSTEM && a.locale == BBF_LOCALE_FA);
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
    CHECK(fb == 2 && a.mode == BBF_THEME_SYSTEM);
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
