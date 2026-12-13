/* PRV-R09 — fixture acceptance of the model preparation mechanism (bb_prep_testseam + bb_packages_testtrust).
 * Run by tests/prep/run_prep_tests.py, which builds the fixture world (gen_prep_recipes.py --fixture), serves it over a
 * loopback HTTP server with Range support and a flaky/tampered path, and passes:
 *   argv[1] fixture world dir   argv[2] host Python interpreter (test seam; production uses the pinned runtime)
 * No real model, no weights, no network beyond 127.0.0.1. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "pkg_fixture.h"
#include "bbf_check.h"
#include "bbf/bbf_net.h"
#include "bb_prep.h"
#include "cJSON.h"
#include <stdlib.h>
#include <string.h>

static const char *g_world, *g_py;
static char g_kid[96], g_pub[80];

static void put_env(const char *k, const char *v) {
#ifdef _WIN32
    char b[256];
    snprintf(b, sizeof b, "%s=%s", k, v ? v : "");
    _putenv(b);
#else
    if (v) setenv(k, v, 1); else unsetenv(k);
#endif
}

typedef struct pctx { volatile int cancel; const char *cancel_stage; double cancel_at; int reports; char last_stage[32]; double last; int monotonic_violations; } pctx;
static void on_prog(void *u, double f, const char *stage) {
    pctx *c = (pctx *)u;
    c->reports++;
    if (f + 1e-9 < c->last) { c->monotonic_violations++; printf("progress went back %.4f -> %.4f (%s -> %s)\n", c->last, f, c->last_stage, stage ? stage : ""); }
    c->last = f;
    snprintf(c->last_stage, sizeof c->last_stage, "%s", stage ? stage : "");
    if (c->cancel_stage && stage && !strcmp(stage, c->cancel_stage) && f >= c->cancel_at) c->cancel = 1;
}

static int g_real_runtime;   /* argv[3] "real-runtime" (Windows CI): the pinned CPython embeddable runtime, no host seam */
static bbf_prep *open_prep(bbf_pkgmgr *pm, const char *root, const char *recipes, bbf_error *e) {
    char rp[900], sp[900], wr[900];
    bbf_prep_config c;
    snprintf(rp, sizeof rp, "%s/%s", g_world, recipes);
    snprintf(sp, sizeof sp, "%s/sources", g_world);
    snprintf(wr, sizeof wr, "%s/prep", root);
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.pm = pm; c.work_root = wr;
    c.test_recipes_json = rp; c.test_sources_dir = sp; c.test_interpreter = g_real_runtime ? NULL : g_py;
    return bbf_prep_open(&c, e);
}
static const char *state_of(bbf_prep *p, const char *id, char *buf, size_t cap) {
    bbf_error e;
    char *l = bbf_prep_list_json(p, &e);
    cJSON *d = l ? cJSON_Parse(l) : NULL, *it;
    buf[0] = 0;
    cJSON_ArrayForEach(it, cJSON_GetObjectItemCaseSensitive(d, "items")) {
        cJSON *i = cJSON_GetObjectItemCaseSensitive(it, "id"), *s = cJSON_GetObjectItemCaseSensitive(it, "state");
        if (cJSON_IsString(i) && !strcmp(i->valuestring, id) && cJSON_IsString(s)) snprintf(buf, cap, "%s", s->valuestring);
    }
    cJSON_Delete(d);
    bbf_free(l);
    return buf;
}
/* the ASR model packs depend on module.asr (>=1.0.0): a placeholder package stands in for the engine module here */
static int install_module_placeholder(bbf_pkgmgr *pm, const char *root) {
    fx_key k;
    char d[700], sha[65];
    bbf_error e;
    fx_key_make(&k, "test-prv-r09-placeholder", 77);
    if (bbf_pkg_trust_add(pm, k.id, k.pub, "placeholder", &e) != BBF_OK) return BBF_E_UNTRUSTED;
    snprintf(d, sizeof d, "%s/module-asr-placeholder", root);
    bbf_mkdirs(d);
    if (fx_package(d, &k, "module.asr", "1.0.0", "placeholder", "", NULL, 0, sha) != BBF_OK) return BBF_E_IO;
    return bbf_pkg_import(pm, d, "module.asr", "1.0.0", NULL, &e);
}
static bbf_pkgmgr *fresh_pm(char *root, size_t cap, const char *tag) {
    bbf_error e;
    bbf_pkgmgr *pm;
    fx_root(root, cap, tag);
    pm = fx_open(root, &e);
    if (pm) bbf_pkg_trust_add(pm, g_kid, g_pub, "model", &e);
    if (pm && strcmp(tag, "recipes-requires.json") && strcmp(tag, "prep-main") && install_module_placeholder(pm, root) != BBF_OK) {
        bbf_pkg_close(pm); return NULL;
    }
    return pm;
}
static int run(bbf_prep *p, const char *id, pctx *c, bbf_error *e) {
    bbf_progress pr;
    memset(&pr, 0, sizeof pr);
    pr.user = c; pr.report = on_prog; pr.cancel = &c->cancel;
    memset(e, 0, sizeof *e);
    return bbf_prep_run(p, id, "1.0.0", &pr, e);
}

