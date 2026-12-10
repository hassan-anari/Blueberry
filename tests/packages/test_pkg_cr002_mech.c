/* PH03-CR-002 I01 (final) mechanism completion suite (A-CORE + D-PACKAGES; author tests - NOT independent acceptance).
 * The REAL package manager (both registry backends), the REAL trust gate (src/app/bbf_pkg_gate.c) and the REAL host
 * with TEST-ONLY runtimes and engines (tests/fixtures/interop), signed with test-trust fixture keys only.
 * ACCEPTANCE_MATRIX cases (criteria unchanged; markers printed for the evidence):
 *   CAN-06  t_authority (instance / load-generation authority, stale, forged and released handles),
 *           t_call_scope (call-scoped PCM source and progress record)                cr002_can06=checked
 *   VAL-06  t_val06: exhaustive gate table + asr@1 / subtitle@1 test engines end to end      cr002_val06=checked
 *   CAN-02  t_can02: media@1 reader cancel isolation (two readers, two jobs)                 cr002_can02=checked
 *   ABI-06  t_can02 (host side): 64-size provider never cancelled; 72-size DLL with a 64 manifest refused
 *   TMP-03  t_tmp03: 240-iteration swap race between pm verification and host mapping     cr002_tmp03=checked
 *   TMP-06  t_tmp06: impostors beside the module, in the app dir, in CWD and on PATH        cr002_tmp06=checked
 *   LC-03   t_lc03: threaded runtime teardown order                                          cr002_lc03=checked
 *   LC-06   t_lc06: shutdown with jobs in flight holding leases                              cr002_lc06=checked
 *   LC-07   t_lc07: refresh and package changes during LOADING with load-time leases        cr002_lc07=checked
 *   REC-05  t_rec05: asset rollback with an exact pin                                        cr002_rec05=checked
 *   N-12    t_close: package-manager close vs owner / waiters / main thread / re-entrant  cr002_close=checked
 *   REC-01  t_rec01: process killed while holding leases (child process)                    cr002_rec01=checked
 *   REC-02  t_rec02: process killed at each install crash point of a runtime package       cr002_rec02=checked
 *   REC-03  t_rec03: registry restore -> INDETERMINATE -> not leasable, never broken        cr002_rec03=checked
 *   TMP-10  prepares the store the PRODUCTION-library suite (prod_cr002_leases.c) opens.
 * Amendment C: none of this is isolation from malicious native code. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "pkg_fixture.h"
#include "bbf_check.h"
#include "bbf_host_internal.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_interop.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_platform.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#include <direct.h>
#define getcwd _getcwd
#define chdir _chdir
static unsigned long tid_now(void) { return (unsigned long)GetCurrentThreadId(); }
static void env_set(const char *k, const char *v) { _putenv_s(k, v ? v : ""); }
#else
#include <pthread.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
static unsigned long tid_now(void) { return (unsigned long)pthread_self(); }
static void env_set(const char *k, const char *v) { if (v && *v) setenv(k, v, 1); else unsetenv(k); }
#endif

typedef struct bb_interop_ctl_v1 { uint32_t abi, size; int (*ctl)(bbf_module_inst *m, const char *cmd, char *out, size_t cap); } bb_interop_ctl_v1;

static fx_key g_key;
static char g_base[700], g_repo[900], g_root[800], g_self[1200];
static bbf_pkgmgr *g_pm;
static bbf_host *g_h;
static bbf_jobs *g_js;
static bbf_trust_gate g_gate;
static const bb_interop_ctl_v1 *g_ctl;
static bbf_module_inst *g_inst;

static const char *base_of(const char *p) { const char *b = p, *q; for (q = p; *q; q++) if (*q == '/' || *q == '\\') b = q + 1; return b; }
static void dir_of(const char *p, char *out, size_t cap) { size_t n; bbf_strlcpy(out, p, cap); n = strlen(out); while (n && out[n - 1] != '/' && out[n - 1] != '\\') n--; out[n ? n - 1 : 0] = 0; }
static int copy_file(const char *src, const char *dst) { size_t n = 0; char *d = fx_read(src, &n); int r = d ? fx_write(dst, d, n) : BBF_E_IO; free(d); return r; }

/* ------------------------------------------------------------------ packages */
static int rt_pkg(const char *id, const char *ver, const char *const *paths, int n, const char *deps, const char *policy, const char *iface, const char *sysimp) {
    fx_entry f[8];
    char *bins[8], names[8][160], man[4096], libs[2048] = "", extra[1024], msha[65];
    size_t bl[8];
    int i, rc;
    for (i = 0; i < n; i++) {
        bins[i] = fx_read(paths[i], &bl[i]);
        if (!bins[i]) return BBF_E_IO;
        snprintf(names[i], sizeof names[i], "bin/%s", base_of(paths[i]));
        f[i].name = names[i]; f[i].data = bins[i]; f[i].len = bl[i];
        { size_t l = strlen(libs); snprintf(libs + l, sizeof libs - l, "%s{\"path\":\"%s\",\"role\":\"%s\"}", i ? "," : "", names[i], iface && !strcmp(iface, base_of(names[i])) ? "interface" : "library"); }
    }
    snprintf(man, sizeof man,
             "{\"schema\":\"blueberry.runtime_manifest.v1\",\"runtime_id\":\"%s\",\"version\":\"%s\",\"platform\":\"%s\",\"libraries\":[%s],"
             "\"interface\":%s%s%s%s,\"system_imports\":%s,\"unload_policy\":\"%s\",\"shadows_system\":[],\"provenance\":{\"builder\":\"tests/packages (CR-002 I01 final)\"}}",
             id, ver, bbf_platform_tag(), libs, iface ? "{\"library\":\"" : "null", iface ? iface : "", iface ? "\",\"symbol\":\"bbtestrt_get\",\"abi\":\"bbtestrt@1\"" : "", iface ? "}" : "",
             sysimp, policy);
    f[n].name = "runtime.manifest.json"; f[n].data = man; f[n].len = strlen(man);
    snprintf(extra, sizeof extra, "\"module_abi\":1,\"entry\":\"runtime.manifest.json\",%s", deps ? deps : "");
    rc = fx_package(g_repo, &g_key, id, ver, "runtime", extra, f, n + 1, msha);
    for (i = 0; i < n; i++) free(bins[i]);
    return rc;
}
#define SYSIMP "[\"libc.so.6\",\"libpthread.so.0\",\"libdl.so.2\",\"kernel32.dll\",\"msvcrt.dll\",\"ucrtbase.dll\"]"

/* engine module package: provides_json, caps_csv as the package capabilities */
static int mod_pkg(const char *id, const char *dll, const char *provides, const char *caps, const char *deps, const char *opt, const char *consumes) {
    char em[8192], extra[2048], ename[300], msha[65];
    size_t n = 0;
    char *bin = fx_read(dll, &n);
    fx_entry f[2];
    int rc;
    if (!bin) return BBF_E_IO;
    snprintf(em, sizeof em,
             "{\"schema\":\"blueberry.engine_manifest.v1\",\"module_id\":\"%s\",\"version\":\"1.0.0\",\"module_abi\":1,\"core_api\":{\"min\":1,\"max\":1},"
             "\"provides\":%s,\"requires\":[],\"optional_packages\":[%s],\"threading\":{\"max_concurrent_jobs\":2,\"uses_gpu\":false},\"license\":\"CC0-1.0\"%s%s}",
             id, provides, opt ? opt : "", consumes ? ",\"consumes\":" : "", consumes ? consumes : "");
    snprintf(ename, sizeof ename, "bin/%s", base_of(dll));
    f[0].name = ename; f[0].data = bin; f[0].len = n;
    f[1].name = "engine.manifest.json"; f[1].data = em; f[1].len = strlen(em);
    snprintf(extra, sizeof extra, "\"module_abi\":1,\"entry\":\"%s\",\"capabilities\":[%s],%s", ename, caps, deps ? deps : "");
    rc = fx_package(g_repo, &g_key, id, "1.0.0", "native_module", extra, f, 2, msha);
    free(bin);
    return rc;
}
static int imp(const char *id, const char *ver) {
    bbf_error e;
    int r;
    memset(&e, 0, sizeof e);
    r = bbf_pkg_import(g_pm, g_repo, id, ver, NULL, &e);
    if (r != BBF_OK) printf("import %s@%s -> %s: %s\n", id, ver, bbf_status_name(r), e.message);
    return r;
}
static char g_msha100[65], g_msha110[65];
static void install_all(void) {
    const char *a1[1] = { BB_RT_A }, *b1[1] = { BB_RT_B }, *t1[1] = { BB_RT_T };
    char prov[2048], ctlp[256], opt[1024];
    static const char pj100[] = "{\"pack\":\"bb.test.pack\",\"version\":\"1.0.0\"}", pj110[] = "{\"pack\":\"bb.test.pack\",\"version\":\"1.1.0\"}";
    static const char data[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    fx_entry f[2];
    CHECK(rt_pkg("bb.test.rt.a", "1.0.0", a1, 1, NULL, "lease", NULL, SYSIMP) == BBF_OK);
    CHECK(rt_pkg("bb.test.rt.b", "1.0.0", b1, 1, "\"dependencies\":[{\"id\":\"bb.test.rt.a\",\"version\":\"=1.0.0\"}],", "lease", "bbtestrt_b" BB_DLL_SUFFIX, SYSIMP) == BBF_OK);
    CHECK(rt_pkg("bb.test.rt.t", "1.0.0", t1, 1, NULL, "lease", NULL, SYSIMP) == BBF_OK);
    CHECK(rt_pkg("bb.test.rt.ra", "1.0.0", a1, 1, NULL, "lease", NULL, SYSIMP) == BBF_OK);
    CHECK(rt_pkg("bb.test.rt.rb", "1.0.0", b1, 1, "\"dependencies\":[{\"id\":\"bb.test.rt.ra\",\"version\":\"=1.0.0\"}],", "lease", "bbtestrt_b" BB_DLL_SUFFIX, SYSIMP) == BBF_OK);
    CHECK(rt_pkg("bb.test.rt.lt", "1.0.0", t1, 1, NULL, "lease", NULL, SYSIMP) == BBF_OK);
    CHECK(rt_pkg("bb.test.rt.c2", "1.0.1", t1, 1, NULL, "lease", NULL, SYSIMP) == BBF_OK);
    CHECK(rt_pkg("bb.test.rt.c2", "1.0.2", t1, 1, NULL, "lease", NULL, SYSIMP) == BBF_OK);
    CHECK(rt_pkg("bb.test.rt.c2", "1.0.3", t1, 1, NULL, "lease", NULL, SYSIMP) == BBF_OK);
    snprintf(ctlp, sizeof ctlp, "{\"id\":\"bb.test.interop@1\",\"table_abi\":1,\"table_min_size\":%u,\"features\":[],\"operations\":[\"ctl\"]}", (unsigned)(8 + sizeof(void *)));
    /* interop: director@1 + control table; optional runtimes and the asset-pack kind */
    snprintf(prov, sizeof prov, "[{\"id\":\"director@1\",\"table_abi\":1,\"table_min_size\":%u,\"features\":[\"cancel\"],\"operations\":[\"validate_scene\",\"render_preview\"]},%s]",
             (unsigned)BBF_ENGINE_V1_MIN_SIZE, ctlp);
    snprintf(opt, sizeof opt, "{\"package_id\":\"bb.test.rt.b\",\"purpose\":\"runtime\",\"version\":\"1.0.0\"},{\"package_id\":\"bb.test.rt.t\",\"purpose\":\"runtime\"},"
                              "{\"package_id\":\"bb.test.rt.rb\",\"purpose\":\"runtime\"},{\"package_id\":\"bb.test.rt.missing\",\"purpose\":\"runtime\"},"
                              "{\"package_id\":\"bb.test.rt.c2\",\"purpose\":\"runtime\"}");
    CHECK(mod_pkg("bb.test.interop", BB_INTEROP_MOD, prov, "\"director@1\",\"bb.test.interop@1\"", NULL, opt, "[\"asset-pack\"]") == BBF_OK);
    CHECK(mod_pkg("bb.test.interop2", BB_INTEROP2_MOD, prov, "\"director@1\",\"bb.test.interop@1\"", "\"dependencies\":[{\"id\":\"bb.test.rt.lt\",\"version\":\"=1.0.0\"}],", NULL, "[\"asset-pack\"]") == BBF_OK);
    /* media@1 variants (CAN-02 / ABI-06) */
    CHECK(mod_pkg("bb.test.media", BB_MEDIA_MOD, "[{\"id\":\"media@1\",\"table_abi\":1,\"table_min_size\":72,\"features\":[\"decode_audio\",\"reader_cancel\"],\"operations\":[]}]", "\"media@1\"", NULL, NULL, NULL) == BBF_OK);
    CHECK(mod_pkg("bb.test.media64", BB_MEDIA64_MOD, "[{\"id\":\"media@1\",\"table_abi\":1,\"table_min_size\":64,\"features\":[\"decode_audio\"],\"operations\":[]}]", "\"media@1\"", NULL, NULL, NULL) == BBF_OK);
    CHECK(mod_pkg("bb.test.media72x", BB_MEDIA72X_MOD, "[{\"id\":\"media@1\",\"table_abi\":1,\"table_min_size\":64,\"features\":[\"decode_audio\"],\"operations\":[]}]", "\"media@1\"", NULL, NULL, NULL) == BBF_OK);
    /* asr@1 / subtitle@1 test engines (VAL-06 / CAN-06 call scope) */
    {
        static const struct { const char *id, *dll, *asrf, *subf; } E[] = {
            { "bb.test.eng.all", BB_ENG_ALL_MOD, "\"pinned_model\"", "\"semantic_rules\",\"semantic_model\",\"preview_warnings\"" },
            { "bb.test.eng.none", BB_ENG_NONE_MOD, "", "" },
            { "bb.test.eng.rules", BB_ENG_RULES_MOD, "", "\"semantic_rules\",\"preview_warnings\"" },
        };
        size_t k;
        for (k = 0; k < sizeof E / sizeof E[0]; k++) {
            snprintf(prov, sizeof prov,
                     "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":%u,\"features\":[%s],\"operations\":[\"transcribe\",\"list_models\"]},"
                     "{\"id\":\"subtitle@1\",\"table_abi\":1,\"table_min_size\":%u,\"features\":[%s],\"operations\":[\"compose\",\"render_preview\"]},%s]",
                     (unsigned)BBF_ASR_V1_MIN_SIZE, E[k].asrf, (unsigned)BBF_ENGINE_V1_MIN_SIZE, E[k].subf, ctlp);
            CHECK(mod_pkg(E[k].id, E[k].dll, prov, "\"asr@1\",\"subtitle@1\",\"bb.test.interop@1\"", NULL, NULL, NULL) == BBF_OK);
        }
    }
    f[0].name = "pack.json"; f[0].data = pj100; f[0].len = strlen(pj100);
    f[1].name = "data/blob.bin"; f[1].data = data; f[1].len = strlen(data);
    CHECK(fx_package(g_repo, &g_key, "bb.test.pack", "1.0.0", "asset-pack", "", f, 2, g_msha100) == BBF_OK);
    CHECK(fx_package(g_repo, &g_key, "bb.test.pack.rec", "1.0.0", "asset-pack", "", f, 2, NULL) == BBF_OK);
    f[0].data = pj110; f[0].len = strlen(pj110);
    CHECK(fx_package(g_repo, &g_key, "bb.test.pack", "1.1.0", "asset-pack", "", f, 2, g_msha110) == BBF_OK);
    {
        static const char *const IDS[][2] = { { "bb.test.rt.a", "1.0.0" }, { "bb.test.rt.b", "1.0.0" }, { "bb.test.rt.t", "1.0.0" }, { "bb.test.rt.ra", "1.0.0" },
                                              { "bb.test.rt.rb", "1.0.0" }, { "bb.test.rt.lt", "1.0.0" }, { "bb.test.interop", "1.0.0" }, { "bb.test.interop2", "1.0.0" },
                                              { "bb.test.media", "1.0.0" }, { "bb.test.media64", "1.0.0" }, { "bb.test.media72x", "1.0.0" }, { "bb.test.eng.all", "1.0.0" },
                                              { "bb.test.eng.none", "1.0.0" }, { "bb.test.eng.rules", "1.0.0" }, { "bb.test.pack", "1.0.0" }, { "bb.test.pack", "1.1.0" },
                                              { "bb.test.pack.rec", "1.0.0" } };
        size_t k;
        for (k = 0; k < sizeof IDS / sizeof IDS[0]; k++) CHECK_EQ_INT(imp(IDS[k][0], IDS[k][1]), BBF_OK);
    }
}

/* ------------------------------------------------------------------ host helpers */
static int is_loaded_cb(void *u, const char *id) { return bbf_host_is_loaded((bbf_host *)u, id); }
static bbf_host *mk_host(const bbf_trust_gate *g) {
    bbf_host_config hc;
    bbf_error e;
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1);
    hc.jobs = g_js; hc.trust = g; hc.locale = "en";
    return bbf_host_new(&hc, &e);
}
static const char *const MODS[] = { "bb.test.interop", "bb.test.interop2", "bb.test.media", "bb.test.media64", "bb.test.media72x",
                                    "bb.test.eng.all", "bb.test.eng.none", "bb.test.eng.rules" };
