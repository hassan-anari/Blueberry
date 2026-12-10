/* PH03-E03 independent N-12 acceptance (QA-owned): the REAL host (src/core/bbf_host.c), the REAL product gate adapter
 * (src/app/bbf_pkg_gate.c), the REAL package manager (test-trust build: fixture keys only) and REAL module DLLs.
 * Focus: races between package verification, module loading, package/dependency changes and capability acquisition.
 *
 *   N12-A  binary swapped between the gate's verification and LoadLibrary (TOCTOU)
 *   N12-B  package changed by a worker thread while the host is LOADING (after verification, before READY):
 *          a new version activated / the loaded version removed
 *   N12-C  stress: main thread load/require/unload against a worker thread import/rollback/remove/verify loop
 *   N12-D  BUSY propagation on the main thread, retry after release, state never "not installed"
 *   N12-E  legacy public API used by a v1-size gate (outside the product composition): engine loads unverified
 *   N12-F  verification hooks present but the entry flag withheld by a wrapping gate
 *   N12-G  unverified / tampered / historical package never activates
 * Markers: qa_n12_toctou= qa_n12_loading_window= qa_n12_stress= qa_n12_busy= qa_n12_legacy= */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "qa_e03_common.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_platform.h"
#include <stdlib.h>
#include <string.h>

#define ID "bb.test.echo"
static fx_key g_key;
static char g_base[700];

static const char *const PROVIDES =
    "[{\"id\":\"echo@1\",\"table_abi\":1,\"table_min_size\":24,\"features\":[\"cancel\"],\"operations\":[\"echo\"]},"
    "{\"id\":\"bb.test.work@1\",\"table_abi\":1,\"table_min_size\":32,\"features\":[],\"operations\":[\"set_busy\",\"set_cooperative\",\"cancel_calls\"]}]";
typedef struct echo_v1 { uint32_t abi, size; char *(*echo)(bbf_module_inst *m, const char *s); void (*free_mem)(void *p); } echo_v1;

static const char *base_name(const char *p) {
    const char *b = p, *q;
    for (q = p; *q; q++) if (*q == '/' || *q == '\\') b = q + 1;
    return b;
}

static void add_pkg(const char *repo, const char *ver, const char *dll_path) {
    char em[2048], extra[1024], ename[300], s[65];
    size_t n = 0;
    char *bin = fx_read(dll_path, &n);
    fx_entry f[2];
    QA_CHECK(bin && n);
    fx_engine_manifest(em, sizeof em, ID, ver, PROVIDES, "[]");
    snprintf(ename, sizeof ename, "bin/%s", base_name(dll_path));
    f[0].name = ename; f[0].data = bin; f[0].len = n;
    f[1].name = "engine.manifest.json"; f[1].data = em; f[1].len = strlen(em);
    snprintf(extra, sizeof extra, "\"module_abi\":1,\"entry\":\"%s\",\"capabilities\":[\"echo@1\",\"bb.test.work@1\"],", ename);
    fx_package(repo, &g_key, ID, ver, "native_module", extra, f, 2, s);
    free(bin);
}

static bbf_pkgmgr *mk_root(const char *tag, const char *dll, const char *const *vers, int nv, char *root, size_t cap) {
    char repo[900];
    bbf_error e;
    bbf_pkgmgr *pm;
    int i;
    snprintf(root, cap, "%s/%s", g_base, tag);
    snprintf(repo, sizeof repo, "%s/repo", root);
    bbf_rmtree(root);
    bbf_mkdirs(repo);
    for (i = 0; i < nv; i++) add_pkg(repo, vers[i], dll);
    pm = fx_open(root, &e);
    QA_CHECK(pm != NULL);
    if (!pm) return NULL;
    bbf_pkg_trust_add(pm, g_key.id, g_key.pub, "native", &e);
    QA_CHECK(bbf_pkg_import(pm, repo, ID, vers[0], NULL, &e) == BBF_OK);
    return pm;
}

static int import_ver(bbf_pkgmgr *pm, const char *root, const char *ver) {
    char repo[900];
    bbf_error e;
    snprintf(repo, sizeof repo, "%s/repo", root);
    return bbf_pkg_import(pm, repo, ID, ver, NULL, &e);
}

