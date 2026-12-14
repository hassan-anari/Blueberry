/* PH03-CR-002 I01 mechanism suite (A-CORE + D-PACKAGES; author tests - NOT independent acceptance).
 * The REAL package manager (both registry backends), the REAL trust gate (src/app/bbf_pkg_gate.c) and the REAL host
 * load test-only runtimes, assets and a test engine (tests/fixtures/interop), all signed with test-trust fixture keys.
 * Covers ACCEPTANCE_MATRIX groups ID, TAMPER, RT (runtime), LC, REC and VAL dispatch on the mechanism:
 *   install   runtime package rules: entry, closure, shadowing, VC++ never "system", unlisted code, never a module
 *   assets    exact pin / active / NOT_FOUND / VERIFY (identity, content pin, tamper) / FORBIDDEN / list / inventory /
 *             verified views and streaming reads / BUSY for remove and rollback while leased
 *   runtime   on-demand lease, closure preload + System32-only search, interface symbol, CONFLICT on an ambiguous base
 *             name, UNAVAILABLE / FORBIDDEN, worker-thread release never unmaps (main-thread reaper does)
 *   dispatch  strict request validation (engine not called), signed-operation dispatch, invalid-result quarantine
 *             (new work refused at once, idle unload, FAILED, reload), cancellation, deadline -> TIMEOUT
 *   lifecycle accounts: calls block unload, instance references never do; leaked references force-released after
 *             destroy(); load-time runtimes mapped before the module; process-pinned runtime stays mapped and in use
 *   recovery  leases are in memory only: a reopened manager holds nothing; old (v1.4) gates give no services
 * Markers: cr002_install=checked cr002_assets=checked cr002_runtime=checked cr002_dispatch=checked
 *          cr002_lifecycle=checked cr002_recovery=checked */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "pkg_fixture.h"
#include "bbf_check.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_interop.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct bb_interop_ctl_v1 { uint32_t abi, size; int (*ctl)(bbf_module_inst *m, const char *cmd, char *out, size_t cap); } bb_interop_ctl_v1;

static fx_key g_key;
static char g_base[700], g_repo[900], g_root[800];
static char g_msha_pack100[65], g_msha_pack110[65], g_packjson_sha[65];

#if defined(_WIN32)
#define SHADOW_NAME "version.dll"
#else
#define SHADOW_NAME "libc.so.6"
#endif

static const char *base_of(const char *p) { const char *b = p, *q; for (q = p; *q; q++) if (*q == '/' || *q == '\\') b = q + 1; return b; }

/* runtime package: libs = files under bin/, manifest lists `listed` of them (in order) */
static int rt_pkg(const char *id, const char *ver, const char *const *paths, int n, int listed, const char *deps, const char *policy,
                  const char *iface, const char *sysimp, const char *entry, const char *rename0) {
    fx_entry f[8];
    char *bins[8], names[8][160], man[4096], libs[2048] = "", extra[1024], msha[65];
    size_t bl[8];
    int i, rc;
    for (i = 0; i < n; i++) {
        bins[i] = fx_read(paths[i], &bl[i]);
        if (!bins[i]) return BBF_E_IO;
        snprintf(names[i], sizeof names[i], "bin/%s", (i == 0 && rename0) ? rename0 : base_of(paths[i]));
        f[i].name = names[i]; f[i].data = bins[i]; f[i].len = bl[i];
        if (i < listed) { size_t l = strlen(libs); snprintf(libs + l, sizeof libs - l, "%s{\"path\":\"%s\",\"role\":\"%s\"}", i ? "," : "", names[i], iface && !strcmp(iface, base_of(names[i])) ? "interface" : "library"); }
    }
    snprintf(man, sizeof man,
             "{\"schema\":\"blueberry.runtime_manifest.v1\",\"runtime_id\":\"%s\",\"version\":\"%s\",\"platform\":\"%s\",\"libraries\":[%s],"
             "\"interface\":%s%s%s%s,\"system_imports\":%s,\"unload_policy\":\"%s\",\"shadows_system\":[],\"provenance\":{\"builder\":\"tests/packages (CR-002 I01)\"}}",
             id, ver, bbf_platform_tag(), libs, iface ? "{\"library\":\"" : "null", iface ? iface : "", iface ? "\",\"symbol\":\"bbtestrt_get\",\"abi\":\"bbtestrt@1\"" : "", iface ? "}" : "",
             sysimp, policy);
    f[n].name = "runtime.manifest.json"; f[n].data = man; f[n].len = strlen(man);
    snprintf(extra, sizeof extra, "\"module_abi\":1,\"entry\":\"%s\",%s", entry ? entry : "runtime.manifest.json", deps ? deps : "");
    rc = fx_package(g_repo, &g_key, id, ver, "runtime", extra, f, n + 1, msha);
    for (i = 0; i < n; i++) free(bins[i]);
    return rc;
}