static void new_host(void) {
    size_t k;
    CHECK(bbf_pkg_trust_gate(g_pm, &g_gate, NULL) == BBF_OK);
    g_h = mk_host(&g_gate);
    CHECK(g_h != NULL);
    if (!g_h) return;
    bbf_pkg_set_loaded_query(g_pm, is_loaded_cb, g_h);
    for (k = 0; k < sizeof MODS / sizeof MODS[0]; k++) CHECK(bbf_host_declare(g_h, MODS[k], MODS[k], NULL) == BBF_OK);
}
static void unload_all(void) {
    size_t k;
    bbf_error e;
    for (k = 0; k < sizeof MODS / sizeof MODS[0]; k++) if (bbf_host_is_loaded(g_h, MODS[k])) bbf_host_unload(g_h, MODS[k], 5000, &e);
    bbf_host_refresh(g_h);
    g_ctl = NULL; g_inst = NULL;
}
/* the table of one LOADED module (several test modules provide the same capability; bbf_host_require would pick the
 * first declared provider and load it on demand). Media tables come from the host's verified list. */
static const void *mod_table(const char *id, const char *cap, bbf_module_inst **inst) {
    int mi = host_find_mod(g_h, id), k;
    module *m;
    if (inst) *inst = NULL;
    if (mi < 0) return NULL;
    m = &g_h->mods[mi];
    if (!host_is_loaded_state(m->state) || !m->desc) return NULL;
    if (inst) *inst = m->inst;
    for (k = 0; k < m->nverified; k++) if (!strcmp(m->verified[k].cap_id, cap)) return m->verified[k].table;
    return m->desc->query ? m->desc->query(m->inst, cap) : NULL;
}
static int load(const char *id) {
    bbf_error e;
    int r;
    unload_all();
    r = bbf_host_load(g_h, id, &e);
    if (r != BBF_OK) { printf("load %s: %s %s\n", id, bbf_status_name(r), e.message); return r; }
    g_ctl = (const bb_interop_ctl_v1 *)mod_table(id, "bb.test.interop@1", &g_inst);
    return BBF_OK;
}
static int ctl(const char *cmd, char *out, size_t cap) {
    int r;
    if (!g_ctl) { snprintf(out, cap, "no ctl"); return BBF_E_STATE; }
    r = g_ctl->ctl(g_inst, cmd, out, cap);
    printf("ctl %.60s -> %.160s\n", cmd, out);
    return r;
}
static char *fixture(const char *name) {
    char p[1200];
    snprintf(p, sizeof p, "%s/contracts/v1/fixtures/native/%s", BB_SOURCE_DIR, name);
    return fx_read(p, NULL);
}
static char *json_min(const char *txt) { cJSON *j = cJSON_Parse(txt); char *s = j ? cJSON_PrintUnformatted(j) : NULL; cJSON_Delete(j); return s; }

/* ------------------------------------------------------------------ CAN-06 / ID-10: instance authority, stale and forged handles */
static void t_authority(void) {
    char o[2048], cmd[256], ctx_old[40], lease[40], file[40], rt[40];
    int v0;
    CHECK_EQ_INT(load("bb.test.interop"), BBF_OK);
    v0 = bbf_host__diag_violations();
    /* admitted instance authority: outside any engine call, from the test thread and from a MODULE-OWNED thread */
    CHECK_EQ_INT(ctl("asset active bb.test.pack", o, sizeof o), BBF_OK);
    CHECK_EQ_INT(ctl("release_assets", o, sizeof o), BBF_OK);
    CHECK_EQ_INT(ctl("thread_asset bb.test.pack", o, sizeof o), BBF_OK);
    ctl("ctxval", ctx_old, sizeof ctx_old);
    snprintf(cmd, sizeof cmd, "asset_ctx %s bb.test.pack", ctx_old);
    CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_OK);
    CHECK(bbf_host__diag_violations() == v0);                                   /* legitimate use: nothing logged */
    /* invalid (forged / garbage) contexts: refused without being dereferenced */
    CHECK_EQ_INT(ctl("asset_ctx 1 bb.test.pack", o, sizeof o), BBF_E_ARG);
    CHECK_EQ_INT(ctl("asset_ctx deadbeef0001 bb.test.pack", o, sizeof o), BBF_E_ARG);
    snprintf(cmd, sizeof cmd, "asset_ctx %llx bb.test.pack", (unsigned long long)(uintptr_t)g_h);   /* a real host address */
    CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_E_ARG);
    snprintf(cmd, sizeof cmd, "asset_ctx %llx bb.test.pack", (unsigned long long)(uintptr_t)o);     /* a stack address */
    CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_E_ARG);
    /* released handles: refused (STATE), never a use-after-free; double release is harmless */
    CHECK_EQ_INT(ctl("asset active bb.test.pack", o, sizeof o), BBF_OK);
    ctl("leaseval", lease, sizeof lease);
    CHECK_EQ_INT(ctl("file pack.json", o, sizeof o), BBF_OK);
    ctl("fileval", file, sizeof file);
    snprintf(cmd, sizeof cmd, "read_file %s", file);
    CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_OK);
    snprintf(cmd, sizeof cmd, "rel_lease %s", lease);
    ctl(cmd, o, sizeof o);
    snprintf(cmd, sizeof cmd, "file_lease %s pack.json", lease);
    CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_E_STATE);
    snprintf(cmd, sizeof cmd, "read_file %s", file);                            /* the lease's files went with it */
    CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_E_STATE);
    snprintf(cmd, sizeof cmd, "rel_lease %s", lease);
    ctl(cmd, o, sizeof o);                                                       /* second release: refused, logged */
    CHECK_EQ_INT(bbf_pkg_lease_count(g_pm, "bb.test.pack"), 0);
    CHECK_EQ_INT(ctl("runtime bb.test.rt.b", o, sizeof o), BBF_OK);
    ctl("rtval", rt, sizeof rt);
    snprintf(cmd, sizeof cmd, "sym_rt %s", rt);
    CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_OK);
    snprintf(cmd, sizeof cmd, "rel_rt %s", rt);
    ctl(cmd, o, sizeof o);
    snprintf(cmd, sizeof cmd, "sym_rt %s", rt);
    CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_E_NOT_FOUND);                       /* NULL symbol */
    bbf_host_refresh(g_h);                                                       /* reaper on the main thread */
    CHECK(!bbf_dl_is_loaded("bbtestrt_b" BB_DLL_SUFFIX));
    CHECK(bbf_host__diag_violations() >= v0 + 6);                                /* every refusal logged */
    /* a context of an ENDED generation (stale): refused after reload, the new generation's own context works */
    CHECK_EQ_INT(ctl("release_assets", o, sizeof o), BBF_OK);
    CHECK_EQ_INT(load("bb.test.interop"), BBF_OK);
    snprintf(cmd, sizeof cmd, "asset_ctx %s bb.test.pack", ctx_old);
    CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_E_STATE);
    {
        char ctx_new[40];
        ctl("ctxval", ctx_new, sizeof ctx_new);
        CHECK(strcmp(ctx_new, ctx_old) != 0);                                    /* generation-unique */
        snprintf(cmd, sizeof cmd, "asset_ctx %s bb.test.pack", ctx_new);
        CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_OK);
    }
    unload_all();
    CHECK_EQ_INT(bbf_host__diag_live_handles(g_h), 0);                          /* nothing left pinned or unfreed */
    CHECK_EQ_INT(bbf_pkg_lease_count(g_pm, NULL), 0);
    printf("cr002_can06_instance=checked violations_logged=%d\n", bbf_host__diag_violations() - v0);
}