static bbf_jobs *g_js;
static bbf_host *mk_host(const bbf_trust_gate *g) {
    bbf_host_config hc;
    bbf_error e;
    bbf_host *h;
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1);
    hc.jobs = g_js; hc.trust = g; hc.locale = "en";
    h = bbf_host_new(&hc, &e);
    QA_CHECK(h != NULL);
    if (h) QA_CHECK(bbf_host_declare(h, ID, ID, NULL) == BBF_OK);
    return h;
}
static int hload(bbf_host *h, char *msg, size_t cap) {
    bbf_error e;
    int r;
    memset(&e, 0, sizeof e);
    r = bbf_host_load(h, ID, &e);
    if (msg) bbf_strlcpy(msg, e.message, cap);
    return r;
}
static int is_loaded_cb(void *u, const char *id) { return bbf_host_is_loaded((bbf_host *)u, id); }
static int echo_ok(bbf_host *h) {
    bbf_module_inst *inst = NULL;
    bbf_error e;
    const echo_v1 *ec = (const echo_v1 *)bbf_host_require(h, "echo@1", &inst, &e);
    char *s;
    int ok;
    if (!ec || !inst || ec->size < sizeof *ec || !ec->echo) return 0;
    s = ec->echo(inst, "qa");
    ok = s && !strcmp(s, "echo:qa");
    if (s) ec->free_mem(s);
    return ok;
}

/* ------------------------------------------------------------------ wrapping gate (delegates to the real adapter) */
typedef struct wrap {
    bbf_trust_gate real;
    int mode;                     /* 1 swap the binary after verification; 2 act in the LOADING window; 3 drop entry flag */
    const char *swap_src;
    char verified_path[1024];
    void (*window_fn)(struct wrap *w);
    int window_rc, window_done;
    bbf_pkgmgr *pm;
    const char *root;
} wrap;
static int w_entry(void *u, const char *id, char *dll, size_t cap, uint32_t *flags, bbf_error *err) {
    wrap *w = (wrap *)u;
    int r = w->real.verify_native_entry_ex(w->real.user, id, dll, cap, flags, err);
    if (r == BBF_OK) bbf_strlcpy(w->verified_path, dll, sizeof w->verified_path);
    if (r == BBF_OK && w->mode == 1 && w->swap_src) qa_copy(w->swap_src, dll);   /* after the hash check, before LoadLibrary */
    if (r == BBF_OK && w->mode == 3 && flags) *flags = 0;
    return r;
}
static int w_desc(void *u, const char *id, const bbf_module_desc *d, bbf_error *err) { wrap *w = (wrap *)u; return w->real.verify_descriptor(w->real.user, id, d, err); }
static int w_table(void *u, const char *id, const char *cap, const void *t, bbf_error *err) {
    wrap *w = (wrap *)u;
    int r = w->real.verify_table(w->real.user, id, cap, t, err);
    /* the last verification step of a load: everything verified, module not READY yet (state LOADING) */
    if (r == BBF_OK && w->mode == 2 && w->window_fn && !w->window_done && !strcmp(cap, "bb.test.work@1")) { w->window_done = 1; w->window_fn(w); }
    return r;
}
static int w_state(void *u, const char *id, char *v, size_t vc) { wrap *w = (wrap *)u; return w->real.package_state(w->real.user, id, v, vc); }
static void wrap_init(wrap *w, bbf_pkgmgr *pm, bbf_trust_gate *out) {
    bbf_error e;
    memset(w, 0, sizeof *w);
    QA_CHECK(bbf_pkg_trust_gate(pm, &w->real, &e) == BBF_OK);
    w->pm = pm;
    *out = w->real;
    out->user = w;
    out->verify_native_entry_ex = w_entry;
    out->verify_descriptor = w_desc;
    out->verify_table = w_table;
    out->package_state = w_state;
}

