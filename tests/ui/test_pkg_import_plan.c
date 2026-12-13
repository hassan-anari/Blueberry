/* PRV-R02 (PRV-004): the local import planner (src/ui/bb_pkg_import.c). Pure pre-flight over files written here (no
 * signing: the planner never verifies; the import service does - see test_ui_pkg_import for the real service). Checks:
 *  - acquisition layout searched below a chosen root: FFmpeg runtime -> Media -> ASR ordered dependencies first, even
 *    though the folders sort the other way;
 *  - installed exact identity -> PRESENT (reused), installed active version satisfying a range -> dependency met;
 *  - missing dependency named; a dependency that is itself refused propagates;
 *  - unsigned (no .sig), archive missing, file name / identity mismatch, malformed manifest -> refused with a reason;
 *  - byte-identical duplicate ignored, same id with different bytes/versions -> conflict (both refused);
 *  - dependency cycle refused; a selected manifest plans only itself and what it needs;
 *  - engineering TEST trust detected from the registry document; only the exact pinned engineering keys are known. */
#include "bb_pkg_import.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif

static char g_root[700];

static void wr(const char *path, const char *s) { CHECK_EQ_INT(bbf_write_file_atomic(path, s, strlen(s)), BBF_OK); }

/* writes <root>/<sub>/<id>-<ver>.manifest.json (+ .sig unless !sig, + archive unless !arc) */
static void pkg(const char *sub, const char *id, const char *ver, const char *deps, int sig, int arc, const char *file_override) {
    char dir[900], p[1100], m[2048];
    snprintf(dir, sizeof dir, "%s/%s", g_root, sub);
    bbf_mkdirs(dir);
    snprintf(m, sizeof m,
             "{\"schema\":1,\"id\":\"%s\",\"version\":\"%s\",\"kind\":\"native_module\",\"dependencies\":[%s],"
             "\"archive\":{\"url\":\"%s-%s.zip\",\"sha256\":\"%064d\",\"bytes\":1048576,\"unpacked_bytes\":2097152},\"files\":[]}",
             id, ver, deps ? deps : "", id, ver, 0);
    if (file_override) snprintf(p, sizeof p, "%s/%s", dir, file_override);
    else snprintf(p, sizeof p, "%s/%s-%s.manifest.json", dir, id, ver);
    wr(p, m);
    if (sig) { strncat(p, ".sig", sizeof p - strlen(p) - 1); wr(p, "{\"key_id\":\"test-g-media-native\",\"sig\":\"00\"}"); }
    if (arc) { snprintf(p, sizeof p, "%s/%s-%s.zip", dir, id, ver); wr(p, "PK"); }
}

static const bb_pkgi_item *find(const bb_pkgi_plan *pl, const char *id, const char *sub) {
    int i;
    for (i = 0; i < pl->n; i++)
        if (!strcmp(pl->items[i].id, id) && (!sub || strstr(pl->items[i].dir, sub))) return &pl->items[i];
    return NULL;
}
static int pos(const bb_pkgi_plan *pl, const char *id) {
    int k;
    for (k = 0; k < pl->norder; k++) if (!strcmp(pl->items[pl->order[k]].id, id)) return k;
    return -1;
}
#define ST(pl, id, sub) (find((pl), (id), (sub)) ? find((pl), (id), (sub))->status : -1)