/* ------------------------------------------------------------------ CAN-06: call-scoped authority (asr@1 PCM source, progress) */
/* ---- R1 quarantine authority (D-CR002-QA01-05): new acquisitions / list / inventory refused; held resources usable
 * and releasable; executable code not unmapped early; a new generation has full authority again */
static int dir_call(const char *req, char **res) {
    bbf_engine_call c;
    bbf_error e;
    int r;
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.cap_id = "director@1"; c.request_json = req;
    r = bbf_host_engine_call(g_h, &c, res, &e);
    printf("director engine_call -> %s (%s)\n", bbf_status_name(r), e.message);
    return r;
}
static void t_quarantine(void) {
    char o[2048], cmd[256], lease[40], file[40], rt[40], *res = NULL, *pv = fixture("op-director-render-preview-request.json");
    int q0 = bbf_host__diag_quarantine_refusals(), v0;
    CHECK(pv != NULL);
    if (!pv) return;
    CHECK_EQ_INT(load("bb.test.interop"), BBF_OK);
    /* resources held BEFORE the quarantine: an asset lease with an open file, and a runtime lease */
    CHECK_EQ_INT(ctl("asset active bb.test.pack", o, sizeof o), BBF_OK);
    ctl("leaseval", lease, sizeof lease);
    CHECK_EQ_INT(ctl("file pack.json", o, sizeof o), BBF_OK);
    ctl("fileval", file, sizeof file);
    CHECK_EQ_INT(ctl("runtime bb.test.rt.b", o, sizeof o), BBF_OK);
    ctl("rtval", rt, sizeof rt);
    CHECK_EQ_INT(dir_call(pv, &res), BBF_OK);                                    /* valid result: not quarantined */
    bbf_free(res); res = NULL;
    CHECK(!bbf_host_is_quarantined(g_h, "bb.test.interop"));
    CHECK_EQ_INT(ctl("list", o, sizeof o), BBF_OK);                              /* outside quarantine: allowed */
    CHECK_EQ_INT(ctl("inventory", o, sizeof o), BBF_OK);
    ctl("mode badhandle", o, sizeof o);
    CHECK_EQ_INT(dir_call(pv, &res), BBF_E_FORMAT);                              /* invalid result: quarantined */
    bbf_free(res); res = NULL;
    CHECK(bbf_host_is_quarantined(g_h, "bb.test.interop"));
    v0 = bbf_host__diag_violations();
    /* NEW authority refused (BBF_E_STATE): acquisitions, list, inventory, opening further files, from any thread */
    CHECK_EQ_INT(ctl("asset active bb.test.pack", o, sizeof o), BBF_E_STATE);
    CHECK_EQ_INT(ctl("thread_asset bb.test.pack", o, sizeof o), BBF_E_STATE);   /* module-owned thread */
    CHECK_EQ_INT(ctl("runtime bb.test.rt.b", o, sizeof o), BBF_E_STATE);
    CHECK_EQ_INT(ctl("list", o, sizeof o), BBF_E_STATE);
    CHECK_EQ_INT(ctl("inventory", o, sizeof o), BBF_E_STATE);
    snprintf(cmd, sizeof cmd, "file_lease %s pack.json", lease);
    CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_E_STATE);
    CHECK_EQ_INT(dir_call(pv, &res), BBF_E_STATE);                               /* new engine call (unchanged rule) */
    bbf_free(res); res = NULL;
    CHECK(bbf_host__diag_quarantine_refusals() >= q0 + 6);                       /* the six service refusals above */
    CHECK_EQ_INT(bbf_pkg_lease_count(g_pm, "bb.test.pack"), 1);                  /* nothing new was leased */
    /* ADMITTED work completes and held resources stay usable: read the open file, resolve and call the held runtime */
    snprintf(cmd, sizeof cmd, "read_file %s", file);
    CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_OK);
    snprintf(cmd, sizeof cmd, "sym_rt %s", rt);
    CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_OK);
    CHECK_EQ_INT(ctl("call", o, sizeof o), BBF_OK);
    CHECK(strcmp(o, "OK 42") == 0);
    /* the held runtime's code stays mapped while it is leased (no early unmap) */
    CHECK(bbf_dl_is_loaded("bbtestrt_b" BB_DLL_SUFFIX));
    /* cleanup of held resources stays available and is not a violation */
    CHECK_EQ_INT(ctl("release_runtimes", o, sizeof o), BBF_OK);
    CHECK(bbf_dl_is_loaded("bbtestrt_b" BB_DLL_SUFFIX));                        /* released: queued, not unmapped off-main */
    CHECK_EQ_INT(ctl("release_assets", o, sizeof o), BBF_OK);
    CHECK_EQ_INT(bbf_pkg_lease_count(g_pm, "bb.test.pack"), 0);
    CHECK(bbf_host__diag_violations() == v0);                                    /* releases/reads are legitimate */
    bbf_host_refresh(g_h);                                                       /* reaper + quarantine idle unload */
    CHECK(!bbf_dl_is_loaded("bbtestrt_b" BB_DLL_SUFFIX));
    CHECK(!bbf_host_is_loaded(g_h, "bb.test.interop"));
    /* a new generation is not quarantined and has full instance authority again */
    CHECK_EQ_INT(load("bb.test.interop"), BBF_OK);
    CHECK(!bbf_host_is_quarantined(g_h, "bb.test.interop"));
    CHECK_EQ_INT(ctl("asset active bb.test.pack", o, sizeof o), BBF_OK);
    CHECK_EQ_INT(ctl("list", o, sizeof o), BBF_OK);
    CHECK_EQ_INT(ctl("release_assets", o, sizeof o), BBF_OK);
    unload_all();
    CHECK_EQ_INT(bbf_host__diag_live_handles(g_h), 0);
    free(pv);
    printf("cr002_r1_quarantine refusals=%d\n", bbf_host__diag_quarantine_refusals() - q0);
    printf("cr002_r1_quarantine=checked\n");
}

static volatile int g_pcm_reads, g_pcm_offmain, g_reports, g_reports_after;
static volatile int g_in_call;
static int pcm_read(void *ctx, float *dst, uint32_t max_frames, uint32_t *got) {
    uint32_t i, n = max_frames > 1600 ? 1600 : max_frames;
    (void)ctx;
    g_pcm_reads++;
    if (!bbf_thread_is_main()) g_pcm_offmain++;
    for (i = 0; i < n; i++) dst[i] = 0.0f;
    *got = n;
    return BBF_OK;
}
static void report_cb(void *u, double f, const char *s) { (void)u; (void)f; (void)s; g_reports++; if (!g_in_call) g_reports_after++; }
static int asr_call(const char *req, char **res) {
    bbf_engine_call c;
    bbf_pcm_source_v1 pcm;
    bbf_progress pg;
    bbf_error e;
    int r;
    memset(&pcm, 0, sizeof pcm);
    pcm.abi = BBF_INTEROP_ABI; pcm.size = (uint32_t)sizeof pcm; pcm.total_frames = 1920000; pcm.read = pcm_read; pcm.ctx = &pcm;
    memset(&pg, 0, sizeof pg);
    pg.report = report_cb;
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.cap_id = "asr@1"; c.request_json = req; c.pcm = &pcm; c.progress = &pg;
    g_in_call = 1;
    r = bbf_host_engine_call(g_h, &c, res, &e);
    g_in_call = 0;
    printf("asr engine_call -> %s (%s)\n", bbf_status_name(r), e.message);
    return r;
}
static void t_call_scope(void) {
    char *req = fixture("op-asr-transcribe-request.json"), *res = fixture("op-asr-transcribe-result.json"), *rq = NULL, *rs = NULL, *out = NULL;
    char o[2048], cmd[16384];
    int v0, r0, reads;
    CHECK(req && res);
    if (!req || !res) { free(req); free(res); return; }
    rq = json_min(req); rs = json_min(res);
    CHECK_EQ_INT(load("bb.test.eng.all"), BBF_OK);
    snprintf(cmd, sizeof cmd, "result %s", rs);
    ctl(cmd, o, sizeof o);
    v0 = bbf_host__diag_violations();
    /* on the call thread, during the call: legitimate */
    ctl("pulls 3", o, sizeof o);
    CHECK_EQ_INT(asr_call(rq, &out), BBF_OK);
    bbf_free(out); out = NULL;
    ctl("rc", o, sizeof o);
    CHECK(strstr(o, "pcm=0 ") && strstr(o, "pulled=4800"));
    CHECK(g_pcm_reads == 3 && g_pcm_offmain == 0 && g_reports >= 3 && g_reports_after == 0);
    CHECK(bbf_host__diag_violations() == v0);
    /* from another thread during the call: refused (BBF_E_STATE), the source is not touched */
    ctl("plain", o, sizeof o);
    ctl("thread_pcm", o, sizeof o);
    reads = g_pcm_reads;
    CHECK_EQ_INT(asr_call(rq, &out), BBF_OK);
    bbf_free(out); out = NULL;
    ctl("rc", o, sizeof o);
    snprintf(cmd, sizeof cmd, "thread=%d ", BBF_E_STATE);
    CHECK(strstr(o, cmd) != NULL);
    CHECK(g_pcm_reads == reads && g_pcm_offmain == 0);
    /* after the call returned: refused, the caller's report callback is not reached */
    ctl("plain", o, sizeof o);
    ctl("stash", o, sizeof o);
    r0 = g_reports;
    CHECK_EQ_INT(asr_call(rq, &out), BBF_OK);
    bbf_free(out); out = NULL;
    CHECK(g_reports == r0);                                                      /* 0 pulls: no report during the call */
    CHECK_EQ_INT(ctl("stale_pcm", o, sizeof o), BBF_E_STATE);
    CHECK(strstr(o, "got=0") != NULL && g_pcm_reads == reads);
    ctl("stale_report", o, sizeof o);
    CHECK(g_reports_after == 0);
    CHECK(bbf_host__diag_violations() >= v0 + 3);
    ctl("plain", o, sizeof o);
    unload_all();
    printf("cr002_can06=checked call_scope_violations=%d\n", bbf_host__diag_violations() - v0);
    free(req); free(res); cJSON_free(rq); cJSON_free(rs);
}