/* ------------------------------------------------------------------ N12-A: TOCTOU */
static void t_toctou(void) {
    static const char *const V[] = { "1.0.0" };
    char root[800], msg[512], hs[65], hl[65];
    bbf_pkgmgr *pm = mk_root("toctou", BB_TEST_MODULE_PATH, V, 1, root, sizeof root);
    bbf_trust_gate g;
    wrap w;
    bbf_host *h;
    int r;
    bbf_error e;
    if (!pm) return;
    bbf_pkg_set_loaded_query(pm, NULL, NULL);
    wrap_init(&w, pm, &g);
    w.mode = 1;
    w.swap_src = BB_TEST_MODULE_SWAP;   /* a different binary (another build of the module) with an identical descriptor */
    h = mk_host(&g);
    if (!h) { bbf_pkg_close(pm); return; }
    bbf_pkg_set_loaded_query(pm, is_loaded_cb, h);
    r = hload(h, msg, sizeof msg);
    qa_sha(BB_TEST_MODULE_PATH, hs);
    qa_sha(w.verified_path, hl);
    printf("N12-A load=%s msg=\"%s\" signed=%.12s loaded_file=%.12s\n", bbf_status_name(r), msg, hs, hl);
    QA_CHECK(strcmp(hs, hl) != 0);                         /* the file the host loaded is not the signed binary */
    /* correct behaviour: the host never runs bytes the package manager did not verify */
    QA_KNOWN("QA-N12-1 (unsigned binary loaded: verification and LoadLibrary are not bound to the same file)", r != BBF_OK);
    if (r == BBF_OK) QA_CHECK(bbf_host_unload(h, ID, 2000, &e) == BBF_OK);
    /* the package manager itself detects the tampering afterwards (what it would have said at load time) */
    QA_CHECK(bbf_pkg_verify(pm, ID, &e) != BBF_OK);
    printf("qa_n12_toctou=checked load=%s\n", bbf_status_name(r));
    bbf_host_free(h);
    bbf_pkg_set_loaded_query(pm, NULL, NULL);
    bbf_pkg_close(pm);
}

/* ------------------------------------------------------------------ N12-B: the LOADING window */
typedef struct job { wrap *w; int which; int rc; char msg[256]; } job;
static void job_thread(void *p) {
    job *j = (job *)p;
    char imp[256] = "";
    bbf_error e;
    memset(&e, 0, sizeof e);
    if (j->which == 1) j->rc = bbf_pkg_rollback(j->w->pm, ID, &e);                                 /* switch the active version */
    else j->rc = bbf_pkg_remove(j->w->pm, ID, "1.0.0", 0, imp, sizeof imp, &e);                    /* remove the loading version */
    bbf_strlcpy(j->msg, e.message, sizeof j->msg);
}
static void run_window(wrap *w, int which) {
    job j;
    bbf_thread *t;
    memset(&j, 0, sizeof j);
    j.w = w; j.which = which; j.rc = -1;
    t = bbf_thread_start(job_thread, &j);   /* a UI/host job thread completes its package operation in the window */
    bbf_thread_join(t);
    w->window_rc = j.rc;
    if (j.rc != BBF_OK) printf("N12-B window op refused: %s\n", j.msg);
}
static void window_rollback(wrap *w) { run_window(w, 1); }
static void window_remove(wrap *w) { run_window(w, 2); }