static int mod_pkg(const char *id, const char *dll, const char *deps, const char *opt, const char *consumes) {
    char em[4096], extra[2048], ename[300], msha[65];
    size_t n = 0;
    char *bin = fx_read(dll, &n);
    fx_entry f[2];
    int rc;
    if (!bin) return BBF_E_IO;
    snprintf(em, sizeof em,
             "{\"schema\":\"blueberry.engine_manifest.v1\",\"module_id\":\"%s\",\"version\":\"1.0.0\",\"module_abi\":1,\"core_api\":{\"min\":1,\"max\":1},"
             "\"provides\":[{\"id\":\"director@1\",\"table_abi\":1,\"table_min_size\":%u,\"features\":[\"cancel\"],\"operations\":[\"validate_scene\",\"render_preview\"]},"
             "{\"id\":\"bb.test.interop@1\",\"table_abi\":1,\"table_min_size\":%u,\"features\":[],\"operations\":[\"ctl\"]}],"
             "\"requires\":[],\"optional_packages\":[%s],\"threading\":{\"max_concurrent_jobs\":2,\"uses_gpu\":false},\"license\":\"CC0-1.0\"%s%s}",
             id, (unsigned)BBF_ENGINE_V1_MIN_SIZE, (unsigned)(8 + sizeof(void *)), opt ? opt : "", consumes ? ",\"consumes\":" : "", consumes ? consumes : "");
    snprintf(ename, sizeof ename, "bin/%s", base_of(dll));
    f[0].name = ename; f[0].data = bin; f[0].len = n;
    f[1].name = "engine.manifest.json"; f[1].data = em; f[1].len = strlen(em);
    snprintf(extra, sizeof extra, "\"module_abi\":1,\"entry\":\"%s\",\"capabilities\":[\"director@1\",\"bb.test.interop@1\"],%s", ename, deps ? deps : "");
    rc = fx_package(g_repo, &g_key, id, "1.0.0", "native_module", extra, f, 2, msha);
    free(bin);
    return rc;
}

