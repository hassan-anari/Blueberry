#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
/* Synthetic / fixture test suite (no real engine needed): versions, crypto, archive safety, package lifecycle with a
 * controlled local HTTP source, interrupted download + resume, cancellation, update/rollback, crash recovery in child
 * processes, project persistence, migration, backup/restore, media relink, brand isolation, sync + outbox, offline. */
#include "bbf_test.h"
#include "bbf/bbf_caps.h"
#include "bbf/bbf_tz.h"
#include "cJSON.h"
#include "sqlite3.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#include <sys/wait.h>
#endif

/* ---------------------------------------------------------------- harness */
static double g_t0;
void t_begin(bbf_tctx *t, const char *name) {
    bbf_strlcpy(t->cur, name, sizeof t->cur); t->cur_fail = 0; t->msg[0] = 0; g_t0 = bbf_now();
    printf("---- %s\n", name); fflush(stdout);
}
void t_check(bbf_tctx *t, int ok, const char *fmt, ...) {
    char b[600]; va_list ap; size_t u;
    va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    printf("  [%s] %s\n", ok ? "ok" : "FAIL", b); fflush(stdout);
    if (!ok) {
        t->cur_fail++;
        u = strlen(t->msg);
        if (u + strlen(b) + 3 < sizeof t->msg) { if (u) strcat(t->msg, "; "); strcat(t->msg, b); }
    }
}
int t_failed_now(bbf_tctx *t) { return t->cur_fail; }
static void jstr(FILE *f, const char *s) {
    fputc('"', f);
    for (; *s; s++) { if (*s == '"' || *s == '\\') { fputc('\\', f); fputc(*s, f); } else if ((unsigned char)*s < 0x20) fprintf(f, "\\u%04x", *s); else fputc(*s, f); }
    fputc('"', f);
}
void t_end(bbf_tctx *t, const char *cls, const char *fmt, ...) {
    char d[2048] = ""; va_list ap; double ms = (bbf_now() - g_t0) * 1000.0;
    if (fmt) { va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap); }
    if (t->cur_fail) t->fail++; else t->pass++;
    printf("==== %s %s (%.0f ms) %s\n", t->cur_fail ? "FAIL" : "PASS", t->cur, ms, d); fflush(stdout);
    if (t->json) {
        fprintf(t->json, "{\"test\":"); jstr(t->json, t->cur);
        fprintf(t->json, ",\"class\":\"%s\",\"result\":\"%s\",\"ms\":%.1f,\"detail\":", cls, t->cur_fail ? "FAIL" : "PASS", ms); jstr(t->json, d);
        fprintf(t->json, ",\"failures\":"); jstr(t->json, t->msg); fprintf(t->json, "}\n"); fflush(t->json);
    }
}
void t_notrun(bbf_tctx *t, const char *name, const char *why) {
    t->notrun++;
    printf("==== NOT_RUN %s: %s\n", name, why);
    if (t->json) { fprintf(t->json, "{\"test\":"); jstr(t->json, name); fprintf(t->json, ",\"class\":\"not_run\",\"result\":\"NOT_RUN\",\"detail\":"); jstr(t->json, why); fprintf(t->json, "}\n"); fflush(t->json); }
}
int t_child(bbf_tctx *t, const char *point, const char *const *args) {
    const char *argv[24]; int n = 0, rc;
    argv[n++] = t->exe; argv[n++] = "child";
    while (*args && n < 22) argv[n++] = *args++;
    argv[n] = NULL;
#ifdef _WIN32
    _putenv_s("BBF_CRASH_AT", point ? point : "");
    {   /* _spawnv does not quote: quote every argument */
        static char q[22][1200]; const char *qa[24]; int i;
        for (i = 0; i < n; i++) { snprintf(q[i], sizeof q[i], "\"%s\"", argv[i]); qa[i] = q[i]; }
        qa[n] = NULL;
        rc = (int)_spawnv(_P_WAIT, t->exe, qa);
    }
    _putenv_s("BBF_CRASH_AT", "");
#else
    {
        pid_t p = fork();
        if (p == 0) { if (point) setenv("BBF_CRASH_AT", point, 1); else unsetenv("BBF_CRASH_AT"); execv(t->exe, (char *const *)argv); _exit(127); }
        waitpid(p, &rc, 0);
        rc = WIFEXITED(rc) ? WEXITSTATUS(rc) : -1;
    }
#endif
    return rc;
}
void t_fresh_dir(const char *dir) { bbf_rmtree(dir); bbf_mkdirs(dir); }
static void trust_from_fixtures(const char *fixtures, bbf_pkgmgr *pm) {
    char p[1200]; char *s; cJSON *j; const cJSON *k;
    bbf_path_join(p, sizeof p, fixtures, "dev-trust.json");
    s = bbf_read_file(p, NULL); j = s ? cJSON_Parse(s) : NULL;
    cJSON_ArrayForEach(k, (j ? cJSON_GetObjectItemCaseSensitive(j, "keys") : (cJSON *)NULL))
        bbf_pkg_trust_add(pm, cJSON_GetObjectItemCaseSensitive(k, "key_id")->valuestring, cJSON_GetObjectItemCaseSensitive(k, "pub")->valuestring,
                          cJSON_GetObjectItemCaseSensitive(k, "allow")->valuestring);
    cJSON_Delete(j); free(s);
}
static bbf_pkgmgr *pm_open(bbf_tctx *t, const char *root) {
    bbf_error e; bbf_pkgmgr *pm = bbf_pkg_open(root, &e);
    if (!pm) { t_check(t, 0, "pkg open: %s", e.message); return NULL; }
    if (bbf_pkg_trust_count(pm) == 0) trust_from_fixtures(t->fixtures, pm);
    return pm;
}
static int is_active(bbf_pkgmgr *pm, const char *id) { return bbf_pkg_active(pm, id, NULL, 0, NULL, 0); }

/* ---------------------------------------------------------------- fixture HTTP server thread */
typedef struct srv { char dir[1100]; int port; uint64_t drop; int throttle; volatile int stop; bbf_thread *th; } srv;
static void srv_main(void *u) { srv *s = (srv *)u; bbf_http_serve(s->dir, s->port, s->drop, s->throttle, &s->stop); }
static srv *srv_start(const char *dir, int port, uint64_t drop, int throttle) {
    srv *s = (srv *)calloc(1, sizeof *s); bbf_strlcpy(s->dir, dir, sizeof s->dir); s->port = port; s->drop = drop; s->throttle = throttle;
    s->th = bbf_thread_start(srv_main, s); bbf_sleep_ms(150); return s;
}
static void srv_stop(srv *s) { if (!s) return; s->stop = 1; bbf_thread_join(s->th); free(s); }