static void t_loading_window(void) {
    static const char *const V1[] = { "1.0.0", "1.0.1" };   /* after setup: 1.0.0 active, 1.0.1 retained as previous */
    static const char *const V2[] = { "1.0.0" };
    char root[800], msg[512], act[64] = "", dir[1024], imp[256];
    int pass;
    for (pass = 1; pass <= 2; pass++) {
        bbf_pkgmgr *pm = pass == 1 ? mk_root("window-rollback", BB_TEST_MODULE_PATH, V1, 2, root, sizeof root)
                                   : mk_root("window-remove", BB_TEST_MODULE_PATH, V2, 1, root, sizeof root);
        bbf_trust_gate g;
        wrap w;
        bbf_host *h;
        bbf_mod_info mi;
        bbf_error e;
        int r, a;
        if (!pm) continue;
        if (pass == 1) { QA_CHECK(import_ver(pm, root, "1.0.1") == BBF_OK); QA_CHECK(bbf_pkg_rollback(pm, ID, &e) == BBF_OK);
            QA_CHECK(bbf_pkg_active_ex(pm, ID, act, sizeof act, dir, sizeof dir, &e) == 1 && !strcmp(act, "1.0.0")); }
        wrap_init(&w, pm, &g);
        w.root = root;
        w.mode = 2;
        w.window_fn = pass == 1 ? window_rollback : window_remove;
        h = mk_host(&g);
        if (!h) { bbf_pkg_close(pm); continue; }
        bbf_pkg_set_loaded_query(pm, is_loaded_cb, h);       /* as the product composition wires it */
        /* control: the same operation is refused while the module is READY (pm: "never while in use") */
        w.window_done = 1;
        QA_CHECK(hload(h, msg, sizeof msg) == BBF_OK);
        if (pass == 1) QA_CHECK(bbf_pkg_rollback(pm, ID, &e) == BBF_E_BUSY);
        else QA_CHECK(bbf_pkg_remove(pm, ID, "1.0.0", 0, imp, sizeof imp, &e) == BBF_E_BUSY);
        QA_CHECK(bbf_host_unload(h, ID, 2000, &e) == BBF_OK);
        /* the race: the same operation, completed by a worker thread after verification and before READY */
        w.window_done = 0;
        r = hload(h, msg, sizeof msg);
        a = bbf_pkg_active_ex(pm, ID, act, sizeof act, dir, sizeof dir, &e);
        BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
        bbf_host_info_by_id(h, ID, &mi);
        printf("N12-B pass=%d op=%s op_rc=%s load=%s msg=\"%s\" loaded=%d loaded_version=%s active=%d active_version=%s\n", pass,
               pass == 1 ? "rollback" : "remove-1.0.0", bbf_status_name(w.window_rc), bbf_status_name(r), msg,
               bbf_host_is_loaded(h, ID), mi.version, a, act);
        QA_CHECK(w.window_done == 1);
        /* correct: the package operation is refused while the module is being loaded (as while it is READY), or the load
         * fails; never a module that becomes READY after its version stopped being the active, installed one. (Windows:
         * the remove reports BUSY "removal stays committed" because the mapped DLL cannot be deleted - the registry
         * change is committed all the same, so the state is judged, not the return code.) */
        QA_KNOWN(pass == 1 ? "QA-N12-2 (rollback completes while the module is LOADING)"
                           : "QA-N12-2 (the loading version is removed while the module is LOADING)",
                 !(r == BBF_OK && bbf_host_is_loaded(h, ID) && (a != 1 || strcmp(act, mi.version) != 0)));
        if (r == BBF_OK && bbf_host_is_loaded(h, ID)) {
            printf("N12-B pass=%d READY module %s while the active version is \"%s\" (active=%d)\n", pass, mi.version, act, a);
            bbf_host_unload(h, ID, 2000, &e);
        }
        bbf_host_free(h);
        bbf_pkg_set_loaded_query(pm, NULL, NULL);
        bbf_pkg_close(pm);
    }
    printf("qa_n12_loading_window=checked\n");
}