static void data_pkgs(void) {
    static const char pj100[] = "{\"pack\":\"bb.test.pack\",\"version\":\"1.0.0\"}", pj110[] = "{\"pack\":\"bb.test.pack\",\"version\":\"1.1.0\"}";
    static const char data[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    fx_entry f[2];
    f[0].name = "pack.json"; f[0].data = pj100; f[0].len = strlen(pj100);
    f[1].name = "data/blob.bin"; f[1].data = data; f[1].len = strlen(data);
    bbf_sha256_hex(pj100, strlen(pj100), g_packjson_sha);
    CHECK(fx_package(g_repo, &g_key, "bb.test.pack", "1.0.0", "asset-pack", "", f, 2, g_msha_pack100) == BBF_OK);
    f[0].data = pj110; f[0].len = strlen(pj110);
    CHECK(fx_package(g_repo, &g_key, "bb.test.pack", "1.1.0", "asset-pack", "", f, 2, g_msha_pack110) == BBF_OK);
    f[0].name = "model.json"; f[0].data = pj100; f[0].len = strlen(pj100);
    CHECK(fx_package(g_repo, &g_key, "bb.test.model", "1.0.0", "asr-model", "", f, 1, NULL) == BBF_OK);
}

static bbf_pkgmgr *g_pm;
static int imp(const char *id, const char *ver, char *msg, size_t cap) {
    bbf_error e;
    int r;
    memset(&e, 0, sizeof e);
    r = bbf_pkg_import(g_pm, g_repo, id, ver, NULL, &e);
    if (msg) bbf_strlcpy(msg, e.message, cap);
    if (r != BBF_OK) printf("import %s@%s -> %s: %s\n", id, ver, bbf_status_name(r), e.message);
    return r;
}

/* ------------------------------------------------------------------ install rules */
static void t_install(void) {
    const char *ab[2] = { BB_RT_A, BB_RT_B }, *a1[1] = { BB_RT_A }, *b1[1] = { BB_RT_B }, *conf[1] = { BB_RT_A_CONFLICT };
    char msg[512], dll[1100];
    bbf_error e;
    /* valid runtimes */
    CHECK(rt_pkg("bb.test.rt.a", "1.0.0", a1, 1, 1, NULL, "lease", NULL, "[\"libc.so.6\",\"kernel32.dll\"]", NULL, NULL) == BBF_OK);
    CHECK(rt_pkg("bb.test.rt.b", "1.0.0", b1, 1, 1, "\"dependencies\":[{\"id\":\"bb.test.rt.a\",\"version\":\"=1.0.0\"}],", "lease", "bbtestrt_b" BB_DLL_SUFFIX,
                 "[\"libc.so.6\",\"kernel32.dll\",\"msvcrt.dll\"]", NULL, NULL) == BBF_OK);
    CHECK(rt_pkg("bb.test.rt.conflict", "1.0.0", conf, 1, 1, NULL, "lease", NULL, "[\"libc.so.6\",\"kernel32.dll\"]", NULL, NULL) == BBF_OK);
    CHECK(rt_pkg("bb.test.rt.p", "1.0.0", a1, 1, 1, NULL, "process", NULL, "[\"libc.so.6\",\"kernel32.dll\"]", NULL, NULL) == BBF_OK);
    /* invalid runtimes */
    CHECK(rt_pkg("bb.test.rt.bonly", "1.0.0", b1, 1, 1, NULL, "lease", NULL, "[\"libc.so.6\",\"kernel32.dll\",\"msvcrt.dll\"]", NULL, NULL) == BBF_OK);
    CHECK(rt_pkg("bb.test.rt.unlisted", "1.0.0", ab, 2, 1, NULL, "lease", NULL, "[\"libc.so.6\",\"kernel32.dll\"]", NULL, NULL) == BBF_OK);
    CHECK(rt_pkg("bb.test.rt.vcrt", "1.0.0", a1, 1, 1, NULL, "lease", NULL, "[\"libc.so.6\",\"vcruntime140.dll\"]", NULL, NULL) == BBF_OK);
    CHECK(rt_pkg("bb.test.rt.shadow", "1.0.0", a1, 1, 1, NULL, "lease", NULL, "[\"libc.so.6\",\"kernel32.dll\"]", NULL, SHADOW_NAME) == BBF_OK);
    CHECK(rt_pkg("bb.test.rt.entry", "1.0.0", a1, 1, 1, NULL, "lease", NULL, "[\"libc.so.6\",\"kernel32.dll\"]", "bin/bbtestrt_a" BB_DLL_SUFFIX, NULL) == BBF_OK);
    CHECK_EQ_INT(imp("bb.test.rt.a", "1.0.0", msg, sizeof msg), BBF_OK);
    CHECK_EQ_INT(imp("bb.test.rt.b", "1.0.0", msg, sizeof msg), BBF_OK);
    CHECK_EQ_INT(imp("bb.test.rt.conflict", "1.0.0", msg, sizeof msg), BBF_OK);
    CHECK_EQ_INT(imp("bb.test.rt.p", "1.0.0", msg, sizeof msg), BBF_OK);
    CHECK_EQ_INT(imp("bb.test.rt.bonly", "1.0.0", msg, sizeof msg), BBF_E_DEPENDENCY);      /* B imports A: not in its closure */
    CHECK_EQ_INT(imp("bb.test.rt.unlisted", "1.0.0", msg, sizeof msg), BBF_E_UNTRUSTED);    /* unlisted code */
    CHECK_EQ_INT(imp("bb.test.rt.vcrt", "1.0.0", msg, sizeof msg), BBF_E_UNSAFE);           /* VC++ is never "system" */
    CHECK_EQ_INT(imp("bb.test.rt.shadow", "1.0.0", msg, sizeof msg), BBF_E_UNSAFE);         /* shadows a system library */
    CHECK_EQ_INT(imp("bb.test.rt.entry", "1.0.0", msg, sizeof msg), BBF_E_UNTRUSTED);       /* entry must be the runtime manifest */
    CHECK(bbf_pkg_native_entry(g_pm, "bb.test.rt.a", dll, sizeof dll, &e) == BBF_E_INCOMPATIBLE);   /* never a module */
    /* modules and data */
    CHECK(mod_pkg("bb.test.interop", BB_INTEROP_MOD, NULL,
                  "{\"package_id\":\"bb.test.rt.b\",\"purpose\":\"runtime\",\"version\":\"1.0.0\"},{\"package_id\":\"bb.test.rt.conflict\",\"purpose\":\"runtime\"},"
                  "{\"package_id\":\"bb.test.rt.missing\",\"purpose\":\"runtime\"}", "[\"asset-pack\"]") == BBF_OK);
    CHECK(mod_pkg("bb.test.interop2", BB_INTEROP2_MOD, "\"dependencies\":[{\"id\":\"bb.test.rt.p\",\"version\":\"=1.0.0\"}],", NULL, NULL) == BBF_OK);
    CHECK_EQ_INT(imp("bb.test.interop", "1.0.0", msg, sizeof msg), BBF_OK);
    CHECK_EQ_INT(imp("bb.test.interop2", "1.0.0", msg, sizeof msg), BBF_OK);
    data_pkgs();
    CHECK_EQ_INT(imp("bb.test.pack", "1.0.0", msg, sizeof msg), BBF_OK);
    CHECK_EQ_INT(imp("bb.test.pack", "1.1.0", msg, sizeof msg), BBF_OK);
    CHECK_EQ_INT(imp("bb.test.model", "1.0.0", msg, sizeof msg), BBF_OK);
    printf("cr002_install=checked\n");
}

/* ------------------------------------------------------------------ host helpers */
static bbf_host *g_h;
static bbf_jobs *g_js;
static const bb_interop_ctl_v1 *g_ctl;
static bbf_module_inst *g_inst;
static int is_loaded_cb(void *u, const char *id) { return bbf_host_is_loaded((bbf_host *)u, id); }

static int ctl(const char *cmd, char *out, size_t cap) { int r = g_ctl->ctl(g_inst, cmd, out, cap); printf("ctl %s -> %s\n", cmd, out); return r; }
static int starts(const char *s, const char *p) { return !strncmp(s, p, strlen(p)); }
static int load_interop(const char *id) {
    bbf_error e;
    int r = bbf_host_load(g_h, id, &e);
    if (r != BBF_OK) { printf("load %s: %s %s\n", id, bbf_status_name(r), e.message); return r; }
    g_ctl = (const bb_interop_ctl_v1 *)bbf_host_require(g_h, "bb.test.interop@1", &g_inst, &e);
    return g_ctl ? BBF_OK : BBF_E_STATE;
}

static void t_assets(void) {
    char o[2048], cmd[512], p[1200];
    bbf_error e;
    char impact[256];
    CHECK_EQ_INT(load_interop("bb.test.interop"), BBF_OK);
    ctl("services", o, sizeof o);
    CHECK(!strcmp(o, "size=96") || starts(o, "size="));
    ctl("path_packages", o, sizeof o);
    CHECK(!strcmp(o, "null"));                                               /* OD-10 */
    snprintf(cmd, sizeof cmd, "asset exact bb.test.pack 1.0.0 %s", g_msha_pack100);
    CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_OK);                              /* exact retained (non-active) version */
    CHECK(strstr(o, "1.0.0") && strstr(o, g_msha_pack100));
    CHECK_EQ_INT(ctl("asset active bb.test.pack", o, sizeof o), BBF_OK);
    CHECK(strstr(o, "1.1.0") != NULL);
    CHECK_EQ_INT(ctl("asset exact bb.test.pack 9.9.9", o, sizeof o), BBF_E_NOT_FOUND);       /* never substituted */
    snprintf(cmd, sizeof cmd, "asset exact bb.test.pack 1.0.0 %s", g_msha_pack110);
    CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_E_VERIFY);                                        /* identity mismatch */
    snprintf(cmd, sizeof cmd, "asset exact bb.test.pack 1.0.0 - pack.json %s", g_packjson_sha);
    CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_OK);                                              /* content pin */
    snprintf(cmd, sizeof cmd, "asset exact bb.test.pack 1.1.0 - pack.json %s", g_packjson_sha);
    CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_E_VERIFY);                                        /* content pin differs */
    snprintf(cmd, sizeof cmd, "asset exact bb.test.pack 1.0.0 - nothere.json %s", g_packjson_sha);
    CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_E_NOT_FOUND);
    CHECK_EQ_INT(ctl("asset active bb.test.model", o, sizeof o), BBF_E_FORBIDDEN);            /* kind not consumed */
    CHECK_EQ_INT(ctl("asset active bb.test.rt.a", o, sizeof o), BBF_E_FORBIDDEN);             /* code is never an asset */
    CHECK_EQ_INT(ctl("asset active bb.test.nothing", o, sizeof o), BBF_E_NOT_FOUND);
    CHECK_EQ_INT(ctl("file pack.json", o, sizeof o), BBF_OK);
    CHECK(strstr(o, "{\"pack\":\"bb.test") != NULL);
    CHECK_EQ_INT(ctl("read data/blob.bin 10 6", o, sizeof o), BBF_OK);
    CHECK(!strcmp(o, "OK abcdef"));
    CHECK_EQ_INT(ctl("file ../manifest.json", o, sizeof o), BBF_E_ARG);
    CHECK_EQ_INT(ctl("file missing.bin", o, sizeof o), BBF_E_NOT_FOUND);
    CHECK_EQ_INT(ctl("list asset-pack", o, sizeof o), BBF_OK);
    CHECK(strstr(o, "bb.test.pack") && !strstr(o, "bb.test.model"));
    CHECK_EQ_INT(ctl("inventory", o, sizeof o), BBF_OK);
    CHECK(strstr(o, "data/blob.bin") != NULL);
    /* in use: no remove / rollback while leased (Amendment B: BUSY) */
    CHECK(bbf_pkg_lease_count(g_pm, "bb.test.pack") > 0);
    CHECK_EQ_INT(bbf_pkg_remove(g_pm, "bb.test.pack", "1.0.0", 0, impact, sizeof impact, &e), BBF_E_BUSY);
    CHECK_EQ_INT(bbf_pkg_rollback(g_pm, "bb.test.pack", &e), BBF_E_BUSY);
    CHECK_EQ_INT(ctl("release_assets", o, sizeof o), BBF_OK);
    CHECK_EQ_INT(bbf_pkg_lease_count(g_pm, "bb.test.pack"), 0);
    /* tamper with a stored file (not held now): the next verified open refuses it and marks the version broken */
    snprintf(p, sizeof p, "%s/packages/store/bb.test.pack/1.0.0/payload/data/blob.bin", g_root);
    CHECK(fx_write(p, "TAMPERED----------------------------", 36) == BBF_OK);   /* same size, other bytes */
    CHECK_EQ_INT(ctl("asset exact bb.test.pack 1.0.0", o, sizeof o), BBF_OK);
    CHECK_EQ_INT(ctl("file data/blob.bin", o, sizeof o), BBF_E_VERIFY);
    CHECK_EQ_INT(ctl("release_assets", o, sizeof o), BBF_OK);
    CHECK_EQ_INT(ctl("asset exact bb.test.pack 1.0.0", o, sizeof o), BBF_E_VERIFY);          /* broken stays refused */
    CHECK_EQ_INT(ctl("asset active bb.test.pack", o, sizeof o), BBF_OK);                     /* other version unaffected */
    CHECK_EQ_INT(ctl("release_assets", o, sizeof o), BBF_OK);
    printf("cr002_assets=checked\n");
}