/* ------------------------------------------------------------------ VAL-06 */
static const char *const FEATS[] = { BBF_FEATURE_ASR_PINNED_MODEL, BBF_FEATURE_SUBTITLE_SEMANTIC_RULES, BBF_FEATURE_SUBTITLE_SEMANTIC_MODEL, BBF_FEATURE_PREVIEW_WARNINGS };
static void binding_for(unsigned mask, char *out, size_t cap) {
    char f[256] = "";
    unsigned k;
    for (k = 0; k < 4; k++) if (mask & (1u << k)) { size_t l = strlen(f); snprintf(f + l, sizeof f - l, "%s\"%s\"", l ? "," : "", FEATS[k]); }
    snprintf(out, cap, "{\"provides\":[{\"id\":\"asr@1\",\"features\":[%s]},{\"id\":\"subtitle@1\",\"features\":[%s]},{\"id\":\"director@1\",\"features\":[%s]}]}", f, f, f);
}
static void t_val06_table(void) {
    static const struct { const char *cap, *op, *where, *obj; int need; } C[] = {
        /* need: bit set of features of which ONE is required (0 = always admitted); 0x100 = needs semantic_model only */
        { "asr@1", "transcribe", "input", "{\"language\":\"fa\"}", 0 },
        { "asr@1", "transcribe", "input", "{\"model_pin\":{\"package_id\":\"x\",\"version\":\"1\",\"manifest_sha256\":\"00\"}}", 1 },
        { "subtitle@1", "compose", "input", "{\"language\":\"fa\"}", 0 },
        { "subtitle@1", "compose", "input", "{\"semantic\":{\"provider\":\"off\",\"overrides\":[]}}", 2 | 4 },
        { "subtitle@1", "compose", "input", "{\"semantic\":{\"provider\":\"rules\",\"overrides\":[]}}", 2 | 4 },
        { "subtitle@1", "compose", "input", "{\"semantic\":{\"provider\":\"rules\",\"model_pin\":null,\"overrides\":[]}}", 2 | 4 },
        { "subtitle@1", "compose", "input", "{\"semantic\":{\"provider\":\"model\",\"overrides\":[]}}", 0x100 },
        { "subtitle@1", "compose", "input", "{\"semantic\":{\"provider\":\"auto\",\"overrides\":[]}}", 0x100 },
        { "subtitle@1", "compose", "input", "{\"semantic\":{\"provider\":\"rules\",\"model_pin\":{\"package_id\":\"x\",\"version\":\"1\",\"manifest_sha256\":\"00\"},\"overrides\":[]}}", 0x100 },
        { "subtitle@1", "render_preview", "output", "{\"width\":16}", 0 },
        { "subtitle@1", "render_preview", "output", "{\"warnings\":[]}", 8 },
        { "director@1", "render_preview", "output", "{\"warnings\":[{\"code\":\"font_fallback\",\"ref\":\"x\"}]}", 8 },
        { "director@1", "render_preview", "output", "{\"width\":16}", 0 },
    };
    unsigned mask;
    size_t k;
    int n = 0, bad = 0;
    char b[1024];
    for (mask = 0; mask < 16; mask++) {
        binding_for(mask, b, sizeof b);
        for (k = 0; k < sizeof C / sizeof C[0]; k++) {
            int want = C[k].need == 0 ? 1 : C[k].need == 0x100 ? ((mask & 4) != 0) : ((mask & (unsigned)C[k].need) != 0);
            int got = bbf_host__diag_gate(b, C[k].cap, C[k].op, C[k].where, C[k].obj);
            n++;
            if (got != want) { bad++; printf("VAL-06 gate mismatch mask=%u case=%u got=%d want=%d\n", mask, (unsigned)k, got, want); }
        }
    }
    for (k = 0; k < sizeof C / sizeof C[0]; k++) {   /* no verified binding (non-engine provider): gated members never pass */
        int got = bbf_host__diag_gate(NULL, C[k].cap, C[k].op, C[k].where, C[k].obj);
        n++;
        if (got != (C[k].need == 0)) { bad++; printf("VAL-06 gate mismatch (no binding) case=%u got=%d\n", (unsigned)k, got); }
    }
    CHECK_EQ_INT(bad, 0);
    printf("cr002_val06_table=%d/%d\n", n - bad, n);
}
static int sub_call(const char *req, char **res) {
    bbf_engine_call c;
    bbf_error e;
    int r;
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.cap_id = "subtitle@1"; c.request_json = req;
    r = bbf_host_engine_call(g_h, &c, res, &e);
    printf("subtitle engine_call -> %s (%s)\n", bbf_status_name(r), e.message);
    return r;
}
static int calls_now(void) { char o[64]; ctl("calls", o, sizeof o); return atoi(o); }
/* request/result JSON with a member added under input (or output) */
static char *with_member(const char *txt, const char *where, const char *name, const char *member_json) {
    cJSON *j = cJSON_Parse(txt), *w = j ? cJSON_GetObjectItemCaseSensitive(j, where) : NULL;
    char *s;
    if (!w) { cJSON_Delete(j); return NULL; }
    cJSON_DeleteItemFromObjectCaseSensitive(w, name);
    cJSON_AddItemToObject(w, name, cJSON_Parse(member_json));
    s = cJSON_PrintUnformatted(j);
    cJSON_Delete(j);
    return s;
}
static void t_val06(void) {
    char *areq = fixture("op-asr-transcribe-request.json"), *apin = fixture("op-asr-transcribe-request-pinned.json"), *ares = fixture("op-asr-transcribe-result.json");
    char *creq = fixture("op-subtitle-compose-request.json"), *cres = fixture("op-subtitle-compose-result.json");
    char *preq = fixture("op-subtitle-render-preview-request.json"), *pres = fixture("op-subtitle-render-preview-result.json");
    char *sem_rules = NULL, *sem_model = NULL, *pres_w = NULL, *apin_res = NULL, *out = NULL, *a = NULL, *ar = NULL, *cr = NULL, *cs = NULL, *pr = NULL, *ps = NULL;
    char cmd[65536], o[65536];
    int c0;
    t_val06_table();
    CHECK(areq && apin && ares && creq && cres && preq && pres);
    if (!(areq && apin && ares && creq && cres && preq && pres)) goto out;
    a = json_min(areq); ar = json_min(ares); cr = json_min(creq); cs = json_min(cres); pr = json_min(preq); ps = json_min(pres);
    sem_rules = with_member(creq, "input", "semantic", "{\"provider\":\"rules\",\"overrides\":[]}");
    sem_model = with_member(creq, "input", "semantic", "{\"provider\":\"model\",\"model_pin\":null,\"overrides\":[]}");
    pres_w = with_member(pres, "output", "warnings", "[{\"code\":\"font_fallback\",\"ref\":\"Vazirmatn\"}]");
    {   /* pinned result: transcript provenance = the pinned identity (ID-08 echo rule) */
        cJSON *rq = cJSON_Parse(apin), *rs = cJSON_Parse(ares);
        cJSON *pin = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(rq, "input"), "model_pin");
        cJSON *eng = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(rs, "output"), "engine");
        cJSON_ReplaceItemInObjectCaseSensitive(rs, "request_id", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(rq, "request_id"), 1));
        if (pin && eng) {
            cJSON_ReplaceItemInObjectCaseSensitive(eng, "package_id", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(pin, "package_id"), 1));
            cJSON_ReplaceItemInObjectCaseSensitive(eng, "package_version", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(pin, "version"), 1));
        }
        {   /* the result must echo the pinned request's own transcript id / content / source */
            cJSON *ri = cJSON_GetObjectItemCaseSensitive(rq, "input"), *ro = cJSON_GetObjectItemCaseSensitive(rs, "output");
            const char *const K[] = { "transcript_id", "content_id", "source" };
            size_t k;
            for (k = 0; k < 3 && ri && ro; k++) cJSON_ReplaceItemInObjectCaseSensitive(ro, K[k], cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(ri, K[k]), 1));
        }
        apin_res = cJSON_PrintUnformatted(rs);
        cJSON_Delete(rq); cJSON_Delete(rs);
        { char *t = json_min(apin); free(apin); apin = (char *)malloc(strlen(t) + 1); strcpy(apin, t); cJSON_free(t); }
    }
    CHECK(sem_rules && sem_model && pres_w && apin_res);
    /* --- engine WITHOUT features: every gated member refused before the engine (call counter unchanged) */
    CHECK_EQ_INT(load("bb.test.eng.none"), BBF_OK);
    c0 = calls_now();
    snprintf(cmd, sizeof cmd, "result %s", apin_res); ctl(cmd, o, sizeof o);
    CHECK_EQ_INT(asr_call(apin, &out), BBF_E_UNSUPPORTED); bbf_free(out); out = NULL;
    snprintf(cmd, sizeof cmd, "result %s", cs); ctl(cmd, o, sizeof o);
    CHECK_EQ_INT(sub_call(sem_rules, &out), BBF_E_UNSUPPORTED); bbf_free(out); out = NULL;
    CHECK_EQ_INT(sub_call(sem_model, &out), BBF_E_UNSUPPORTED); bbf_free(out); out = NULL;
    CHECK_EQ_INT(calls_now(), c0);
    CHECK_EQ_INT(sub_call(cr, &out), BBF_OK); bbf_free(out); out = NULL;                 /* ungated request reaches it */
    ctl("last", o, sizeof o);
    CHECK(strstr(o, "\"semantic\"") == NULL);
    snprintf(cmd, sizeof cmd, "result %s", ar); ctl(cmd, o, sizeof o);
    CHECK_EQ_INT(asr_call(a, &out), BBF_OK); bbf_free(out); out = NULL;
    ctl("last", o, sizeof o);
    CHECK(strstr(o, "model_pin") == NULL);
    /* result side: an engine without preview_warnings that returns warnings -> FORMAT, quarantined */
    snprintf(cmd, sizeof cmd, "result %s", pres_w); ctl(cmd, o, sizeof o);
    CHECK_EQ_INT(sub_call(pr, &out), BBF_E_FORMAT); CHECK(out == NULL); bbf_free(out); out = NULL;
    CHECK(bbf_host_is_quarantined(g_h, "bb.test.eng.none"));
    bbf_host_refresh(g_h);
    /* --- semantic_rules + preview_warnings only: rules admitted, the model route refused */
    CHECK_EQ_INT(load("bb.test.eng.rules"), BBF_OK);
    c0 = calls_now();
    snprintf(cmd, sizeof cmd, "result %s", cs); ctl(cmd, o, sizeof o);
    CHECK_EQ_INT(sub_call(sem_rules, &out), BBF_OK); bbf_free(out); out = NULL;
    ctl("last", o, sizeof o);
    CHECK(strstr(o, "\"semantic\"") != NULL);
    CHECK_EQ_INT(sub_call(sem_model, &out), BBF_E_UNSUPPORTED); bbf_free(out); out = NULL;
    snprintf(cmd, sizeof cmd, "result %s", apin_res); ctl(cmd, o, sizeof o);
    CHECK_EQ_INT(asr_call(apin, &out), BBF_E_UNSUPPORTED); bbf_free(out); out = NULL;
    CHECK_EQ_INT(calls_now(), c0 + 1);
    snprintf(cmd, sizeof cmd, "result %s", pres_w); ctl(cmd, o, sizeof o);
    CHECK_EQ_INT(sub_call(pr, &out), BBF_OK); bbf_free(out); out = NULL;               /* warnings admitted */
    /* --- every feature: everything reaches the engine */
    CHECK_EQ_INT(load("bb.test.eng.all"), BBF_OK);
    snprintf(cmd, sizeof cmd, "result %s", apin_res); ctl(cmd, o, sizeof o);
    CHECK_EQ_INT(asr_call(apin, &out), BBF_OK); bbf_free(out); out = NULL;
    ctl("last", o, sizeof o);
    CHECK(strstr(o, "model_pin") != NULL);
    snprintf(cmd, sizeof cmd, "result %s", cs); ctl(cmd, o, sizeof o);
    CHECK_EQ_INT(sub_call(sem_model, &out), BBF_OK); bbf_free(out); out = NULL;
    unload_all();
    printf("cr002_val06=checked\n");
out:
    free(areq); free(apin); free(ares); free(creq); free(cres); free(preq); free(pres);
    cJSON_free(sem_rules); cJSON_free(sem_model); cJSON_free(pres_w); cJSON_free(apin_res);
    cJSON_free(a); cJSON_free(ar); cJSON_free(cr); cJSON_free(cs); cJSON_free(pr); cJSON_free(ps);
}