/* ------------------------------------------------------------------ N12-C: stress */
typedef struct stress { bbf_pkgmgr *pm; const char *root; volatile int stop; int ops, ok, busy, refused, other; } stress;
static void stress_thread(void *p) {
    stress *s = (stress *)p;
    int i = 0;
    while (!s->stop) {
        bbf_error e;
        char imp[256];
        int r;
        switch (i++ % 4) {
        case 0: r = import_ver(s->pm, s->root, "1.0.1"); break;
        case 1: r = bbf_pkg_rollback(s->pm, ID, &e); break;
        case 2: r = bbf_pkg_remove(s->pm, ID, "1.0.1", 0, imp, sizeof imp, &e); break;
        default: r = import_ver(s->pm, s->root, "1.0.0"); break;
        }
        s->ops++;
        if (r == BBF_OK) s->ok++; else if (r == BBF_E_BUSY) s->busy++; else s->refused++;
        bbf_sleep_ms(1);
    }
}
static void t_stress(void) {
    static const char *const V[] = { "1.0.0", "1.0.1" };
    char root[800], msg[512], act[64], dir[1024];
    bbf_pkgmgr *pm = mk_root("stress", BB_TEST_MODULE_PATH, V, 2, root, sizeof root);
    bbf_trust_gate g;
    bbf_host *h;
    bbf_thread *t;
    stress s;
    bbf_error e;
    int i, ok = 0, busy = 0, refused = 0, bad = 0, mism = 0;
    if (!pm) return;
    QA_CHECK(bbf_pkg_trust_gate(pm, &g, &e) == BBF_OK);
    h = mk_host(&g);
    if (!h) { bbf_pkg_close(pm); return; }
    bbf_pkg_set_loaded_query(pm, is_loaded_cb, h);
    memset(&s, 0, sizeof s);
    s.pm = pm; s.root = root;
    t = bbf_thread_start(stress_thread, &s);
    {
    double until = bbf_now() + 4.0;
    for (i = 0; bbf_now() < until; i++) {
        int r;
        bbf_sleep_ms(2);
        bbf_host_refresh(h);
        r = hload(h, msg, sizeof msg);
        if (r == BBF_OK) {
            bbf_mod_info mi;
            ok++;
            if (!echo_ok(h)) bad++;
            BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
            bbf_host_info_by_id(h, ID, &mi);
            if (strcmp(mi.version, "1.0.0") != 0) bad++;                 /* only 1.0.0's descriptor is ever valid */
            if (bbf_pkg_active_ex(pm, ID, act, sizeof act, dir, sizeof dir, &e) == 1 && strcmp(act, mi.version) != 0) mism++;
            bbf_host_unload(h, ID, 2000, &e);
        } else if (r == BBF_E_BUSY) busy++;
        else refused++;
    }
    }
    s.stop = 1;
    bbf_thread_join(t);
    printf("N12-C host: ok=%d busy=%d refused=%d bad=%d ready_while_other_active=%d | pkg: ops=%d ok=%d busy=%d refused=%d\n",
           ok, busy, refused, bad, mism, s.ops, s.ok, s.busy, s.refused);
    /* G-5 (QA01 GUARD_AMENDMENTS, PH03-INT03): the unchanged criteria reported as two named checks */
    printf("N12-C-safety bad=%d %s\n", bad, bad == 0 ? "PASS" : "FAIL");
    printf("N12-C-liveness host_ok=%d pkg_ops=%d %s\n", ok, s.ops, ok > 0 && s.ops > 0 ? "PASS" : "FAIL");
    QA_CHECK(bad == 0);
    QA_CHECK(ok > 0 && s.ops > 0);
    /* end state consistent: every installed version verifies, the module loads again when 1.0.0 is active */
    {
        char *l = bbf_pkg_list_json(pm, &e);
        QA_CHECK(l != NULL && !strstr(l, "\"broken\""));
        if (l && strstr(l, "\"broken\"")) printf("N12-C list after stress: %s\n", l);
        bbf_free(l);
    }
    for (i = 0; i < 3 && (bbf_pkg_active_ex(pm, ID, act, sizeof act, dir, sizeof dir, &e) != 1 || strcmp(act, "1.0.0")); i++)
        if (bbf_pkg_rollback(pm, ID, &e) != BBF_OK) import_ver(pm, root, "1.0.0");
    bbf_host_refresh(h);
    QA_CHECK(hload(h, msg, sizeof msg) == BBF_OK && echo_ok(h));
    bbf_host_unload(h, ID, 2000, &e);
    printf("qa_n12_stress=checked ready_while_other_active=%d\n", mism);
    bbf_host_free(h);
    bbf_pkg_set_loaded_query(pm, NULL, NULL);
    bbf_pkg_close(pm);
}