typedef struct hold_arg { bbf_pkgmgr *pm; volatile int release, held; } hold_arg;
static void hold_thread(void *p) { hold_arg *a = (hold_arg *)p; bbf_pkg__test_hold_owner(a->pm, &a->release, &a->held); }
static void t_busy_owner(void) {
    hold_arg ha;
    bbf_thread *th;
    char o[1024];
    double t0;
    int i;
    memset(&ha, 0, sizeof ha);
    ha.pm = g_pm;
    th = bbf_thread_start(hold_thread, &ha);
    for (i = 0; i < 2000 && ha.held != 1; i++) bbf_sleep_ms(1);
    CHECK(ha.held == 1);
    t0 = bbf_now();
    CHECK_EQ_INT(ctl("asset active bb.test.pack", o, sizeof o), BBF_E_BUSY);
    printf("cr002_main_thread_busy_ms=%.1f\n", (bbf_now() - t0) * 1000.0);
    CHECK((bbf_now() - t0) < 0.5);
    ha.release = 1;
    bbf_thread_join(th);
}

typedef struct ctl_job { const char *cmd; char out[1024]; int rc; } ctl_job;
static void ctl_thread(void *p) { ctl_job *j = (ctl_job *)p; j->rc = g_ctl->ctl(g_inst, j->cmd, j->out, sizeof j->out); }