/* PRV-R09-D02 B: a work root of exactly `len` characters under root (padding folders of at most 60 characters) */
static int deep_work_root(char *out, size_t cap, const char *root, size_t len) {
    size_t n, room, take, k;
    snprintf(out, cap, "%s/deep", root);
    n = strlen(out);
    while (n + 5 < len && n + 70 < cap) {
        room = len - 5 - n;                       /* characters still to add before "/prep" */
        if (room == 1) { out[n++] = 'z'; out[n] = 0; break; }
        take = room - 1 > 60 ? 60 : room - 1;
        out[n++] = '/';
        for (k = 0; k < take; k++) out[n++] = (char)('a' + (int)(k % 26));
        out[n] = 0;
    }
    snprintf(out + n, cap - n, "/prep");
    bbf_mkdirs(out);
    return (int)strlen(out);
}
static bbf_prep *open_prep_wr(bbf_pkgmgr *pm, const char *wr, const char *recipes, bbf_error *e) {
    char rp[900], sp[900];
    bbf_prep_config c;
    snprintf(rp, sizeof rp, "%s/%s", g_world, recipes);
    snprintf(sp, sizeof sp, "%s/sources", g_world);
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.pm = pm; c.work_root = wr;
    c.test_recipes_json = rp; c.test_sources_dir = sp; c.test_interpreter = g_real_runtime ? NULL : g_py;
    return bbf_prep_open(&c, e);
}
static int dir_has_jobs(const char *wr) { char j[1200]; snprintf(j, sizeof j, "%s/j", wr); return bbf_exists(j); }
static int dir_has_dl(const char *wr) { char j[1200]; snprintf(j, sizeof j, "%s/dl", wr); return bbf_exists(j); }
#ifdef _WIN32
#include <windows.h>
static int os_long_paths(void) {
    DWORD v = 0, sz = sizeof v;
    return RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\FileSystem", L"LongPathsEnabled", RRF_RT_REG_DWORD,
                        NULL, &v, &sz) == ERROR_SUCCESS && v == 1;
}
#endif
/* negative control: a fresh manager + the named recipe variant; expect rc, and the package never installed */
static void negative(const char *variant, const char *id, int want, const char *msg_part) {
    char root[600], st[32], v[64];
    bbf_error e;
    pctx c;
    bbf_pkgmgr *pm = fresh_pm(root, sizeof root, variant);
    bbf_prep *p = pm ? open_prep(pm, root, variant, &e) : NULL;
    int rc;
    CHECK(p != NULL);
    if (!p) return;
    memset(&c, 0, sizeof c);
    rc = run(p, id, &c, &e);
    printf("negative %-28s rc=%s msg=%s\n", variant, bbf_status_name(rc), e.message);
    CHECK_EQ_INT(rc, want);
    if (msg_part) CHECK(strstr(e.message, msg_part) != NULL);
    CHECK(bbf_pkg_active(pm, id, v, sizeof v, NULL, 0) == 0);   /* nothing installed, nothing substituted */
    CHECK(strcmp(state_of(p, id, st, sizeof st), "installed") != 0);
    bbf_prep_close(p);
    bbf_pkg_close(pm);
}

