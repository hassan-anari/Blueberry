/* PH06-J-MODEL01 sem_svc_probe — the PRIVATE semantic component's Foundation 1.5.0 services route, end to end through
 * the REAL package manager (test-trust build), the REAL trust gate (src/app/bbf_pkg_gate.c) and the REAL host
 * (bbf_host + 1.5.0 services). TEST/CI only; test-signed packages only; never shipped.
 *
 *   sem_svc_probe fake                     test pins: fake model fixture + fake bbss plugin as the runtime package
 *   sem_svc_probe ort MODEL_DIR BUNDLE_DIR SYSIMPORTS_JSON [VARIANT [RUNTIME_LIBRARY]]
 *                                          engineering pins: the pinned ShenavaSanj model data package (VARIANT, default
 *                                          int8) + runtime.semantic-ort (bbss_ort + ONNX Runtime 1.32.0) exact-bound to
 *                                          runtime.vcredist-x64 (OD-4); prints load memory and scores
 *   sem_svc_probe j3 FP32_MODEL_DIR BUNDLE_DIR SYSIMPORTS_JSON RUNTIME_LIBRARY OUT_JSON
 *                                          PH06-J-MODEL03 (J-MODEL03_CRITERIA.md): FP32 through the services route on the
 *                                          given (static) runtime package with no VC++ package: memory stages M1-M5,
 *                                          latency L1-L4, admission E1/E2, cancel C1-C3, fallback F1-F3, retention R2
 * Output: "PASS|FAIL Sxx title — details"; exit 1 on any FAIL. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "pkg_fixture.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_interop.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#define SFX ".dll"
static void env_set(const char *k, const char *v) { _putenv_s(k, v); }
static double peak_ws_mib(void) { PROCESS_MEMORY_COUNTERS p; memset(&p, 0, sizeof p); p.cb = sizeof p; GetProcessMemoryInfo(GetCurrentProcess(), &p, sizeof p); return p.PeakWorkingSetSize / 1048576.0; }
static double priv_mib(void) { PROCESS_MEMORY_COUNTERS_EX p; memset(&p, 0, sizeof p); p.cb = sizeof p; GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&p, sizeof p); return p.PrivateUsage / 1048576.0; }
static double ws_mib(void) { PROCESS_MEMORY_COUNTERS p; memset(&p, 0, sizeof p); p.cb = sizeof p; GetProcessMemoryInfo(GetCurrentProcess(), &p, sizeof p); return p.WorkingSetSize / 1048576.0; }
#else
#define SFX ".so"
static void env_set(const char *k, const char *v) { setenv(k, v, 1); }
static double rd(const char *k) { FILE *f = fopen("/proc/self/status", "r"); char l[256]; double v = -1; if (!f) return v; while (fgets(l, sizeof l, f)) if (!strncmp(l, k, strlen(k))) v = atof(l + strlen(k)) / 1024.0; fclose(f); return v; }
static double peak_ws_mib(void) { return rd("VmHWM:"); }
static double ws_mib(void) { return rd("VmRSS:"); }
static double priv_mib(void) { return rd("RssAnon:"); }
#endif

typedef struct { uint32_t abi, size; int (*ctl)(bbf_module_inst *m, const char *cmd, char *out, size_t cap); } semhost_ctl;

static int g_fail, g_pass;
static void rec(const char *id, const char *title, int ok, const char *fmt, ...) {
    char d[2048]; va_list ap; va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap);
    printf("%s %-4s %s — %s\n", ok ? "PASS" : "FAIL", id, title, d); fflush(stdout);
    if (ok) g_pass++; else g_fail++;
}
static fx_key g_key; static char g_base[700], g_repo[900], g_root[800]; static bbf_pkgmgr *g_pm; static bbf_host *g_h; static bbf_jobs *g_js; static bbf_trust_gate g_gate;
static const char *base_of(const char *p) { const char *b = p, *q; for (q = p; *q; q++) if (*q == '/' || *q == '\\') b = q + 1; return b; }

static const char *g_policy = "lease";   /* runtime unload_policy written into runtime manifests (lease | process) */
static int rt_pkg(const char *id, const char *ver, const char *const *paths, int n, const char *deps, const char *sysimp) {
    fx_entry f[12]; char *bins[12], names[12][200], man[16384], libs[4096] = "", extra[1024], msha[65]; size_t bl[12]; int i, rc;
    for (i = 0; i < n; i++) {
        if (!(bins[i] = fx_read(paths[i], &bl[i]))) { printf("cannot read %s\n", paths[i]); return BBF_E_IO; }
        snprintf(names[i], sizeof names[i], "bin/%s", base_of(paths[i]));
        f[i].name = names[i]; f[i].data = bins[i]; f[i].len = bl[i];
        { size_t l = strlen(libs); snprintf(libs + l, sizeof libs - l, "%s{\"path\":\"%s\",\"role\":\"library\"}", i ? "," : "", names[i]); }
    }
    snprintf(man, sizeof man, "{\"schema\":\"blueberry.runtime_manifest.v1\",\"runtime_id\":\"%s\",\"version\":\"%s\",\"platform\":\"%s\",\"libraries\":[%s],"
             "\"interface\":null,\"system_imports\":%s,\"unload_policy\":\"%s\",\"shadows_system\":[],\"provenance\":{\"builder\":\"engines/semantic/tests/svcprobe (PH06-J-MODEL01, test trust)\"}}",
             id, ver, bbf_platform_tag(), libs, sysimp, g_policy);
    f[n].name = "runtime.manifest.json"; f[n].data = man; f[n].len = strlen(man);
    snprintf(extra, sizeof extra, "\"module_abi\":1,\"entry\":\"runtime.manifest.json\",%s", deps ? deps : "");
    rc = fx_package(g_repo, &g_key, id, ver, "runtime", extra, f, n + 1, msha);
    for (i = 0; i < n; i++) free(bins[i]);
    return rc;
}
static int model_pkg(const char *id, const char *ver, const char *dir, const char *onnx_name, const char *bad_onnx, char msha[65]) {
    char p[1200]; fx_entry f[3]; char *d[3]; size_t n[3]; int i, rc;
    const char *names[3] = { "bbsem-model.json", "vocab.txt", NULL }; names[2] = onnx_name;
    for (i = 0; i < 3; i++) { snprintf(p, sizeof p, "%s/%s", dir, names[i]); if (!(d[i] = fx_read(p, &n[i]))) { printf("cannot read %s\n", p); return BBF_E_IO; } f[i].name = names[i]; f[i].data = d[i]; f[i].len = n[i]; }
    if (bad_onnx) { free(d[2]); d[2] = (char *)malloc(strlen(bad_onnx) + 1); memcpy(d[2], bad_onnx, strlen(bad_onnx) + 1); f[2].data = d[2]; f[2].len = strlen(bad_onnx); }
    rc = fx_package(g_repo, &g_key, id, ver, "semantic-model", "", f, 3, msha);
    for (i = 0; i < 3; i++) free(d[i]);
    return rc;
}
static int mod_pkg(const char *id, const char *cap, const char *dll, const char *opt) {
    char em[4096], extra[1024], ename[300], msha[65]; size_t n = 0; char *bin = fx_read(dll, &n); fx_entry f[2]; int rc;
    if (!bin) { printf("cannot read %s\n", dll); return BBF_E_IO; }
    snprintf(em, sizeof em, "{\"schema\":\"blueberry.engine_manifest.v1\",\"module_id\":\"%s\",\"version\":\"1.0.0\",\"module_abi\":1,\"core_api\":{\"min\":1,\"max\":1},"
             "\"provides\":[{\"id\":\"%s\",\"table_abi\":1,\"table_min_size\":%u,\"features\":[],\"operations\":[\"ctl\"]}],\"requires\":[],"
             "\"optional_packages\":[%s],\"threading\":{\"max_concurrent_jobs\":2,\"uses_gpu\":false},\"license\":\"CC0-1.0\",\"consumes\":[\"semantic-model\"]}",
             id, cap, (unsigned)(8 + sizeof(void *)), opt);
    snprintf(ename, sizeof ename, "bin/%s", base_of(dll));
    f[0].name = ename; f[0].data = bin; f[0].len = n; f[1].name = "engine.manifest.json"; f[1].data = em; f[1].len = strlen(em);
    snprintf(extra, sizeof extra, "\"module_abi\":1,\"entry\":\"%s\",\"capabilities\":[\"%s\"],", ename, cap);
    rc = fx_package(g_repo, &g_key, id, "1.0.0", "native_module", extra, f, 2, msha);
    free(bin);
    return rc;
}
static int imp(const char *id, const char *ver) { bbf_error e; int r; memset(&e, 0, sizeof e); r = bbf_pkg_import(g_pm, g_repo, id, ver, NULL, &e); if (r) printf("import %s@%s -> %s: %s\n", id, ver, bbf_status_name(r), e.message); return r; }
static int is_loaded_cb(void *u, const char *id) { return bbf_host_is_loaded((bbf_host *)u, id); }