static void t_runtime(void) {
    char o[1024];
    bbf_error e;
    char impact[256];
    CHECK_EQ_INT(ctl("runtime bb.test.rt.b", o, sizeof o), BBF_OK);
    CHECK(strstr(o, "bbtestrt@1") != NULL);
    CHECK(bbf_dl_is_loaded("bbtestrt_a" BB_DLL_SUFFIX) && bbf_dl_is_loaded("bbtestrt_b" BB_DLL_SUFFIX));
    CHECK_EQ_INT(ctl("call", o, sizeof o), BBF_OK);
    CHECK(!strcmp(o, "OK 42"));                                                               /* B -> A (41) + 1 */
    CHECK_EQ_INT(ctl("call bbtestrt_a" BB_DLL_SUFFIX " bbtestrt_a_value", o, sizeof o), BBF_E_NOT_FOUND);   /* interface only */
    CHECK_EQ_INT(ctl("runtime bb.test.rt.conflict", o, sizeof o), BBF_E_CONFLICT);            /* same base name, other bytes */
    CHECK_EQ_INT(ctl("runtime bb.test.rt.missing", o, sizeof o), BBF_E_UNAVAILABLE);
    CHECK_EQ_INT(ctl("runtime bb.test.rt.a", o, sizeof o), BBF_E_FORBIDDEN);                  /* not a declared companion */
    CHECK_EQ_INT(bbf_pkg_remove(g_pm, "bb.test.rt.b", "1.0.0", 0, impact, sizeof impact, &e), BBF_E_BUSY);
    CHECK_EQ_INT(bbf_pkg_remove(g_pm, "bb.test.rt.a", "1.0.0", 0, impact, sizeof impact, &e), BBF_E_BUSY);   /* closure dependency */
    {   /* Amendment A: a worker-thread release never unmaps; the main-thread reaper does */
        ctl_job j;
        bbf_thread *t;
        memset(&j, 0, sizeof j);
        j.cmd = "release_runtimes";
        t = bbf_thread_start(ctl_thread, &j);
        bbf_thread_join(t);
        CHECK_EQ_INT(j.rc, BBF_OK);
        CHECK(bbf_dl_is_loaded("bbtestrt_b" BB_DLL_SUFFIX));                                  /* still mapped */
        bbf_host_refresh(g_h);                                                                 /* reaper */
        CHECK(!bbf_dl_is_loaded("bbtestrt_b" BB_DLL_SUFFIX) && !bbf_dl_is_loaded("bbtestrt_a" BB_DLL_SUFFIX));
        CHECK_EQ_INT(bbf_pkg_lease_count(g_pm, "bb.test.rt.b"), 0);
    }
    CHECK_EQ_INT(ctl("runtime bb.test.rt.conflict", o, sizeof o), BBF_OK);                    /* no longer ambiguous */
    CHECK_EQ_INT(ctl("release_runtimes", o, sizeof o), BBF_OK);
    bbf_host_refresh(g_h);
    printf("cr002_runtime=checked\n");
}

static char *fixture(const char *name) {
    char p[1200];
    snprintf(p, sizeof p, "%s/contracts/v1/fixtures/native/%s", BB_SOURCE_DIR, name);
    return fx_read(p, NULL);
}
static int call(const char *req, const bbf_progress *pg, char **res) {
    bbf_engine_call c;
    bbf_error e;
    int r;
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c;
    c.cap_id = "director@1";
    c.request_json = req;
    c.progress = pg;
    r = bbf_host_engine_call(g_h, &c, res, &e);
    printf("engine_call -> %s (%s)\n", bbf_status_name(r), e.message);
    return r;
}
typedef struct cancel_arg { volatile int *flag; int ms; } cancel_arg;
static void cancel_thread(void *p) { cancel_arg *a = (cancel_arg *)p; bbf_sleep_ms(a->ms); *a->flag = 1; }
typedef struct call_arg { const char *req; int rc; volatile int *flag; } call_arg;
static void call_thread(void *p) {
    call_arg *a = (call_arg *)p;
    bbf_progress pg;
    char *res = NULL;
    memset(&pg, 0, sizeof pg);
    pg.cancel = a->flag;
    a->rc = call(a->req, &pg, &res);
    bbf_free(res);
}