/* ------------------------------------------------------------------ CAN-02 + ABI-06 host side */
typedef struct rd_job { const bbf_media_v1 *t; bbf_module_inst *inst; const char *path; bbf_media_reader *r; volatile int opened; int rc; double t_end; unsigned long long hash; long long frames; } rd_job;
static void rd_main(void *p) {
    rd_job *j = (rd_job *)p;
    bbf_audio_format want;
    bbf_audio_buffer b;
    char err[128];
    memset(&want, 0, sizeof want);
    want.abi = 1; want.size = (uint32_t)sizeof want; want.sample_rate = 16000; want.channels = 1; want.sample_format = BBF_SAMPLE_S16;
    j->hash = 1469598103934665603ull;
    if ((j->rc = j->t->open(j->inst, j->path, 0, &j->r, err, sizeof err)) != BBF_OK) { j->opened = -1; return; }
    j->opened = 1;
    for (;;) {
        uint32_t i;
        j->rc = j->t->read_audio(j->r, &want, 16000, &b);
        if (j->rc != BBF_OK) break;
        for (i = 0; i < b.frames * 2; i++) { j->hash ^= ((const unsigned char *)b.planes[0])[i]; j->hash *= 1099511628211ull; }
        j->frames += b.frames;
        if (b.release) b.release(&b);
    }
    j->t_end = bbf_now();
    if (j->rc == BBF_E_NOT_FOUND) j->rc = BBF_OK;   /* end of stream */
    if (j->rc == BBF_CANCELLED) { bbf_audio_buffer b2; j->rc = j->t->read_audio(j->r, &want, 16000, &b2) == BBF_CANCELLED ? BBF_CANCELLED : BBF_E_STATE; }
    j->t->close(j->r);   /* on its owner thread */
}
static void t_can02(void) {
    char f1[900], f2[900], o[256];
    const bbf_media_v1 *t;
    bbf_module_inst *mi = NULL;
    bbf_error e;
    rd_job ref, j1, j2;
    bbf_thread *t1, *t2;
    double t0;
    int i;
    snprintf(f1, sizeof f1, "%s/long.media", g_base);
    snprintf(f2, sizeof f2, "%s/short.media", g_base);
    CHECK(fx_write_str(f1, "frames=64000 pull_ms=30000 seed=1") == BBF_OK);   /* each pull models a 30 s decoder step */
    CHECK(fx_write_str(f2, "frames=48000 pull_ms=40 seed=2") == BBF_OK);
    CHECK_EQ_INT(load("bb.test.media"), BBF_OK);
    t = (const bbf_media_v1 *)mod_table("bb.test.media", BBF_CAP_MEDIA_V1, &mi);
    CHECK(t != NULL && t->size >= (uint32_t)BBF_MEDIA_V1_1_SIZE);
    if (!t) return;
    memset(&ref, 0, sizeof ref);
    ref.t = t; ref.inst = mi; ref.path = f2;
    rd_main(&ref);                                                               /* reference output of reader 2 alone */
    CHECK_EQ_INT(ref.rc, BBF_OK);
    CHECK(ref.frames == 48000);
    memset(&j1, 0, sizeof j1); memset(&j2, 0, sizeof j2);
    j1.t = j2.t = t; j1.inst = j2.inst = mi; j1.path = f1; j2.path = f2;
    t1 = bbf_thread_start(rd_main, &j1);
    t2 = bbf_thread_start(rd_main, &j2);
    for (i = 0; i < 2000 && j1.opened != 1; i++) bbf_sleep_ms(1);
    bbf_sleep_ms(100);                                                          /* reader 1 is inside its 30 s pull */
    t0 = bbf_now();
    CHECK_EQ_INT(bbf_host__media_reader_cancel(g_h, t, j1.r, &e), BBF_OK);
    bbf_thread_join(t1);
    printf("cr002_can02_cancel_ms=%.1f\n", (j1.t_end - t0) * 1000.0);
    CHECK_EQ_INT(j1.rc, BBF_CANCELLED);                                          /* and every later call too */
    CHECK((j1.t_end - t0) <= 0.25);
    bbf_thread_join(t2);
    CHECK_EQ_INT(j2.rc, BBF_OK);
    CHECK(j2.frames == ref.frames && j2.hash == ref.hash);                       /* byte-identical, unaffected */
    /* ABI-06 host side: a provider without the signed minor (size-64 table, no reader_cancel) is never cancelled per
     * reader; its job is cancelled by the flag only and a pull already inside the decoder finishes */
    CHECK_EQ_INT(load("bb.test.media64"), BBF_OK);
    t = (const bbf_media_v1 *)mod_table("bb.test.media64", BBF_CAP_MEDIA_V1, &mi);
    CHECK(t != NULL && t->size == (uint32_t)BBF_MEDIA_V1_MIN_SIZE);
    if (t) {
        bbf_media_reader *r = NULL;
        char err[64];
        CHECK_EQ_INT(t->open(mi, f2, 0, &r, err, sizeof err), BBF_OK);
        CHECK_EQ_INT(bbf_host__media_reader_cancel(g_h, t, r, &e), BBF_E_UNSUPPORTED);
        if (r) t->close(r);
    }
    /* a DLL whose table reaches the minor member but whose signed manifest says 64: refused at table verification */
    unload_all();
    {
        int r = bbf_host_load(g_h, "bb.test.media72x", &e);
        printf("media72x load -> %s (%s)\n", bbf_status_name(r), e.message);
        CHECK_EQ_INT(r, BBF_E_INCOMPATIBLE);
        CHECK(!bbf_host_is_loaded(g_h, "bb.test.media72x"));
    }
    ctl("noop", o, sizeof o);
    unload_all();
    printf("cr002_can02=checked\ncr002_abi06_host=checked\n");
}

/* ------------------------------------------------------------------ TMP-03 swap race */
typedef struct swap_ctx { char path[1000], orig[1000], imp[1000]; int tried, swapped, refused, last_swapped; uint64_t imp_v, imp_f; } swap_ctx;
static void premap(void *u, const char *rid) {
    swap_ctx *s = (swap_ctx *)u;
    char tmp[1100];
    if (strcmp(rid, "bb.test.rt.rb")) return;
    s->tried++;
    snprintf(tmp, sizeof tmp, "%s.swap", s->path);
    s->last_swapped = 0;
    if (copy_file(s->imp, tmp) == BBF_OK && bbf_rename(tmp, s->path) == BBF_OK) {   /* impostor over the verified path */
        s->swapped++;
        s->last_swapped = bbf_path_identity(s->path, &s->imp_v, &s->imp_f) == BBF_OK;   /* the impostor file's identity */
    } else { s->refused++; bbf_remove(tmp); }                                    /* Windows: held without delete sharing */
}
typedef struct idq { uint64_t v, f; int hits; } idq;
static void id_cb(void *u, const char *p) { idq *q = (idq *)u; uint64_t v = 0, f = 0; if (bbf_path_identity(p, &v, &f) == BBF_OK && v == q->v && f == q->f) q->hits++; }
static void t_tmp03(void) {
    swap_ctx s;
    char o[512], tmp[1100];
    int i, ok = 0, refused = 0, wrong = 0, mapped_imp = 0;
    memset(&s, 0, sizeof s);
    snprintf(s.path, sizeof s.path, "%s/packages/store/bb.test.rt.ra/1.0.0/payload/bin/bbtestrt_a" BB_DLL_SUFFIX, g_root);
    snprintf(s.orig, sizeof s.orig, "%s/orig_a" BB_DLL_SUFFIX, g_base);
    snprintf(s.imp, sizeof s.imp, "%s/imp_dir/bbtestrt_a" BB_DLL_SUFFIX, g_base);
    snprintf(tmp, sizeof tmp, "%s/imp_dir", g_base);
    bbf_mkdirs(tmp);
    CHECK(copy_file(s.path, s.orig) == BBF_OK && copy_file(BB_RT_A_CONFLICT, s.imp) == BBF_OK);
    CHECK_EQ_INT(load("bb.test.interop"), BBF_OK);
    CHECK(g_ctl != NULL);
    if (!g_ctl) return;
    bbf_host__set_premap_hook(premap, &s);
    for (i = 0; i < 240; i++) {
        int r = g_ctl->ctl(g_inst, "runtime bb.test.rt.rb", o, sizeof o);
        if (r == BBF_OK) {
            idq q;
            memset(&q, 0, sizeof q);
            if (s.last_swapped) { q.v = s.imp_v; q.f = s.imp_f; bbf_dl_enum(id_cb, &q); }   /* the impostor file mapped? */
            mapped_imp += q.hits;
            g_ctl->ctl(g_inst, "call", o, sizeof o);
            if (!strcmp(o, "OK 42")) ok++; else { wrong++; printf("TMP-03 iteration %d: %s\n", i, o); }   /* 100 = B + impostor A (99) */
            g_ctl->ctl(g_inst, "release_runtimes", o, sizeof o);
        } else refused++;
        bbf_host_refresh(g_h);
        /* restore the verified bytes for the next iteration (the version must stay leasable to keep testing the window) */
        snprintf(tmp, sizeof tmp, "%s.back", s.path);
        if (copy_file(s.orig, tmp) == BBF_OK) { if (bbf_rename(tmp, s.path) != BBF_OK) bbf_remove(tmp); }
    }
    bbf_host__set_premap_hook(NULL, NULL);
    printf("cr002_tmp03 iterations=240 swap_attempts=%d swapped=%d os_refused=%d leased_ok=%d refused=%d wrong_value=%d impostor_mapped=%d\n",
           s.tried, s.swapped, s.refused, ok, refused, wrong, mapped_imp);
    CHECK_EQ_INT(wrong, 0);
    CHECK_EQ_INT(mapped_imp, 0);
    CHECK_EQ_INT(s.tried, 240);
    CHECK(ok + refused == 240);
    CHECK(ok > 0);                                                              /* the window was exercised with real mappings */
    unload_all();
    printf("cr002_tmp03=checked\n");
}

/* ------------------------------------------------------------------ TMP-06 impostors on every search location */
static void t_tmp06(void) {
    char mdir[1000], adir[1000], cwd_dir[1000], pdir[1000], paths[4][1100], o[512], oldcwd[1000], oldpath[8192] = "";
    const char *pe = getenv("PATH");
    int k, hits = 0;
    if (pe) bbf_strlcpy(oldpath, pe, sizeof oldpath);
    snprintf(mdir, sizeof mdir, "%s/packages/store/bb.test.interop/1.0.0/payload/bin", g_root);   /* beside the module */
    dir_of(g_self, adir, sizeof adir);                                                             /* application dir */
    snprintf(cwd_dir, sizeof cwd_dir, "%s/cwd", g_base);
    snprintf(pdir, sizeof pdir, "%s/pathdir", g_base);
    bbf_mkdirs(cwd_dir); bbf_mkdirs(pdir);
    snprintf(paths[0], sizeof paths[0], "%s/bbtestrt_a" BB_DLL_SUFFIX, mdir);
    snprintf(paths[1], sizeof paths[1], "%s/bbtestrt_a" BB_DLL_SUFFIX, adir);
    snprintf(paths[2], sizeof paths[2], "%s/bbtestrt_a" BB_DLL_SUFFIX, cwd_dir);
    snprintf(paths[3], sizeof paths[3], "%s/bbtestrt_a" BB_DLL_SUFFIX, pdir);
    CHECK_EQ_INT(load("bb.test.interop"), BBF_OK);   /* the module itself is verified first; then the impostors appear */
    for (k = 0; k < 4; k++) CHECK(copy_file(BB_RT_A_CONFLICT, paths[k]) == BBF_OK);
    if (!getcwd(oldcwd, sizeof oldcwd)) oldcwd[0] = 0;
    CHECK(chdir(cwd_dir) == 0);
    {
        char np[16500];
#if defined(_WIN32)
        snprintf(np, sizeof np, "%s;%s", pdir, oldpath);
#else
        snprintf(np, sizeof np, "%s:%s", pdir, oldpath);
        env_set("LD_LIBRARY_PATH", pdir);
#endif
        env_set("PATH", np);
    }
    CHECK_EQ_INT(ctl("runtime bb.test.rt.b", o, sizeof o), BBF_OK);
    CHECK_EQ_INT(ctl("call", o, sizeof o), BBF_OK);
    CHECK(!strcmp(o, "OK 42"));                                                  /* the verified A, not 99 */
    for (k = 0; k < 4; k++) { idq q; memset(&q, 0, sizeof q); if (bbf_path_identity(paths[k], &q.v, &q.f) == BBF_OK) bbf_dl_enum(id_cb, &q); hits += q.hits; }
    ctl("release_runtimes", o, sizeof o);
    bbf_host_refresh(g_h);
    /* the pinned runtime is not installed: unavailable, and no impostor stands in for it */
    CHECK_EQ_INT(ctl("runtime bb.test.rt.missing", o, sizeof o), BBF_E_UNAVAILABLE);
    for (k = 0; k < 4; k++) { idq q; memset(&q, 0, sizeof q); if (bbf_path_identity(paths[k], &q.v, &q.f) == BBF_OK) bbf_dl_enum(id_cb, &q); hits += q.hits; }
    CHECK(!bbf_dl_is_loaded("bbtestrt_a" BB_DLL_SUFFIX));
    unload_all();
    env_set("PATH", oldpath);
#if !defined(_WIN32)
    env_set("LD_LIBRARY_PATH", NULL);
#endif
    if (oldcwd[0]) CHECK(chdir(oldcwd) == 0);
    for (k = 0; k < 4; k++) bbf_remove(paths[k]);
    printf("cr002_tmp06 locations=4 impostor_mappings=%d\n", hits);
    CHECK_EQ_INT(hits, 0);
    printf("cr002_tmp06=checked\n");
}