static const semhost_ctl *g_ctl; static bbf_module_inst *g_inst;
static int use(const char *mod, const char *cap) {
    bbf_error e; int r;
    g_ctl = NULL; g_inst = NULL;
    if ((r = bbf_host_load(g_h, mod, &e)) != BBF_OK) { printf("load %s: %s %s\n", mod, bbf_status_name(r), e.message); return r; }
    g_ctl = (const semhost_ctl *)bbf_host_require(g_h, cap, &g_inst, &e);
    return g_ctl ? BBF_OK : BBF_E_NOT_FOUND;
}
static void drop(const char *mod) { bbf_error e; if (bbf_host_is_loaded(g_h, mod)) bbf_host_unload(g_h, mod, 10000, &e); bbf_host_refresh(g_h); g_ctl = NULL; g_inst = NULL; }
static const char *C(const char *cmd) { static char out[4096]; out[0] = 0; if (g_ctl) g_ctl->ctl(g_inst, cmd, out, sizeof out); else snprintf(out, sizeof out, "NO_MODULE"); printf("  ctl %.120s -> %.300s\n", cmd, out); return out; }
static int starts(const char *s, const char *p) { return !strncmp(s, p, strlen(p)); }

static int g_keep_root;   /* PH06-J-MODEL03 measure phase: reuse the root prepared by a separate process */
static int setup(const char *tag) {
    bbf_error e; bbf_jobs_config jc;
    bbf_platform_init(&e);
    fx_key_make(&g_key, "test-semsvc", 41);
    { const char *jb = getenv("SEM_J3_BASE");   /* PH06-J-MODEL03: fixed root shared by the prepare and measure processes */
      if (jb && *jb && !strcmp(tag, "semsvc-j3")) { snprintf(g_base, sizeof g_base, "%s", jb); if (!g_keep_root) { bbf_rmtree(g_base); bbf_mkdirs(g_base); } }
      else fx_root(g_base, sizeof g_base, tag); }
    snprintf(g_root, sizeof g_root, "%s/root", g_base); snprintf(g_repo, sizeof g_repo, "%s/repo", g_base);
    if (!g_keep_root) { bbf_rmtree(g_base); bbf_mkdirs(g_repo); }
    if (!(g_pm = fx_open(g_root, &e))) { printf("pm: %s\n", e.message); return 1; }
    if (bbf_pkg_trust_add(g_pm, g_key.id, g_key.pub, "native,data,model,asset", &e) != BBF_OK && !g_keep_root) { printf("trust: %s\n", e.message); return 1; }
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1); jc.workers = 2;
    g_js = bbf_jobs_new(&jc, &e);
    return g_js ? 0 : 1;
}
static int new_host(const char *const *mods, int n) {
    bbf_host_config hc; bbf_error e; int k;
    if (bbf_pkg_trust_gate(g_pm, &g_gate, &e) != BBF_OK) return 1;
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1); hc.jobs = g_js; hc.trust = &g_gate; hc.locale = "en";
    if (!(g_h = bbf_host_new(&hc, &e))) { printf("host: %s\n", e.message); return 1; }
    bbf_pkg_set_loaded_query(g_pm, is_loaded_cb, g_h);
    for (k = 0; k < n; k++) bbf_host_declare(g_h, mods[k], mods[k], NULL);
    return 0;
}
#define SYSIMP "[\"libc.so.6\",\"libpthread.so.0\",\"libdl.so.2\",\"libm.so.6\",\"kernel32.dll\",\"msvcrt.dll\",\"ucrtbase.dll\"]"