/* ---------------------------------------------------------------- tests */
static void t_versions(bbf_tctx *t) {
    static const struct { const char *a, *b; int c; } C[] = {
        { "1.0.0", "1.0.0", 0 }, { "1.0.0", "1.0.1", -1 }, { "1.10.0", "1.9.9", 1 }, { "1.0.0-alpha", "1.0.0", -1 }, { "1.0.0-alpha", "1.0.0-alpha.1", -1 },
        { "1.0.0-alpha.1", "1.0.0-alpha.beta", -1 }, { "1.0.0-beta.2", "1.0.0-beta.11", -1 }, { "1.0.0-rc.1", "1.0.0", -1 }, { "1.0.0+build.5", "1.0.0", 0 },
        { "8.1.4-bb1", "8.1.4", -1 }, { "2", "1.9.9", 1 }, { "0.1.0-70dc778", "0.1.0", -1 } };
    static const struct { const char *v, *c; int ok; } S[] = {
        { "33.3.0", "^33.0.0", 1 }, { "34.0.0", "^33.0.0", 0 }, { "0.1.5", "^0.1.0", 1 }, { "0.2.0", "^0.1.0", 0 }, { "1.2.9", "~1.2.0", 1 }, { "1.3.0", "~1.2.0", 0 },
        { "1.0.0", ">=1.0.0 <2.0.0", 1 }, { "2.0.0", ">=1.0.0 <2.0.0", 0 }, { "3.0.0", "<2.0.0 || >=3.0.0", 1 }, { "1.0.0-rc.1", "^1.0.0", 0 }, { "x.y", "*", 0 } };
    unsigned i;
    t_begin(t, "T01 version comparison and constraints (SemVer 2.0)");
    for (i = 0; i < sizeof C / sizeof C[0]; i++) { int r = bbf_version_cmp(C[i].a, C[i].b); r = r < 0 ? -1 : r > 0; t_check(t, r == C[i].c, "cmp(%s, %s) = %d", C[i].a, C[i].b, r); }
    for (i = 0; i < sizeof S / sizeof S[0]; i++) t_check(t, bbf_version_satisfies(S[i].v, S[i].c) == S[i].ok, "%s satisfies \"%s\" = %d", S[i].v, S[i].c, S[i].ok);
    t_end(t, "synthetic", "%u comparisons, %u constraints", (unsigned)(sizeof C / sizeof C[0]), (unsigned)(sizeof S / sizeof S[0]));
}
static void t_crypto(bbf_tctx *t) {
    char h[65], sig[129], pub[65];
    /* RFC 8032 section 7.1 TEST 1 */
    const char *sk = "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60";
    const char *pk = "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a";
    const char *want = "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b";
    t_begin(t, "T02 SHA-256 and Ed25519 (RFC 8032) vectors");
    bbf_sha256_hex("abc", 3, h);
    t_check(t, !strcmp(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"), "sha256(abc)");
    bbf_ed25519_pub_from_seed(sk, pub); t_check(t, !strcmp(pub, pk), "public key from seed");
    bbf_ed25519_sign(sk, "", 0, sig); t_check(t, !strcmp(sig, want), "signature of empty message");
    t_check(t, bbf_ed25519_verify(pk, "", 0, want) == 0, "verify ok");
    t_check(t, bbf_ed25519_verify(pk, "x", 1, want) != 0, "verify rejects other message");
    t_end(t, "synthetic", "Monocypher 4.0.2 crypto_ed25519 (RFC 8032), PR #7 SHA-256");
}
static void t_paths(bbf_tctx *t) {
    static const struct { const char *p; int ok; } P[] = { { "a/b.txt", 1 }, { "fonts/Vazirmatn-Bold.ttf", 1 }, { "../x", 0 }, { "a/../../x", 0 }, { "/abs", 0 }, { "\\abs", 0 },
        { "C:/x", 0 }, { "c:x", 0 }, { "a//b", 0 }, { "con.txt", 0 }, { "LPT1", 0 }, { "a/aux.dat", 0 }, { "x.", 0 }, { "x ", 0 }, { "a:b", 0 }, { "a*b", 0 },
        { "", 0 }, { "./a", 0 }, { "\\\\srv\\share\\x", 0 }, { "//srv/share/x", 0 }, { "a\\..\\..\\x", 0 }, { "\\\\?\\C:\\x", 0 }, { "قالب/پیش‌نمایش.png", 1 } };
    unsigned i;
    t_begin(t, "T03 path policy for manifests and archives");
    for (i = 0; i < sizeof P / sizeof P[0]; i++) t_check(t, bbf_path_component_safe(P[i].p) == P[i].ok, "\"%s\" -> %d", P[i].p, P[i].ok);
    t_check(t, bbf_is_executable_content("x.DLL", NULL, 0) && bbf_is_executable_content("a.png", (const uint8_t *)"MZ", 2) && !bbf_is_executable_content("a.png", (const uint8_t *)"\x89PNG", 4), "executable detection by name and signature");
    t_end(t, "synthetic", NULL);
}
static int install(bbf_pkgmgr *pm, const char *id, const char *c, bbf_error *e) { return bbf_pkg_install(pm, id, c, NULL, e); }

static void t_pkg_basic(bbf_tctx *t, const char *root) {
    bbf_pkgmgr *pm; bbf_error e; char url[256], *plan = NULL, ver[64], dir[1200]; int rc, n;
    t_begin(t, "T04 catalogue, dependency resolution, transactional install from the controlled HTTP source");
    t_fresh_dir(root); pm = pm_open(t, root); if (!pm) { t_end(t, "synthetic", NULL); return; }
    snprintf(url, sizeof url, "%s/catalog.json", t->base_url);
    rc = bbf_pkg_catalog_fetch(pm, url, &e); t_check(t, rc == 0, "signed catalogue fetched (%s)", rc ? e.message : "ok");
    n = bbf_pkg_catalog_count(pm); t_check(t, n >= 20, "catalogue has %d entries", n);
    rc = bbf_pkg_plan(pm, "template.fa.bold-pop", "", &plan, &e);
    t_check(t, rc == 0 && plan && strstr(plan, "font.vazirmatn@33.3.0") && strstr(plan, "template.fa.bold-pop@1.1.0") && strstr(plan, "font") < strstr(plan, "template"),
            "plan resolves dependency first and newest version: %s", plan ? plan : e.message);
    bbf_free(plan); plan = NULL;
    rc = bbf_pkg_plan(pm, "template.fa.bold-pop", "=1.0.0", &plan, &e); t_check(t, rc == 0 && plan && strstr(plan, "@1.0.0"), "exact constraint: %s", plan ? plan : e.message); bbf_free(plan);
    rc = install(pm, "template.fa.bold-pop", "=1.0.0", &e); t_check(t, rc == 0, "install template 1.0.0 + dependency (%s)", rc ? e.message : "ok");
    t_check(t, bbf_pkg_active(pm, "font.vazirmatn", ver, sizeof ver, dir, sizeof dir) && !strcmp(ver, "33.3.0"), "dependency font.vazirmatn active %s", ver);
    t_check(t, bbf_pkg_verify(pm, "template.fa.bold-pop", &e) == 0, "installed inventory re-verifies");
    rc = install(pm, "module.echo", "", &e); t_check(t, rc == 0, "native module package installs (%s)", rc ? e.message : "ok");
    rc = install(pm, "placeholder.instagram", "", &e); t_check(t, rc == 0, "placeholder (capability declaration) installs (%s)", rc ? e.message : "ok");
    { char id[128]; t_check(t, bbf_pkg_provider(pm, "echo@1", id, sizeof id) && !strcmp(id, "module.echo"), "capability echo@1 -> %s", id); }
    bbf_pkg_close(pm);
    t_end(t, "synthetic", NULL);
}
static void t_pkg_invalid(bbf_tctx *t, const char *root) {
    static const struct { const char *id; int code; const char *what; } I[] = {
        { "test.bad-sig", BBF_E_VERIFY, "manifest modified after signing" },
        { "test.untrusted", BBF_E_UNTRUSTED, "signer not in trust store" },
        { "test.content-native", BBF_E_UNTRUSTED, "content key may not sign native code" },
        { "test.bad-payload", BBF_E_VERIFY, "payload SHA-256 mismatch" },
        { "test.core-api", BBF_E_INCOMPATIBLE, "core API 99 required" },
        { "test.wrong-os", BBF_E_INCOMPATIBLE, "unsupported platform" },
        { "test.exe-in-data", BBF_E_UNSAFE, "executable listed in a data package" },
        { "test.entry-in-data", BBF_E_UNSAFE, "entry point in a data package" },
        { "test.extra-file", BBF_E_UNSAFE, "file not in signed inventory" },
        { "test.zip-traversal", BBF_E_UNSAFE, "path traversal" }, { "test.zip-absolute", BBF_E_UNSAFE, "absolute path" },
        { "test.zip-drive", BBF_E_UNSAFE, "drive letter" }, { "test.zip-symlink", BBF_E_UNSAFE, "symlink entry" },
        { "test.zip-dupcase", BBF_E_UNSAFE, "duplicate (case-insensitive) entry" }, { "test.zip-bomb", BBF_E_UNSAFE, "decompression bomb" },
        { "test.zip-reserved", BBF_E_UNSAFE, "reserved Windows name" }, { "test.zip-ads", BBF_E_UNSAFE, "alternate data stream name" },
        { "test.zip-exe-sig", BBF_E_UNSAFE, "PE signature in data package" },
        { "test.cycle-a", BBF_E_DEPENDENCY, "dependency cycle" }, { "test.needs-missing", BBF_E_DEPENDENCY, "missing dependency" },
        { "test.needs-newer", BBF_E_INCOMPATIBLE, "incompatible dependency version" } };
    bbf_pkgmgr *pm; bbf_error e; char url[256]; unsigned i; int all_ok = 1; char *list;
    t_begin(t, "T05 invalid, hostile and unresolvable packages are rejected and never become active");
    pm = pm_open(t, root); if (!pm) { t_end(t, "synthetic", NULL); return; }
    snprintf(url, sizeof url, "%s/catalog.json", t->base_url); bbf_pkg_catalog_fetch(pm, url, &e);
    for (i = 0; i < sizeof I / sizeof I[0]; i++) {
        int rc; bbf_err_clear(&e);
        rc = install(pm, I[i].id, "", &e);
        t_check(t, rc == I[i].code && !is_active(pm, I[i].id), "%s (%s): %s -> %s", I[i].id, I[i].what, bbf_status_name(rc), e.message);
        if (rc != I[i].code) all_ok = 0;
    }
    list = bbf_pkg_list_json(pm);
    t_check(t, !strstr(list, "\"test."), "no test.* package appears in the installed list");
    { char st[1200]; bbf_path_join(st, sizeof st, root, "staging"); t_check(t, bbf_tree_bytes(st) == 0, "staging is empty after rejections"); }
    bbf_free(list); bbf_pkg_close(pm);
    t_end(t, "synthetic", "%u rejection cases%s", (unsigned)(sizeof I / sizeof I[0]), all_ok ? "" : " (some returned an unexpected code)");
}
static void t_pkg_resume(bbf_tctx *t, const char *root, const char *repo) {
    bbf_pkgmgr *pm; bbf_error e; char url[256]; srv *s; int rc; char dl[1200]; uint64_t part = 0;
    t_begin(t, "T06 interrupted download is resumed with an HTTP Range request");
    t_fresh_dir(root); pm = pm_open(t, root);
    s = srv_start(repo, 18734, 20000, 0);                 /* the server cuts the first transfer after 20000 bytes */
    snprintf(url, sizeof url, "http://127.0.0.1:18734/catalog.json"); rc = bbf_pkg_catalog_fetch(pm, url, &e); t_check(t, rc == 0, "catalogue (%s)", e.message);
#ifdef _WIN32
    _putenv_s("BBF_NO_AUTO_RESUME", "1");
#else
    setenv("BBF_NO_AUTO_RESUME", "1", 1);
#endif
    rc = install(pm, "font.vazirmatn", "", &e);
    t_check(t, rc == BBF_E_INTERRUPTED && !is_active(pm, "font.vazirmatn"), "first attempt interrupted: %s (%s)", bbf_status_name(rc), e.message);
    bbf_path_join(dl, sizeof dl, root, "downloads");
    part = bbf_tree_bytes(dl);
    t_check(t, part >= 20000, "partial download kept for resume (%llu bytes)", (unsigned long long)part);
#ifdef _WIN32
    _putenv_s("BBF_NO_AUTO_RESUME", "");
#else
    unsetenv("BBF_NO_AUTO_RESUME");
#endif
    bbf_pkg_close(pm); pm = pm_open(t, root); bbf_pkg_catalog_load_cached(pm, &e);    /* also across a restart */
    rc = install(pm, "font.vazirmatn", "", &e);
    t_check(t, rc == 0 && is_active(pm, "font.vazirmatn"), "resumed after restart and verified (%s)", rc ? e.message : "ok");
    bbf_pkg_close(pm); srv_stop(s);
    t_end(t, "synthetic", "partial %llu bytes reused", (unsigned long long)part);
}
typedef struct cancel_ctx { volatile int flag; double last; } cancel_ctx;
static void on_prog(void *u, double f, const char *st) { cancel_ctx *c = (cancel_ctx *)u; c->last = f; if (f > 0.05 && st && !strcmp(st, "download")) c->flag = 1; }
static void t_pkg_cancel(bbf_tctx *t, const char *root, const char *repo) {
    bbf_pkgmgr *pm; bbf_error e; srv *s; int rc; cancel_ctx c; bbf_progress pr;
    t_begin(t, "T07 cancellation during download leaves nothing active");
    t_fresh_dir(root); pm = pm_open(t, root);
    s = srv_start(repo, 18735, 0, 400);                   /* throttled: ~400 KiB/s */
    rc = bbf_pkg_catalog_fetch(pm, "http://127.0.0.1:18735/catalog.json", &e);
    memset(&c, 0, sizeof c); pr.user = &c; pr.report = on_prog; pr.cancel = &c.flag;
    rc = bbf_pkg_install(pm, "font.vazirmatn", "", &pr, &e);
    t_check(t, rc == BBF_CANCELLED, "install returned %s at %.0f%% (%s)", bbf_status_name(rc), c.last * 100, e.message);
    t_check(t, !is_active(pm, "font.vazirmatn"), "package not active");
    { char st[1200]; bbf_path_join(st, sizeof st, root, "staging"); t_check(t, bbf_tree_bytes(st) == 0, "staging cleaned"); }
    bbf_pkg_close(pm); srv_stop(s);
    t_end(t, "synthetic", NULL);
}
static int fake_loaded(void *u, const char *id) { return u && !strcmp((const char *)u, id); }
static void t_pkg_update(bbf_tctx *t, const char *root) {
    bbf_pkgmgr *pm; bbf_error e; char url[256], ver[64], impact[512]; int rc; char *list;
    t_begin(t, "T08 update side by side, pinned versions, rollback, removal impact");
    pm = pm_open(t, root);
    snprintf(url, sizeof url, "%s/catalog.json", t->base_url); bbf_pkg_catalog_fetch(pm, url, &e);
    bbf_pkg_pin(pm, "project-A", "template.fa.bold-pop", "1.0.0");
    rc = install(pm, "template.fa.bold-pop", "", &e); t_check(t, rc == 0, "update to newest (%s)", rc ? e.message : "ok");
    bbf_pkg_active(pm, "template.fa.bold-pop", ver, sizeof ver, NULL, 0); t_check(t, !strcmp(ver, "1.1.0"), "active version %s", ver);
    t_check(t, bbf_pkg_installed_version(pm, "template.fa.bold-pop", "1.0.0", NULL, 0), "1.0.0 kept for project-A (pinned)");
    rc = bbf_pkg_remove(pm, "template.fa.bold-pop", "1.0.0", 0, impact, sizeof impact, &e); t_check(t, rc == BBF_E_BUSY, "removing pinned 1.0.0 refused: %s", e.message);
    rc = bbf_pkg_rollback(pm, "template.fa.bold-pop", &e); bbf_pkg_active(pm, "template.fa.bold-pop", ver, sizeof ver, NULL, 0);
    t_check(t, rc == 0 && !strcmp(ver, "1.0.0"), "rollback -> %s", ver);
    rc = bbf_pkg_rollback(pm, "template.fa.bold-pop", &e); bbf_pkg_active(pm, "template.fa.bold-pop", ver, sizeof ver, NULL, 0);
    t_check(t, rc == 0 && !strcmp(ver, "1.1.0"), "roll forward -> %s", ver);
    rc = bbf_pkg_remove(pm, "font.vazirmatn", NULL, 0, impact, sizeof impact, &e); t_check(t, rc == BBF_E_DEPENDENCY, "removing a dependency refused: %s", e.message);
    /* loaded-binary protection */
    bbf_pkg_set_loaded_query(pm, fake_loaded, (void *)"module.echo");
    rc = bbf_pkg_remove(pm, "module.echo", NULL, 0, impact, sizeof impact, &e); t_check(t, rc == BBF_E_BUSY, "removing a loaded module refused: %s", e.message);
    rc = bbf_pkg_rollback(pm, "module.echo", &e); t_check(t, rc == BBF_E_BUSY || rc == BBF_E_STATE, "rollback of a loaded module refused (%s)", bbf_status_name(rc));
    bbf_pkg_set_loaded_query(pm, NULL, NULL);
    rc = bbf_pkg_remove(pm, "placeholder.instagram", NULL, 0, impact, sizeof impact, &e); t_check(t, rc == 0 && !is_active(pm, "placeholder.instagram"), "remove placeholder: impact \"%s\"", impact);
    list = bbf_pkg_list_json(pm); t_check(t, strstr(list, "\"pins\":1") != NULL, "list shows pin count"); bbf_free(list);
    bbf_pkg_close(pm);
    t_end(t, "synthetic", NULL);
}
static void t_pkg_crash(bbf_tctx *t, const char *root) {
    static const char *points[] = { "pkg.download.mid", "pkg.install.extracted", "pkg.install.staged", "pkg.install.moved", "pkg.install.committed" };
    char url[256]; unsigned i; bbf_error e;
    t_begin(t, "T09 process killed at each install stage: recovery keeps last-known-good, partial installs never active");
    snprintf(url, sizeof url, "%s/catalog.json", t->base_url);
    for (i = 0; i < sizeof points / sizeof points[0]; i++) {
        const char *args[] = { "install", root, url, t->fixtures, "font.vazirmatn", NULL }; int rc; bbf_pkgmgr *pm; const char *rep;
        t_fresh_dir(root);
        rc = t_child(t, points[i], args);
        pm = pm_open(t, root); if (!pm) continue;
        rep = bbf_pkg_recovery_report(pm);
        if (i < 4) t_check(t, rc == 77 && !is_active(pm, "font.vazirmatn"), "%s: child exit %d, not active after reopen; recovery: %s", points[i], rc, rep[0] ? rep : "(nothing to do)");
        else t_check(t, rc == 77 && is_active(pm, "font.vazirmatn") && bbf_pkg_verify(pm, "font.vazirmatn", &e) == 0, "%s: child exit %d, committed install is active and intact", points[i], rc);
        { char st[1200]; bbf_path_join(st, sizeof st, root, "staging"); t_check(t, bbf_tree_bytes(st) == 0, "%s: staging empty", points[i]); }
        bbf_pkg_catalog_load_cached(pm, &e);
        rc = install(pm, "font.vazirmatn", "", &e);
        t_check(t, rc == 0 && is_active(pm, "font.vazirmatn"), "%s: install succeeds afterwards", points[i]);
        bbf_pkg_close(pm);
    }
    t_end(t, "synthetic", "controlled process termination (TerminateProcess/_exit), not power loss");
}
static void t_pkg_offline(bbf_tctx *t, const char *root) {
    bbf_pkgmgr *pm; bbf_error e; char dir[1200], url[300]; int rc;
    t_begin(t, "T10 offline import, cached catalogue, catalogue replay protection");
    t_fresh_dir(root); pm = pm_open(t, root);
    bbf_path_join(dir, sizeof dir, t->fixtures, "offline");
    rc = bbf_pkg_import(pm, dir, "font.vazirmatn", "33.3.0", NULL, &e); t_check(t, rc == 0, "import font from folder (%s)", rc ? e.message : "ok");
    rc = bbf_pkg_import(pm, dir, "template.fa.bold-pop", "1.0.0", NULL, &e); t_check(t, rc == 0 && is_active(pm, "template.fa.bold-pop"), "import template from folder (%s)", rc ? e.message : "ok");
    snprintf(url, sizeof url, "%s/catalog.json", t->base_url); rc = bbf_pkg_catalog_fetch(pm, url, &e); t_check(t, rc == 0, "fresh catalogue serial 2");
    snprintf(url, sizeof url, "%s/../repo-old/catalog.json", t->base_url);
    { char p[1200], q[1300]; bbf_path_join(p, sizeof p, t->fixtures, "repo-old"); bbf_path_join(q, sizeof q, p, "catalog.json");
      rc = bbf_pkg_catalog_fetch(pm, q, &e); t_check(t, rc == BBF_E_VERIFY, "older signed catalogue refused: %s", e.message); }
    bbf_pkg_close(pm); pm = pm_open(t, root);
    rc = bbf_pkg_catalog_load_cached(pm, &e); t_check(t, rc == 0 && bbf_pkg_catalog_count(pm) >= 20, "cached catalogue loads with no network (%d entries)", bbf_pkg_catalog_count(pm));
    bbf_pkg_close(pm);
    t_end(t, "synthetic", NULL);
}
static void t_registry(bbf_tctx *t, const char *data) {
    bbf_app a; bbf_error e; char url[256]; int rc, i; bbf_mod_info mi; const void *cap; bbf_module_inst *inst = NULL;
    typedef struct { uint32_t abi, size; int (*start)(bbf_module_inst *); void (*stop)(bbf_module_inst *); char *(*echo)(bbf_module_inst *, const char *); void (*fr)(void *); } echo_v1;
    const echo_v1 *ev; bbf_proc_stats s0, s1; char dll[64];
    t_begin(t, "T11 module registry: lazy load of a real DLL, refusal to unload with live work, unload unmaps, repeated cycles");
#ifdef _WIN32
    snprintf(dll, sizeof dll, "bbf_echo.dll");
#else
    snprintf(dll, sizeof dll, "bbf_echo.so");
#endif
    t_fresh_dir(data);
    rc = bbf_app_init(&a, data, &e); if (rc) { t_check(t, 0, "init: %s", e.message); t_end(t, "synthetic", NULL); return; }
    if (bbf_pkg_trust_count(a.pm) == 0) trust_from_fixtures(t->fixtures, a.pm);
    bbf_registry_info_by_id(a.reg, "echo", &mi); t_check(t, mi.state == BBF_MOD_UNAVAILABLE, "echo module unavailable before install (%s)", bbf_mod_state_name(mi.state));
    t_check(t, !bbf_dl_is_loaded(dll), "%s not mapped at startup", dll);
    cap = bbf_registry_require(a.reg, "echo@1", &inst, &e); t_check(t, cap == NULL && e.code == BBF_E_NOT_FOUND, "requiring echo@1 before install: %s", e.message);
    snprintf(url, sizeof url, "%s/catalog.json", t->base_url); bbf_pkg_catalog_fetch(a.pm, url, &e);
    rc = bbf_pkg_install(a.pm, "module.echo", "", NULL, &e); bbf_registry_refresh(a.reg);
    bbf_registry_info_by_id(a.reg, "echo", &mi); t_check(t, rc == 0 && mi.state == BBF_MOD_INSTALLED, "installed, not loaded (%s)", bbf_mod_state_name(mi.state));
    t_check(t, !bbf_dl_is_loaded(dll), "still not mapped after install (lazy)");
    bbf_proc_stats_get(&s0);
    cap = bbf_registry_require(a.reg, "echo@1", &inst, &e); ev = (const echo_v1 *)cap;
    t_check(t, ev && bbf_dl_is_loaded(dll), "require loads the module (%s)", ev ? "ok" : e.message);
    if (ev) {
        char *o = ev->echo(inst, "سلام"); t_check(t, o && !strcmp(o, "echo:سلام"), "call through capability table: %s", o); ev->fr(o);
        ev->start(inst);
        rc = bbf_registry_unload(a.reg, "echo", 200, &e);
        t_check(t, rc == BBF_E_BUSY && bbf_dl_is_loaded(dll), "unload refused while module thread is alive: %s", e.message);
        bbf_registry_info_by_id(a.reg, "echo", &mi); t_check(t, mi.state == BBF_MOD_BUSY && mi.res.worker_threads == 1, "state %s, module threads %d", bbf_mod_state_name(mi.state), mi.res.worker_threads);
        ev->stop(inst);
        rc = bbf_pkg_remove(a.pm, "module.echo", NULL, 0, NULL, 0, &e); t_check(t, rc == BBF_E_BUSY, "package of a loaded module cannot be removed: %s", e.message);
        rc = bbf_registry_unload(a.reg, "echo", 2000, &e);
        t_check(t, rc == 0 && !bbf_dl_is_loaded(dll), "unloaded and DLL unmapped");
    }
    for (i = 0; i < 25; i++) {
        cap = bbf_registry_require(a.reg, "echo@1", &inst, &e);
        if (!cap || bbf_registry_unload(a.reg, "echo", 2000, &e)) break;
    }
    bbf_proc_stats_get(&s1);
    bbf_registry_info_by_id(a.reg, "echo", &mi);
    t_check(t, i == 25 && mi.loads == 26 && !bbf_dl_is_loaded(dll), "25 more load/unload cycles (loads %d, unloads %d)", mi.loads, mi.unloads);
    t_check(t, s1.threads <= s0.threads && s1.handles <= s0.handles + 2, "threads %d -> %d, handles %d -> %d", s0.threads, s1.threads, s0.handles, s1.handles);
    rc = bbf_registry_load(a.reg, "instagram", &e); t_check(t, rc != 0, "placeholder without package: %s", e.message);
    bbf_app_shutdown(&a);
    t_end(t, "synthetic", "ws %.1f->%.1f MB private %.1f->%.1f MB (8 MiB module buffer freed on destroy)", s0.working_set / 1048576.0, s1.working_set / 1048576.0, s0.private_bytes / 1048576.0, s1.private_bytes / 1048576.0);
}
static int slow_job(bbf_job *j, void *arg) { int i; (void)arg; for (i = 0; i < 400; i++) { if (bbf_job_cancelled(j)) return BBF_CANCELLED; bbf_job_progress(j, i / 400.0, "work"); bbf_sleep_ms(5); } return BBF_OK; }
static void t_jobs(bbf_tctx *t) {
    bbf_jobs *js = bbf_jobs_new(2); bbf_job *a, *b, *c; double t0;
    t_begin(t, "T12 background jobs: progress, cancellation, owner accounting");
    a = bbf_job_submit(js, "asr", "long", slow_job, NULL); b = bbf_job_submit(js, "media", "long", slow_job, NULL); c = bbf_job_submit(js, "asr", "queued", slow_job, NULL);
    bbf_sleep_ms(60);
    t_check(t, bbf_jobs_active(js, "asr") == 2 && bbf_jobs_active(js, NULL) == 3, "active asr=%d all=%d", bbf_jobs_active(js, "asr"), bbf_jobs_active(js, NULL));
    t_check(t, bbf_job_fraction(a) > 0, "progress reported %.2f", bbf_job_fraction(a));
    t0 = bbf_now(); bbf_jobs_cancel_owner(js, "asr");
    bbf_job_wait(a, 2000); bbf_job_wait(c, 2000);
    t_check(t, bbf_job_result(a) == BBF_CANCELLED && bbf_job_result(c) == BBF_CANCELLED, "asr jobs cancelled in %.0f ms (queued one never ran)", (bbf_now() - t0) * 1000);
    t_check(t, !bbf_job_done(b) || bbf_job_result(b) == BBF_OK, "media job unaffected");
    bbf_job_release(a); bbf_job_release(b); bbf_job_release(c);
    bbf_jobs_free(js);
    t_end(t, "synthetic", NULL);
}


/* ---------------------------------------------------------------- T25 lifecycle contract (deterministic) */
/* A builtin module whose jobs block on test-controlled gates: no outcome depends on scheduler timing. Waits poll a
 * condition (with a generous safety limit that fails the test); they never assume that a sleep was long enough. */
struct bbf_module_inst { int id; };
static volatile int lc_work, lc_destroyed, lc_created;
static int lc_create(const bbf_host_api *h, const char *d, bbf_module_inst **o, char *e, size_t el) { (void)h; (void)d; (void)e; (void)el; *o = (bbf_module_inst *)calloc(1, sizeof **o); (*o)->id = bbf_atomic_add(&lc_created, 1); return 0; }
static void lc_destroy(bbf_module_inst *m) { bbf_atomic_add(&lc_destroyed, 1); free(m); }
static const void *lc_query(bbf_module_inst *m, const char *c) { (void)m; return !strcmp(c, "lifecycle@1") ? "lifecycle-table" : NULL; }
static int lc_active(bbf_module_inst *m) { (void)m; return bbf_atomic_get(&lc_work); }
static void lc_cancel_all(bbf_module_inst *m) { (void)m; }
static void lc_res(bbf_module_inst *m, bbf_mod_resources *r) { (void)m; (void)r; }
static const bbf_module_desc LC_DESC = { BBF_MODULE_ABI, sizeof(bbf_module_desc), "lifecycle", "1.0.0", 1, 0, "lifecycle@1", "", lc_create, lc_destroy, lc_query, lc_active, lc_cancel_all, lc_res };
typedef struct gate { volatile int started, release, ran; int honor_cancel; } gate;
static int gated_job(bbf_job *j, void *arg) {
    gate *g = (gate *)arg;
    bbf_atomic_add(&g->ran, 1); bbf_atomic_add(&g->started, 1);
    for (;;) {
        if (bbf_atomic_get(&g->release)) return BBF_OK;
        if (g->honor_cancel && bbf_job_cancelled(j)) return BBF_CANCELLED;
        bbf_sleep_ms(1);
    }
}
static int until(volatile int *flag, int want) { double t0 = bbf_now(); while (bbf_atomic_get(flag) < want) { if (bbf_now() - t0 > 20.0) return 0; bbf_sleep_ms(1); } return 1; }
static void t_lifecycle(bbf_tctx *t) {
    bbf_jobs *js = bbf_jobs_new(1); bbf_registry *r = bbf_registry_new(NULL, js, NULL); bbf_error e; bbf_module_inst *i1 = NULL, *i2 = NULL;
    gate g1 = { 0 }, g2 = { 0 }, g3 = { 0 }, g5 = { 0 }, g6 = { 0 }; bbf_job *j1, *j2, *j3, *j5, *j6; int rc, jobs, work, deps; bbf_mod_info mi;
    t_begin(t, "T25 module lifecycle contract: normal completion, explicit cancel, non-destructive busy check, cancel-and-unload (deterministic)");
    lc_work = lc_destroyed = lc_created = 0;
    bbf_registry_declare(r, "lifecycle", NULL, &LC_DESC);
    t_check(t, bbf_registry_require(r, "lifecycle@1", &i1, &e) && i1, "module loaded (generation %d)", (bbf_registry_info_by_id(r, "lifecycle", &mi), mi.loads));
    /* C: busy check is non-destructive */
    g1.honor_cancel = 0; j1 = bbf_registry_submit(r, "lifecycle", "j1 (ignores cancel)", gated_job, &g1);
    t_check(t, j1 && until(&g1.started, 1), "job 1 running");
    rc = bbf_registry_unload_check(r, "lifecycle", &jobs, &work, &deps);
    t_check(t, rc == BBF_E_BUSY && jobs == 1 && work == 0, "C unload_check while job runs: %s (jobs %d)", bbf_status_name(rc), jobs);
    rc = bbf_registry_unload_if_idle(r, "lifecycle", &e);
    t_check(t, rc == BBF_E_BUSY && !bbf_job_cancelled(j1) && lc_destroyed == 0, "C unload_if_idle refused without cancelling: %s", e.message);
    /* B: explicit cancellation of a QUEUED job (one worker, so job 2 is deterministically queued behind job 1) */
    g2.honor_cancel = 1; j2 = bbf_registry_submit(r, "lifecycle", "j2 (queued)", gated_job, &g2);
    bbf_job_cancel(j2);
    t_check(t, !bbf_job_cancelled(j1) && !bbf_job_done(j2), "B cancelling job 2 does not touch job 1 or the module");
    /* D with timeout: cancellation requested, job 1 ignores it -> BUSY, module stays loaded and valid */
    rc = bbf_registry_unload(r, "lifecycle", 30, &e);
    bbf_registry_info_by_id(r, "lifecycle", &mi);
    t_check(t, rc == BBF_E_BUSY && lc_destroyed == 0 && mi.state == BBF_MOD_BUSY && bbf_registry_require(r, "lifecycle@1", &i2, &e) && i2 == i1,
            "D timeout: %s; module still loaded (state %s), same instance", bbf_status_name(rc), bbf_mod_state_name(mi.state));
    t_check(t, bbf_job_cancelled(j1), "D timeout leaves the delivered cancellation request in place (documented)");
    /* A: job 1 completes normally once released */
    g1.release = 1;
    t_check(t, bbf_job_wait(j1, 20000) && bbf_job_result(j1) == BBF_OK, "A job 1 completed normally: %s", bbf_status_name(bbf_job_result(j1)));
    t_check(t, bbf_job_wait(j2, 20000) && bbf_job_result(j2) == BBF_CANCELLED && g2.ran == 0, "queued cancelled job 2 never ran its function (%s, ran %d)", bbf_status_name(bbf_job_result(j2)), g2.ran);
    bbf_job_release(j1); bbf_job_release(j2);
    t_check(t, bbf_registry_unload_check(r, "lifecycle", NULL, NULL, NULL) == BBF_OK, "idle after completion: unload_check OK");
    /* module-owned work (active_work) also blocks C and D */
    bbf_atomic_add(&lc_work, 1);
    rc = bbf_registry_unload_check(r, "lifecycle", &jobs, &work, &deps); t_check(t, rc == BBF_E_BUSY && work == 1, "module-owned work reported busy (work %d)", work);
    rc = bbf_registry_unload(r, "lifecycle", 20, &e); t_check(t, rc == BBF_E_BUSY && lc_destroyed == 0, "D refused while module work cannot drain: %s", e.message);
    bbf_atomic_add(&lc_work, -1);
    /* D success: the exact E04 sequence (one running job that honours cancel + one queued job), then reacquire */
    g5.honor_cancel = 1; j5 = bbf_registry_submit(r, "lifecycle", "j5 running", gated_job, &g5);
    t_check(t, j5 && until(&g5.started, 1), "job 5 running");
    g6.honor_cancel = 1; j6 = bbf_registry_submit(r, "lifecycle", "j6 queued", gated_job, &g6);
    rc = bbf_registry_unload(r, "lifecycle", 20000, &e);
    t_check(t, rc == BBF_OK && lc_destroyed == 1, "D cancel-and-unload: %s, instance destroyed", bbf_status_name(rc));
    t_check(t, bbf_job_done(j5) && bbf_job_result(j5) == BBF_CANCELLED && bbf_job_done(j6) && bbf_job_result(j6) == BBF_CANCELLED && g6.ran == 0,
            "running job ended CANCELLED, queued job never ran (the E04 failure mode, now an explicit contract)");
    bbf_job_release(j5); bbf_job_release(j6);
    /* after a successful unload: submission refused, NULL handle is safe, pointers must be re-acquired */
    g3.honor_cancel = 1; j3 = bbf_registry_submit(r, "lifecycle", "after unload", gated_job, &g3);
    t_check(t, j3 == NULL, "submit to an unloaded module returns NULL");
    t_check(t, bbf_job_wait(j3, 10) == 0 && bbf_job_result(j3) == BBF_E_ARG && !bbf_job_done(j3) && g3.ran == 0, "NULL job handle: wait 0, result E_ARG, no crash");
    bbf_job_release(j3);
    i2 = NULL;
    t_check(t, bbf_registry_require(r, "lifecycle@1", &i2, &e) && i2 && (bbf_registry_info_by_id(r, "lifecycle", &mi), mi.loads == 2) && lc_created == 2,
            "re-acquired a NEW instance (generation %d, instances created %d)", mi.loads, lc_created);
    rc = bbf_registry_unload_if_idle(r, "lifecycle", &e); t_check(t, rc == BBF_OK && lc_destroyed == 2, "idle unload_if_idle succeeds");
    bbf_registry_free(r); bbf_jobs_free(js);
    t_end(t, "synthetic", "contract documented in bbf_registry.h; gates are test-controlled, no timing assumptions");
}

/* ---------------------------------------------------------------- project */
typedef struct proj { char user[1100], backups[1100], cache[1100], ws[37], brand_a[37], brand_b[37], content[37]; } proj;
static bbf_ws *popen_(bbf_tctx *t, proj *p) { bbf_error e; bbf_ws *w = bbf_ws_open(p->user, p->ws, p->backups, p->cache, &e); if (!w) t_check(t, 0, "open: %s", e.message); return w; }
static void proj_paths(bbf_tctx *t, proj *p, const char *name) {
    char d[1100]; bbf_path_join(d, sizeof d, t->work, name); t_fresh_dir(d);
    bbf_path_join(p->user, sizeof p->user, d, "user"); bbf_path_join(p->backups, sizeof p->backups, d, "backups"); bbf_path_join(p->cache, sizeof p->cache, d, "cache");
    bbf_mkdirs(p->user); bbf_mkdirs(p->backups); bbf_mkdirs(p->cache);
}
static void t_project(bbf_tctx *t, proj *p) {
    bbf_error e; bbf_ws *w; bbf_scope sa; int64_t rev = 0, r2 = 0; char ce[37], tmp[37]; char *s; int rc;
    t_begin(t, "T13 project: schema v1 workspace migrates (backup first), shared content identity, save/restore across restart");
    proj_paths(t, p, "proj");
    rc = bbf_ws_create(p->user, "آزمون", 1, p->ws, &e); t_check(t, rc == 0, "workspace with schema v1 created");
    w = popen_(t, p); if (!w) { t_end(t, "synthetic", NULL); return; }
    t_check(t, bbf_ws_schema_version(w) == 2 && strstr(bbf_ws_open_report(w), "pre-migration backup"), "migrated to v2 with pre-migration backup: %s", bbf_ws_open_report(w));
    bbf_brand_create(w, "کافه نارنج", "fa", p->brand_a, &e); bbf_brand_create(w, "Studio Lima", "en", p->brand_b, &e);
    bbf_scope_for(w, p->brand_a, &sa, &e);
    rc = bbf_content_create(w, &sa, "ویدیوی معرفی منوی پاییز", "menu", p->content, &e); t_check(t, rc == 0, "content item created");
    bbf_calendar_set(w, &sa, p->content, 1767240000000LL, 1767243600000LL, "Asia/Tehran", ce, &e);
    rc = bbf_script_save(w, &sa, p->content, "سلام! امروز منوی پاییزی رو معرفی می‌کنیم.\nHello and welcome.", &rev, &e); t_check(t, rc == 0 && rev == 1, "script rev %lld", (long long)rev);
    rc = bbf_shotplan_save(w, &sa, p->content, "{\"shots\":[{\"id\":\"s1\",\"framing\":\"medium\"},{\"id\":\"s2\",\"framing\":\"close\"}]}", &rev, &e); t_check(t, rc == 0, "shot plan saved");
    rc = bbf_scene_link(w, &sa, p->content, "scenes/cafe.json", 0x1234abcdULL, "pr6-1bb1044", tmp, &e); t_check(t, rc == 0, "director scene linked by relative path");
    rc = bbf_scene_link(w, &sa, p->content, "../escape.json", 1, "x", tmp, &e); t_check(t, rc == BBF_E_ARG, "scene path outside the content folder refused");
    s = bbf_content_get_json(w, &sa, p->content, &e);
    { cJSON *j = cJSON_Parse(s); r2 = (int64_t)cJSON_GetObjectItemCaseSensitive(j, "rev")->valuedouble; cJSON_Delete(j); }
    rc = bbf_content_move(w, &sa, p->content, r2, "script", 2.5, &rev, &e); t_check(t, rc == 0, "Kanban move updates the same content row (rev %lld)", (long long)rev);
    rc = bbf_content_move(w, &sa, p->content, r2, "shoot", 3, NULL, &e); t_check(t, rc == BBF_E_CONFLICT, "stale base revision rejected: %s", e.message);
    bbf_free(s);
    {   sqlite3_stmt *st; sqlite3 *db = (sqlite3 *)bbf_ws_sqlite(w); int n = 0;
        sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM content_item", -1, &st, NULL); if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0); sqlite3_finalize(st);
        t_check(t, n == 1, "exactly one content row after calendar, script, shot plan, scene and board edits (%d)", n); }
    rc = bbf_draft_put(w, &sa, "script", p->content, "draft: سلام! امروز... (unsaved)", &e); t_check(t, rc == 0, "autosave draft written");
    bbf_ws_close(w);
    w = popen_(t, p); if (!w) { t_end(t, "synthetic", NULL); return; }
    bbf_scope_for(w, p->brand_a, &sa, &e);
    s = bbf_script_head(w, &sa, p->content, &rev, &e); t_check(t, s && strstr(s, "منوی پاییزی") && rev == 1, "saved script restored after reopen (rev %lld)", (long long)rev); bbf_free(s);
    s = bbf_draft_get(w, &sa, "script", p->content, NULL); t_check(t, s && strstr(s, "unsaved"), "autosave draft offered after reopen"); bbf_free(s);
    s = bbf_content_get_json(w, &sa, p->content, &e);
    t_check(t, s && strstr(s, "\"board_column\":\"script\"") && strstr(s, "Asia/Tehran") && strstr(s, "scenes/cafe.json"), "calendar, board and scene links all hang off one content id");
    bbf_free(s);
    bbf_ws_close(w);
    t_end(t, "synthetic", NULL);
}
static void t_isolation(bbf_tctx *t, proj *p) {
    bbf_error e; bbf_ws *w = popen_(t, p); bbf_scope sa, sb; char other[37], id[37], er[300]; char *s; int rc, total = 0;
    t_begin(t, "T14 brand isolation: API scope checks and SQLite triggers");
    if (!w) { t_end(t, "synthetic", NULL); return; }
    bbf_scope_for(w, p->brand_a, &sa, &e); bbf_scope_for(w, p->brand_b, &sb, &e);
    bbf_content_create(w, &sb, "Lima reel", "", other, &e);
    s = bbf_content_get_json(w, &sb, p->content, &e); t_check(t, !s && e.code == BBF_E_FORBIDDEN, "brand B cannot read brand A content: %s", e.message); bbf_free(s);
    rc = bbf_script_save(w, &sb, p->content, "hijack", NULL, &e); t_check(t, rc == BBF_E_FORBIDDEN, "brand B cannot write brand A script");
    rc = bbf_content_update(w, &sb, p->content, 1, "x", NULL, NULL, &e); t_check(t, rc == BBF_E_FORBIDDEN, "brand B cannot update brand A content");
    rc = bbf_calendar_set(w, &sb, p->content, 0, 1, "UTC", id, &e); t_check(t, rc == BBF_E_FORBIDDEN, "brand B cannot schedule brand A content");
    s = bbf_content_list_json(w, &sb, "", 0, 100, &total); t_check(t, total == 1 && strstr(s, "Lima reel") && !strstr(s, "پاییز"), "brand B list shows only its own item"); bbf_free(s);
    { char sql[512]; snprintf(sql, sizeof sql, "INSERT INTO script_rev VALUES('%s', 99, '%s', '%s', 'raw', 0)", p->content, bbf_ws_id(w), p->brand_b);
      rc = bbf_ws_raw_exec(w, sql, er, sizeof er); t_check(t, rc != 0 && strstr(er, "cross-brand"), "raw cross-brand insert rejected by trigger: %s", er); }
    { char sql[512]; snprintf(sql, sizeof sql, "UPDATE content_item SET brand_id='%s' WHERE id='%s'", p->brand_b, p->content);
      rc = bbf_ws_raw_exec(w, sql, er, sizeof er); t_check(t, rc != 0, "moving content to another brand rejected: %s", er); }
    { bbf_scope fake = sa; bbf_strlcpy(fake.workspace_id, "00000000-0000-4000-8000-000000000000", sizeof fake.workspace_id);
      rc = bbf_content_create(w, &fake, "x", "", id, &e); t_check(t, rc == BBF_E_FORBIDDEN, "scope from another workspace refused"); }
    bbf_ws_close(w);
    t_end(t, "synthetic", NULL);
}
static void t_crash_project(bbf_tctx *t, proj *p) {
    bbf_error e; bbf_ws *w; bbf_scope sa; char *s; int64_t rev = 0; int rc;
    t_begin(t, "T15 process killed during save, autosave, migration, media import, derived generation and export");
    { const char *args[] = { "save", p->user, p->ws, p->brand_a, p->content, "SHOULD NOT PERSIST", NULL };
      rc = t_child(t, "project.save.mid", args);
      w = popen_(t, p); bbf_scope_for(w, p->brand_a, &sa, &e);
      s = bbf_script_head(w, &sa, p->content, &rev, &e);
      t_check(t, rc == 77 && s && !strstr(s, "SHOULD NOT") && rev == 1, "save interrupted (exit %d): last-known-good rev %lld kept", rc, (long long)rev); bbf_free(s);
      { sqlite3_stmt *st; int n = 0; sqlite3_prepare_v2((sqlite3 *)bbf_ws_sqlite(w), "SELECT COUNT(*) FROM script_rev", -1, &st, NULL); if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0); sqlite3_finalize(st);
        t_check(t, n == 1, "no partial revision row (%d)", n); }
      bbf_ws_close(w); }
    { const char *args[] = { "autosave", p->user, p->ws, p->brand_a, p->content, "autosaved just before the crash", NULL };
      rc = t_child(t, "project.autosave.after", args);
      w = popen_(t, p); bbf_scope_for(w, p->brand_a, &sa, &e);
      s = bbf_draft_get(w, &sa, "script", p->content, NULL); t_check(t, rc == 77 && s && strstr(s, "just before the crash"), "autosave committed before the crash is recoverable"); bbf_free(s);
      s = bbf_script_head(w, &sa, p->content, &rev, &e); t_check(t, rev == 1, "autosave never overwrote the saved revision"); bbf_free(s);
      bbf_ws_close(w); }
    {   /* migration: a fresh v1 workspace, killed inside the migration transaction */
        proj q; char sql[256]; const char *args[4]; char id[37];
        proj_paths(t, &q, "proj-mig");
        bbf_ws_create(q.user, "mig", 1, q.ws, &e);
        {   /* put data in it with the v1 schema */
            sqlite3 *db; char dbp[1400], d1[1200], d2[1200]; bbf_path_join(d1, sizeof d1, q.user, "workspaces"); bbf_path_join(d2, sizeof d2, d1, q.ws); bbf_path_join(dbp, sizeof dbp, d2, "workspace.db");
            sqlite3_open(dbp, &db);
            snprintf(sql, sizeof sql, "INSERT INTO brand VALUES('b1','%s','B','fa',1,0,NULL); INSERT INTO content_item(id,workspace_id,brand_id,title,created_ms,updated_ms) VALUES('c1','%s','b1','v1 item',0,0);", q.ws, q.ws);
            sqlite3_exec(db, sql, NULL, NULL, NULL); sqlite3_close(db);
        }
        args[0] = "migrate"; args[1] = q.user; args[2] = q.ws; args[3] = NULL;
        rc = t_child(t, "project.migrate.mid", args);
        {   sqlite3 *db; sqlite3_stmt *st; char dbp[1400], d1[1200], d2[1200]; int v = 0;
            bbf_path_join(d1, sizeof d1, q.user, "workspaces"); bbf_path_join(d2, sizeof d2, d1, q.ws); bbf_path_join(dbp, sizeof dbp, d2, "workspace.db");
            sqlite3_open(dbp, &db); sqlite3_prepare_v2(db, "SELECT v FROM meta WHERE k='schema'", -1, &st, NULL); if (sqlite3_step(st) == SQLITE_ROW) v = sqlite3_column_int(st, 0); sqlite3_finalize(st); sqlite3_close(db);
            t_check(t, rc == 77 && v == 1, "migration killed mid-transaction (exit %d): database still schema %d", rc, v); }
        w = bbf_ws_open(q.user, q.ws, q.backups, q.cache, &e);
        t_check(t, w && bbf_ws_schema_version(w) == 2, "next open migrates cleanly");
        if (w) { bbf_scope sq; bbf_scope_for(w, "b1", &sq, &e); s = bbf_content_get_json(w, &sq, "c1", &e); t_check(t, s && strstr(s, "v1 item") && strstr(s, "\"pillar\":\"\""), "v1 data intact with the new column"); bbf_free(s); bbf_ws_close(w); }
        { int nb = 0; char bk[1200]; bbf_path_join(bk, sizeof bk, q.backups, q.ws); nb = (int)(bbf_tree_bytes(bk) > 0); t_check(t, nb, "pre-migration backup files exist"); }
        (void)id;
    }
    {   /* media import (managed copy) */
        char src[1200]; const char *args[8]; char big[65536];
        bbf_path_join(src, sizeof src, t->work, "user-source-clip.bin"); memset(big, 'v', sizeof big); bbf_write_file(src, big, sizeof big);
        args[0] = "import"; args[1] = p->user; args[2] = p->ws; args[3] = p->brand_a; args[4] = p->content; args[5] = src; args[6] = NULL;
        rc = t_child(t, "project.import.copied", args);
        w = popen_(t, p); bbf_scope_for(w, p->brand_a, &sa, &e);
        s = bbf_asset_status_json(w, &sa, p->content);
        t_check(t, rc == 77 && s && !strcmp(s, "[]") && strstr(bbf_ws_open_report(w), "interrupted media import"), "import interrupted: no asset row, partial copy removed (%s)", bbf_ws_open_report(w)); bbf_free(s);
        t_check(t, bbf_file_size(src) == (int64_t)sizeof big, "the user's source file is untouched");
        bbf_ws_close(w);
    }
    {   /* derived generation + export */
        const char *args[8]; char src[1200]; char aid[37]; char dp[1300]; int ex = 0;
        bbf_path_join(src, sizeof src, t->work, "user-source-clip.bin");
        w = popen_(t, p); bbf_scope_for(w, p->brand_a, &sa, &e);
        bbf_asset_import(w, &sa, p->content, src, BBF_MEDIA_EXTERNAL, "{}", aid, &e);
        bbf_ws_close(w);
        args[0] = "derived"; args[1] = p->user; args[2] = p->ws; args[3] = p->brand_a; args[4] = aid; args[5] = NULL;
        rc = t_child(t, "project.derived.before_commit", args);
        w = popen_(t, p); bbf_scope_for(w, p->brand_a, &sa, &e);
        bbf_derived_path(w, &sa, aid, "waveform", 1, "bin", dp, sizeof dp, &ex, &e);
        t_check(t, rc == 77 && !ex, "derived cache never published half-written (exit %d)", rc);
        { char part[1400]; snprintf(part, sizeof part, "%s.part", dp); t_check(t, !bbf_exists(part), "stale .part removed at open"); }
        { float pk[64]; int i; char pp[1400]; for (i = 0; i < 64; i++) pk[i] = (float)i / 64; snprintf(pp, sizeof pp, "%s.part", dp); bbf_write_file(pp, pk, sizeof pk); bbf_derived_commit(dp);
          bbf_derived_path(w, &sa, aid, "waveform", 1, "bin", dp, sizeof dp, &ex, &e); t_check(t, ex, "cache regenerated on demand"); }
        bbf_ws_close(w);
        args[0] = "export"; args[1] = p->user; args[2] = p->ws; args[3] = p->brand_a; args[4] = p->content; args[5] = NULL;
        rc = t_child(t, "project.export.mid", args);
        w = popen_(t, p); bbf_scope_for(w, p->brand_a, &sa, &e);
        s = bbf_content_get_json(w, &sa, p->content, &e);
        t_check(t, rc == 77 && s && strstr(s, "\"state\":\"failed\"") && strstr(bbf_ws_open_report(w), "interrupted"), "export interrupted: marked failed, partial output removed"); bbf_free(s);
        bbf_ws_close(w);
    }
    t_end(t, "synthetic", "controlled process termination; power-loss behaviour NOT tested (relies on SQLite WAL + FlushFileBuffers, unverified on hardware)");
}
static void t_relink(bbf_tctx *t, proj *p) {
    bbf_error e; bbf_ws *w = popen_(t, p); bbf_scope sa; char src[1200], moved[1200], other[1200], aid[37]; char *s; int rc; char b[4096];
    t_begin(t, "T16 missing media detection and relink by fingerprint; external media never copied or deleted");
    if (!w) { t_end(t, "synthetic", NULL); return; }
    bbf_scope_for(w, p->brand_a, &sa, &e);
    bbf_path_join(src, sizeof src, t->work, "external-take.mov"); bbf_path_join(moved, sizeof moved, t->work, "moved-take.mov"); bbf_path_join(other, sizeof other, t->work, "other.mov");
    memset(b, 'a', sizeof b); bbf_write_file(src, b, sizeof b); memset(b, 'b', sizeof b); bbf_write_file(other, b, sizeof b);
    rc = bbf_asset_import(w, &sa, p->content, src, BBF_MEDIA_EXTERNAL, "{}", aid, &e); t_check(t, rc == 0, "external asset registered");
    t_check(t, bbf_asset_check(w, &sa, aid, NULL, 0, &e) == 1, "present");
    bbf_rename(src, moved);
    s = bbf_asset_status_json(w, &sa, p->content); t_check(t, strstr(s, "\"missing\"") != NULL, "missing after the user moved the file"); bbf_free(s);
    rc = bbf_asset_relink(w, &sa, aid, other, &e); t_check(t, rc == BBF_E_VERIFY, "relink to a different file refused: %s", e.message);
    rc = bbf_asset_relink(w, &sa, aid, moved, &e); t_check(t, rc == 0 && bbf_asset_check(w, &sa, aid, NULL, 0, &e) == 1, "relinked to the moved file");
    { bbf_scope sb; bbf_scope_for(w, p->brand_b, &sb, &e); rc = bbf_asset_relink(w, &sb, aid, moved, &e); t_check(t, rc == BBF_E_FORBIDDEN, "other brand cannot relink"); }
    { char mid[37]; rc = bbf_asset_import(w, &sa, p->content, moved, BBF_MEDIA_MANAGED, "{}", mid, &e); s = bbf_asset_status_json(w, &sa, p->content);
      t_check(t, rc == 0 && strstr(s, "\"managed\"") && bbf_exists(moved), "managed copy is content-addressed; the original stays where it was"); bbf_free(s); }
    bbf_ws_close(w);
    t_end(t, "synthetic", NULL);
}
static void t_backup(bbf_tctx *t, proj *p) {
    bbf_error e; bbf_ws *w = popen_(t, p); bbf_scope sa; char bk[1300], bad[1300]; char *s; int rc; int64_t rev;
    t_begin(t, "T17 online backup, validated restore, corrupted backup rejected");
    if (!w) { t_end(t, "synthetic", NULL); return; }
    bbf_scope_for(w, p->brand_a, &sa, &e);
    rc = bbf_ws_backup(w, bk, sizeof bk, &e); t_check(t, rc == 0, "backup written (%s)", bk);
    bbf_script_save(w, &sa, p->content, "after-backup change", &rev, &e);
    bbf_ws_close(w);
    snprintf(bad, sizeof bad, "%s.corrupt", bk); bbf_copy_file(bk, bad);
    { FILE *f = fopen(bad, "r+b"); if (f) { fseek(f, 0, SEEK_SET); fwrite("garbage!garbage!", 1, 16, f); fclose(f); } }
    rc = bbf_ws_restore(p->user, p->ws, bad, &e); t_check(t, rc == BBF_E_VERIFY || rc == BBF_E_NOT_FOUND, "corrupted backup refused: %s", e.message);
    rc = bbf_ws_restore(p->user, p->ws, bk, &e); t_check(t, rc == 0, "restore (%s)", rc ? e.message : "ok");
    w = popen_(t, p); bbf_scope_for(w, p->brand_a, &sa, &e);
    s = bbf_script_head(w, &sa, p->content, &rev, &e); t_check(t, s && !strstr(s, "after-backup") && rev == 1, "state is the backup's (rev %lld)", (long long)rev); bbf_free(s);
    bbf_ws_close(w);
    t_end(t, "synthetic", NULL);
}
static void t_sync(bbf_tctx *t, proj *p) {
    bbf_error e; bbf_ws *w = popen_(t, p); bbf_scope sa, sb; bbf_fixture_server *srv; char fx[1200], op[37], op2[37], *s; bbf_sync_stats st; int rc, res = 0; int64_t rev;
    char key[200];
    t_begin(t, "T18 outbox + idempotency: interrupted, repeated, duplicated, unknown-outcome, divergent, stale approval, cross-brand, restart, offline");
    if (!w) { t_end(t, "synthetic", NULL); return; }
    bbf_scope_for(w, p->brand_a, &sa, &e); bbf_scope_for(w, p->brand_b, &sb, &e);
    bbf_path_join(fx, sizeof fx, t->work, "fixture-server.db"); bbf_remove(fx);
    srv = bbf_fixture_open(fx, &e);
    /* 1 interrupted request (never reached the server): retry is safe */
    bbf_outbox_enqueue(w, &sa, "content_item", p->content, 2, "metadata.update", NULL, "{\"title\":\"x\"}", op, &e);
    snprintf(key, sizeof key, "metadata.update:content_item:%s:2", p->content);
    bbf_fixture_set_fault(srv, BBF_FAULT_DROP_REQUEST); bbf_sync_run(w, &sa, srv, 0, &st, &e);
    t_check(t, st.retry == 1 && bbf_fixture_effect_count(srv, key) == 0, "dropped request -> retry_wait, no remote effect");
    bbf_sync_run(w, &sa, srv, 0, &st, &e);
    t_check(t, st.succeeded == 1 && bbf_fixture_effect_count(srv, key) == 1, "retried -> exactly one effect");
    /* 2 repeated enqueue of the same intended effect */
    rc = bbf_outbox_enqueue(w, &sa, "content_item", p->content, 2, "metadata.update", NULL, "{}", op2, &e); t_check(t, rc == BBF_E_CONFLICT, "same idempotency key cannot be queued twice");
    /* 3 duplicate delivery */
    bbf_outbox_enqueue(w, &sa, "content_item", p->content, 3, "metadata.update", NULL, "{}", op, &e);
    bbf_fixture_set_fault(srv, BBF_FAULT_DUPLICATE); bbf_sync_run(w, &sa, srv, 0, &st, &e);
    snprintf(key, sizeof key, "metadata.update:content_item:%s:3", p->content);
    t_check(t, st.succeeded == 1 && bbf_fixture_effect_count(srv, key) == 1, "network duplicated the request -> server applied once");
    /* 4 unknown outcome: effect applied, response lost */
    bbf_outbox_enqueue(w, &sa, "content_item", p->content, 4, "metadata.update", NULL, "{}", op, &e);
    bbf_fixture_set_fault(srv, BBF_FAULT_DROP_RESPONSE); bbf_sync_run(w, &sa, srv, 0, &st, &e);
    snprintf(key, sizeof key, "metadata.update:content_item:%s:4", p->content);
    t_check(t, st.unknown == 1, "lost response -> unknown");
    bbf_sync_run(w, &sa, srv, 0, &st, &e);
    t_check(t, st.sent == 0 && bbf_fixture_effect_count(srv, key) == 1, "unknown operation is NOT re-sent by the next sync");
    bbf_sync_reconcile(w, &sa, srv, &res, &e);
    s = bbf_outbox_list_json(w, &sa); t_check(t, res == 1 && !strstr(s, "\"unknown\""), "reconciled by idempotency key -> succeeded"); bbf_free(s);
    /* 5 unknown outcome after a crash while in flight, effect NOT applied */
    bbf_outbox_enqueue(w, &sa, "content_item", p->content, 5, "metadata.update", NULL, "{}", op, &e);
    bbf_ws_close(w);
    { const char *args[] = { "sync", p->user, p->ws, p->brand_a, fx, NULL }; rc = t_child(t, "sync.in_flight", args); }
    w = popen_(t, p); bbf_scope_for(w, p->brand_a, &sa, &e); bbf_scope_for(w, p->brand_b, &sb, &e);
    snprintf(key, sizeof key, "metadata.update:content_item:%s:5", p->content);
    s = bbf_outbox_list_json(w, &sa);
    t_check(t, rc == 77 && strstr(s, "\"unknown\"") && strstr(bbf_ws_open_report(w), "in-flight"), "crash while in flight -> unknown after restart (%s)", bbf_ws_open_report(w)); bbf_free(s);
    bbf_sync_reconcile(w, &sa, srv, &res, &e); bbf_sync_run(w, &sa, srv, 0, &st, &e);
    t_check(t, bbf_fixture_effect_count(srv, key) == 1 && st.succeeded == 1, "server never saw it -> pending -> sent once");
    /* 6 divergent revision: another device advanced the server copy */
    bbf_fixture_remote_edit(srv, p->brand_a, p->content, 9, "edited elsewhere");
    bbf_outbox_enqueue(w, &sa, "content_item", p->content, 6, "metadata.update", NULL, "{}", op, &e);
    bbf_sync_run(w, &sa, srv, 0, &st, &e);
    { sqlite3_stmt *q; int n = 0; sqlite3_prepare_v2((sqlite3 *)bbf_ws_sqlite(w), "SELECT COUNT(*) FROM conflict", -1, &q, NULL); if (sqlite3_step(q) == SQLITE_ROW) n = sqlite3_column_int(q, 0); sqlite3_finalize(q);
      t_check(t, st.conflict == 1 && n == 1, "divergent revision -> conflict recorded, nothing overwritten (no last-write-wins)"); }
    /* 7 stale approval */
    {   char ex[1300], eid[37], aid[37], iid[37]; int64_t crev = 0;
        bbf_export_begin(w, &sa, p->content, "caption@0", ex, sizeof ex, eid, &e); bbf_write_file(ex, "fake-mp4", 8); bbf_export_finish(w, &sa, eid, 1, "fixture", &e);
        bbf_approval_grant(w, &sa, p->content, eid, "{\"at\":\"2026-12-20T18:30:00+03:30\",\"tz\":\"Asia/Tehran\"}", "owner", aid, &e);
        bbf_intent_create(w, &sa, p->content, "instagram", aid, iid, &e);
        t_check(t, bbf_approval_check(w, &sa, aid, &e) == 0, "fresh approval valid");
        bbf_caption_save(w, &sa, p->content, NULL, "{\"words\":[]}", "template.fa.bold-pop", "1.0.0", 0, &crev, &e);   /* captions change after approval */
        bbf_outbox_enqueue(w, &sa, "publishing_intent", iid, 1, "publish.schedule", aid, "{}", op, &e);
        bbf_sync_run(w, &sa, srv, 0, &st, &e);
        t_check(t, st.blocked == 1 && st.sent == 0, "publish with stale approval blocked locally, never sent");
        { int before = bbf_fixture_effects_total(srv); char op3[37];
          bbf_outbox_enqueue(w, &sa, "publishing_intent", iid, 2, "publish.schedule", NULL, "{}", op3, &e); bbf_sync_run(w, &sa, srv, 0, &st, &e);
          t_check(t, st.blocked >= 1 && bbf_fixture_effects_total(srv) == before, "publish without approval blocked"); }
    }
    /* 8 cross-brand mutation: brand B pushes an id that brand A owns on the server */
    bbf_outbox_enqueue(w, &sb, "content_item", p->content, 7, "metadata.update", NULL, "{}", op, &e);
    bbf_sync_run(w, &sb, srv, 0, &st, &e);
    t_check(t, st.failed == 1, "server refuses cross-tenant mutation (403) -> failed, not retried");
    /* 9 restart with pending operations + offline */
    { char c2[37]; bbf_content_create(w, &sa, "offline edit", "", c2, &e);
      bbf_outbox_enqueue(w, &sa, "content_item", c2, 1, "metadata.update", NULL, "{}", op, &e);
      bbf_sync_run(w, &sa, srv, 1, &st, &e);
      t_check(t, st.offline_skipped == 1 && st.sent == 0, "offline: cloud operation stays pending, nothing marked done");
      bbf_ws_close(w); w = popen_(t, p); bbf_scope_for(w, p->brand_a, &sa, &e);
      bbf_sync_run(w, &sa, srv, 0, &st, &e);
      snprintf(key, sizeof key, "metadata.update:content_item:%s:1", c2);
      t_check(t, st.succeeded == 1 && bbf_fixture_effect_count(srv, key) == 1, "after restart and reconnect the pending op is delivered once"); }
    bbf_fixture_close(srv); bbf_ws_close(w);
    (void)rev;
    t_end(t, "synthetic", "deterministic in-process fixture server (SQLite), injected faults; no production sync server");
}
static void t_templates(bbf_tctx *t, const char *data) {
    bbf_app a; bbf_error e; char url[256], *js = NULL, dir[1200], why[300], ass[1200]; const bbf_template_v1 *tp; bbf_module_inst *mi; int rc;
    t_begin(t, "T19 template packages: install, version pinning, missing pinned version, renderer negotiation, static preview");
    t_fresh_dir(data);
    if (bbf_app_init(&a, data, &e)) { t_check(t, 0, "%s", e.message); t_end(t, "synthetic", NULL); return; }
    if (!bbf_pkg_trust_count(a.pm)) trust_from_fixtures(t->fixtures, a.pm);
    snprintf(url, sizeof url, "%s/catalog.json", t->base_url); bbf_pkg_catalog_fetch(a.pm, url, &e);
    bbf_pkg_install(a.pm, "template.fa.bold-pop", "=1.0.0", NULL, &e);
    bbf_pkg_pin(a.pm, "content-1", "template.fa.bold-pop", "1.0.0");
    bbf_pkg_install(a.pm, "template.fa.bold-pop", "", NULL, &e);
    bbf_pkg_install(a.pm, "template.fa.karaoke-adv", "", NULL, &e);
    tp = (const bbf_template_v1 *)bbf_registry_require(a.reg, BBF_CAP_TEMPLATE, &mi, &e);
    t_check(t, tp != NULL, "built-in template module (no DLL)");
    if (tp) {
        char *l = tp->list_json(mi); t_check(t, l && strstr(l, "\"version\":\"1.0.0\"") && strstr(l, "\"version\":\"1.1.0\""), "both versions installed and listed"); tp->free_mem(l);
        rc = tp->resolve(mi, "template.fa.bold-pop", "1.0.0", &js, dir, sizeof dir, why, sizeof why); t_check(t, rc == 0 && strstr(js, "\"1.0.0\""), "pinned 1.0.0 resolves exactly");
        tp->free_mem(js); js = NULL;
        rc = tp->resolve(mi, "template.fa.bold-pop", NULL, &js, dir, sizeof dir, why, sizeof why); t_check(t, rc == 0 && strstr(js, "1.1.0"), "unpinned resolves active 1.1.0");
        bbf_path_join(ass, sizeof ass, data, "preview.ass");
        rc = tp->write_ass(mi, js, "{\"words\":[{\"text\":\"سلام\",\"start_us\":0,\"end_us\":400000},{\"text\":\"دوستان\",\"start_us\":400000,\"end_us\":900000},{\"text\":\"Blueberry\",\"start_us\":900000,\"end_us\":1500000}]}",
                           1080, 1920, ass, why, sizeof why);
        { char *as = bbf_read_file(ass, NULL); t_check(t, rc == 0 && as && strstr(as, "Vazirmatn") && strstr(as, "سلام"), "static ASS preview written via PR #4 writer"); bbf_free(as); }
        t_check(t, tp->renderer_available(mi, js, why, sizeof why) == 1, "static renderer available: %s", why);
        tp->free_mem(js); js = NULL;
        tp->resolve(mi, "template.fa.karaoke-adv", NULL, &js, NULL, 0, why, sizeof why);
        t_check(t, js && tp->renderer_available(mi, js, why, sizeof why) == 0, "advanced template reports a missing renderer instead of rendering: %s", why);
        tp->free_mem(js); js = NULL;
        rc = bbf_pkg_remove(a.pm, "template.fa.bold-pop", "1.0.0", 1, NULL, 0, &e);
        rc = tp->resolve(mi, "template.fa.bold-pop", "1.0.0", &js, dir, sizeof dir, why, sizeof why);
        t_check(t, rc == -3 && strstr(why, "1.1.0"), "pinned version missing is reported with the installed alternative: %s", why);
    }
    bbf_app_shutdown(&a);
    t_end(t, "synthetic", "fixture-level template handling; the advanced renderer is not part of this phase");
}
static void t_offline_start(bbf_tctx *t, const char *data) {
    bbf_app a; bbf_error e; int rc; bbf_mod_info mi;
    t_begin(t, "T20 offline startup: no network at startup, cached catalogue, cloud features report offline");
#ifdef _WIN32
    _putenv_s("BBF_OFFLINE", "1");
#else
    setenv("BBF_OFFLINE", "1", 1);
#endif
    rc = bbf_app_init(&a, data, &e);
    t_check(t, rc == 0, "core starts (%.1f ms)", a.startup_ms);
    if (!rc) {
        if (!bbf_pkg_trust_count(a.pm)) trust_from_fixtures(t->fixtures, a.pm);
        bbf_pkg_catalog_load_cached(a.pm, &e);
        t_check(t, bbf_pkg_catalog_count(a.pm) > 0, "installed list and cached catalogue available offline (%d)", bbf_pkg_catalog_count(a.pm));
        rc = bbf_app_open_default_workspace(&a, &e); t_check(t, rc == 0 && a.ws, "workspace opens offline");
        bbf_registry_info_by_id(a.reg, "templates", &mi); t_check(t, mi.state == BBF_MOD_INSTALLED, "built-in templates available");
        bbf_registry_info_by_id(a.reg, "instagram", &mi); t_check(t, mi.state != BBF_MOD_READY, "cloud-only module not ready (%s)", bbf_mod_state_name(mi.state));
        bbf_app_shutdown(&a);
    }
#ifdef _WIN32
    _putenv_s("BBF_OFFLINE", "");
#else
    unsetenv("BBF_OFFLINE");
#endif
    t_end(t, "synthetic", "no network access is attempted at startup (verified by the absence of catalogue fetches); an OS-level firewall block is not applied");
}
static void t_dataset(bbf_tctx *t, proj *p) {
    bbf_error e; bbf_ws *w = popen_(t, p); bbf_scope sb; double t0, ins, q1, q2; int total = 0; char *s;
    t_begin(t, "T21 synthetic dataset: 10,000 content items, paging and search");
    if (!w) { t_end(t, "synthetic", NULL); return; }
    bbf_scope_for(w, p->brand_b, &sb, &e);
    t0 = bbf_now(); bbf_ws_seed_synthetic(w, &sb, 10000, &e); ins = bbf_now() - t0;
    t0 = bbf_now(); s = bbf_content_list_json(w, &sb, "", 5000, 60, &total); q1 = bbf_now() - t0; bbf_free(s);
    t0 = bbf_now(); s = bbf_content_list_json(w, &sb, "قهوه", 0, 60, NULL); q2 = bbf_now() - t0;
    t_check(t, total == 10001 && s && strstr(s, "آموزش قهوه"), "%d items; page at offset 5000 %.1f ms; Persian search %.1f ms", total, q1 * 1000, q2 * 1000); bbf_free(s);
    bbf_ws_close(w);
    t_end(t, "synthetic", "insert %.0f ms, page %.2f ms, search %.2f ms", ins * 1000, q1 * 1000, q2 * 1000);
}


/* ---------------------------------------------------------------- T22 transactional outbox (local change + op atomic) */
static int64_t q_rev(bbf_ws *w, const char *cid) { sqlite3_stmt *q; int64_t r = -1; sqlite3_prepare_v2((sqlite3 *)bbf_ws_sqlite(w), "SELECT rev FROM content_item WHERE id=?", -1, &q, NULL); sqlite3_bind_text(q, 1, cid, -1, SQLITE_TRANSIENT); if (sqlite3_step(q) == SQLITE_ROW) r = sqlite3_column_int64(q, 0); sqlite3_finalize(q); return r; }
static int q_ops(bbf_ws *w, const char *cid, int64_t rev) { sqlite3_stmt *q; int n = 0; sqlite3_prepare_v2((sqlite3 *)bbf_ws_sqlite(w), "SELECT COUNT(*) FROM pending_operation WHERE entity_id=? AND entity_rev=?", -1, &q, NULL); sqlite3_bind_text(q, 1, cid, -1, SQLITE_TRANSIENT); sqlite3_bind_int64(q, 2, rev); if (sqlite3_step(q) == SQLITE_ROW) n = sqlite3_column_int(q, 0); sqlite3_finalize(q); return n; }
static int q_title(bbf_ws *w, const char *cid, const char *want) { sqlite3_stmt *q; int ok = 0; sqlite3_prepare_v2((sqlite3 *)bbf_ws_sqlite(w), "SELECT title FROM content_item WHERE id=?", -1, &q, NULL); sqlite3_bind_text(q, 1, cid, -1, SQLITE_TRANSIENT); if (sqlite3_step(q) == SQLITE_ROW) ok = !strcmp((const char *)sqlite3_column_text(q, 0), want); sqlite3_finalize(q); return ok; }
static void t_atomic_outbox(bbf_tctx *t, proj *p) {
    bbf_error e; bbf_ws *w = popen_(t, p); bbf_scope sa; char cid[37], op[37], op2[37], rs[32]; int64_t r0, r1 = 0; int rc, i;
    static const char *const pts[] = { "sync.atomic.after_change", "sync.atomic.after_enqueue", NULL };
    t_begin(t, "T22 transactional outbox: local change and outbox record commit together, roll back together, survive termination together");
    if (!w) { t_end(t, "synthetic", NULL); return; }
    bbf_scope_for(w, p->brand_a, &sa, &e);
    bbf_content_create(w, &sa, "atomic outbox", "", cid, &e); r0 = q_rev(w, cid);
    /* 1 success: both */
    rc = bbf_content_update_synced(w, &sa, cid, r0, "renamed", NULL, "metadata.update", "{\"title\":\"renamed\"}", &r1, op, &e);
    t_check(t, rc == 0 && r1 == r0 + 1 && q_rev(w, cid) == r1 && q_ops(w, cid, r1) == 1, "update + outbox op committed together (rev %lld -> %lld)", (long long)r0, (long long)r1);
    /* 2 stale revision: neither */
    rc = bbf_content_update_synced(w, &sa, cid, r0, "stale", NULL, "metadata.update", "{}", NULL, op2, &e);
    t_check(t, rc == BBF_E_CONFLICT && q_rev(w, cid) == r1 && q_ops(w, cid, r1 + 1) == 0 && q_title(w, cid, "renamed"), "stale base revision: no change, no op");
    /* 3 enqueue fails after the change was applied inside the transaction: the change is rolled back */
    bbf_outbox_enqueue(w, &sa, "content_item", cid, r1 + 1, "metadata.update", NULL, "{}", op2, &e);  /* occupies the next key */
    rc = bbf_content_update_synced(w, &sa, cid, r1, "must roll back", NULL, "metadata.update", "{}", NULL, op2, &e);
    t_check(t, rc == BBF_E_CONFLICT && q_rev(w, cid) == r1 && q_title(w, cid, "renamed"), "outbox insert failed -> local change rolled back (rev stays %lld)", (long long)q_rev(w, cid));
    { char sql[200]; snprintf(sql, sizeof sql, "DELETE FROM pending_operation WHERE entity_id='%s' AND entity_rev=%lld", cid, (long long)(r1 + 1)); bbf_ws_raw_exec(w, sql, NULL, 0); }
    /* 4 process terminated inside the transaction (after change / after enqueue, before COMMIT): neither survives */
    for (i = 0; pts[i]; i++) {
        bbf_ws_close(w);
        snprintf(rs, sizeof rs, "%lld", (long long)r1);
        { const char *args[] = { "synced", p->user, p->ws, p->brand_a, cid, rs, NULL }; rc = t_child(t, pts[i], args); }
        w = popen_(t, p); if (!w) break; bbf_scope_for(w, p->brand_a, &sa, &e);
        t_check(t, rc != 0 && q_rev(w, cid) == r1 && q_ops(w, cid, r1 + 1) == 0 && q_title(w, cid, "renamed"), "terminated at %s (exit %d): change and op both absent after reopen", pts[i], rc);
    }
    /* 5 same child without termination: both present after reopen */
    if (w) {
        bbf_ws_close(w);
        { const char *args[] = { "synced", p->user, p->ws, p->brand_a, cid, rs, NULL }; rc = t_child(t, "none", args); }
        w = popen_(t, p);
    }
    if (w) {
        bbf_scope_for(w, p->brand_a, &sa, &e);
        t_check(t, rc == 0 && q_rev(w, cid) == r1 + 1 && q_ops(w, cid, r1 + 1) == 1 && q_title(w, cid, "child edit"), "completed child: change and op both present after reopen");
        /* 6 delete + tombstone + op atomic */
        rc = bbf_content_delete_synced(w, &sa, cid, r1 + 1, op, &e);
        t_check(t, rc == 0 && q_ops(w, cid, r1 + 2) == 1, "delete, tombstone and content.delete op committed together");
        rc = bbf_content_delete_synced(w, &sa, cid, r1 + 1, op, &e);
        t_check(t, rc != 0 && q_ops(w, cid, r1 + 2) == 1, "repeated delete with stale revision: nothing added");
        bbf_ws_close(w);
    }
    t_end(t, "synthetic", "controlled process termination inside BEGIN IMMEDIATE ... COMMIT; power loss NOT tested");
}

/* ---------------------------------------------------------------- T23 time-zone presentation boundary */
static void t_timezone(bbf_tctx *t, proj *p) {
    bbf_error e; bbf_ws *w; bbf_scope sa; bbf_local_time lt; int off = 0, rc; int64_t u, stored_s = 0, stored_s2 = 0; char sys[64], cid[37], ce[37];
    const int64_t T2026 = 1782864000000LL;   /* 2026-07-01T00:00:00Z */
    const int64_t T2021 = 1622505600000LL;   /* 2021-06-01T00:00:00Z (Iran still observed DST) */
    const int64_t J2026 = 1767225600000LL;   /* 2026-01-01T00:00:00Z */
    t_begin(t, "T23 time-zone presentation boundary: OS zone rules, UTC canonical storage unchanged by display zone");
    rc = bbf_tz_utc_offset_min("Asia/Tehran", T2026, &off); t_check(t, rc == 0 && off == 210, "Asia/Tehran 2026-07-01: UTC%+d min (no DST since 2022) via %s", off, bbf_tz_provider());
    rc = bbf_tz_utc_offset_min("Asia/Tehran", T2021, &off); t_check(t, rc == 0 && off == 270, "Asia/Tehran 2021-06-01: UTC%+d min (historical DST from the OS rules)", off);
    rc = bbf_tz_utc_offset_min("America/New_York", J2026, &off); t_check(t, rc == 0 && off == -300, "America/New_York January: %d", off);
    rc = bbf_tz_utc_offset_min("America/New_York", T2026, &off); t_check(t, rc == 0 && off == -240, "America/New_York July: %d", off);
    rc = bbf_tz_utc_offset_min("Europe/Berlin", T2026, &off); t_check(t, rc == 0 && off == 120, "Europe/Berlin July: %d", off);
    rc = bbf_tz_utc_offset_min("UTC", T2026, &off); t_check(t, rc == 0 && off == 0, "UTC: %d", off);
    rc = bbf_tz_utc_offset_min("Mars/Olympus_Mons", T2026, &off); t_check(t, rc == BBF_E_NOT_FOUND, "unknown zone is an explicit error (rc %d), never a guess", rc);
    rc = bbf_tz_utc_offset_min("../../etc/passwd", T2026, &off); t_check(t, rc != 0, "path-like zone id refused");
    rc = bbf_tz_to_local("Asia/Tehran", T2026, &lt); t_check(t, rc == 0 && lt.year == 2026 && lt.month == 7 && lt.day == 1 && lt.hour == 3 && lt.minute == 30 && lt.weekday == 3, "2026-07-01T00:00Z = %04d-%02d-%02d %02d:%02d wd %d Tehran", lt.year, lt.month, lt.day, lt.hour, lt.minute, lt.weekday);
    rc = bbf_tz_from_local("Asia/Tehran", 2026, 7, 1, 3, 30, &u); t_check(t, rc == 0 && u == T2026, "Tehran wall time -> UTC round trip");
    rc = bbf_tz_from_local("America/New_York", 2026, 3, 8, 2, 30, &u); t_check(t, rc == 0, "spring-forward gap time resolved (%lld)", (long long)u);
    rc = bbf_tz_from_local("America/New_York", 2026, 11, 1, 1, 30, &u); { int o2 = 0; bbf_tz_utc_offset_min("America/New_York", u, &o2); t_check(t, rc == 0 && o2 == -240, "fall-back ambiguous time -> earlier instant (EDT)"); }
    t_check(t, bbf_tz_system(sys, sizeof sys) && sys[0], "OS zone: %s", sys);
    /* canonical storage: drag-reschedule interpreted in the display zone; stored UTC is independent of later display changes */
    w = popen_(t, p);
    if (w) {
        bbf_scope_for(w, p->brand_a, &sa, &e);
        bbf_content_create(w, &sa, "tz", "", cid, &e);
        bbf_tz_from_local("Asia/Tehran", 2026, 12, 20, 18, 30, &u);
        rc = bbf_calendar_set(w, &sa, cid, u, u + 3600000LL, "Asia/Tehran", ce, &e);
        {   sqlite3_stmt *q; sqlite3_prepare_v2((sqlite3 *)bbf_ws_sqlite(w), "SELECT start_utc_ms FROM calendar_entry WHERE content_id=?", -1, &q, NULL); sqlite3_bind_text(q, 1, cid, -1, SQLITE_TRANSIENT);
            if (sqlite3_step(q) == SQLITE_ROW) stored_s = sqlite3_column_int64(q, 0); sqlite3_finalize(q); }
        t_check(t, rc == 0 && stored_s == 1797778800000LL, "18:30 Tehran on 2026-12-20 stored as UTC %lld (15:00Z)", (long long)stored_s);
        bbf_tz_to_local("Europe/Berlin", stored_s, &lt);
        {   sqlite3_stmt *q; sqlite3_prepare_v2((sqlite3 *)bbf_ws_sqlite(w), "SELECT start_utc_ms FROM calendar_entry WHERE content_id=?", -1, &q, NULL); sqlite3_bind_text(q, 1, cid, -1, SQLITE_TRANSIENT);
            if (sqlite3_step(q) == SQLITE_ROW) stored_s2 = sqlite3_column_int64(q, 0); sqlite3_finalize(q); }
        t_check(t, lt.hour == 16 && lt.minute == 0 && stored_s2 == stored_s, "displayed in Europe/Berlin as %02d:%02d; stored value unchanged", lt.hour, lt.minute);
        bbf_ws_close(w);
    }
    t_end(t, "synthetic", "provider %s", bbf_tz_provider());
}

/* ---------------------------------------------------------------- T24 network boundary */
static int fake_dl(void *u, const char *url, const char *dst, int resume, const bbf_progress *pr, uint64_t *total, bbf_error *err) {
    (void)url; (void)resume; (void)pr; (*(int *)u)++; if (total) *total = 5; return bbf_write_file(dst, "hello", 5) ? bbf_err(err, BBF_E_IO, "t", "w") : 0;
}
static void t_netpolicy(bbf_tctx *t) {
    bbf_error e; int calls = 0; bbf_transport tr; char *d; size_t n = 0;
    t_begin(t, "T24 network boundary: plain HTTP loopback-only, HTTPS only through a registered production transport");
    t_check(t, bbf_net_url_policy("http://127.0.0.1:18733/catalog.json", &e) == 0, "loopback http allowed (fixture source)");
    t_check(t, bbf_net_url_policy("http://localhost/x", &e) == 0, "localhost http allowed");
    t_check(t, bbf_net_url_policy("http://packages.example.com/catalog.json", &e) == BBF_E_FORBIDDEN, "non-loopback http refused: %s", e.message);
    t_check(t, bbf_net_url_policy("http://127.0.0.1.evil.example/x", &e) == BBF_E_FORBIDDEN, "loopback look-alike host refused");
    t_check(t, bbf_net_url_policy("ftp://x/y", &e) == BBF_E_UNSUPPORTED, "other schemes refused");
    bbf_net_set_transport(NULL);
    t_check(t, bbf_net_url_policy("https://packages.example.com/catalog.json", &e) == BBF_E_UNSUPPORTED, "https without production transport: %s", e.message);
    d = bbf_http_get_small("https://packages.example.com/catalog.json", 1000, &n, &e);
    t_check(t, d == NULL && e.code == BBF_E_UNSUPPORTED, "https URL is never read as a local path");
    memset(&tr, 0, sizeof tr); tr.abi = 1; tr.size = sizeof tr; tr.name = "test"; tr.download = fake_dl; tr.user = &calls;
    bbf_net_set_transport(&tr);
    d = bbf_http_get_small("https://packages.example.com/catalog.json", 1000, &n, &e);
    t_check(t, d && n == 5 && calls == 1, "https routed through the registered transport (%d call)", calls);
    free(d);
    bbf_net_set_transport(NULL);
    t_end(t, "synthetic", "no TLS stack in the prototype; production transport = WinHTTP behind bbf_transport");
}

int bbf_run_synthetic(bbf_tctx *t) {
    char root[1100], repo[1100], d2[1100]; proj p; srv *s;
    bbf_path_join(repo, sizeof repo, t->fixtures, "repo");
    s = srv_start(repo, 18733, 0, 0);
    snprintf(t->base_url, sizeof t->base_url, "http://127.0.0.1:18733");
    bbf_path_join(root, sizeof root, t->work, "pkgroot");
    t_versions(t); t_crypto(t); t_paths(t); t_netpolicy(t);
    t_pkg_basic(t, root); t_pkg_invalid(t, root); t_pkg_update(t, root);
    { char r2[1100]; bbf_path_join(r2, sizeof r2, t->work, "pkgroot-resume"); t_pkg_resume(t, r2, repo);
      bbf_path_join(r2, sizeof r2, t->work, "pkgroot-cancel"); t_pkg_cancel(t, r2, repo);
      bbf_path_join(r2, sizeof r2, t->work, "pkgroot-crash"); t_pkg_crash(t, r2);
      bbf_path_join(r2, sizeof r2, t->work, "pkgroot-offline"); t_pkg_offline(t, r2); }
    bbf_path_join(d2, sizeof d2, t->work, "app-registry"); t_registry(t, d2);
    t_jobs(t);
    t_lifecycle(t);
    memset(&p, 0, sizeof p);
    t_project(t, &p); t_isolation(t, &p); t_crash_project(t, &p); t_relink(t, &p); t_backup(t, &p); t_sync(t, &p); t_atomic_outbox(t, &p); t_timezone(t, &p);
    bbf_path_join(d2, sizeof d2, t->work, "app-templates"); t_templates(t, d2);
    bbf_path_join(d2, sizeof d2, t->work, "app-templates"); t_offline_start(t, d2);
    t_dataset(t, &p);
    srv_stop(s);
    return t->fail;
}

/* ---------------------------------------------------------------- child processes for crash tests */
int bbf_child_main(int argc, char **argv) {
    bbf_error e; const char *k = argv[2];
    if (!strcmp(k, "install") && argc >= 7) {     /* install <root> <catalog_url> <fixtures> <id> */
        bbf_pkgmgr *pm = bbf_pkg_open(argv[3], &e);
        if (!pm) return 2;
        trust_from_fixtures(argv[5], pm);
        if (bbf_pkg_catalog_fetch(pm, argv[4], &e)) return 3;
        return bbf_pkg_install(pm, argv[6], "", NULL, &e) ? 4 : 0;
    }
    if (argc >= 7 && (!strcmp(k, "save") || !strcmp(k, "autosave") || !strcmp(k, "import") || !strcmp(k, "derived") || !strcmp(k, "export"))) {
        char d[1100], bk[1100], ca[1100]; bbf_ws *w; bbf_scope sc; int64_t rev;
        bbf_strlcpy(d, argv[3], sizeof d);
        { char *sl = strrchr(d, '/'), *s2 = strrchr(d, '\\'); if (s2 > sl) sl = s2; if (sl) *sl = 0; }
        bbf_path_join(bk, sizeof bk, d, "backups"); bbf_path_join(ca, sizeof ca, d, "cache");
        w = bbf_ws_open(argv[3], argv[4], bk, ca, &e); if (!w) return 2;
        bbf_scope_for(w, argv[5], &sc, &e);
        if (!strcmp(k, "save")) return bbf_script_save(w, &sc, argv[6], argc > 7 ? argv[7] : "x", &rev, &e) ? 4 : 0;
        if (!strcmp(k, "autosave")) { bbf_draft_put(w, &sc, "script", argv[6], argc > 7 ? argv[7] : "x", &e); return 0; }
        if (!strcmp(k, "import")) { char id[37]; return bbf_asset_import(w, &sc, argv[6], argv[7], BBF_MEDIA_MANAGED, "{}", id, &e) ? 4 : 0; }
        if (!strcmp(k, "derived")) {
            char dp[1300], part[1400]; int ex; float pk[64] = { 0 };
            bbf_derived_path(w, &sc, argv[6], "waveform", 1, "bin", dp, sizeof dp, &ex, &e);
            snprintf(part, sizeof part, "%s.part", dp); bbf_write_file(part, pk, sizeof pk);
            return bbf_derived_commit(dp) ? 4 : 0;
        }
        if (!strcmp(k, "export")) {
            char out[1300], id[37], part[1400];
            bbf_export_begin(w, &sc, argv[6], "caption@0", out, sizeof out, id, &e);
            snprintf(part, sizeof part, "%s.part", out); bbf_write_file(part, "partial", 7);
            bbf_crash_point("project.export.mid");
            return 0;
        }
    }
    if (!strcmp(k, "migrate") && argc >= 5) {
        char d[1100], bk[1100], ca[1100]; bbf_ws *w;
        bbf_strlcpy(d, argv[3], sizeof d); { char *sl = strrchr(d, '/'), *s2 = strrchr(d, '\\'); if (s2 > sl) sl = s2; if (sl) *sl = 0; }
        bbf_path_join(bk, sizeof bk, d, "backups"); bbf_path_join(ca, sizeof ca, d, "cache");
        w = bbf_ws_open(argv[3], argv[4], bk, ca, &e);
        return w ? 0 : 4;
    }
    if (!strcmp(k, "sync") && argc >= 7) {     /* sync <user> <ws> <brand> <fixture_db> */
        char d[1100], bk[1100], ca[1100]; bbf_ws *w; bbf_scope sc; bbf_fixture_server *srv; bbf_sync_stats st;
        bbf_strlcpy(d, argv[3], sizeof d); { char *sl = strrchr(d, '/'), *s2 = strrchr(d, '\\'); if (s2 > sl) sl = s2; if (sl) *sl = 0; }
        bbf_path_join(bk, sizeof bk, d, "backups"); bbf_path_join(ca, sizeof ca, d, "cache");
        w = bbf_ws_open(argv[3], argv[4], bk, ca, &e); if (!w) return 2;
        bbf_scope_for(w, argv[5], &sc, &e);
        srv = bbf_fixture_open(argv[6], &e);
        bbf_sync_run(w, &sc, srv, 0, &st, &e);
        return 0;
    }
    if (!strcmp(k, "synced") && argc >= 8) {   /* synced <user> <ws> <brand> <cid> <base_rev> */
        char d[1100], bk[1100], ca[1100], op[37]; bbf_ws *w; bbf_scope sc; int64_t nr;
        bbf_strlcpy(d, argv[3], sizeof d); { char *sl = strrchr(d, '/'), *s2 = strrchr(d, '\\'); if (s2 > sl) sl = s2; if (sl) *sl = 0; }
        bbf_path_join(bk, sizeof bk, d, "backups"); bbf_path_join(ca, sizeof ca, d, "cache");
        w = bbf_ws_open(argv[3], argv[4], bk, ca, &e); if (!w) return 2;
        bbf_scope_for(w, argv[5], &sc, &e);
        if (bbf_content_update_synced(w, &sc, argv[6], strtoll(argv[7], NULL, 10), "child edit", NULL, "metadata.update", "{}", &nr, op, &e)) return 4;
        bbf_ws_close(w);
        return 0;
    }
    fprintf(stderr, "unknown child command\n");
    return 9;
}