/* ------------------------------------------------------------------ LC-03 threaded runtime, LC-06 shutdown */
static char g_order[1000];
static int order_has_in_order(const char *const *ev, int n, unsigned long main_tid, int check_tid) {
    char *log = fx_read(g_order, NULL);
    const char *p = log;
    int i, ok = log != NULL;
    for (i = 0; i < n && ok; i++) { const char *q = p ? strstr(p, ev[i]) : NULL; if (!q) ok = 0; else p = q + strlen(ev[i]); }
    if (ok && check_tid) {
        char want[64];
        snprintf(want, sizeof want, "module_unmapped tid=%lu", main_tid);
        ok = strstr(log, want) != NULL;
    }
    if (!ok) printf("order log:\n%s\n", log ? log : "(none)");
    free(log);
    return ok;
}
static void t_lc03(void) {
    char o[256];
    static const char *const EV[] = { "rt_started", "rt_joined", "module_unmapped", "runtime_unmapped live_threads=0" };
    snprintf(g_order, sizeof g_order, "%s/order_lc03.log", g_base);
    bbf_remove(g_order);
    env_set("BB_TEST_ORDER_LOG", g_order);
    CHECK_EQ_INT(load("bb.test.interop"), BBF_OK);
    CHECK_EQ_INT(ctl("runtime bb.test.rt.t", o, sizeof o), BBF_OK);
    CHECK_EQ_INT(ctl("tstart", o, sizeof o), BBF_OK);
    bbf_sleep_ms(50);
    unload_all();
    CHECK(!bbf_dl_is_loaded("bbtestrt_t" BB_DLL_SUFFIX));                        /* no image left mapped (lease policy) */
    CHECK(order_has_in_order(EV, 4, tid_now(), 1));                              /* join < module unmap < runtime unmap, main thread */
    env_set("BB_TEST_ORDER_LOG", NULL);
    printf("cr002_lc03=checked\n");
}
typedef struct lc06_job { int lease; int rc_asset, rc_call; } lc06_job;
static int lc06_fn(bbf_job *job, void *arg) {
    lc06_job *j = (lc06_job *)arg;
    char *ok = fixture("op-director-validate-scene-request.json"), *res = NULL, o[512];
    bbf_engine_call c;
    bbf_progress pg;
    bbf_error e;
    if (j->lease) j->rc_asset = g_ctl ? g_ctl->ctl(g_inst, "asset active bb.test.pack", o, sizeof o) : BBF_E_STATE;   /* instance reference from a job */
    memset(&pg, 0, sizeof pg);
    pg.cancel = bbf_job_cancel_flag(job);
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.cap_id = "director@1"; c.request_json = ok; c.progress = &pg;
    j->rc_call = ok ? bbf_host_engine_call(g_h, &c, &res, &e) : BBF_E_IO;
    bbf_free(res);
    free(ok);
    return j->rc_call;
}
static void t_lc06(void) {
    char o[256];
    lc06_job a, b;
    bbf_job *ja, *jb;
    bbf_error e;
    double t0;
    int i, ok = 0;
    static const char *const EV[] = { "module_unmapped" };
    snprintf(g_order, sizeof g_order, "%s/order_lc06.log", g_base);
    bbf_remove(g_order);
    env_set("BB_TEST_ORDER_LOG", g_order);
    CHECK_EQ_INT(load("bb.test.interop"), BBF_OK);
    ctl("mode slow", o, sizeof o);
    memset(&a, 0, sizeof a); memset(&b, 0, sizeof b);
    a.lease = 1; a.rc_asset = a.rc_call = b.rc_call = -999;
    ja = bbf_host_submit(g_h, "bb.test.interop", "lc06", lc06_fn, &a, &e);
    jb = bbf_host_submit(g_h, "bb.test.interop", "lc06", lc06_fn, &b, &e);
    CHECK(ja && jb);
    for (i = 0; i < 400; i++) { int jo = 0, mw = 0, dp = 0; bbf_host_unload_check(g_h, "bb.test.interop", &jo, &mw, &dp); if (mw >= 2 && a.rc_asset != -999) break; bbf_sleep_ms(5); }
    CHECK(bbf_pkg_lease_count(g_pm, "bb.test.pack") > 0);                        /* a job holds a lease */
    t0 = bbf_now();
    bbf_host_free(g_h);                                                          /* shutdown with work in flight */
    g_h = NULL; g_ctl = NULL; g_inst = NULL;
    printf("cr002_lc06_shutdown_ms=%.1f\n", (bbf_now() - t0) * 1000.0);
    CHECK(bbf_now() - t0 < 5.0);
    if (ja) { CHECK(bbf_job_wait(ja, 5000) == 1 || bbf_job_done(ja)); bbf_job_release(ja); }
    if (jb) { CHECK(bbf_job_wait(jb, 5000) == 1 || bbf_job_done(jb)); bbf_job_release(jb); }
    ok = a.rc_call == BBF_CANCELLED && b.rc_call == BBF_CANCELLED && a.rc_asset == BBF_OK;
    printf("cr002_lc06 job_a asset=%s call=%s job_b call=%s\n", bbf_status_name(a.rc_asset), bbf_status_name(a.rc_call), bbf_status_name(b.rc_call));
    CHECK(ok);
    CHECK_EQ_INT(bbf_pkg_lease_count(g_pm, NULL), 0);                            /* drained, references released */
    CHECK(order_has_in_order(EV, 1, tid_now(), 1));                              /* FreeLibrary on the main thread */
    env_set("BB_TEST_ORDER_LOG", NULL);
    new_host();
    printf("cr002_lc06=checked\n");
}

/* ------------------------------------------------------------------ LC-07 refresh and package changes during LOADING */
static int (*g_orig_vd)(void *user, const char *package_id, const bbf_module_desc *desc, bbf_error *err);
static int g_lc07_seen, g_lc07_busy;
static int vd_wrap(void *user, const char *package_id, const bbf_module_desc *desc, bbf_error *err) {
    if (!strcmp(package_id, "bb.test.interop2") && !g_lc07_seen) {
        char impact[256];
        bbf_error e;
        bbf_mod_info mi;
        g_lc07_seen = 1;
        BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
        bbf_host_refresh(g_h);                                                   /* re-entrant refresh during LOADING */
        if (bbf_host_info_by_id(g_h, "bb.test.interop2", &mi) == BBF_OK && mi.state == BBF_MOD_LOADING) g_lc07_busy |= 1;
        if (bbf_pkg_lease_count(g_pm, "bb.test.rt.lt") > 0) g_lc07_busy |= 2;    /* load-time runtime already leased */
        if (bbf_pkg_remove(g_pm, "bb.test.rt.lt", "1.0.0", 0, impact, sizeof impact, &e) == BBF_E_BUSY) g_lc07_busy |= 4;
        if (bbf_pkg_remove(g_pm, "bb.test.interop2", "1.0.0", 0, impact, sizeof impact, &e) == BBF_E_BUSY) g_lc07_busy |= 8;
        {   /* install-over of the leased runtime: refused as in use */
            int r = bbf_pkg_import(g_pm, g_repo, "bb.test.rt.lt", "1.0.0", NULL, &e);
            printf("cr002_lc07 import-over during LOADING -> %s (%s)\n", bbf_status_name(r), e.message);
            if (r == BBF_E_BUSY) g_lc07_busy |= 16;
        }
    }
    return g_orig_vd(user, package_id, desc, err);
}
static void t_lc07(void) {
    bbf_trust_gate g;
    char impact[256];
    bbf_error e;
    unload_all();
    bbf_host_free(g_h);
    CHECK(bbf_pkg_trust_gate(g_pm, &g, &e) == BBF_OK);
    g_orig_vd = g.verify_descriptor;
    g.verify_descriptor = vd_wrap;
    g_h = mk_host(&g);
    CHECK(g_h != NULL);
    if (!g_h) { new_host(); return; }
    bbf_pkg_set_loaded_query(g_pm, is_loaded_cb, g_h);
    CHECK(bbf_host_declare(g_h, "bb.test.interop2", "bb.test.interop2", NULL) == BBF_OK);
    CHECK_EQ_INT(bbf_host_load(g_h, "bb.test.interop2", &e), BBF_OK);
    printf("cr002_lc07 seen=%d busy_mask=%d\n", g_lc07_seen, g_lc07_busy);
    CHECK(g_lc07_seen == 1 && g_lc07_busy == 31);
    CHECK_EQ_INT(bbf_pkg_remove(g_pm, "bb.test.rt.lt", "1.0.0", 0, impact, sizeof impact, &e), BBF_E_BUSY);   /* still leased */
    CHECK_EQ_INT(bbf_host_unload(g_h, "bb.test.interop2", 5000, &e), BBF_OK);
    bbf_host_refresh(g_h);
    CHECK_EQ_INT(bbf_pkg_lease_count(g_pm, "bb.test.rt.lt"), 0);
    {   /* released: package changes are allowed again (the module first, then its exact-bound runtime) */
        int r1 = bbf_pkg_remove(g_pm, "bb.test.interop2", "1.0.0", 0, impact, sizeof impact, &e), r2;
        printf("cr002_lc07 after release: remove module -> %s (%s)\n", bbf_status_name(r1), e.message);
        r2 = bbf_pkg_remove(g_pm, "bb.test.rt.lt", "1.0.0", 0, impact, sizeof impact, &e);
        printf("cr002_lc07 after release: remove runtime -> %s (%s)\n", bbf_status_name(r2), e.message);
        CHECK_EQ_INT(r1, BBF_OK);
        CHECK_EQ_INT(r2, BBF_OK);
    }
    bbf_host_free(g_h);
    new_host();
    printf("cr002_lc07=checked\n");
}

/* ------------------------------------------------------------------ REC-05 exact pin across an asset rollback */
static void t_rec05(void) {
    char o[512], impact[256];
    bbf_error e;
    CHECK_EQ_INT(load("bb.test.interop"), BBF_OK);
    CHECK_EQ_INT(ctl("asset active bb.test.pack", o, sizeof o), BBF_OK);
    CHECK(strstr(o, "OK 1.1.0") != NULL);
    CHECK_EQ_INT(ctl("release_assets", o, sizeof o), BBF_OK);
    CHECK_EQ_INT(bbf_pkg_rollback(g_pm, "bb.test.pack", &e), BBF_OK);
    CHECK_EQ_INT(ctl("asset active bb.test.pack", o, sizeof o), BBF_OK);
    CHECK(strstr(o, "OK 1.0.0") != NULL);                                        /* active consumers follow at the next lease */
    CHECK_EQ_INT(ctl("release_assets", o, sizeof o), BBF_OK);
    {
        char cmd[256];
        snprintf(cmd, sizeof cmd, "asset exact bb.test.pack 1.1.0 %s", g_msha110);
        CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_OK);                             /* the exact pin keeps resolving (retained) */
        CHECK(strstr(o, "OK 1.1.0") != NULL);
        CHECK_EQ_INT(bbf_pkg_remove(g_pm, "bb.test.pack", "1.1.0", 0, impact, sizeof impact, &e), BBF_E_BUSY);
        CHECK_EQ_INT(ctl("release_assets", o, sizeof o), BBF_OK);
        CHECK_EQ_INT(bbf_pkg_remove(g_pm, "bb.test.pack", "1.1.0", 0, impact, sizeof impact, &e), BBF_OK);
        CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_E_NOT_FOUND);                    /* fails truthfully, never substituted */
        snprintf(cmd, sizeof cmd, "asset exact bb.test.pack 1.0.0 %s", g_msha100);
        CHECK_EQ_INT(ctl(cmd, o, sizeof o), BBF_OK);
        CHECK_EQ_INT(ctl("release_assets", o, sizeof o), BBF_OK);
    }
    unload_all();
    printf("cr002_rec05=checked\n");
}