int main(void) {
    static bb_pkgi_plan pl;
    char p[900];
    const char *pub, *allow;
    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);
    snprintf(g_root, sizeof g_root, "%s/pkgi-%llu", BB_TEST_WORK_DIR, (unsigned long long)bbf_unix_ms());
    bbf_mkdirs(g_root);

    /* ---- the acquisition layout: asr/ sorts before media/, the plan still imports FFmpeg first */
    pkg("eng/asr/module.asr", "module.asr", "1.1.0", "{\"id\":\"module.media\",\"version\":\"^1.1.0\"}", 1, 1, NULL);
    pkg("eng/media/packages/module.media", "module.media", "1.1.1", "{\"id\":\"runtime.ffmpeg-min\",\"version\":\"8.1.4-bb.4\"}", 1, 1, NULL);
    pkg("eng/media/packages/runtime.ffmpeg-min", "runtime.ffmpeg-min", "8.1.4-bb.4", NULL, 1, 1, NULL);
    snprintf(p, sizeof p, "%s/eng", g_root);
    CHECK_EQ_INT(bb_pkgi_plan_build(p, NULL, &pl), BBF_OK);
    CHECK_EQ_INT(pl.n, 3);
    CHECK_EQ_INT(pl.nready, 3);
    CHECK_EQ_INT(pl.norder, 3);
    CHECK(pos(&pl, "runtime.ffmpeg-min") == 0 && pos(&pl, "module.media") == 1 && pos(&pl, "module.asr") == 2);
    CHECK(pl.total_archive == 3.0 * 1048576 && pl.total_disk == 3.0 * 2097152);
    CHECK(!pl.test_trust);
    printf("order: %s, %s, %s\n", pl.items[pl.order[0]].id, pl.items[pl.order[1]].id, pl.items[pl.order[2]].id);

    /* ---- already installed: exact identity reused; an installed active version satisfies the range; test trust seen */
    {
        const char *list = "{\"trust_mode\":\"test-fixture\",\"packages\":["
                           "{\"id\":\"runtime.ffmpeg-min\",\"version\":\"8.1.4-bb.4\",\"state\":\"installed\",\"active\":true}]}";
        CHECK_EQ_INT(bb_pkgi_plan_build(p, list, &pl), BBF_OK);
        CHECK_EQ_INT(ST(&pl, "runtime.ffmpeg-min", NULL), BB_PKGI_PRESENT);
        CHECK_EQ_INT(pl.nready, 2);
        CHECK(pos(&pl, "module.media") == 0 && pos(&pl, "module.asr") == 1);
        CHECK(pl.test_trust);
    }
    /* ---- a selected manifest file: itself + what it needs, siblings not needed are not imported */
    snprintf(p, sizeof p, "%s/eng/media/packages/module.media/module.media-1.1.1.manifest.json", g_root);
    CHECK_EQ_INT(bb_pkgi_plan_build(p, NULL, &pl), BBF_OK);
    CHECK_EQ_INT(ST(&pl, "module.media", NULL), BB_PKGI_MISSING_DEP);   /* its runtime is in ANOTHER folder: not found */
    CHECK(strstr(find(&pl, "module.media", NULL)->detail, "runtime.ffmpeg-min") != NULL);
    CHECK_EQ_INT(pl.nready, 0);

    /* ---- refusals with reasons */
    pkg("bad/unsigned", "bb.unsigned", "1.0.0", NULL, 0, 1, NULL);
    pkg("bad/noarc", "bb.noarc", "1.0.0", NULL, 1, 0, NULL);
    pkg("bad/misnamed", "bb.realname", "1.0.0", NULL, 1, 1, "bb.other-1.0.0.manifest.json");
    pkg("bad/needs", "bb.needs", "1.0.0", "{\"id\":\"bb.nowhere\",\"version\":\"^1.0.0\"}", 1, 1, NULL);
    pkg("bad/needsrefused", "bb.needsrefused", "1.0.0", "{\"id\":\"bb.unsigned\",\"version\":\"^1.0.0\"}", 1, 1, NULL);
    pkg("bad/cyc", "bb.cyc.a", "1.0.0", "{\"id\":\"bb.cyc.b\",\"version\":\"^1.0.0\"}", 1, 1, NULL);
    pkg("bad/cyc", "bb.cyc.b", "1.0.0", "{\"id\":\"bb.cyc.a\",\"version\":\"^1.0.0\"}", 1, 1, NULL);
    snprintf(p, sizeof p, "%s/bad/junk", g_root);
    bbf_mkdirs(p);
    snprintf(p, sizeof p, "%s/bad/junk/bb.junk-1.0.0.manifest.json", g_root);
    wr(p, "{ not json");
    pkg("bad/dup1", "bb.dup", "1.0.0", NULL, 1, 1, NULL);
    pkg("bad/dup2", "bb.dup", "1.0.0", NULL, 1, 1, NULL);          /* byte-identical: one is ignored */
    pkg("bad/conf1", "bb.conf", "1.0.0", NULL, 1, 1, NULL);
    pkg("bad/conf2", "bb.conf", "1.1.0", NULL, 1, 1, NULL);        /* two versions in one selection: conflict */
    snprintf(p, sizeof p, "%s/bad", g_root);
    CHECK_EQ_INT(bb_pkgi_plan_build(p, NULL, &pl), BBF_OK);
    CHECK_EQ_INT(ST(&pl, "bb.unsigned", NULL), BB_PKGI_UNSIGNED);
    CHECK_EQ_INT(ST(&pl, "bb.noarc", NULL), BB_PKGI_NO_ARCHIVE);
    CHECK_EQ_INT(ST(&pl, "bb.realname", NULL), BB_PKGI_INVALID);
    CHECK_EQ_INT(ST(&pl, "bb.needs", NULL), BB_PKGI_MISSING_DEP);
    CHECK(strstr(find(&pl, "bb.needs", NULL)->detail, "bb.nowhere") != NULL);
    CHECK_EQ_INT(ST(&pl, "bb.needsrefused", NULL), BB_PKGI_MISSING_DEP);
    CHECK(strstr(find(&pl, "bb.needsrefused", NULL)->detail, "UNSIGNED") != NULL);
    CHECK_EQ_INT(ST(&pl, "bb.cyc.a", NULL), BB_PKGI_CYCLE);
    CHECK_EQ_INT(ST(&pl, "bb.cyc.b", NULL), BB_PKGI_CYCLE);
    CHECK_EQ_INT(ST(&pl, "", "junk"), BB_PKGI_INVALID);
    CHECK(ST(&pl, "bb.dup", "dup1") == BB_PKGI_READY && ST(&pl, "bb.dup", "dup2") == BB_PKGI_DUPLICATE);
    CHECK(ST(&pl, "bb.conf", "conf1") == BB_PKGI_CONFLICT && ST(&pl, "bb.conf", "conf2") == BB_PKGI_CONFLICT);
    CHECK_EQ_INT(pl.nready, 1);                                     /* only one copy of bb.dup */
    CHECK_EQ_INT(pl.norder, 1);
    printf("refusals: %d, ready %d\n", pl.nrefused, pl.nready);

    /* ---- nothing to import */
    snprintf(p, sizeof p, "%s/empty", g_root);
    bbf_mkdirs(p);
    CHECK_EQ_INT(bb_pkgi_plan_build(p, NULL, &pl), BBF_E_NOT_FOUND);
    snprintf(p, sizeof p, "%s/does-not-exist", g_root);
    CHECK_EQ_INT(bb_pkgi_plan_build(p, NULL, &pl), BBF_E_NOT_FOUND);
    CHECK_EQ_INT(bb_pkgi_plan_build("", NULL, &pl), BBF_E_ARG);

    /* ---- pinned engineering keys only */
    CHECK(bb_pkgi_engineering_key("test-g-media-native", &pub, &allow) && !strcmp(allow, "native") && strlen(pub) == 64);
    CHECK(bb_pkgi_engineering_key("test-director-ci", &pub, &allow) && !strcmp(allow, "native,asset"));
    CHECK(bb_pkgi_engineering_key("test-bb-subtitle-ci", &pub, &allow) && !strcmp(allow, "native,data"));
    CHECK(!bb_pkgi_engineering_key("test-rogue", &pub, &allow) && pub == NULL);
    CHECK(!bb_pkgi_engineering_key("prod-key", NULL, NULL));

    bbf_rmtree(g_root);
    return CHECK_DONE("test_pkg_import_plan");
}