static void t_dispatch(void) {
    char *ok = fixture("op-director-validate-scene-request.json"), *bad = fixture("op-director-validate-scene-request-invalid.json");
    char *shot = fixture("op-director-export-shot-list-request.json"), *res = NULL, o[512], *dl;
    static const char *const BADMODES[] = { "noecho", "wrongstatus", "nooutput", "badjson", "resultoncancel" };
    bbf_mod_info mi;
    bbf_error e;
    size_t k;
    CHECK(ok && bad && shot);
    if (!ok || !bad || !shot) return;
    CHECK_EQ_INT(call(ok, NULL, &res), BBF_OK);
    CHECK(res && strstr(res, "\"status\":\"BBF_OK\""));
    bbf_free(res); res = NULL;
    CHECK_EQ_INT(call(bad, NULL, &res), BBF_E_ARG);                                           /* refused before the engine */
    CHECK(res == NULL);
    CHECK_EQ_INT(call(shot, NULL, &res), BBF_E_UNSUPPORTED);                                  /* not a signed operation */
    {   /* VAL-03 end to end through the host: render_preview's OutputFile must echo the request's OutputRef handle */
        char *pv = fixture("op-director-render-preview-request.json");
        CHECK(pv != NULL);
        if (pv) {
            CHECK_EQ_INT(call(pv, NULL, &res), BBF_OK);
            CHECK(res && strstr(res, "8d9e0f1a-2b3c-4d8e-8f9a-0b1c2d3e4f61"));
            bbf_free(res); res = NULL;
            ctl("mode badhandle", o, sizeof o);
            CHECK_EQ_INT(call(pv, NULL, &res), BBF_E_FORMAT);                                 /* echo mismatch: quarantined */
            CHECK(res == NULL);
            CHECK(bbf_host_is_quarantined(g_h, "bb.test.interop"));
            bbf_host_refresh(g_h);                                                            /* idle path -> FAILED */
            CHECK_EQ_INT(load_interop("bb.test.interop"), BBF_OK);
            ctl("mode ok", o, sizeof o);
            printf("cr002_echo_e2e=checked\n");
        }
        free(pv);
    }
    {   /* cancellation: caller flag; deadline -> TIMEOUT */
        volatile int flag = 0;
        cancel_arg ca;
        bbf_progress pg;
        bbf_thread *t;
        ctl("mode slow", o, sizeof o);
        ca.flag = &flag; ca.ms = 100;
        memset(&pg, 0, sizeof pg);
        pg.cancel = &flag;
        t = bbf_thread_start(cancel_thread, &ca);
        CHECK_EQ_INT(call(ok, &pg, &res), BBF_CANCELLED);
        bbf_thread_join(t);
        dl = (char *)malloc(strlen(ok) + 16);
        {
            const char *q = strstr(ok, "\"deadline_ms\": 600000");
            CHECK(q != NULL);
            if (q) { size_t pre = (size_t)(q - ok); memcpy(dl, ok, pre); strcpy(dl + pre, "\"deadline_ms\": 100"); strcat(dl, q + strlen("\"deadline_ms\": 600000")); }
            else strcpy(dl, ok);
        }
        CHECK_EQ_INT(call(dl, NULL, &res), BBF_E_TIMEOUT);
        free(dl);
        /* lifecycle account 1: a call in flight blocks unload; the instance's own references never do */
        {
            volatile int f2 = 0;
            call_arg a;
            bbf_thread *ct;
            int ja = 0, mw = 0, dp = 0, i;
            a.req = ok; a.rc = -1; a.flag = &f2;
            ct = bbf_thread_start(call_thread, &a);
            for (i = 0; i < 200; i++) { bbf_sleep_ms(5); if (bbf_host_unload_check(g_h, "bb.test.interop", &ja, &mw, &dp) == BBF_E_BUSY) break; }
            CHECK(ja > 0 || mw > 0);
            f2 = 1;
            bbf_thread_join(ct);
            CHECK_EQ_INT(a.rc, BBF_CANCELLED);
            CHECK_EQ_INT(bbf_host_unload_check(g_h, "bb.test.interop", &ja, &mw, &dp), BBF_OK);
        }
        ctl("mode ok", o, sizeof o);
    }
    for (k = 0; k < sizeof BADMODES / sizeof BADMODES[0]; k++) {   /* invalid results: quarantine -> idle unload -> FAILED */
        volatile int flag = 0;
        cancel_arg ca;
        bbf_progress pg;
        bbf_thread *t = NULL;
        char m[64];
        snprintf(m, sizeof m, "mode %s", BADMODES[k]);
        ctl(m, o, sizeof o);
        memset(&pg, 0, sizeof pg);
        if (!strcmp(BADMODES[k], "resultoncancel")) { ca.flag = &flag; ca.ms = 50; pg.cancel = &flag; t = bbf_thread_start(cancel_thread, &ca); }
        CHECK_EQ_INT(call(ok, &pg, &res), BBF_E_FORMAT);
        if (t) bbf_thread_join(t);
        CHECK(res == NULL);
        CHECK(bbf_host_is_quarantined(g_h, "bb.test.interop"));
        CHECK_EQ_INT(call(ok, NULL, &res), BBF_E_STATE);                                     /* new work refused at once */
        CHECK(bbf_host_require(g_h, "bb.test.interop@1", NULL, &e) == NULL);
        bbf_host_refresh(g_h);                                                                /* idle path */
        BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
        CHECK(bbf_host_info_by_id(g_h, "bb.test.interop", &mi) == BBF_OK && mi.state == BBF_MOD_FAILED);
        CHECK_EQ_INT(load_interop("bb.test.interop"), BBF_OK);                                /* retry allowed */
        CHECK(!bbf_host_is_quarantined(g_h, "bb.test.interop"));
    }
    free(ok); free(bad); free(shot);
    printf("cr002_dispatch=checked\n");
}

static void t_lifecycle(void) {
    char o[1024], impact[256];
    bbf_error e;
    /* leaked references: unload is not blocked (account 3), the host force-releases them after destroy() */
    CHECK_EQ_INT(ctl("asset active bb.test.pack", o, sizeof o), BBF_OK);
    CHECK_EQ_INT(ctl("runtime bb.test.rt.b", o, sizeof o), BBF_OK);
    ctl("leak", o, sizeof o);
    CHECK_EQ_INT(bbf_host_unload(g_h, "bb.test.interop", 2000, &e), BBF_OK);
    CHECK_EQ_INT(bbf_pkg_lease_count(g_pm, "bb.test.pack"), 0);
    CHECK_EQ_INT(bbf_pkg_lease_count(g_pm, "bb.test.rt.b"), 0);
    CHECK(!bbf_dl_is_loaded("bbtestrt_b" BB_DLL_SUFFIX));
    /* load-time runtime (process-pinned): mapped BEFORE the module, stays mapped and in use after unload */
    CHECK(bbf_host_declare(g_h, "bb.test.interop2", "bb.test.interop2", NULL) == BBF_OK);
    CHECK_EQ_INT(bbf_host_load(g_h, "bb.test.interop2", &e), BBF_OK);
    CHECK(bbf_dl_is_loaded("bbtestrt_a" BB_DLL_SUFFIX));
    CHECK_EQ_INT(bbf_pkg_remove(g_pm, "bb.test.rt.p", "1.0.0", 0, impact, sizeof impact, &e), BBF_E_BUSY);
    CHECK_EQ_INT(bbf_host_unload(g_h, "bb.test.interop2", 2000, &e), BBF_OK);
    bbf_host_refresh(g_h);
    CHECK(bbf_dl_is_loaded("bbtestrt_a" BB_DLL_SUFFIX));                                   /* process policy */
    CHECK_EQ_INT(bbf_pkg_remove(g_pm, "bb.test.rt.p", "1.0.0", 0, impact, sizeof impact, &e), BBF_E_BUSY);   /* until host_free */
    printf("cr002_lifecycle=checked\n");
}