static int run_fake(void) {
    static const char *const MODS[] = { "bb.test.semhost", "bb.test.semhost.prod" };
    const char *plug[1] = { BB_SEM_FAKE_PLUGIN }; char m1[65], m2[65]; const char *o; char cmd[600];
    if (setup("semsvc-fake")) return 1;
    env_set("BBSS_FAKE_ABI", "3");   /* the fake plugin reports ABI 3 (verified-bytes handoff) */
    rec("S00", "test-signed packages built and imported (runtime, model, bad-pin model, engineering + product host modules)",
        !rt_pkg("bb.semantic.rt.fake", "1.0.0", plug, 1, NULL, SYSIMP) &&
        !model_pkg("bb.semantic.model.fake", "1.0.0", BB_SEM_FIXTURES "/fake_model", "fake_int8.onnx", NULL, m1) &&
        !model_pkg("bb.semantic.model.badpin", "1.0.0", BB_SEM_FIXTURES "/fake_model", "fake_int8.onnx", "FAKE-ONNX-1 tampered-bytes-not-the-pin", m2) &&
        !mod_pkg("bb.test.semhost", "bb.test.interop@1", BB_SEMHOST_MOD, "{\"package_id\":\"bb.semantic.rt.fake\",\"purpose\":\"runtime\"},{\"package_id\":\"bb.semantic.rt.missing\",\"purpose\":\"runtime\"}") &&
        !mod_pkg("bb.test.semhost.prod", "bb.test.interop@1", BB_SEMHOST_PROD_MOD, "{\"package_id\":\"bb.semantic.rt.fake\",\"purpose\":\"runtime\"}") &&
        !imp("bb.semantic.rt.fake", "1.0.0") && !imp("bb.semantic.model.fake", "1.0.0") && !imp("bb.semantic.model.badpin", "1.0.0") &&
        !imp("bb.test.semhost", "1.0.0") && !imp("bb.test.semhost.prod", "1.0.0"), "model manifest %s", m1);
    if (new_host(MODS, 1)) { rec("S00h", "host", 0, "no host"); return 1; }
    rec("S01", "engineering host module loads through the trust gate and sees the 1.5.0 services", use("bb.test.semhost", "bb.test.interop@1") == BBF_OK && starts(C("services"), "size="), "%s", C("services"));
    o = C("analyze سلام,دنیا");
    rec("S02", "before any model: Rules path (provider rules)", starts(o, "OK rules"), "%s", o);
    snprintf(cmd, sizeof cmd, "load bb.semantic.model.fake 1.0.1 - bb.semantic.rt.fake bbss_fake" SFX " bbss_fake" SFX " 1");
    o = C(cmd); rec("S03", "exact pin: a version that is not installed is refused (NOT_FOUND -> E_MISSING), never substituted", starts(o, "E_MISSING"), "%s", o);
    snprintf(cmd, sizeof cmd, "load bb.semantic.model.fake 1.0.0 %s bb.semantic.rt.fake bbss_fake" SFX " bbss_fake" SFX " 1", "0000000000000000000000000000000000000000000000000000000000000000");
    o = C(cmd); rec("S04", "package identity pin mismatch is refused", starts(o, "E_"), "%s", o);
    snprintf(cmd, sizeof cmd, "load bb.semantic.model.badpin 1.0.0 - bb.semantic.rt.fake bbss_fake" SFX " bbss_fake" SFX " 1");
    o = C(cmd); rec("S05", "validly signed package whose ONNX bytes are not the compiled pin: refused by the exact content pin (VERIFY -> E_CORRUPT)", starts(o, "E_CORRUPT"), "%s", o);
    snprintf(cmd, sizeof cmd, "load bb.semantic.model.fake 1.0.0 - bb.semantic.rt.missing bbss_fake" SFX " bbss_fake" SFX " 1");
    o = C(cmd); rec("S06", "runtime package not installed: refused, no fallback search", starts(o, "E_"), "%s", o);
    snprintf(cmd, sizeof cmd, "load bb.semantic.model.fake 1.0.0 - bb.semantic.rt.fake nope" SFX " nope" SFX " 1");
    o = C(cmd); rec("S07", "plugin symbols only through runtime_symbol of the leased runtime (unknown library -> E_INCOMPATIBLE)", starts(o, "E_INCOMPATIBLE"), "%s", o);
    o = C("analyze سلام,دنیا");
    rec("S08", "after every refusal the component stays Rules-capable", starts(o, "OK rules"), "%s", o);
    snprintf(cmd, sizeof cmd, "load bb.semantic.model.fake 1.0.0 %s bb.semantic.rt.fake bbss_fake" SFX " bbss_fake" SFX " 1", m1);
    o = C(cmd); rec("S09", "exact model pin (package + version + manifest + content) + leased runtime: model loads", (starts(o, "OK loaded") || !strcmp(o, "OK")), "%s", o);
    o = C("analyze سلام,دنیا");
    rec("S10", "model scores come from the leased runtime plugin (provider shenavasanj, model-scored words)", starts(o, "OK shenavasanj") && strstr(o, "model:"), "%s", o);
    o = C("unload"); rec("S11", "unload releases the session and the runtime lease", (starts(o, "OK loaded") || !strcmp(o, "OK")), "%s", o);
    o = C(cmd); rec("S12", "reload after unload (lease re-acquired)", (starts(o, "OK loaded") || !strcmp(o, "OK")), "%s", o);
    { int was = bbf_host_is_loaded(g_h, "bb.test.semhost"); drop("bb.test.semhost"); if (!was) rec("S13p", "module was loaded before the host unload", 0, "not loaded"); }
    rec("S13", "host unload with the model loaded: instance-owned runtime lease released in destroy (module unloads)", bbf_host_is_loaded(g_h, "bb.test.semhost") == 0, "loaded=%d", bbf_host_is_loaded(g_h, "bb.test.semhost"));
    bbf_host_free(g_h); g_h = NULL;
    if (new_host(MODS + 1, 1)) { rec("S14h", "host", 0, "no host"); return 1; }
    rec("S14", "product build of the component in a host module", use("bb.test.semhost.prod", "bb.test.interop@1") == BBF_OK, "loaded");
    /* PH06-J-MODEL-INT01: explicit resource admission is mandatory in product variants - a product caller that omits it
     * (here: no admission values, i.e. 0 / 0) is refused before the activation gate; with the product admission values
     * the route still stops at the activation gate (model not activated in product builds). */
    o = C(cmd); rec("S15a", "product build refuses a services load without explicit resource admission (E_ARG, no zero/default bypass)", starts(o, "E_ARG") && strstr(o, "explicit resource admission required"), "%s", o);
    { char ca[1100]; snprintf(ca, sizeof ca, "%s 2048 7168", cmd);
      o = C(ca); rec("S15", "product build refuses the model route even with valid pins, a trusted runtime and explicit admission (E_UNAVAILABLE)", starts(o, "E_UNAVAILABLE"), "%s", o); }
    o = C("analyze سلام,دنیا"); rec("S16", "product build: Rules-only behaviour preserved", starts(o, "OK rules"), "%s", o);
    drop("bb.test.semhost.prod");
    bbf_host_free(g_h); bbf_jobs_free(g_js); bbf_pkg_close(g_pm);
    printf("sem_svc_probe fake: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

static int run_ort(const char *mdir, const char *bdir, const char *sysfile, const char *variant, const char *rtlib) {
    static const char *const MODS[] = { "bb.test.semhost.eng" };
    char vc[4][900], ortp[2][900], onnx[200], m1[65], pkg[120], cmd[900], deps[200] = "", *sys; size_t sn; const char *vcp[4], *op[2], *o; int i, nvc = 0, ok; double w0, p0, w1, p1;
    static const char *VC[4] = { "vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll", "msvcp140_1.dll" };
    if (setup("semsvc-ort")) return 1;
    if (!(sys = fx_read(sysfile, &sn))) { printf("cannot read %s\n", sysfile); return 1; }
    for (i = 0; i < 4; i++) { FILE *f; snprintf(vc[i], sizeof vc[i], "%s/%s", bdir, VC[i]); if ((f = fopen(vc[i], "rb"))) { fclose(f); vcp[nvc++] = vc[i]; } }
    snprintf(ortp[0], sizeof ortp[0], "%s/bbss_ort" SFX, bdir); snprintf(ortp[1], sizeof ortp[1], "%s/%s", bdir, rtlib); op[0] = ortp[0]; op[1] = ortp[1];
    snprintf(onnx, sizeof onnx, "shenavasanj_%s.onnx", variant); snprintf(pkg, sizeof pkg, "bb.semantic.shenavasanj-%s", variant);
    if (nvc) snprintf(deps, sizeof deps, "\"dependencies\":[{\"id\":\"runtime.vcredist-x64\",\"version\":\"=14.44.0\"}],");
    ok = (!nvc || (!rt_pkg("runtime.vcredist-x64", "14.44.0", vcp, nvc, NULL, sys) && !imp("runtime.vcredist-x64", "14.44.0"))) &&
         !rt_pkg("runtime.semantic-ort", "1.32.0", op, 2, nvc ? deps : NULL, sys) && !model_pkg(pkg, "1.0.0", mdir, onnx, NULL, m1) &&
         !mod_pkg("bb.test.semhost.eng", "bb.test.interop@1", BB_SEMHOST_ENG_MOD, "{\"package_id\":\"runtime.semantic-ort\",\"purpose\":\"runtime\"}") &&
         !imp("runtime.semantic-ort", "1.32.0") && !imp(pkg, "1.0.0") && !imp("bb.test.semhost.eng", "1.0.0");
    rec("O00", "test-signed runtime.semantic-ort (bbss_ort + ONNX Runtime 1.32.0; exact-bound to runtime.vcredist-x64 only when VC++ runtime files are in the bundle, OD-4), model data package, engineering host module", ok,
        "model %s manifest %s, vcredist files %d", pkg, m1, nvc);
    if (new_host(MODS, 1) || use("bb.test.semhost.eng", "bb.test.interop@1") != BBF_OK) { rec("O01", "engineering host module", 0, "not loaded"); return 1; }
    w0 = ws_mib(); p0 = peak_ws_mib();
    snprintf(cmd, sizeof cmd, "load %s 1.0.0 %s runtime.semantic-ort bbss_ort" SFX " %s 4", pkg, m1, rtlib);
    o = C(cmd); w1 = ws_mib(); p1 = peak_ws_mib();
    rec("O01", "ShenavaSanj through the Foundation route: exact model pin + trust-gated runtime.semantic-ort lease", starts(o, "OK loaded"), "%s | ws before %.1f MiB, after load %.1f MiB, process peak WS before %.1f, after %.1f MiB", o, w0, w1, p0, p1);
    o = C("analyze این,کرم,ضدآفتاب,جدید,تا,دوازده,ساعت,از,پوست,شما,محافظت,می‌کند.");
    rec("O02", "model-scored analysis through the leased ORT runtime (fa001 words; compare with the path route)", starts(o, "OK shenavasanj"), "%s", o);
    o = C("unload"); rec("O03", "unload releases session + runtime lease", !strcmp(o, "OK"), "%s | ws %.1f MiB", o, ws_mib());
    { /* O05 (PH06-J-MODEL02): lifecycle under the runtime manifest's unload_policy; N load/analyse/unload cycles through
       * the services route, private bytes after every unload; bounded = no growth in the second half */
      const char *nc = getenv("SEM_SVC_CYCLES"); int n = nc ? atoi(nc) : 0, k, okc = 1; double first = 0, mid = 0, last = 0, mx = 0;
      char lc[900]; snprintf(lc, sizeof lc, "load %s 1.0.0 %s runtime.semantic-ort bbss_ort" SFX " %s 4", pkg, m1, rtlib);
      if (n > 0) {
          printf("O05 cycles policy=%s n=%d\n", g_policy, n);
          for (k = 0; k < n && okc; k++) {
              char a[64]; double pv;
              snprintf(a, sizeof a, "%s", C(lc)); okc = starts(a, "OK loaded");
              if (okc) okc = starts(C("analyze این,کرم,ضدآفتاب"), "OK shenavasanj");
              if (okc) okc = !strcmp(C("unload"), "OK");
              pv = priv_mib(); if (pv > mx) mx = pv;
              if (k == 0) first = pv; if (k == n / 2) mid = pv; last = pv;
              printf("O05 cycle %d private_after_unload %.1f MiB ws %.1f MiB\n", k + 1, pv, ws_mib());
          }
          rec("O05", "process/lease runtime ownership: repeated load/analyse/unload through the services route, every call OK, private bytes bounded",
              okc && (last - mid) < 8.0, "policy %s, %d cycles: after cycle 1 %.1f MiB, mid %.1f, last %.1f, max %.1f (second-half growth %.1f MiB, bound 8 MiB)", g_policy, k, first, mid, last, mx, last - mid);
          { char *dj = bbf_host_diag_json(g_h); printf("O05 host diag (runtime ownership): %.1500s\n", dj ? dj : "(none)"); bbf_free(dj); }
      }
    }
    snprintf(cmd, sizeof cmd, "load %s 1.0.1 %s runtime.semantic-ort bbss_ort" SFX " %s 4", pkg, m1, rtlib);
    o = C(cmd); rec("O04", "exact pin: absent version refused", starts(o, "E_MISSING"), "%s", o);
    drop("bb.test.semhost.eng");
    bbf_host_free(g_h); bbf_jobs_free(g_js); bbf_pkg_close(g_pm); free(sys);
    printf("sem_svc_probe ort: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

/* ===================================================================== PH06-J-MODEL03 */
#if defined(_WIN32)
static double now_ms(void) { LARGE_INTEGER f, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c); return (double)c.QuadPart * 1000.0 / (double)f.QuadPart; }
static void nap(int ms) { Sleep((DWORD)ms); }
#else
#include <time.h>
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1e6; }
static void nap(int ms) { struct timespec t; t.tv_sec = ms / 1000; t.tv_nsec = (long)(ms % 1000) * 1000000L; nanosleep(&t, NULL); }
#endif
static double num_after(const char *s, const char *key) { const char *p = strstr(s, key); return p ? atof(p + strlen(key)) : -1; }
static int cmpd(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static double pct(double *v, int n, double q) { int i; qsort(v, (size_t)n, sizeof *v, cmpd); i = (int)(q * (n - 1) + 0.5); return v[i < 0 ? 0 : i >= n ? n - 1 : i]; }
static FILE *g_js_out; static int g_js_first = 1;
static void jnum(const char *k, double v) { if (g_js_out) { fprintf(g_js_out, "%s\n \"%s\": %.3f", g_js_first ? "" : ",", k, v); g_js_first = 0; } }
static void jstr(const char *k, const char *v) {
    const char *c; if (!g_js_out) return;
    fprintf(g_js_out, "%s\n \"%s\": \"", g_js_first ? "" : ",", k); g_js_first = 0;
    for (c = v; *c; c++) { if (*c == '"' || *c == '\\') fputc('\\', g_js_out); if ((unsigned char)*c >= 0x20) fputc(*c, g_js_out); }
    fputc('"', g_js_out);
}
static int run_j3(const char *mdir, const char *bdir, const char *sysfile, const char *rtlib, const char *outjs) {
    static const char *const MODS[] = { "bb.test.semhost.eng" };
    char ortp[2][900], m1[65], load[900], tmp[1200], *sys; size_t sn; const char *op[2], *o; int ok, k, i;
    double w_h0, p_h0, v_h0, w_pre, v_pre, p_post, w_set, v_un, l8[9], l220[9], t0, unl, peak_all;
    const char *pkg = "bb.semantic.shenavasanj-fp32"; const char *phase = getenv("SEM_J3_PHASE"); char mf[1000]; FILE *f;
    /* two processes: "prepare" builds + imports the packages (reading the 619 MiB ONNX into memory to sign it would
     * otherwise dominate the process peak that M1/M3 measure); "measure" (default) reuses that root */
    g_keep_root = !(phase && !strcmp(phase, "prepare"));
    if (!getenv("SEM_J3_BASE")) { printf("j3 needs SEM_J3_BASE (root shared by the prepare and measure processes)\n"); return 2; }
    if (setup("semsvc-j3")) return 1;
    snprintf(mf, sizeof mf, "%s/j3_model_manifest.txt", g_base);
    if (!g_keep_root) {
        if (!(sys = fx_read(sysfile, &sn))) { printf("cannot read %s\n", sysfile); return 1; }
        snprintf(ortp[0], sizeof ortp[0], "%s/bbss_ort" SFX, bdir); snprintf(ortp[1], sizeof ortp[1], "%s/%s", bdir, rtlib); op[0] = ortp[0]; op[1] = ortp[1];
        ok = !rt_pkg("runtime.semantic-ort", "1.32.0", op, 2, NULL, sys) && !model_pkg(pkg, "1.0.0", mdir, "shenavasanj_fp32.onnx", NULL, m1) &&
             !mod_pkg("bb.test.semhost.eng", "bb.test.interop@1", BB_SEMHOST_ENG_MOD, "{\"package_id\":\"runtime.semantic-ort\",\"purpose\":\"runtime\"}") &&
             !imp("runtime.semantic-ort", "1.32.0") && !imp(pkg, "1.0.0") && !imp("bb.test.semhost.eng", "1.0.0");
        if (ok && (f = fopen(mf, "w"))) { fprintf(f, "%s\n", m1); fclose(f); } else ok = 0;
        rec("J00p", "prepare: packages built and imported (separate process)", ok, "manifest %s, packaging process peak WS %.1f MiB", m1, peak_ws_mib());
        free(sys); bbf_jobs_free(g_js); bbf_pkg_close(g_pm);
        printf("sem_svc_probe j3 prepare: %d PASS, %d FAIL\n", g_pass, g_fail);
        return g_fail ? 1 : 0;
    }
    (void)bdir; (void)mdir; (void)sysfile; (void)sn; (void)op; (void)ortp; sys = NULL;
    memset(m1, 0, sizeof m1);
    ok = (f = fopen(mf, "r")) != NULL && fscanf(f, "%64s", m1) == 1; if (f) fclose(f);
    if (!(g_js_out = fopen(outjs, "w"))) { printf("cannot write %s\n", outjs); return 1; }
    fputc('{', g_js_out);
    rec("J00", "measure process: packages prepared by a separate process (runtime.semantic-ort = bbss_ort + static-CRT ORT, NO VC++ package; FP32 model data package; engineering host module) found in the real PM root", ok,
        "model %s manifest %s, runtime library %s, unload_policy %s", pkg, m1, rtlib, g_policy);
    jstr("model_package", pkg); jstr("model_manifest_sha256", m1); jstr("unload_policy", g_policy);
    if (!ok || new_host(MODS, 1) || use("bb.test.semhost.eng", "bb.test.interop@1") != BBF_OK) { rec("J01", "engineering host module", 0, "not loaded"); fputs("\n}\n", g_js_out); fclose(g_js_out); return 1; }
    nap(500);
    w_h0 = ws_mib(); p_h0 = peak_ws_mib(); v_h0 = priv_mib();
    jnum("H0_ws_mib", w_h0); jnum("H0_peak_ws_mib", p_h0); jnum("H0_private_mib", v_h0);
    o = C("mem"); jnum("system_total_mib", num_after(o, "total_mib=")); jnum("system_available_mib_at_start", num_after(o, "available_mib="));
    o = C("state"); rec("J01", "R1 on-demand: host + component up, no model loaded, no model memory", strstr(o, "loaded=0") != NULL, "%s | H0 ws %.1f MiB, private %.1f MiB, peak %.1f MiB", o, w_h0, v_h0, p_h0);
    o = C("run model 8"); rec("J02", "F1 explicit model request with no model: error, no result object (no silent Rules)", starts(o, "E_UNAVAILABLE") && strstr(o, "result=none"), "%s", o);
    o = C("run auto 8"); rec("J03", "F3 AUTO (host-internal): Rules with a visible fallback reason", starts(o, "OK provider=rules") && !strstr(o, "fallback=-"), "%s", o);
    o = C("run rules 8"); rec("J04", "F2 explicit Rules: provider rules, no fallback reason", starts(o, "OK provider=rules") && strstr(o, "fallback=-"), "%s", o);
    snprintf(load, sizeof load, "%s 1.0.0 %s runtime.semantic-ort bbss_ort" SFX " %s 4", pkg, m1, rtlib);
    /* C() returns one static buffer: keep a copy of the load reply before asking for "state" (run 48616018911 printed the
     * state line in J05/J06/J09 details and in the E1/E2 JSON fields; verdicts were evaluated on the load reply) */
    { char rep[1200];
    snprintf(tmp, sizeof tmp, "loadc %s 2048 7168", load); snprintf(rep, sizeof rep, "%s", C(tmp));
    rec("J05", "C1 cancel before load: E_CANCELLED, nothing loaded", starts(rep, "E_CANCELLED") && strstr(C("state"), "loaded=0"), "%s", rep);
    snprintf(tmp, sizeof tmp, "load %s 1073741824 0", load); snprintf(rep, sizeof rep, "%s", C(tmp));
    rec("J06", "E2 load-time admission (forced: required available memory above this machine's): E_NOMEM before any byte read, Rules-capable", starts(rep, "E_NOMEM") && strstr(C("state"), "loaded=0"), "%s", rep);
    jstr("E2_refusal_message", rep);
    o = C("run model 8"); rec("J07", "F1 after a refusal: explicit model request still errors with no result", starts(o, "E_UNAVAILABLE") && strstr(o, "result=none"), "%s", o);
    o = C("run rules 8"); rec("J08", "after the refusal an explicit Rules request is served (provider rules)", starts(o, "OK provider=rules"), "%s", o);
    snprintf(tmp, sizeof tmp, "load %s 0 1073741824", load); snprintf(rep, sizeof rep, "%s", C(tmp));
    rec("J09", "E1 device suitability (forced: required total memory above this machine's): E_NOMEM", starts(rep, "E_NOMEM") && strstr(C("state"), "loaded=0"), "%s", rep);
    jstr("E1_refusal_message", rep); }
    w_pre = ws_mib(); v_pre = priv_mib();
    jnum("pre_load_ws_mib", w_pre); jnum("pre_load_private_mib", v_pre);
    snprintf(tmp, sizeof tmp, "load %s 2048 7168", load); o = C(tmp);
    rec("J10", "load with the product admission values (2048 MiB available, 7168 MiB total): FP32 loads through exact pin + leased static runtime", starts(o, "OK loaded"), "%s", o);
    jnum("L3_load_ms", num_after(o, "load_ms=")); jnum("L3_wall_ms", num_after(o, "wall_ms="));
    jnum("after_load_ws_mib", ws_mib()); jnum("after_load_peak_ws_mib", peak_ws_mib());
    o = C("run model 220"); rec("J11", "first 220-word analysis: model output (provider shenavasanj, fp32, every word model-scored)", starts(o, "OK provider=shenavasanj variant=fp32") && strstr(o, "model_scored=220"), "%s", o);
    p_post = peak_ws_mib();
    jnum("M1_model_attributable_peak_mib", p_post - w_pre); jnum("M1_process_peak_ws_mib", p_post);
    rec("M1", "model-attributable peak (process peak after load + first 220-word analysis - WS before load) <= 1700 MiB", p_post - w_pre <= 1700.0, "%.1f MiB (peak %.1f, before load %.1f)", p_post - w_pre, p_post, w_pre);
    for (k = 0; k < 9; k++) { o = C("run model 8"); l8[k] = num_after(o, "ms="); if (!starts(o, "OK provider=shenavasanj")) l8[k] = 1e9; }
    for (k = 0; k < 9; k++) { o = C("run model 220"); l220[k] = num_after(o, "ms="); if (!starts(o, "OK provider=shenavasanj")) l220[k] = 1e9; }
    { double a50 = pct(l8, 9, 0.5), a95 = pct(l8, 9, 0.95), b50 = pct(l220, 9, 0.5), b95 = pct(l220, 9, 0.95);
      jnum("L1_8w_p50_ms", a50); jnum("L1_8w_p95_ms", a95); jnum("L2_220w_p50_ms", b50); jnum("L2_220w_p95_ms", b95);
      rec("L1", "8-word analysis p50 < 100 ms (services route, 4 threads, warm, 9 runs)", a50 < 100.0, "p50 %.2f ms, p95 %.2f ms", a50, a95);
      rec("L2", "220-word analysis p50 < 2000 ms (same)", b50 < 2000.0, "p50 %.2f ms, p95 %.2f ms", b50, b95); }
    nap(1000); w_set = ws_mib();
    jnum("M2_loaded_increment_mib", w_set - w_pre); jnum("loaded_ws_mib", w_set); jnum("loaded_private_mib", priv_mib());
    rec("M2", "loaded steady state: WS increment after settle <= 800 MiB", w_set - w_pre <= 800.0, "%.1f MiB (ws %.1f, before load %.1f)", w_set - w_pre, w_set, w_pre);
    o = C("scores"); rec("J12", "Q2 input: fa001 model scores through the services route (compared with the path route by the workflow)", starts(o, "OK fp32"), "%s", o);
    jstr("Q2_services_fa001", o);
    o = C("par2 220"); rec("J13", "P2 two concurrent 220-word model analyses on one loaded session: both model output", starts(o, "OK"), "%s", o);
    jnum("P2_wall_ms", num_after(o, "wall_ms=")); jnum("P2_peak_ws_mib", peak_ws_mib());
    o = C("run model 2200 50");
    { double cl = num_after(o, "cancel_latency_ms="); jnum("C2_cancel_latency_ms", cl);
      rec("C2", "cancel 50 ms into a 2200-word analysis: E_CANCELLED, no result, within 1000 ms of the request", starts(o, "E_CANCELLED") && strstr(o, "result=none") && cl >= 0 && cl <= 1000.0, "%s", o); }
    o = C("run model 8"); rec("J14", "after cancellation the loaded model serves the next request", starts(o, "OK provider=shenavasanj"), "%s", o);
    o = C("cancelunload 2200 50 5000");
    rec("C3", "cancel-and-unload with an analysis in flight: OK, unloaded, analysis cancelled", starts(o, "OK") && strstr(o, "loaded=0") && strstr(o, "E_CANCELLED"), "%s", o);
    jnum("C3_unload_ms", num_after(o, "unload_ms="));
    snprintf(tmp, sizeof tmp, "load %s 2048 7168", load); o = C(tmp);
    t0 = now_ms(); o = C("unload"); unl = now_ms() - t0;
    jnum("L4_unload_ms", unl); rec("L4", "unload (session + runtime lease) <= 2000 ms", !strcmp(o, "OK") && unl <= 2000.0, "%s in %.1f ms", o, unl);
    nap(1000); v_un = priv_mib(); jnum("M5_private_after_unload_mib", v_un); jnum("ws_after_unload_mib", ws_mib());
    rec("M5", "release: private bytes after unload <= private before first load + 64 MiB", v_un <= v_pre + 64.0, "%.1f MiB after unload vs %.1f before load (+%.1f)", v_un, v_pre, v_un - v_pre);
    { double first = 0, c10 = 0, c20 = 0, mx = 0; int okc = 1;
      for (i = 0; i < 20 && okc; i++) {
          double pv;
          snprintf(tmp, sizeof tmp, "load %s 2048 7168", load); okc = starts(C(tmp), "OK loaded");
          if (okc) okc = starts(C("run model 8"), "OK provider=shenavasanj");
          if (okc) okc = !strcmp(C("unload"), "OK");
          pv = priv_mib(); if (pv > mx) mx = pv; if (i == 0) first = pv; if (i == 9) c10 = pv; if (i == 19) c20 = pv;
          printf("R2 cycle %d private_after_unload %.1f MiB ws %.1f MiB\n", i + 1, pv, ws_mib());
      }
      jnum("R2_cycle1_private_mib", first); jnum("R2_cycle10_private_mib", c10); jnum("R2_cycle20_private_mib", c20); jnum("R2_max_private_mib", mx);
      rec("R2", "bounded retention: 20 FP32 load/analyse/unload cycles, every call OK, private growth cycle 10 -> 20 < 8 MiB", okc && i == 20 && (c20 - c10) < 8.0,
          "policy %s, %d cycles: cycle 1 %.1f, cycle 10 %.1f, cycle 20 %.1f, max %.1f MiB (growth %.1f)", g_policy, i, first, c10, c20, mx, c20 - c10); }
    peak_all = peak_ws_mib(); jnum("M3_full_process_peak_ws_mib", peak_all);
    rec("M3", "full host-process peak over the whole sequence (incl. two concurrent analyses) <= 1900 MiB", peak_all <= 1900.0, "%.1f MiB", peak_all);
    jnum("M4_combined_mib", peak_all + 50 + 128);
    rec("M4", "combined machine budget M3 + 50 MiB UI + 128 MiB concurrent ASR <= 2100 MiB (arithmetic)", peak_all + 178.0 <= 2100.0, "%.1f MiB", peak_all + 178.0);
    { char *dj = bbf_host_diag_json(g_h); printf("J3 host diag (runtime ownership): %.1500s\n", dj ? dj : "(none)"); bbf_free(dj); }
    drop("bb.test.semhost.eng");
    bbf_host_free(g_h); bbf_jobs_free(g_js); bbf_pkg_close(g_pm); free(sys);
    jnum("pass", g_pass); jnum("fail", g_fail); fputs("\n}\n", g_js_out); fclose(g_js_out);
    printf("sem_svc_probe j3: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

/* PH06-SEM-INT06 (owner decision D4 = PIN, D4_PIN_DECISION.md section 4). The runtime package id
 * runtime.semantic-ort is accepted by the engineering component only as the exact identity 1.32.0-bb.2, manifest
 * 83129ba3... (TEST key test-j-semantic-runtime; PH06-SEM-INT07 corrected identity of the same two DLLs); product builds
 * still refuse the route.
 *   pinfixture      a validly signed fixture runtime.semantic-ort 1.32.0-bb.2 carrying other DLL bytes (the fake
 *                   plugin) is refused by the pin (E_INCOMPATIBLE) before any runtime symbol is used (any platform)
 *   pin DIST_DIR [OLD_DIR]  the EXACT pinned distribution package 1.32.0-bb.2 recovered from Draft Release 479658993
 *                   (flat DIST_DIR with the zip, manifest and signature; OLD_DIR: the superseded 1.32.0-bb.1 from 479430840,
 *                   which must be refused) through the REAL package manager: refused without its TEST key,
 *                   tampered manifest / archive refused, then imported, installed bytes = the pinned digests, verify OK,
 *                   and the engineering component passes the D4 pin with it (the fake test model then fails in the real
 *                   runtime, never at the pin); product component refuses. Windows x64 only. No weights anywhere. */
#define PIN_ID "runtime.semantic-ort"
#define PIN_VER "1.32.0-bb.2"   /* PH06-SEM-INT07 (owner O-1): corrected identity, draft release 479658993 */
#define OLD_VER "1.32.0-bb.1"   /* superseded: inner runtime_id != package id, refused by the package manager */
#define PIN_MSHA "83129ba3db8b24d248f6c3e23fd237bcd72dd2e66608c139624b891e1fec630d"
#define PIN_ORT "67beeb1e504c8b2ea42d5cefd60ef01d0bc3080dd9e6fac72f39e4f653d1b11e"
#define PIN_PLUGIN "2b90e559ed365f4208394a9d24496bcfd35d42bc9ec6ad039713fb0be6fe1b00"
#define PIN_KEY_ID "test-j-semantic-runtime"
#define PIN_KEY_PUB "7b9eb51f1a40781728ccb5e606bec1b11b4af0dba7acaf25e13ac2a70142a5c2"
static int imp_from(const char *dir, const char *id, const char *ver, char *msg, size_t cap) {
    bbf_error e; int r; memset(&e, 0, sizeof e); r = bbf_pkg_import(g_pm, dir, id, ver, NULL, &e);
    snprintf(msg, cap, "%s %s", bbf_status_name(r), e.message); return r;
}
static int copy_flip(const char *src_dir, const char *dst_dir, const char *flip_name, long flip_from_end) {
    static const char *N[3] = { PIN_ID "-" PIN_VER ".zip", PIN_ID "-" PIN_VER ".manifest.json", PIN_ID "-" PIN_VER ".manifest.json.sig" };
    char a[1200], b[1200]; size_t n; char *d; int i;
    bbf_mkdirs(dst_dir);
    for (i = 0; i < 3; i++) {
        snprintf(a, sizeof a, "%s/%s", src_dir, N[i]); snprintf(b, sizeof b, "%s/%s", dst_dir, N[i]);
        if (!(d = fx_read(a, &n))) { printf("cannot read %s\n", a); return 1; }
        if (!strcmp(N[i], flip_name) && n > (size_t)flip_from_end) d[n - (size_t)flip_from_end] ^= 1;
        fx_write(b, d, n); free(d);
    }
    return 0;
}
static int run_pinfixture(void) {
    static const char *const MODS[] = { "bb.test.semhost", "bb.test.semhost.prod" };
    const char *plug[2] = { BB_SEM_FAKE_PLUGIN, BB_SEM_FAKE_PLUGIN }; char m1[65], cmd[700]; const char *o;
    if (setup("semsvc-pinfx")) return 1;
    env_set("BBSS_FAKE_ABI", "3");
    rec("F00", "fixture runtime.semantic-ort " PIN_VER " (fake bytes, validly test-signed), fake model and host modules imported",
        !rt_pkg(PIN_ID, PIN_VER, plug, 1, NULL, SYSIMP) &&
        !model_pkg("bb.semantic.model.fake", "1.0.0", BB_SEM_FIXTURES "/fake_model", "fake_int8.onnx", NULL, m1) &&
        !mod_pkg("bb.test.semhost", "bb.test.interop@1", BB_SEMHOST_MOD, "{\"package_id\":\"" PIN_ID "\",\"purpose\":\"runtime\"}") &&
        !mod_pkg("bb.test.semhost.prod", "bb.test.interop@1", BB_SEMHOST_PROD_MOD, "{\"package_id\":\"" PIN_ID "\",\"purpose\":\"runtime\"}") &&
        !imp(PIN_ID, PIN_VER) && !imp("bb.semantic.model.fake", "1.0.0") && !imp("bb.test.semhost", "1.0.0") && !imp("bb.test.semhost.prod", "1.0.0"),
        "model manifest %s", m1);
    (void)plug[1];
    if (new_host(MODS, 1)) { rec("F00h", "host", 0, "no host"); return 1; }
    rec("F01", "engineering host module loads", use("bb.test.semhost", "bb.test.interop@1") == BBF_OK, "loaded");
    snprintf(cmd, sizeof cmd, "load bb.semantic.model.fake 1.0.0 %s " PIN_ID " bbss_fake" SFX " bbss_fake" SFX " 1", m1);
    o = C(cmd);
    rec("F02", "D4 pin: runtime.semantic-ort " PIN_VER " whose manifest is not the pinned 83129ba3 (other DLL bytes) is refused before any runtime symbol (E_INCOMPATIBLE)",
        starts(o, "E_INCOMPATIBLE") && strstr(o, "D4-pinned"), "%s", o);
    o = C("analyze سلام,دنیا"); rec("F03", "after the refusal the component stays Rules-capable", starts(o, "OK rules"), "%s", o);
    drop("bb.test.semhost"); bbf_host_free(g_h);
    if (new_host(MODS + 1, 1)) { rec("F04h", "host", 0, "no host"); return 1; }
    rec("F04", "product build of the component in a host module", use("bb.test.semhost.prod", "bb.test.interop@1") == BBF_OK, "loaded");
    { char ca[800]; snprintf(ca, sizeof ca, "%s 2048 7168", cmd); o = C(ca);
      rec("F05", "product build refuses the model route with explicit admission (E_UNAVAILABLE); Rules only", starts(o, "E_UNAVAILABLE"), "%s", o); }
    drop("bb.test.semhost.prod");
    bbf_host_free(g_h); bbf_jobs_free(g_js); bbf_pkg_close(g_pm);
    printf("sem_svc_probe pinfixture: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
static int run_pin(const char *dist, const char *old) {
    static const char *const MODS[] = { "bb.test.semhost", "bb.test.semhost.prod" };
    char m1[65], cmd[700], msg[700], t1[900], t2[900], ver[64] = "", idir[1200] = "", p[1400], h1[65] = "", h2[65] = ""; const char *o; bbf_error e; int r;
    if (setup("semsvc-pin")) return 1;
    rec("P00", "fixture model + host modules (test key test-semsvc) built and imported",
        !model_pkg("bb.semantic.model.fake", "1.0.0", BB_SEM_FIXTURES "/fake_model", "fake_int8.onnx", NULL, m1) &&
        !mod_pkg("bb.test.semhost", "bb.test.interop@1", BB_SEMHOST_MOD, "{\"package_id\":\"" PIN_ID "\",\"purpose\":\"runtime\"}") &&
        !mod_pkg("bb.test.semhost.prod", "bb.test.interop@1", BB_SEMHOST_PROD_MOD, "{\"package_id\":\"" PIN_ID "\",\"purpose\":\"runtime\"}") &&
        !imp("bb.semantic.model.fake", "1.0.0") && !imp("bb.test.semhost", "1.0.0") && !imp("bb.test.semhost.prod", "1.0.0"), "model manifest %s", m1);
    r = imp_from(dist, PIN_ID, PIN_VER, msg, sizeof msg);
    rec("P01", "real package manager refuses the exact package while its TEST signing key is not trusted", r != BBF_OK, "%s", msg);
    memset(&e, 0, sizeof e);
    rec("P02", "TEST key " PIN_KEY_ID " (public seed) added to this test-trust manager for native packages",
        bbf_pkg_trust_add(g_pm, PIN_KEY_ID, PIN_KEY_PUB, "native", &e) == BBF_OK, "%s", e.message);
    snprintf(t1, sizeof t1, "%s/tam_manifest", g_base); snprintf(t2, sizeof t2, "%s/tam_archive", g_base);
    copy_flip(dist, t1, PIN_ID "-" PIN_VER ".manifest.json", 40); copy_flip(dist, t2, PIN_ID "-" PIN_VER ".zip", 200);
    if (old) { r = imp_from(old, PIN_ID, OLD_VER, msg, sizeof msg);
      rec("P02b", "superseded runtime.semantic-ort 1.32.0-bb.1 (accepted bytes, inner runtime_id != package id) refused by the unchanged package-manager validation", r != BBF_OK && strstr(msg, "runtime_id differs"), "%s", msg); }
    r = imp_from(t1, PIN_ID, PIN_VER, msg, sizeof msg); rec("P03", "one flipped manifest byte: signature refused, nothing installed", r != BBF_OK, "%s", msg);
    r = imp_from(t2, PIN_ID, PIN_VER, msg, sizeof msg); rec("P04", "one flipped archive byte: archive digest refused, nothing installed", r != BBF_OK, "%s", msg);
    r = imp_from(dist, PIN_ID, PIN_VER, msg, sizeof msg);
    rec("P05", "REAL package-manager import of the exact pinned runtime.semantic-ort " PIN_VER " (TEST signature, manifest, archive, runtime manifest and every file verified)", r == BBF_OK, "%s", msg);
    rec("P06", "installed and active as exactly " PIN_VER, bbf_pkg_active(g_pm, PIN_ID, ver, sizeof ver, idir, sizeof idir) == 1 && !strcmp(ver, PIN_VER), "version '%s' dir %s", ver, idir);
    snprintf(p, sizeof p, "%s/bin/bbss_ort.dll", idir); bbf_sha256_file(p, h1, NULL);
    snprintf(p, sizeof p, "%s/bin/bb_onnxruntime_mt.dll", idir); bbf_sha256_file(p, h2, NULL);
    rec("P07", "installed bytes are the D4-pinned identities (plugin 2b90e559..., runtime 67beeb1e...)", !strcmp(h1, PIN_PLUGIN) && !strcmp(h2, PIN_ORT), "plugin %s runtime %s", h1, h2);
    memset(&e, 0, sizeof e); r = bbf_pkg_verify(g_pm, PIN_ID, &e);
    rec("P08", "package manager re-verification of the installed package", r == BBF_OK, "%s %s", bbf_status_name(r), e.message);
    if (new_host(MODS, 1)) { rec("P09h", "host", 0, "no host"); return 1; }
    rec("P09", "engineering host module loads through the real trust gate", use("bb.test.semhost", "bb.test.interop@1") == BBF_OK, "loaded");
    snprintf(cmd, sizeof cmd, "load bb.semantic.model.fake 1.0.0 %s " PIN_ID " bbss_ort.dll bb_onnxruntime_mt.dll 1", m1);
    o = C(cmd);
    rec("P10", "real host-services runtime acquisition (trust gate lease) + symbol resolution (bbss_abi_version=3, bbss_open3/run/close in bbss_ort.dll, OrtGetApiBase in bb_onnxruntime_mt.dll) past the D4 pin; the 112 B fake TEST model is then rejected by the real ONNX Runtime (E_INFERENCE) - NOT FP32 inference acceptance",
        starts(o, "E_INFERENCE") && strstr(o, "runtime could not open the model") && !strstr(o, "D4"), "%s", o);
    o = C("analyze سلام,دنیا"); rec("P11", "Rules unaffected", starts(o, "OK rules"), "%s", o);
    drop("bb.test.semhost"); bbf_host_free(g_h);
    if (new_host(MODS + 1, 1)) { rec("P12h", "host", 0, "no host"); return 1; }
    rec("P12", "product build of the component in a host module", use("bb.test.semhost.prod", "bb.test.interop@1") == BBF_OK, "loaded");
    { char ca[800]; snprintf(ca, sizeof ca, "%s 2048 7168", cmd); o = C(ca);
      rec("P13", "product build refuses the D4-pinned runtime package even with valid pins and explicit admission (E_UNAVAILABLE)", starts(o, "E_UNAVAILABLE"), "%s", o); }
    o = C("analyze سلام,دنیا"); rec("P14", "product build: Rules only", starts(o, "OK rules"), "%s", o);
    drop("bb.test.semhost.prod");
    bbf_host_free(g_h); bbf_jobs_free(g_js); bbf_pkg_close(g_pm);
    printf("sem_svc_probe pin: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

int main(int argc, char **argv) {
    { const char *pol = getenv("SEM_SVC_POLICY"); if (pol && (!strcmp(pol, "process") || !strcmp(pol, "lease"))) g_policy = pol; }
    if (argc >= 2 && !strcmp(argv[1], "fake")) return run_fake();
    if (argc >= 2 && !strcmp(argv[1], "pinfixture")) return run_pinfixture();
    if (argc >= 3 && !strcmp(argv[1], "pin")) return run_pin(argv[2], argc > 3 ? argv[3] : NULL);
#ifdef BB_SEMHOST_ENG_MOD
    if (argc >= 7 && !strcmp(argv[1], "j3")) return run_j3(argv[2], argv[3], argv[4], argv[5], argv[6]);
    if (argc >= 5 && !strcmp(argv[1], "ort")) return run_ort(argv[2], argv[3], argv[4], argc > 5 ? argv[5] : "int8", argc > 6 ? argv[6] : "onnxruntime.dll");
#endif
    fprintf(stderr, "usage: sem_svc_probe fake | pinfixture | pin DIST_DIR [OLD_DIR] | ort MODEL_DIR BUNDLE_DIR SYSIMPORTS_JSON [VARIANT]\n");
    return 2;
}