/* ------------------------------------------------------------------ N12-D: BUSY propagation */
typedef struct hold { bbf_pkgmgr *pm; volatile int release, held; } hold;
static void hold_thread(void *p) { hold *a = (hold *)p; bbf_pkg__test_hold_owner(a->pm, &a->release, &a->held); }
static void t_busy(void) {
    static const char *const V[] = { "1.0.0" };
    char root[800], msg[512], v[64];
    bbf_pkgmgr *pm = mk_root("busy", BB_TEST_MODULE_PATH, V, 1, root, sizeof root);
    bbf_trust_gate g;
    bbf_host *h;
    bbf_mod_info mi;
    bbf_error e;
    hold ha;
    bbf_thread *t;
    int i;
    if (!pm) return;
    QA_CHECK(bbf_pkg_trust_gate(pm, &g, &e) == BBF_OK);
    h = mk_host(&g);
    if (!h) { bbf_pkg_close(pm); return; }
    bbf_pkg_set_loaded_query(pm, is_loaded_cb, h);
    QA_CHECK(hload(h, msg, sizeof msg) == BBF_OK);          /* loaded before the job starts */
    memset(&ha, 0, sizeof ha);
    ha.pm = pm;
    t = bbf_thread_start(hold_thread, &ha);
    for (i = 0; i < 3000 && ha.held != 1; i++) bbf_sleep_ms(1);
    QA_CHECK(ha.held == 1);
    /* main thread never waits; a READY module stays READY and usable; capability verification of an already verified
     * table needs no package manager; diagnostics reflect BUSY, never NOT_INSTALLED */
    QA_CHECK(g.package_state(g.user, ID, v, sizeof v) == BBF_CAP_BUSY);
    bbf_host_refresh(h);
    BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
    QA_CHECK(bbf_host_info_by_id(h, ID, &mi) == BBF_OK && mi.state == BBF_MOD_READY);
    QA_CHECK(echo_ok(h));
    QA_CHECK(bbf_host_unload(h, ID, 2000, &e) == BBF_OK);
    bbf_host_refresh(h);
    QA_CHECK(bbf_host_info_by_id(h, ID, &mi) == BBF_OK && mi.state == BBF_MOD_INSTALLED);
    QA_CHECK(hload(h, msg, sizeof msg) == BBF_E_BUSY);      /* propagated, nothing loaded */
    QA_CHECK(!bbf_host_is_loaded(h, ID));
    QA_CHECK(bbf_host_info_by_id(h, ID, &mi) == BBF_OK && mi.state != BBF_MOD_READY);
    printf("N12-D busy load msg=\"%s\" state_after=%d\n", msg, mi.state);
    ha.release = 1;
    bbf_thread_join(t);
    bbf_host_refresh(h);
    QA_CHECK(hload(h, msg, sizeof msg) == BBF_OK && echo_ok(h));   /* retry works, no permanent FAILED */
    QA_CHECK(bbf_host_unload(h, ID, 2000, &e) == BBF_OK);
    printf("qa_n12_busy=checked\n");
    bbf_host_free(h);
    bbf_pkg_set_loaded_query(pm, NULL, NULL);
    bbf_pkg_close(pm);
}

/* ------------------------------------------------------------------ N12-E/F: legacy and withheld flags */
static int leg_verify(void *u, const char *id, char *dll, size_t cap, bbf_error *err) { return bbf_pkg_native_entry((bbf_pkgmgr *)u, id, dll, cap, err); }
static int leg_state(void *u, const char *id, char *v, size_t vc) {
    char d[1024];
    if (v && vc) v[0] = 0;
    return bbf_pkg_active((bbf_pkgmgr *)u, id, v, vc, d, sizeof d) == 1 ? BBF_CAP_INSTALLED : BBF_CAP_NOT_INSTALLED;
}
static void t_legacy(void) {
    static const char *const V[] = { "1.0.0" };
    char root[800], msg[512];
    /* the undersized-table variant: the v1.4 product gate refuses it (signed min size 24); a legacy gate does not */
    bbf_pkgmgr *pm = mk_root("legacy", BB_TEST_MODULE_SMALL, V, 1, root, sizeof root);
    bbf_trust_gate g, real;
    bbf_host *h;
    bbf_module_inst *inst = NULL;
    bbf_error e;
    const echo_v1 *t;
    wrap w;
    int r;
    if (!pm) return;
    bbf_pkg_set_loaded_query(pm, NULL, NULL);
    QA_CHECK(bbf_pkg_trust_gate(pm, &real, &e) == BBF_OK);
    h = mk_host(&real);                                      /* control: product gate refuses */
    if (h) { QA_CHECK(hload(h, msg, sizeof msg) == BBF_E_INCOMPATIBLE && !bbf_host_is_loaded(h, ID)); bbf_host_free(h); }
    memset(&g, 0, sizeof g);
    g.abi = 1; g.size = (uint32_t)BBF_TRUST_GATE_V1_SIZE; g.user = pm;
    g.verify_native_entry = leg_verify; g.package_state = leg_state;
    h = mk_host(&g);
    if (h) {
        r = hload(h, msg, sizeof msg);
        t = r == BBF_OK ? (const echo_v1 *)bbf_host_require(h, "echo@1", &inst, &e) : NULL;
        printf("N12-E legacy gate over public bbf_pkg_native_entry: load=%s table_size=%u (signed minimum 24)\n", bbf_status_name(r), t ? (unsigned)t->size : 0u);
        QA_KNOWN("QA-N12-3 (public bbf_pkg_native_entry still hands signed engine binaries to an unverifying gate)", r != BBF_OK);
        if (r == BBF_OK) bbf_host_unload(h, ID, 2000, &e);
        bbf_host_free(h);
    }
    /* N12-F: a wrapper that keeps all hooks but withholds the engine flag still gets descriptor + table checks */
    wrap_init(&w, pm, &g);
    w.mode = 3;
    h = mk_host(&g);
    if (h) {
        r = hload(h, msg, sizeof msg);
        printf("N12-F flag withheld, hooks present: load=%s\n", bbf_status_name(r));
        QA_CHECK(r == BBF_E_INCOMPATIBLE && !bbf_host_is_loaded(h, ID));
        bbf_host_free(h);
    }
    printf("qa_n12_legacy=checked\n");
    bbf_pkg_close(pm);
}