/* ABI-06 (manifest side), CAN-05, TMP-02, TMP-05, LC-05 (100 cycles) */
static void t_extra(void) {
    char o[1024], p[1200], em[2048];
    bbf_proc_stats ps0, ps10, ps55, ps100;
    BBF_STRUCT_INIT_HEADER(ps0, bbf_proc_stats, 1); ps10 = ps0; ps55 = ps0; ps100 = ps0;
    pkg_manifest m;
    pkg_engine *eng = (pkg_engine *)calloc(1, sizeof *eng);
    bbf_error e;
    int i;
    /* ABI-06: media@1 table_min_size 72 only together with feature reader_cancel (and vice versa) */
    memset(&m, 0, sizeof m);
    bbf_strlcpy(m.id, "bb.test.media", sizeof m.id);
    bbf_strlcpy(m.version, "1.0.0", sizeof m.version);
    m.module_abi = 1; m.core_api_min = 1; m.core_api_max = 1; m.ncaps = 1;
    bbf_strlcpy(m.caps[0], "media@1", sizeof m.caps[0]);
    if (sizeof(void *) == 8 && eng) {
        static const struct { const char *prov; int want; } V[] = {
            { "[{\"id\":\"media@1\",\"table_abi\":1,\"table_min_size\":72,\"features\":[\"probe\",\"reader_cancel\"],\"operations\":[]}]", BBF_OK },
            { "[{\"id\":\"media@1\",\"table_abi\":1,\"table_min_size\":64,\"features\":[\"probe\"],\"operations\":[]}]", BBF_OK },
            { "[{\"id\":\"media@1\",\"table_abi\":1,\"table_min_size\":72,\"features\":[\"probe\"],\"operations\":[]}]", BBF_E_INCOMPATIBLE },
            { "[{\"id\":\"media@1\",\"table_abi\":1,\"table_min_size\":64,\"features\":[\"reader_cancel\"],\"operations\":[]}]", BBF_E_INCOMPATIBLE },
        };
        size_t k;
        for (k = 0; k < sizeof V / sizeof V[0]; k++) {
            fx_engine_manifest(em, sizeof em, "bb.test.media", "1.0.0", V[k].prov, "[]");
            CHECK_EQ_INT(pkg_engine_parse(em, strlen(em), &m, eng, &e), V[k].want);
        }
    }
    free(eng);
    CHECK_EQ_INT(load_interop("bb.test.interop"), BBF_OK);
    /* TMP-05: a store directory the package manager never committed is invisible */
    snprintf(p, sizeof p, "%s/packages/store/bb.test.ghost/1.0.0/payload", g_root);
    bbf_mkdirs(p);
    CHECK_EQ_INT(ctl("asset active bb.test.ghost", o, sizeof o), BBF_E_NOT_FOUND);
    CHECK_EQ_INT(ctl("list", o, sizeof o), BBF_OK);
    CHECK(strstr(o, "bb.test.ghost") == NULL);
    /* TMP-02: a held asset file cannot be replaced (Windows sharing rules); on Linux the held handle keeps identity
     * and the view's bytes were re-hashed, so a later change cannot reach the module through this lease */
    CHECK_EQ_INT(ctl("asset active bb.test.pack", o, sizeof o), BBF_OK);
    CHECK_EQ_INT(ctl("file pack.json", o, sizeof o), BBF_OK);
    snprintf(p, sizeof p, "%s/packages/store/bb.test.pack/1.1.0/payload/pack.json", g_root);
#if defined(_WIN32)
    CHECK(fx_write(p, "x", 1) != BBF_OK);
    printf("cr002_tmp02=checked platform=windows\n");
#else
    printf("cr002_tmp02=not-applicable platform=linux (no mandatory locking; identity + re-hash instead)\n");
#endif
    CHECK_EQ_INT(ctl("release_assets", o, sizeof o), BBF_OK);
    /* CAN-05: a job thread waits at most ~2 s for a busy package manager, then BBF_E_BUSY */
    {
        hold_arg ha;
        bbf_thread *th, *ct;
        ctl_job j;
        double t0;
        memset(&ha, 0, sizeof ha);
        ha.pm = g_pm;
        th = bbf_thread_start(hold_thread, &ha);
        for (i = 0; i < 2000 && ha.held != 1; i++) bbf_sleep_ms(1);
        memset(&j, 0, sizeof j);
        j.cmd = "asset active bb.test.pack";
        t0 = bbf_now();
        ct = bbf_thread_start(ctl_thread, &j);
        bbf_thread_join(ct);
        printf("cr002_job_thread_busy_s=%.2f rc=%s\n", bbf_now() - t0, bbf_status_name(j.rc));
        CHECK_EQ_INT(j.rc, BBF_E_BUSY);
        CHECK(bbf_now() - t0 >= 1.5 && bbf_now() - t0 < 10.0);
        ha.release = 1;
        bbf_thread_join(th);
    }
    /* LC-05 (mechanism): 100 load / lease / map / unload cycles (ACCEPTANCE_MATRIX criterion; the earlier 50 did not
     * satisfy it) leave no lease, no mapping and no quarantine behind; handles/threads/modules flat and private bytes
     * classified as in QA #58 §5 (no continuing accumulation: growth over the second 50 cycles small against the first) */
    bbf_proc_stats_get(&ps0);
    for (i = 0; i < 100; i++) {
        if (i == 10) bbf_proc_stats_get(&ps10);
        if (i == 55) bbf_proc_stats_get(&ps55);
        if (i) CHECK_EQ_INT(load_interop("bb.test.interop"), BBF_OK);
        CHECK_EQ_INT(ctl("asset exact bb.test.pack 1.1.0", o, sizeof o), BBF_OK);
        CHECK_EQ_INT(ctl("file pack.json", o, sizeof o), BBF_OK);
        CHECK_EQ_INT(ctl("runtime bb.test.rt.b", o, sizeof o), BBF_OK);
        CHECK_EQ_INT(ctl("call", o, sizeof o), BBF_OK);
        CHECK_EQ_INT(bbf_host_unload(g_h, "bb.test.interop", 2000, &e), BBF_OK);
        CHECK(!bbf_dl_is_loaded("bbtestrt_b" BB_DLL_SUFFIX));
        CHECK_EQ_INT(bbf_pkg_lease_count(g_pm, NULL), 0);
    }
    bbf_proc_stats_get(&ps100);
    printf("cr002_cycles=100 handles=%d/%d/%d/%d threads=%d/%d/%d/%d modules=%d/%d/%d/%d private_kb=%llu/%llu/%llu/%llu\n",
           ps0.handles, ps10.handles, ps55.handles, ps100.handles, ps0.threads, ps10.threads, ps55.threads, ps100.threads,
           ps0.loaded_modules, ps10.loaded_modules, ps55.loaded_modules, ps100.loaded_modules,
           (unsigned long long)(ps0.private_bytes / 1024), (unsigned long long)(ps10.private_bytes / 1024),
           (unsigned long long)(ps55.private_bytes / 1024), (unsigned long long)(ps100.private_bytes / 1024));
    CHECK(ps100.handles <= ps10.handles + 2);                                   /* handle count flat */
    CHECK(ps100.threads <= ps10.threads + 1);
    CHECK(ps100.loaded_modules <= ps10.loaded_modules);                         /* no image left mapped */
    {   /* continuing accumulation would show as second-half growth comparable to the first half's */
        long long g1 = (long long)ps55.private_bytes - (long long)ps10.private_bytes, g2 = (long long)ps100.private_bytes - (long long)ps55.private_bytes;
        printf("cr002_lc05_private_growth_kb first45=%lld last45=%lld\n", g1 / 1024, g2 / 1024);
#if !defined(__SANITIZE_ADDRESS__)
        CHECK(g2 <= 2LL * 1024 * 1024 || g2 <= g1 / 2);                          /* <= 2 MiB over 45 cycles, or decelerating */
#endif
    }
    CHECK_EQ_INT(load_interop("bb.test.interop"), BBF_OK);
}