int main(int argc, char **argv) {
    bbf_error e;
    char root[600], kp[900], st[32], v[64], *keys;
    size_t kn = 0;
    bbf_pkgmgr *pm;
    bbf_prep *p;
    bbf_prep_plan plan;
    uint64_t grant = 0;
    pctx c;
    int rc;
    if (argc < 3) { printf("usage: test_prep WORLD PYTHON\n"); return 2; }
    g_world = argv[1]; g_py = argv[2];
    put_env("BBPREP_LEAK_SENTINEL", "must-not-reach-the-step");   /* D01 B: allow-listed child environment (fixture_convert.py) */
    put_env("HF_TOKEN", "must-not-reach-the-step");
    bbf_platform_init(&e);
    snprintf(kp, sizeof kp, "%s/fixture-keys.json", g_world);
    keys = fx_read(kp, &kn);
    CHECK(keys != NULL);
    {
        cJSON *k = keys ? cJSON_Parse(keys) : NULL;
        snprintf(g_kid, sizeof g_kid, "%s", cJSON_GetObjectItemCaseSensitive(k, "key_id")->valuestring);
        snprintf(g_pub, sizeof g_pub, "%s", cJSON_GetObjectItemCaseSensitive(k, "public_key_hex")->valuestring);
        cJSON_Delete(k);
        bbf_free(keys);
    }
    pm = fresh_pm(root, sizeof root, "prep-main");
    CHECK(pm != NULL);
    p = open_prep(pm, root, "recipes.json", &e);
    CHECK(p != NULL);
    if (!p) return CHECK_DONE("test_prep");

    /* P1 listing before anything: nothing on disk, no network touched; the plan names the missing engine module */
    memset(&plan, 0, sizeof plan); plan.abi = 1; plan.size = (uint32_t)sizeof plan;
    CHECK_EQ_INT(bbf_prep_plan_get(p, "bb.asr.test.prep-fixture", "1.0.0", &plan, &e), BBF_OK);
    CHECK(plan.download_bytes > 1000000 && plan.disk_peak_bytes > 0 && plan.platform_supported == 1 && plan.requires_missing == 1);
    /* P2 no substitution: an unknown version is refused, never mapped to the nearest recipe */
    memset(&c, 0, sizeof c);
    {   bbf_progress pr; memset(&pr, 0, sizeof pr); pr.cancel = &c.cancel;
        CHECK_EQ_INT(bbf_prep_run(p, "bb.asr.test.prep-fixture", "1.0.1", &pr, &e), BBF_E_NOT_FOUND); }
    /* P2b dependency resolution: the model needs module.asr; nothing starts until it is installed (catalogue, R03) */
    CHECK(!strcmp(state_of(p, "bb.asr.test.prep-fixture", st, sizeof st), "blocked"));
    memset(&c, 0, sizeof c);
    CHECK_EQ_INT(run(p, "bb.asr.test.prep-fixture", &c, &e), BBF_E_DEPENDENCY);
    CHECK(strstr(e.message, "module.asr") != NULL);
    CHECK_EQ_INT(install_module_placeholder(pm, root), BBF_OK);
    CHECK(!strcmp(state_of(p, "bb.asr.test.prep-fixture", st, sizeof st), "available"));
    /* P3 no network authorisation -> refused before any byte */
    memset(&c, 0, sizeof c);
    CHECK_EQ_INT(run(p, "bb.asr.test.prep-fixture", &c, &e), BBF_E_FORBIDDEN);
    CHECK_EQ_INT(bbf_net_grant_acquire("test: user prepares a model", &grant), BBF_OK);

    /* P4 ASR path: pinned download -> unchanged packaging tooling -> exact issued identity -> package manager import */
    memset(&c, 0, sizeof c);
    rc = run(p, "bb.asr.test.prep-fixture", &c, &e);
    printf("asr run rc=%s msg=%s stage=%s reports=%d\n", bbf_status_name(rc), e.message, c.last_stage, c.reports);
    CHECK_EQ_INT(rc, BBF_OK);
    CHECK(bbf_pkg_active(pm, "bb.asr.test.prep-fixture", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.0.0"));
    CHECK(!strcmp(state_of(p, "bb.asr.test.prep-fixture", st, sizeof st), "installed"));
    CHECK(c.reports > 5 && c.monotonic_violations == 0 && !strcmp(c.last_stage, "done"));
    CHECK_EQ_INT(bbf_pkg_verify(pm, "bb.asr.test.prep-fixture", &e), BBF_OK);
    /* P5 idempotent: already the exact identity -> OK without work */
    memset(&c, 0, sizeof c);
    CHECK_EQ_INT(run(p, "bb.asr.test.prep-fixture", &c, &e), BBF_OK);

    /* P6 toolchain path, cancelled during the pinned download: partial kept, nothing installed */
    memset(&c, 0, sizeof c); c.cancel_stage = "download"; c.cancel_at = 0.0;
    rc = run(p, "bb.test.prep-convert-fixture", &c, &e);
    printf("convert cancel@download rc=%s msg=%s\n", bbf_status_name(rc), e.message);
    CHECK_EQ_INT(rc, BBF_CANCELLED);
    CHECK(bbf_pkg_active(pm, "bb.test.prep-convert-fixture", v, sizeof v, NULL, 0) == 0);
    /* P7 cancelled while the step runs (process tree ended promptly), nothing installed */
    put_env("BBPREP_FIXTURE_SLEEP", "30");
    memset(&c, 0, sizeof c); c.cancel_stage = "prepare"; c.cancel_at = 0.70;   /* after the step printed "3." */
    {
        double t0 = bbf_now();
        rc = run(p, "bb.test.prep-convert-fixture", &c, &e);
        printf("convert cancel@prepare rc=%s msg=%s after %.1fs\n", bbf_status_name(rc), e.message, bbf_now() - t0);
        CHECK_EQ_INT(rc, BBF_CANCELLED);
        CHECK(bbf_now() - t0 < 25.0);
    }
    put_env("BBPREP_FIXTURE_SLEEP", NULL);
    CHECK(bbf_pkg_active(pm, "bb.test.prep-convert-fixture", v, sizeof v, NULL, 0) == 0);
    /* P8 explicit retry resumes and completes; content pin verified; toolchain data file installed in the prefix */
    memset(&c, 0, sizeof c);
    rc = run(p, "bb.test.prep-convert-fixture", &c, &e);
    printf("convert retry rc=%s msg=%s\n", bbf_status_name(rc), e.message);
    CHECK_EQ_INT(rc, BBF_OK);
    CHECK(bbf_pkg_active(pm, "bb.test.prep-convert-fixture", v, sizeof v, NULL, 0) == 1);
    CHECK(!strcmp(state_of(p, "bb.test.prep-convert-fixture", st, sizeof st), "installed"));
    /* P9 step refusal surfaces the step's own REFUSED text */
    CHECK_EQ_INT(bbf_prep_cleanup(p, NULL, NULL, BBF_PREP_CLEAN_PARTIAL | BBF_PREP_CLEAN_TOOLCHAIN, &e), BBF_OK);
    bbf_prep_close(p);
    bbf_pkg_close(pm);

    put_env("BBPREP_FIXTURE_FAIL", "1");
    negative("recipes.json", "bb.test.prep-convert-fixture", BBF_E_VERIFY, "REFUSED");
    put_env("BBPREP_FIXTURE_FAIL", NULL);
    /* negative controls (each on a fresh manager): tampered/wrong pins, wrong identity, disk, dependency, network */
    negative("recipes-badsha.json", "bb.asr.test.prep-fixture", BBF_E_VERIFY, "pinned SHA-256");
    negative("recipes-tampered.json", "bb.asr.test.prep-fixture", BBF_E_VERIFY, "pinned SHA-256");
    negative("recipes-badident.json", "bb.asr.test.prep-fixture", BBF_E_VERIFY, "not the issued identity");
    negative("recipes-badpin.json", "bb.test.prep-convert-fixture", BBF_E_VERIFY, "content pin");
    negative("recipes-bigdisk.json", "bb.asr.test.prep-fixture", BBF_E_DISK_FULL, NULL);
    negative("recipes-requires.json", "bb.asr.test.prep-fixture", BBF_E_DEPENDENCY, "install first");
    negative("recipes-offline.json", "bb.asr.test.prep-fixture", BBF_E_NETWORK, NULL);
    negative("recipes-badsource.json", "bb.asr.test.prep-fixture", BBF_E_VERIFY, "does not match its pin");
    /* interrupted transfer (server drops the first attempt half way) -> automatic resume with Range -> installed */
    {
        char r2[600];
        bbf_pkgmgr *pm2 = fresh_pm(r2, sizeof r2, "flaky");
        bbf_prep *p2 = pm2 ? open_prep(pm2, r2, "recipes-flaky.json", &e) : NULL;
        CHECK(p2 != NULL);
        if (p2) {
            memset(&c, 0, sizeof c);
            rc = run(p2, "bb.asr.test.prep-fixture", &c, &e);
            printf("flaky rc=%s msg=%s\n", bbf_status_name(rc), e.message);
            CHECK_EQ_INT(rc, BBF_OK);
            CHECK(bbf_pkg_active(pm2, "bb.asr.test.prep-fixture", v, sizeof v, NULL, 0) == 1);
            bbf_prep_close(p2);
        }
        if (pm2) bbf_pkg_close(pm2);
    }
    /* PRV-R09-D02 B: Windows path preflight (simulated OS policy on every host; refused BEFORE any download) */
    {
        char r4[600], wr[1200];
        bbf_pkgmgr *pm4 = fresh_pm(r4, sizeof r4, "deep");
        bbf_prep *p4;
        CHECK(pm4 != NULL);
        if (pm4) {
            deep_work_root(wr, sizeof wr, r4, 200);
            bbf_prep__test_os_policy(0, 1, NULL);            /* Windows without long paths */
            p4 = open_prep_wr(pm4, wr, "recipes.json", &e);
            CHECK(p4 != NULL);
            if (p4) {
                memset(&c, 0, sizeof c);
                rc = run(p4, "bb.asr.test.prep-fixture", &c, &e);
                printf("deep200 no-longpaths rc=%s msg=%s\n", bbf_status_name(rc), e.message);
                CHECK_EQ_INT(rc, BBF_E_INCOMPATIBLE);
                CHECK(strstr(e.message, "LongPathsEnabled") != NULL && strstr(e.message, "nothing was downloaded") != NULL);
                CHECK(!dir_has_jobs(wr) && !dir_has_dl(wr));   /* nothing fetched, nothing written */
                CHECK(!strcmp(state_of(p4, "bb.asr.test.prep-fixture", st, sizeof st), "blocked"));
#ifndef _WIN32   /* on Windows the success path runs on the real OS with the pinned longPathAware python.exe (P10) */
                bbf_prep__test_os_policy(1, 1, NULL);        /* long paths enabled: the same deep root prepares */
                memset(&c, 0, sizeof c);
                rc = run(p4, "bb.asr.test.prep-fixture", &c, &e);
                printf("deep200 longpaths rc=%s msg=%s\n", bbf_status_name(rc), e.message);
                CHECK_EQ_INT(rc, BBF_OK);
                CHECK(bbf_pkg_active(pm4, "bb.asr.test.prep-fixture", v, sizeof v, NULL, 0) == 1);
                CHECK_EQ_INT(bbf_prep_cleanup(p4, NULL, NULL, BBF_PREP_CLEAN_PARTIAL | BBF_PREP_CLEAN_TOOLCHAIN, &e), BBF_OK);
#endif
                bbf_prep_close(p4);
            }
            /* hard limit: the interpreter path / working folder exceed MAX_PATH even with long paths */
            deep_work_root(wr, sizeof wr, r4, 240);
            p4 = open_prep_wr(pm4, wr, "recipes.json", &e);
            CHECK(p4 != NULL);
            if (p4) {
                memset(&c, 0, sizeof c);
                rc = run(p4, "bb.test.prep-convert-fixture", &c, &e);
                printf("deep240 longpaths rc=%s msg=%s\n", bbf_status_name(rc), e.message);
                CHECK_EQ_INT(rc, BBF_E_INCOMPATIBLE);
                CHECK(strstr(e.message, "even with Windows long paths") != NULL);
                CHECK(!dir_has_jobs(wr) && !dir_has_dl(wr));
                bbf_prep_close(p4);
            }
            bbf_prep__test_os_policy(-1, -1, NULL);
            bbf_pkg_close(pm4);
        }
    }
    /* PRV-R09-D02 C: Microsoft Visual C++ runtime system requirement (official redistributable; never installed here) */
    {
        char r5[600];
        bbf_pkgmgr *pm5 = fresh_pm(r5, sizeof r5, "recipes-redist.json");
        bbf_prep *p5 = pm5 ? open_prep(pm5, r5, "recipes-redist.json", &e) : NULL;
        CHECK(p5 != NULL);
        if (p5) {
            char wr5[700];
            snprintf(wr5, sizeof wr5, "%s/prep", r5);
            bbf_prep__test_os_policy(-1, -1, "");          /* not installed */
            memset(&c, 0, sizeof c);
            rc = run(p5, "bb.test.prep-convert-fixture", &c, &e);
            printf("redist missing rc=%s msg=%s\n", bbf_status_name(rc), e.message);
            CHECK_EQ_INT(rc, BBF_E_DEPENDENCY);
            CHECK(strstr(e.message, "https://aka.ms/vc14/vc_redist.x64.exe") != NULL && strstr(e.message, "is missing") != NULL);
            CHECK(!dir_has_jobs(wr5) && !dir_has_dl(wr5));
            bbf_prep__test_os_policy(-1, -1, "14.30");     /* older than the toolchain was built with */
            rc = run(p5, "bb.test.prep-convert-fixture", &c, &e);
            printf("redist old rc=%s msg=%s\n", bbf_status_name(rc), e.message);
            CHECK_EQ_INT(rc, BBF_E_DEPENDENCY);
            CHECK(strstr(e.message, "is older") != NULL);
            CHECK(!strcmp(state_of(p5, "bb.test.prep-convert-fixture", st, sizeof st), "blocked"));
            bbf_prep__test_os_policy(-1, -1, "14.51");     /* present and new enough */
            CHECK(strcmp(state_of(p5, "bb.test.prep-convert-fixture", st, sizeof st), "blocked") != 0);
            bbf_prep__test_os_policy(-1, -1, NULL);
            bbf_prep_close(p5);
        }
        if (pm5) bbf_pkg_close(pm5);
    }
    /* P10 (Windows CI only): the REAL pinned runtime (python.org embeddable, https, SHA-256 pinned) runs the unchanged
     * tooling on fixture data: path file, wheel directories, wheel data files in the prefix, Windows zip host; the fixture
     * ASR archive must again equal its signed identity, now produced by the pinned runtime itself */
    if (argc >= 4 && !strcmp(argv[3], "real-runtime")) {
        char r3[600];
        bbf_pkgmgr *pm3 = fresh_pm(r3, sizeof r3, "realrt");
        bbf_prep *p3;
        g_real_runtime = 1;
        p3 = pm3 ? open_prep(pm3, r3, "recipes-realrt.json", &e) : NULL;
        CHECK(p3 != NULL);
        if (p3) {
            memset(&c, 0, sizeof c);
            rc = run(p3, "bb.asr.test.prep-fixture", &c, &e);
            printf("real-runtime asr rc=%s msg=%s\n", bbf_status_name(rc), e.message);
            CHECK_EQ_INT(rc, BBF_OK);
            memset(&c, 0, sizeof c);
            rc = run(p3, "bb.test.prep-convert-fixture", &c, &e);
            printf("real-runtime convert rc=%s msg=%s\n", bbf_status_name(rc), e.message);
            CHECK_EQ_INT(rc, BBF_OK);
            CHECK(bbf_pkg_active(pm3, "bb.test.prep-convert-fixture", v, sizeof v, NULL, 0) == 1);
            /* D02 B on the real OS: a ~200-character preparation folder; files beyond 260 characters through download,
             * extraction, the pinned python.exe reading them, the package import and cleanup when Windows long paths are
             * enabled, else the actionable refusal before any download */
            {
                char wr6[1200], r6[600], dummy[64];
                bbf_pkgmgr *pm6 = fresh_pm(r6, sizeof r6, "realrt-deep");
                bbf_prep *p6;
                int lp6 = 0;
#ifdef _WIN32
                lp6 = os_long_paths();
#endif
                deep_work_root(wr6, sizeof wr6, r6, 200);
                p6 = pm6 ? open_prep_wr(pm6, wr6, "recipes-realrt.json", &e) : NULL;
                CHECK(p6 != NULL);
                if (p6) {
                    memset(&c, 0, sizeof c);
                    rc = run(p6, "bb.asr.test.prep-fixture", &c, &e);
                    printf("real-runtime deep200 LongPathsEnabled=%d rc=%s msg=%s\n", lp6, bbf_status_name(rc), e.message);
                    if (lp6) {
                        CHECK_EQ_INT(rc, BBF_OK);
                        CHECK(bbf_pkg_active(pm6, "bb.asr.test.prep-fixture", dummy, sizeof dummy, NULL, 0) == 1);
                        CHECK_EQ_INT(bbf_prep_cleanup(p6, NULL, NULL, BBF_PREP_CLEAN_PARTIAL | BBF_PREP_CLEAN_TOOLCHAIN, &e), BBF_OK);
                        { char envd[1300]; snprintf(envd, sizeof envd, "%s/env", wr6); CHECK(!bbf_exists(envd)); }
                        printf("real_runtime_deep_path=PASS-CHECKED\n");
                    } else {
                        CHECK_EQ_INT(rc, BBF_E_INCOMPATIBLE);
                        CHECK(!dir_has_dl(wr6));
                        printf("real_runtime_deep_path=REFUSED-AS-DESIGNED (long paths disabled on this host)\n");
                    }
                    bbf_prep_close(p6);
                }
                if (pm6) bbf_pkg_close(pm6);
            }
            printf("real_runtime=PASS-CHECKED\n");
            bbf_prep_close(p3);
        }
        if (pm3) bbf_pkg_close(pm3);
    } else printf("real_runtime=NOT RUN (host interpreter seam only)\n");
    bbf_net_grant_release(grant);
    return CHECK_DONE("test_prep");
}