/* ------------------------------------------------------------------ N12-G: unverified / tampered / unsigned */
static void t_unverified(void) {
    static const char *const V[] = { "1.0.0" };
    char root[800], msg[512], dll[1024], repo[900], s[65];
    bbf_pkgmgr *pm = mk_root("unverified", BB_TEST_MODULE_PATH, V, 1, root, sizeof root);
    bbf_trust_gate g;
    bbf_host *h;
    bbf_error e;
    uint32_t fl = 0;
    fx_key rogue;
    if (!pm) return;
    bbf_pkg_set_loaded_query(pm, NULL, NULL);
    QA_CHECK(bbf_pkg_trust_gate(pm, &g, &e) == BBF_OK);
    /* tampered on disk while not loaded: refused, marked broken, never READY */
    QA_CHECK(bbf_pkg_native_entry_ex(pm, ID, dll, sizeof dll, &fl, &e) == BBF_OK && (fl & BBF_PKG_ENTRY_ENGINE));
    QA_CHECK(qa_copy(BB_TEST_MODULE_SWAP, dll) == BBF_OK);
    h = mk_host(&g);
    if (h) {
        QA_CHECK(hload(h, msg, sizeof msg) != BBF_OK && !bbf_host_is_loaded(h, ID));
        bbf_host_free(h);
    }
    /* a package signed by an untrusted key is never imported */
    fx_key_make(&rogue, "test-rogue", 77);
    snprintf(repo, sizeof repo, "%s/rogue", root);
    bbf_mkdirs(repo);
    {
        char em[2048], extra[512];
        size_t n = 0;
        char *bin = fx_read(BB_TEST_MODULE_PATH, &n);
        fx_entry f[2];
        fx_engine_manifest(em, sizeof em, "bb.rogue", "1.0.0", PROVIDES, "[]");
        f[0].name = "bin/m.dll"; f[0].data = bin; f[0].len = n;
        f[1].name = "engine.manifest.json"; f[1].data = em; f[1].len = strlen(em);
        snprintf(extra, sizeof extra, "\"module_abi\":1,\"entry\":\"bin/m.dll\",\"capabilities\":[\"echo@1\",\"bb.test.work@1\"],");
        fx_package(repo, &rogue, "bb.rogue", "1.0.0", "native_module", extra, f, 2, s);
        free(bin);
    }
    QA_CHECK(bbf_pkg_import(pm, repo, "bb.rogue", "1.0.0", NULL, &e) != BBF_OK);
    QA_CHECK(bbf_pkg_native_entry_ex(pm, "bb.rogue", dll, sizeof dll, &fl, &e) != BBF_OK);
    printf("qa_n12_unverified=checked\n");
    bbf_pkg_close(pm);
}

int main(int argc, char **argv) {
    bbf_error e;
    bbf_jobs_config jc;
    (void)argc;
    qa_self = argv[0];
    bbf_platform_init(&e);
    if (sizeof(void *) != 8) { printf("QA-SKIP x64 minimum sizes only\n"); return 0; }
    fx_key_make(&g_key, "test-native", 12);
    fx_root(g_base, sizeof g_base, "qa-e03-n12");
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 1;
    g_js = bbf_jobs_new(&jc, &e);
    t_toctou();
    t_loading_window();
    t_stress();
    t_busy();
    t_legacy();
    t_unverified();
    bbf_jobs_free(g_js);
    return qa_done("qa_e03_n12");
}