/* ------------------------------------------------------------------ N-12 close lifetime */
typedef struct hold_arg { bbf_pkgmgr *pm; volatile int release, held; } hold_arg;
static void hold_thread(void *p) { hold_arg *a = (hold_arg *)p; bbf_pkg__test_hold_owner(a->pm, &a->release, &a->held); }
typedef struct close_arg { bbf_pkgmgr *pm; volatile int done; } close_arg;
static void close_thread(void *p) { close_arg *a = (close_arg *)p; bbf_pkg_close(a->pm); a->done = 1; }
typedef struct wait_arg { bbf_pkgmgr *pm; volatile int done; int rc; } wait_arg;
static void wait_thread(void *p) { wait_arg *a = (wait_arg *)p; char v[64]; bbf_error e; a->rc = bbf_pkg_active_ex(a->pm, "bb.test.pack", v, sizeof v, NULL, 0, &e); a->done = 1; }
static bbf_pkgmgr *g_reent_pm;
static int g_reent_seen;
static int reent_loaded(void *u, const char *id) {   /* called by the package manager under its owner */
    (void)u; (void)id;
    if (g_reent_pm && !g_reent_seen) { g_reent_seen = 1; bbf_pkg_close(g_reent_pm); }   /* refused: re-entrant */
    return 0;
}
static void reent_progress(void *u, double f, const char *stage) { (void)u; (void)f; (void)stage; if (g_reent_pm && !g_reent_seen) { g_reent_seen = 1; bbf_pkg_close(g_reent_pm); } }
static void t_close(void) {
    char root2[900], impact[256];
    bbf_pkgmgr *pm2;
    bbf_error e;
    hold_arg ha;
    close_arg ca;
    wait_arg wa;
    bbf_thread *th, *tc, *tw;
    double t0;
    int i;
    snprintf(root2, sizeof root2, "%s/root2", g_base);
    pm2 = fx_open(root2, &e);
    CHECK(pm2 != NULL);
    if (!pm2) return;
    memset(&ha, 0, sizeof ha); memset(&ca, 0, sizeof ca); memset(&wa, 0, sizeof wa);
    ha.pm = ca.pm = wa.pm = pm2;
    th = bbf_thread_start(hold_thread, &ha);
    for (i = 0; i < 2000 && ha.held != 1; i++) bbf_sleep_ms(1);
    CHECK(ha.held == 1);
    tw = bbf_thread_start(wait_thread, &wa);                                     /* a job thread waiting for the owner */
    tc = bbf_thread_start(close_thread, &ca);
    bbf_sleep_ms(200);
    CHECK(!ca.done && !wa.done);                                                 /* close waits: never frees a manager in use */
    t0 = bbf_now();
    CHECK(bbf_pkg_active(pm2, "bb.test.pack", NULL, 0, NULL, 0) == 0);           /* main thread: never waits */
    CHECK(bbf_now() - t0 < 0.05);
    ha.release = 1;
    bbf_thread_join(th);
    bbf_thread_join(tc);
    bbf_thread_join(tw);
    printf("cr002_close waiter=%s\n", bbf_status_name(wa.rc));
    CHECK(ca.done && wa.done);
    CHECK(wa.rc == BBF_E_ARG || wa.rc == 0 || wa.rc == 1);                      /* ran before the close, or saw it closed */
    CHECK(ha.held == 2);
    /* re-entrant close from inside a package-manager callback on the owning thread: refused, the manager survives */
    pm2 = fx_open(root2, &e);
    CHECK(pm2 != NULL);
    if (pm2) {
        bbf_progress pr;
        int r;
        memset(&pr, 0, sizeof pr);
        pr.report = reent_progress;
        CHECK(bbf_pkg_trust_add(pm2, g_key.id, g_key.pub, "native,data,model,asset", &e) == BBF_OK);
        g_reent_pm = pm2;
        r = bbf_pkg_import(pm2, g_repo, "bb.test.pack.rec", "1.0.0", &pr, &e);   /* progress runs under the owner */
        printf("cr002_close reentrant(progress)_seen=%d import=%s\n", g_reent_seen, bbf_status_name(r));
        CHECK(g_reent_seen == 1 && r == BBF_OK);                                 /* the import completed: nothing freed */
        g_reent_seen = 0;
        bbf_pkg_set_loaded_query(pm2, reent_loaded, NULL);
        r = bbf_pkg_remove(pm2, "bb.test.pack.rec", "1.0.0", 0, impact, sizeof impact, &e);   /* asks is_loaded under the owner */
        printf("cr002_close reentrant(loaded-query)_seen=%d remove=%s\n", g_reent_seen, bbf_status_name(r));
        CHECK(g_reent_seen == 1 && r == BBF_OK);
        CHECK(bbf_pkg_trust_count(pm2) == 1);                                    /* still a live, usable handle */
        g_reent_pm = NULL;
        bbf_pkg_close(pm2);
    }
    printf("cr002_close=checked\n");
}