static bbf_host *mk_host(const bbf_trust_gate *g) {
    bbf_host_config hc;
    bbf_error e;
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1);
    hc.jobs = g_js; hc.trust = g; hc.locale = "en";
    return bbf_host_new(&hc, &e);
}

static void t_recovery_and_old_gate(void) {
    bbf_trust_gate g;
    bbf_error e;
    char o[512], impact[256];
    /* host_free ends process-pinned ownership: the runtime becomes removable (the image stays mapped until exit) */
    bbf_host_free(g_h);
    g_h = NULL;
    CHECK_EQ_INT(bbf_pkg_lease_count(g_pm, NULL), 0);
    /* a v1.4-size gate gives modules no services (fail closed) */
    CHECK(bbf_pkg_trust_gate(g_pm, &g, &e) == BBF_OK);
    g.size = (uint32_t)BBF_TRUST_GATE_V1_4_SIZE;
    g_h = mk_host(&g);
    CHECK(g_h != NULL);
    if (g_h) {
        bbf_pkg_set_loaded_query(g_pm, is_loaded_cb, g_h);
        CHECK(bbf_host_declare(g_h, "bb.test.interop", "bb.test.interop", NULL) == BBF_OK);
        CHECK_EQ_INT(load_interop("bb.test.interop"), BBF_OK);
        ctl("services", o, sizeof o);
        CHECK(!strcmp(o, "none"));
        CHECK_EQ_INT(ctl("asset active bb.test.pack", o, sizeof o), BBF_E_UNAVAILABLE);
        bbf_host_free(g_h);
        g_h = NULL;
    }
    /* leases are in memory only: a reopened manager holds nothing */
    bbf_pkg_close(g_pm);
    g_pm = fx_open(g_root, &e);
    CHECK(g_pm != NULL);
    if (!g_pm) return;
    CHECK_EQ_INT(bbf_pkg_lease_count(g_pm, NULL), 0);
    CHECK_EQ_INT(bbf_pkg_remove(g_pm, "bb.test.pack", "1.1.0", 0, impact, sizeof impact, &e), BBF_OK);
    printf("cr002_recovery=checked\n");
}

int main(void) {
    bbf_error e;
    bbf_jobs_config jc;
    bbf_trust_gate g;
    bbf_platform_init(&e);
    fx_key_make(&g_key, "test-cr002", 21);
    fx_root(g_base, sizeof g_base, "cr002");
    snprintf(g_root, sizeof g_root, "%s/root", g_base);
    snprintf(g_repo, sizeof g_repo, "%s/repo", g_base);
    bbf_rmtree(g_base);
    bbf_mkdirs(g_repo);
    g_pm = fx_open(g_root, &e);
    CHECK(g_pm != NULL);
    if (!g_pm) return CHECK_DONE("test_pkg_cr002_interop");
    CHECK(bbf_pkg_trust_add(g_pm, g_key.id, g_key.pub, "native,data,model,asset", &e) == BBF_OK);
    t_install();
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 2;
    g_js = bbf_jobs_new(&jc, &e);
    CHECK(bbf_pkg_trust_gate(g_pm, &g, &e) == BBF_OK && g.size >= (uint32_t)BBF_TRUST_GATE_V1_5_SIZE);
    g_h = mk_host(&g);
    CHECK(g_h != NULL);
    if (g_h) {
        bbf_pkg_set_loaded_query(g_pm, is_loaded_cb, g_h);
        CHECK(bbf_host_declare(g_h, "bb.test.interop", "bb.test.interop", NULL) == BBF_OK);
        t_assets();
        t_busy_owner();
        t_runtime();
        t_extra();
        t_dispatch();
        t_lifecycle();
        t_recovery_and_old_gate();
    }
    if (g_h) bbf_host_free(g_h);
    if (g_pm) bbf_pkg_close(g_pm);
    bbf_jobs_free(g_js);
    return CHECK_DONE("test_pkg_cr002_interop");
}