/* ------------------------------------------------------------------ child processes (REC-01 / REC-02) */
static int run_child(const char *a1, const char *a2, const char *a3, const char *a4) {
#if defined(_WIN32)
    char cmd[4096];
    wchar_t wcmd[4096];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    DWORD code = 99;
    snprintf(cmd, sizeof cmd, "\"%s\" %s \"%s\" \"%s\" \"%s\"", g_self, a1, a2, a3 ? a3 : "-", a4 ? a4 : "-");
    MultiByteToWideChar(CP_UTF8, 0, cmd, -1, wcmd, 4096);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessW(NULL, wcmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return -1;
    CloseHandle(pi.hThread);
    WaitForSingleObject(pi.hProcess, 120000);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    return (int)code;
#else
    pid_t p = fork();
    int st = 0;
    if (p == 0) {
        char *av[6];
        av[0] = g_self; av[1] = (char *)a1; av[2] = (char *)a2; av[3] = (char *)(a3 ? a3 : "-"); av[4] = (char *)(a4 ? a4 : "-"); av[5] = NULL;
        execv(g_self, av);
        _exit(127);
    }
    if (p < 0) return -1;
    waitpid(p, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : WIFSIGNALED(st) ? 128 + WTERMSIG(st) : -1;
#endif
}
static void die_now(int code) {
    fflush(NULL);
#if defined(_WIN32)
    TerminateProcess(GetCurrentProcess(), (UINT)code);
#endif
    _exit(code);
}
/* child: lease an asset and a runtime through the real host, then die without any cleanup */
static int child_rec01(const char *root) {
    bbf_error e;
    bbf_jobs_config jc;
    char o[512];
    bbf_platform_init(&e);
    fx_key_make(&g_key, "test-cr002m", 23);
    snprintf(g_root, sizeof g_root, "%s", root);
    if (!(g_pm = fx_open(root, &e))) return 20;
    bbf_pkg_trust_add(g_pm, g_key.id, g_key.pub, "native,data,model,asset", &e);
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 1;
    g_js = bbf_jobs_new(&jc, &e);
    new_host();
    if (!g_h || load("bb.test.interop") != BBF_OK) return 21;
    if (ctl("asset active bb.test.pack.rec", o, sizeof o) != BBF_OK) return 22;
    if (ctl("runtime bb.test.rt.b", o, sizeof o) != BBF_OK) return 23;
    if (bbf_pkg_lease_count(g_pm, NULL) < 2) return 24;
    die_now(9);
    return 25;
}
static int child_rec02(const char *root, const char *ver) {
    bbf_error e;
    bbf_platform_init(&e);
    fx_key_make(&g_key, "test-cr002m", 23);
    if (!(g_pm = fx_open(root, &e))) return 30;
    bbf_pkg_trust_add(g_pm, g_key.id, g_key.pub, "native,data,model,asset", &e);
    snprintf(g_repo, sizeof g_repo, "%s/../repo", root);
    return imp("bb.test.rt.c2", ver) == BBF_OK ? 0 : 31;   /* BBF_CRASH_AT ends the process (77) before this */
}

static void reopen(void) {
    bbf_error e;
    g_pm = fx_open(g_root, &e);
    CHECK(g_pm != NULL);
    if (g_pm) CHECK(bbf_pkg_trust_add(g_pm, g_key.id, g_key.pub, "native,data,model,asset", &e) == BBF_OK);
}
static void close_all(void) {
    if (g_h) { unload_all(); bbf_host_free(g_h); g_h = NULL; }
    if (g_pm) { bbf_pkg_close(g_pm); g_pm = NULL; }
}
static void t_rec01(void) {
    char impact[256];
    char *j;
    bbf_error e;
    int code;
    close_all();
    code = run_child("--child-rec01", g_root, NULL, NULL);
    printf("cr002_rec01 child_exit=%d\n", code);
    CHECK_EQ_INT(code, 9);                                                       /* killed while holding leases */
    reopen();
    if (!g_pm) return;
    CHECK_EQ_INT(bbf_pkg_lease_count(g_pm, NULL), 0);                            /* no stale lease */
    j = bbf_pkg_list_json(g_pm, &e);
    CHECK(j && !strstr(j, "\"broken\"") && !strstr(j, "in use"));
    bbf_free(j);
    CHECK_EQ_INT(bbf_pkg_remove(g_pm, "bb.test.pack.rec", "1.0.0", 0, impact, sizeof impact, &e), BBF_OK);   /* no residue */
    CHECK_EQ_INT(bbf_pkg_verify(g_pm, "bb.test.rt.b", &e), BBF_OK);
    printf("cr002_rec01=checked\n");
}
static void t_rec02(void) {
    static const char *const PT[][2] = { { "pkg.install.staged", "1.0.1" }, { "pkg.install.moved", "1.0.2" }, { "pkg.install.committed", "1.0.3" } };
    size_t k;
    bbf_trust_gate g;
    bbf_error e;
    for (k = 0; k < 3; k++) {
        int code;
        void *l = NULL;
        char *json = NULL, *lst;
        close_all();
        env_set("BBF_CRASH_AT", PT[k][0]);
        code = run_child("--child-rec02", g_root, PT[k][1], NULL);
        env_set("BBF_CRASH_AT", NULL);
        printf("cr002_rec02 point=%s child_exit=%d\n", PT[k][0], code);
        CHECK_EQ_INT(code, 77);
        reopen();
        if (!g_pm) return;
        lst = bbf_pkg_list_json(g_pm, &e);
        CHECK(lst != NULL);
        CHECK(bbf_pkg_trust_gate(g_pm, &g, &e) == BBF_OK);
        {
            int r = g.lease_runtime(g.user, "bb.test.interop", "bb.test.rt.c2", BBF_TRUST_LEASE_ONDEMAND, &l, &json, &e);
            int listed = lst && strstr(lst, PT[k][1]) != NULL;
            printf("cr002_rec02 point=%s after_recovery lease=%s listed=%d\n", PT[k][0], bbf_status_name(r), listed);
            if (r == BBF_OK) {
                CHECK(json && strstr(json, PT[k][1]) != NULL);                   /* only a complete, verified version */
                CHECK_EQ_INT(bbf_pkg_verify(g_pm, "bb.test.rt.c2", &e), BBF_OK);
                g.lease_release(g.user, l);
            } else {
                CHECK(r == BBF_E_UNAVAILABLE || r == BBF_E_NOT_FOUND);          /* partial version never leasable */
                CHECK(!listed || strstr(lst, "\"broken\"") == NULL);
            }
            if (k < 2) CHECK(r != BBF_OK || listed);
        }
        bbf_free(json); bbf_free(lst);
    }
    printf("cr002_rec02=checked\n");
}

/* ------------------------------------------------------------------ REC-03 registry restore -> INDETERMINATE */
static void t_rec03(void) {
    char bk[900], pk[900], tmp[900], o[512];
    bbf_pkg_config c;
    bbf_trust_gate g;
    bbf_error e;
    void *l = NULL;
    char *json = NULL, *j;
    int r;
    if (!g_pm) reopen();
    if (!g_pm) return;
    snprintf(bk, sizeof bk, "%s/pk.bak", g_base);
    CHECK_EQ_INT(bbf_pkg__registry_backup(g_pm, bk, &e), BBF_OK);
    close_all();
    snprintf(pk, sizeof pk, "%s/packages", g_root);
    snprintf(tmp, sizeof tmp, "%s/temp", g_root);
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.packages_root = pk; c.temp_root = tmp; c.platform = bbf_platform_tag(); c.core_api = BBF_CORE_API_VERSION;
    CHECK_EQ_INT(bbf_pkg_registry_restore(&c, bk, &e), BBF_OK);
    g_pm = fx_open(g_root, &e);                                                  /* trust NOT supplied yet */
    CHECK(g_pm != NULL);
    if (!g_pm) return;
    CHECK(bbf_pkg_trust_gate(g_pm, &g, &e) == BBF_OK);
    r = g.lease_asset(g.user, "bb.test.interop", "bb.test.pack", NULL, NULL, &l, &json, &e);
    printf("cr002_rec03 asset_lease=%s (%s)\n", bbf_status_name(r), e.message);
    CHECK_EQ_INT(r, BBF_E_STATE);
    bbf_free(json); json = NULL;
    r = g.lease_runtime(g.user, "bb.test.interop", "bb.test.rt.b", BBF_TRUST_LEASE_ONDEMAND, &l, &json, &e);
    printf("cr002_rec03 runtime_lease=%s (%s)\n", bbf_status_name(r), e.message);
    CHECK(r == BBF_E_STATE || r == BBF_E_UNAVAILABLE);                          /* INDETERMINATE: never active */
    bbf_free(json); json = NULL;
    j = bbf_pkg_list_json(g_pm, &e);
    CHECK(j && strstr(j, "verification_pending") && !strstr(j, "\"broken\""));   /* never marked broken by trust absence */
    bbf_free(j);
    CHECK(bbf_pkg_trust_add(g_pm, g_key.id, g_key.pub, "native,data,model,asset", &e) == BBF_OK);   /* verified now */
    r = g.lease_asset(g.user, "bb.test.interop", "bb.test.pack", NULL, NULL, &l, &json, &e);
    CHECK_EQ_INT(r, BBF_OK);
    if (r == BBF_OK) g.lease_release(g.user, l);
    bbf_free(json);
    new_host();
    CHECK_EQ_INT(load("bb.test.interop"), BBF_OK);
    CHECK_EQ_INT(ctl("asset active bb.test.pack", o, sizeof o), BBF_OK);
    ctl("release_assets", o, sizeof o);
    unload_all();
    printf("cr002_rec03=checked\n");
}

#if !defined(BBF_PKG_TEST_REG_FIXTURE) && defined(BB_CR002_PROD_DIR)
/* TMP-10: a store of test-signed packages for the PRODUCTION-library suite (prod_cr002_leases.c), which must refuse
 * every lease from it (empty production trust). Written only by the tree-backend variant (the production backend). */
static void prepare_prod_store(void) {
    char root[900];
    bbf_pkgmgr *pm;
    bbf_error e;
    static const char *const IDS[][2] = { { "bb.test.rt.a", "1.0.0" }, { "bb.test.rt.b", "1.0.0" }, { "bb.test.interop", "1.0.0" }, { "bb.test.pack", "1.0.0" } };
    size_t k;
    snprintf(root, sizeof root, "%s", BB_CR002_PROD_DIR);
    bbf_rmtree(root);
    pm = fx_open(root, &e);
    CHECK(pm != NULL);
    if (!pm) return;
    CHECK(bbf_pkg_trust_add(pm, g_key.id, g_key.pub, "native,data,model,asset", &e) == BBF_OK);
    for (k = 0; k < sizeof IDS / sizeof IDS[0]; k++) CHECK_EQ_INT(bbf_pkg_import(pm, g_repo, IDS[k][0], IDS[k][1], NULL, &e), BBF_OK);
    bbf_pkg_close(pm);
    printf("cr002_tmp10_store=prepared\n");
}
#endif

/* ------------------------------------------------------------------ QA02 O-2 / O-3 (PH03-INT03): a service call admitted in
 * generation N whose generation ends (destroy) and is replaced (reload) before the lease is published must NOT publish into
 * generation N+1 (O-2), and a refused acquisition must leave the caller's info untouched (O-3: no pointers into the freed
 * lease). The generation flip is driven from inside the call window (trust lease_asset wrapper / runtime premap hook),
 * calling the services table directly from the test thread so no module code is on the stack. */
static int g_flip_mi = -1, g_flips;
static int (*g_orig_lease_asset)(void *, const char *, const char *, const char *, const char *, void **, char **, bbf_error *);
static void flip_generation(void) {
    if (g_flip_mi < 0) return;
    host_generation_end(g_h, g_flip_mi);     /* destroy() returned: ctx retired, leases force-released */
    host_generation_begin(g_h, g_flip_mi);   /* reload: a new generation with a new module_ctx handle */
    g_flips++;
    g_flip_mi = -1;                          /* once per call */
}
static int flip_lease_asset(void *u, const char *c, const char *p, const char *v, const char *ms, void **l, char **ij, bbf_error *e) {
    int r = g_orig_lease_asset(u, c, p, v, ms, l, ij, e);
    flip_generation();
    return r;
}
static void flip_premap(void *u, const char *rid) { (void)u; (void)rid; flip_generation(); }
static void t_o2_o3(void) {
    int mi, v0, before_a, before_r;
    module *m;
    const bbf_host_services_v1 *sv;
    void *ctx;
    bbf_asset_ref ref;
    bbf_asset_lease *al = NULL;
    bbf_runtime_lease *rl = NULL;
    bbf_asset_info ai;
    bbf_runtime_info ri;
    bbf_error e;
    CHECK_EQ_INT(load("bb.test.interop"), BBF_OK);
    mi = host_find_mod(g_h, "bb.test.interop");
    CHECK(mi >= 0);
    if (mi < 0) return;
    m = &g_h->mods[mi];
    sv = m->ctx.api.services;
    CHECK(sv != NULL);
    if (!sv) return;
    v0 = bbf_host__diag_violations();
    memset(&ref, 0, sizeof ref);
    ref.abi = 1; ref.size = (uint32_t)sizeof ref; ref.package_id = "bb.test.pack"; ref.flags = BBF_ASSET_ACTIVE;
    /* control: the same direct call without a flip is published, info filled */
    ctx = m->ctx.handle;
    memset(&ai, 0, sizeof ai); ai.size = (uint32_t)sizeof ai;
    CHECK_EQ_INT(sv->asset_acquire(ctx, &ref, &al, &ai, &e), BBF_OK);
    CHECK(al != NULL && ai.package_id != NULL && !strcmp(ai.package_id, "bb.test.pack"));
    sv->asset_release(al);
    al = NULL;
    /* O-2 asset: generation flips between admission and publication */
    ctx = m->ctx.handle;
    before_a = m->inst_assets;
    memset(&ai, 0, sizeof ai); ai.size = (uint32_t)sizeof ai;
    g_orig_lease_asset = g_h->trust.lease_asset;
    g_h->trust.lease_asset = flip_lease_asset;
    g_flip_mi = mi;
    CHECK_EQ_INT(sv->asset_acquire(ctx, &ref, &al, &ai, &e), BBF_E_STATE);
    g_h->trust.lease_asset = g_orig_lease_asset;
    CHECK_EQ_INT(g_flips, 1);
    CHECK(al == NULL);
    CHECK(m->assets == NULL);                                                    /* nothing published into generation N+1 */
    CHECK_EQ_INT(m->inst_assets, 0);
    (void)before_a;
    /* O-3 asset: info untouched by the refusal (no pointers into the freed lease) */
    CHECK(ai.package_id == NULL && ai.version == NULL && ai.manifest_sha256 == NULL && ai.kind == NULL && ai.file_count == 0);
    CHECK_EQ_INT(bbf_pkg_lease_count(g_pm, "bb.test.pack"), 0);                  /* the refused lease was released */
    /* the new generation's own context has full authority */
    CHECK(m->ctx.handle != ctx);
    memset(&ai, 0, sizeof ai); ai.size = (uint32_t)sizeof ai;
    CHECK_EQ_INT(sv->asset_acquire(m->ctx.handle, &ref, &al, &ai, &e), BBF_OK);
    CHECK(al != NULL && ai.package_id != NULL);
    sv->asset_release(al);
    al = NULL;
    /* O-2 runtime: same flip inside the runtime acquisition window (after verification, before mapping) */
    ctx = m->ctx.handle;
    before_r = m->inst_runtimes;
    memset(&ri, 0, sizeof ri); ri.size = (uint32_t)sizeof ri;
    bbf_host__set_premap_hook(flip_premap, NULL);
    g_flip_mi = mi;
    CHECK_EQ_INT(sv->runtime_acquire(ctx, "bb.test.rt.b", &rl, &ri, &e), BBF_E_STATE);
    bbf_host__set_premap_hook(NULL, NULL);
    CHECK_EQ_INT(g_flips, 2);
    CHECK(rl == NULL);
    CHECK(m->runtimes == NULL);
    CHECK_EQ_INT(m->inst_runtimes, 0);
    (void)before_r;
    CHECK(ri.runtime_id == NULL && ri.version == NULL && ri.manifest_sha256 == NULL && ri.interface_abi == NULL);   /* O-3 */
    /* control: the new generation acquires the runtime normally */
    memset(&ri, 0, sizeof ri); ri.size = (uint32_t)sizeof ri;
    CHECK_EQ_INT(sv->runtime_acquire(m->ctx.handle, "bb.test.rt.b", &rl, &ri, &e), BBF_OK);
    CHECK(rl != NULL && ri.runtime_id != NULL);
    sv->runtime_release(rl);
    bbf_host_refresh(g_h);
    CHECK(bbf_host__diag_violations() >= v0 + 2);                                /* both late publications logged */
    unload_all();
    CHECK_EQ_INT(bbf_host__diag_live_handles(g_h), 0);
    CHECK_EQ_INT(bbf_pkg_lease_count(g_pm, NULL), 0);
    CHECK(!bbf_dl_is_loaded("bbtestrt_b" BB_DLL_SUFFIX));
    printf("cr002_o2_o3=checked flips=%d\n", g_flips);
}

int main(int argc, char **argv) {
    bbf_error e;
    bbf_jobs_config jc;
    bbf_strlcpy(g_self, argv[0], sizeof g_self);
#if defined(_WIN32)
    { wchar_t w[1200]; DWORD n = GetModuleFileNameW(NULL, w, 1200); if (n) WideCharToMultiByte(CP_UTF8, 0, w, -1, g_self, sizeof g_self, NULL, NULL); }
#endif
    if (argc >= 3 && !strcmp(argv[1], "--child-rec01")) return child_rec01(argv[2]);
    if (argc >= 4 && !strcmp(argv[1], "--child-rec02")) return child_rec02(argv[2], argv[3]);
    bbf_platform_init(&e);
    fx_key_make(&g_key, "test-cr002m", 23);
    fx_root(g_base, sizeof g_base, "cr002m");
    snprintf(g_root, sizeof g_root, "%s/root", g_base);
    snprintf(g_repo, sizeof g_repo, "%s/repo", g_base);
    bbf_rmtree(g_base);
    bbf_mkdirs(g_repo);
    g_pm = fx_open(g_root, &e);
    CHECK(g_pm != NULL);
    if (!g_pm) return CHECK_DONE("test_pkg_cr002_mech");
    CHECK(bbf_pkg_trust_add(g_pm, g_key.id, g_key.pub, "native,data,model,asset", &e) == BBF_OK);
    install_all();
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 3;
    g_js = bbf_jobs_new(&jc, &e);
    new_host();
    if (g_h) {
        t_authority();
        t_call_scope();
        t_quarantine();
        t_o2_o3();
        t_val06();
        t_can02();
        t_tmp06();
        t_lc03();
        t_lc06();
        t_lc07();
        t_tmp03();
        t_rec05();
        t_close();
#if !defined(BBF_PKG_TEST_REG_FIXTURE) && defined(BB_CR002_PROD_DIR)
        prepare_prod_store();
#endif
        t_rec01();
        t_rec02();
        t_rec03();
    }
    close_all();
    bbf_jobs_free(g_js);
    return CHECK_DONE("test_pkg_cr002_mech");
}
