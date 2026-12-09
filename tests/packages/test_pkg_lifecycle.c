/* End-to-end package lifecycle with signed fixtures over the loopback transport: explicit catalogue fetch, plan with
 * shared-dependency dedupe and incremental size, install, idempotence, immutability, upgrade + retained previous,
 * rollback, pins, dependents, loaded protection, verify/tamper, native entry vs data-only, offline import, removal
 * with fallback, negative paths (replay, expiry, downgrade, substitution, unexpected id, cycle, missing, conflict,
 * incompatible, unsigned, wrong class, revoked via catalogue, bad hash, extra archive content), network failures,
 * cancellation, disk-space preflight and write faults. Owner: D-PACKAGES. */
#include "pkg_fixture.h"
#include "bbf/bbf_net.h"
#include "bbf_check.h"
#include "bbf/bbf_host.h"
#include <stdlib.h>
#include <string.h>

static char g_repo[800];
static fx_key g_data, g_native, g_cat, g_rogue;
static int g_loaded;
static int is_loaded(void *u, const char *id) { (void)u; return g_loaded && !strcmp(id, "bb.mod"); }

static const char *A1 = "font bytes v1\n", *A2 = "font bytes v2!\n", *B1 = "template referencing bb.font\n";
static const char DLL[] = "MZ\x90\x00 fixture native module (not a real PE)";

static char *entries(void) {
    static char buf[16384];
    char e[2048];
    const char *plat = NULL;
    char natplat[64];
    snprintf(natplat, sizeof natplat, "[\"%s\"]", bbf_platform_tag());
    buf[0] = 0;
#define ADD(id, ver, kind, deps, pl) do { fx_catalog_entry(e, sizeof e, g_repo, id, ver, kind, deps, pl); if (buf[0]) strcat(buf, ","); strcat(buf, e); } while (0)
    ADD("bb.font", "1.0.0", "font", "[]", plat);
    ADD("bb.font", "1.1.0", "font", "[]", plat);
    ADD("bb.tpl", "1.0.0", "template-pack", "[{\"id\":\"bb.font\",\"version\":\"^1.0.0\"}]", plat);
    ADD("bb.tpl2", "1.0.0", "template-pack", "[{\"id\":\"bb.font\",\"version\":\"^1.0.0\"}]", plat);
    ADD("bb.mod", "1.0.0", "native_module", "[]", natplat);
    ADD("bb.cyc.a", "1.0.0", "font", "[{\"id\":\"bb.cyc.b\",\"version\":\"^1.0.0\"}]", plat);
    ADD("bb.cyc.b", "1.0.0", "font", "[{\"id\":\"bb.cyc.a\",\"version\":\"^1.0.0\"}]", plat);
    ADD("bb.miss", "1.0.0", "font", "[{\"id\":\"bb.nowhere\",\"version\":\"^1.0.0\"}]", plat);
    ADD("bb.conf", "1.0.0", "font", "[{\"id\":\"bb.tpl\",\"version\":\"^1.0.0\"},{\"id\":\"bb.font\",\"version\":\"^2.0.0\"}]", plat);
    ADD("bb.arm", "1.0.0", "font", "[]", "[\"windows-arm64-not-this\"]");
    ADD("bb.wrongclass", "1.0.0", "font", "[]", plat);
    ADD("bb.extra", "1.0.0", "font", "[]", plat);
    ADD("bb.liar", "1.0.0", "font", "[]", plat);
#undef ADD
    return buf;
}

static void build_repo(void) {
    char sha[65];
    fx_entry f1[] = { { "fonts/vazir.ttf", A1, strlen(A1) }, { "LICENSE.txt", "OFL", 3 } };
    fx_entry f2[] = { { "fonts/vazir.ttf", A2, strlen(A2) }, { "LICENSE.txt", "OFL", 3 } };
    fx_entry ft[] = { { "templates/t.json", B1, strlen(B1) } };
    static char em[1024];
    fx_entry fm[] = { { "bin/mod.dll", DLL, sizeof DLL - 1 }, { "engine.manifest.json", em, 0 } };   /* N-12: signed engine manifest */
    fx_engine_manifest(em, sizeof em, "bb.mod", "1.0.0", FX_ECHO_PROVIDES, "[]");
    fm[1].len = strlen(em);
    fx_package(g_repo, &g_data, "bb.font", "1.0.0", "font", "\"capabilities\":[\"font.fa@1\"],", f1, 2, sha);
    fx_package(g_repo, &g_data, "bb.font", "1.1.0", "font", "\"capabilities\":[\"font.fa@1\"],", f2, 2, sha);
    fx_package(g_repo, &g_data, "bb.tpl", "1.0.0", "template-pack", "\"dependencies\":[{\"id\":\"bb.font\",\"version\":\"^1.0.0\"}],", ft, 1, sha);
    { fx_entry ft2[] = { { "templates/t2.json", "second template\n", 16 } };
      fx_package(g_repo, &g_data, "bb.tpl2", "1.0.0", "template-pack", "\"dependencies\":[{\"id\":\"bb.font\",\"version\":\"^1.0.0\"}],", ft2, 1, sha); }
    fx_package(g_repo, &g_native, "bb.mod", "1.0.0", "native_module", "\"module_abi\":1,\"entry\":\"bin/mod.dll\",\"capabilities\":[\"echo@1\"],", fm, 2, sha);
    fx_package(g_repo, &g_data, "bb.cyc.a", "1.0.0", "font", "\"dependencies\":[{\"id\":\"bb.cyc.b\",\"version\":\"^1.0.0\"}],", f1, 1, sha);
    fx_package(g_repo, &g_data, "bb.cyc.b", "1.0.0", "font", "\"dependencies\":[{\"id\":\"bb.cyc.a\",\"version\":\"^1.0.0\"}],", f1, 1, sha);
    fx_package(g_repo, &g_data, "bb.miss", "1.0.0", "font", "\"dependencies\":[{\"id\":\"bb.nowhere\",\"version\":\"^1.0.0\"}],", f1, 1, sha);
    fx_package(g_repo, &g_data, "bb.conf", "1.0.0", "font", "\"dependencies\":[{\"id\":\"bb.tpl\",\"version\":\"^1.0.0\"},{\"id\":\"bb.font\",\"version\":\"^2.0.0\"}],", f1, 1, sha);
    fx_package(g_repo, &g_data, "bb.arm", "1.0.0", "font", "", f1, 1, sha);
    fx_package(g_repo, &g_native, "bb.wrongclass", "1.0.0", "font", "", f1, 1, sha);     /* data package signed by the native key */
    fx_package(g_repo, &g_data, "bb.extra", "1.0.0", "font", "", f1, 1, sha);
    {   /* bb.extra: archive gains an unlisted file after signing (inventory mismatch); hash/size re-signed honestly */
        fx_entry fx2[] = { { "fonts/vazir.ttf", A1, strlen(A1) }, { "smuggled.txt", "x", 1 } };
        char zp[900], mp[900], *m, *ns, *p, *sig, zsha[65], old[65];
        uint64_t zb = 0;
        size_t ml;
        snprintf(zp, sizeof zp, "%s/bb.extra-1.0.0.zip", g_repo);
        snprintf(mp, sizeof mp, "%s/bb.extra-1.0.0.manifest.json", g_repo);
        bbf_sha256_file(zp, old, &zb);
        fx_zip(zp, fx2, 2);
        bbf_sha256_file(zp, zsha, &zb);
        m = fx_read(mp, &ml);
        ns = (char *)malloc(ml + 64);
        p = strstr(m, old);
        memcpy(ns, m, (size_t)(p - m));
        strcpy(ns + (p - m), zsha);
        strcat(ns, p + 64);
        { char *b = strstr(ns, "\"bytes\":"); char tail[8192]; char *q = b + 8; while (*q >= '0' && *q <= '9') q++; strcpy(tail, q); sprintf(b, "\"bytes\":%llu%s", (unsigned long long)zb, tail); }
        fx_write_str(mp, ns);
        sig = fx_sign(&g_data, PKG_DOMAIN_MANIFEST, ns, strlen(ns));
        { char sp[920]; snprintf(sp, sizeof sp, "%s.sig", mp); fx_write_str(sp, sig); }
        bbf_free(sig); bbf_free(m); free(ns);
    }
    fx_package(g_repo, &g_data, "bb.liar", "1.0.0", "font", "", f1, 1, sha);
    {   /* bb.liar: the catalogue entry points at bb.font's manifest (unexpected package id) */
        char a[900], b[900], *m; size_t ml;
        snprintf(a, sizeof a, "%s/bb.font-1.0.0.manifest.json", g_repo); snprintf(b, sizeof b, "%s/bb.liar-1.0.0.manifest.json", g_repo);
        m = fx_read(a, &ml); fx_write(b, m, ml); bbf_free(m);
        snprintf(a, sizeof a, "%s/bb.font-1.0.0.manifest.json.sig", g_repo); snprintf(b, sizeof b, "%s/bb.liar-1.0.0.manifest.json.sig", g_repo);
        m = fx_read(a, &ml); fx_write(b, m, ml); bbf_free(m);
    }
}

static void trust(bbf_pkgmgr *pm) {
    bbf_error e;
    bbf_pkg_trust_add(pm, g_data.id, g_data.pub, "data,model,asset,placeholder", &e);
    bbf_pkg_trust_add(pm, g_native.id, g_native.pub, "native", &e);
    bbf_pkg_trust_add(pm, g_cat.id, g_cat.pub, "catalog", &e);
}

static int g_ref_mode;   /* 0 none, 1 error, 2 one reference */
static int fx_refs(void *u, const char *id, const char *ver, int *count, bbf_error *err) {
    (void)u; (void)id; (void)ver;
    if (g_ref_mode == 1) { *count = -1; return bbf_err(err, BBF_E_IO, "storage", "fixture: workspace unreadable"); }
    *count = g_ref_mode == 2 ? 1 : 0;
    return BBF_OK;
}

static int has(const char *json, const char *needle) { return json && strstr(json, needle) != NULL; }

typedef struct prog { int calls; double last; volatile int cancel; int cancel_at_stage; } prog;
static void on_prog(void *u, double f, const char *stage) {
    prog *p = (prog *)u;
    p->calls++;
    p->last = f;
    if (p->cancel_at_stage && stage && !strcmp(stage, "extract")) p->cancel = 1;
}

int main(void) {
    bbf_error e;
    char root[600], v[64], d[900], impact[512], *j = NULL;
    bbf_pkgmgr *pm;
    fx_transport ft;
    int rc;
    int64_t far = bbf_unix_ms() + 86400000LL;
    bbf_platform_init(&e);
    fx_root(root, sizeof root, "life");
    snprintf(g_repo, sizeof g_repo, "%s/repo", root);
    bbf_mkdirs(g_repo);
    fx_key_make(&g_data, "test-data", 11);
    fx_key_make(&g_native, "test-native", 12);
    fx_key_make(&g_cat, "test-catalog", 13);
    fx_key_make(&g_rogue, "test-rogue", 14);
    build_repo();
    CHECK(fx_catalog(g_repo, &g_cat, 10, far, entries(), NULL) == BBF_OK);
    fx_transport_init(&ft, g_repo);

    pm = fx_open(root, &e);
    CHECK(pm != NULL);
    if (!pm) return CHECK_DONE("test_pkg_lifecycle");
    trust(pm);
    bbf_pkg_set_loaded_query(pm, is_loaded, NULL);

    /* ---- clean start: nothing installed, no network was touched at open */
    j = bbf_pkg_list_json(pm, &e);
    CHECK(has(j, "\"packages\":[]") && has(j, "test-fixture"));
    bbf_free(j);
    CHECK(ft.requests == 0);
    CHECK(bbf_pkg_install(pm, "bb.font", "*", NULL, &e) == BBF_E_STATE);         /* no catalogue yet */
    CHECK(bbf_net_authorized() == 0 && bbf_pkg_catalog_fetch(pm, FX_URL "/catalog.json", &e) == BBF_E_FORBIDDEN);   /* bbf_net, not authorized */
    bbf_pkg__set_transport(pm, &ft.t);
    CHECK(bbf_pkg_catalog_fetch(pm, "http://example.com/catalog.json", &e) == BBF_E_FORBIDDEN);
    CHECK(bbf_pkg_catalog_fetch(pm, "\\\\evil\\share\\catalog.json", &e) != BBF_OK);
    /* ---- catalogue: network down, rate limit, then success */
    ft.fail_mode = 1;
    CHECK(bbf_pkg_catalog_fetch(pm, FX_URL "/catalog.json", &e) == BBF_E_NETWORK);
    ft.fail_mode = 3;
    CHECK(bbf_pkg_catalog_fetch(pm, FX_URL "/catalog.json", &e) == BBF_E_BUSY);
    ft.fail_mode = 0;
    rc = bbf_pkg_catalog_fetch(pm, FX_URL "/catalog.json", &e);
    if (rc) printf("catalog: %s\n", e.message);
    CHECK(rc == BBF_OK);
    j = bbf_pkg_catalog_json(pm, &e);
    CHECK(has(j, "\"state\":\"available\"") && has(j, "\"state\":\"incompatible\"") && has(j, "\"serial\":10"));
    bbf_free(j);

    /* ---- plan: shared dependency once, incremental size */
    rc = bbf_pkg_plan(pm, "bb.tpl", "^1.0.0", &j, &e);
    CHECK(rc == BBF_OK);
    CHECK(has(j, "\"id\":\"bb.font\",\"version\":\"1.1.0\",\"action\":\"install\"") && has(j, "\"id\":\"bb.tpl\""));
    bbf_free(j);
    CHECK(bbf_pkg_plan(pm, "bb.cyc.a", NULL, &j, &e) == BBF_E_DEPENDENCY && strstr(e.message, "cycle"));
    CHECK(bbf_pkg_plan(pm, "bb.miss", NULL, &j, &e) == BBF_E_DEPENDENCY);
    CHECK(bbf_pkg_plan(pm, "bb.conf", NULL, &j, &e) == BBF_E_DEPENDENCY && strstr(e.message, "conflicting"));
    CHECK(bbf_pkg_plan(pm, "bb.arm", NULL, &j, &e) == BBF_E_INCOMPATIBLE);
    CHECK(bbf_pkg_plan(pm, "bb.nothing", NULL, &j, &e) == BBF_E_NOT_FOUND);
    CHECK(bbf_pkg_plan(pm, "bb.font", "=1.0", &j, &e) == BBF_E_ARG);              /* invalid range refused (bbf_version_range_valid) */
    CHECK(bbf_pkg_plan(pm, "bb.font", "^1", &j, &e) == BBF_OK); bbf_free(j);    /* partial caret operand is a valid v1.1.0 range */

    /* ---- install closure: dependency first, installed once, then reused */
    {
        prog p; bbf_progress pr;
        memset(&p, 0, sizeof p);
        pr.user = &p; pr.report = on_prog; pr.cancel = &p.cancel;
        rc = bbf_pkg_install(pm, "bb.tpl", "^1.0.0", &pr, &e);
        if (rc) printf("install tpl: %s\n", e.message);
        CHECK(rc == BBF_OK && p.calls > 0 && p.last == 1.0);
    }
    CHECK(bbf_pkg_active(pm, "bb.font", v, sizeof v, d, sizeof d) == 1 && !strcmp(v, "1.1.0"));
    {   char f[1000]; snprintf(f, sizeof f, "%s/fonts/vazir.ttf", d); { size_t n; char *x = fx_read(f, &n); CHECK(x && n == strlen(A2) && !memcmp(x, A2, n)); bbf_free(x); } }
    {
        int before = ft.downloads;
        CHECK(bbf_pkg_plan(pm, "bb.tpl2", NULL, &j, &e) == BBF_OK && has(j, "\"action\":\"reuse\"") && has(j, "\"download_bytes\":"));
        bbf_free(j);
        CHECK(bbf_pkg_install(pm, "bb.tpl2", NULL, NULL, &e) == BBF_OK);
        CHECK(ft.downloads == before + 1);                                   /* only bb.tpl2's archive: font shared */
        CHECK(bbf_pkg_install(pm, "bb.tpl2", NULL, NULL, &e) == BBF_OK && ft.downloads == before + 1);   /* idempotent */
    }
    CHECK(bbf_pkg_provider(pm, "font.fa@1", v, sizeof v) == BBF_OK && !strcmp(v, "bb.font"));
    CHECK(bbf_pkg_provider(pm, "nothing@1", v, sizeof v) == BBF_E_UNAVAILABLE);

    /* ---- explicit older install below the floor = unauthorised downgrade */
    CHECK(bbf_pkg_install(pm, "bb.font", "=1.0.0", NULL, &e) == BBF_E_CONFLICT);

    /* ---- negative installs */
    CHECK(bbf_pkg_install(pm, "bb.wrongclass", NULL, NULL, &e) == BBF_E_UNTRUSTED);   /* native key signed a data pkg */
    rc = bbf_pkg_install(pm, "bb.extra", NULL, NULL, &e);                           /* unlisted archive content */
    CHECK(rc == BBF_E_VERIFY || rc == BBF_E_UNSAFE);
    CHECK(bbf_pkg_install(pm, "bb.liar", NULL, NULL, &e) == BBF_E_VERIFY);            /* catalogue hash != manifest */
    CHECK(bbf_pkg_active(pm, "bb.extra", NULL, 0, NULL, 0) == 0 && bbf_pkg_active(pm, "bb.liar", NULL, 0, NULL, 0) == 0);

    /* ---- native module: entry verification, loaded protection */
    rc = bbf_pkg_install(pm, "bb.mod", NULL, NULL, &e);
    if (rc) printf("install mod: %s\n", e.message);
    CHECK(rc == BBF_OK);
    {
        char dll[1024];
        /* PH03 A03 R3 (spec change for 1.4.0): the legacy entry point refuses signed engine packages; the v1.4 path
         * returns the verified entry (and its signed hash after the path) */
        CHECK(bbf_pkg_native_entry(pm, "bb.mod", dll, sizeof dll, &e) == BBF_E_INCOMPATIBLE && !dll[0]);
        {
            uint32_t fl0 = 0;
            CHECK(bbf_pkg_native_entry_ex(pm, "bb.mod", dll, sizeof dll, &fl0, &e) == BBF_OK && strstr(dll, "mod.dll") && (fl0 & BBF_PKG_ENTRY_ENGINE));
            CHECK(!strncmp(dll + strlen(dll) + 1, "sha256=", 7));
        }
        CHECK(bbf_pkg_native_entry(pm, "bb.font", dll, sizeof dll, &e) == BBF_E_UNTRUSTED);   /* data-only: never code */
        CHECK(bbf_pkg_native_entry(pm, "bb.absent", dll, sizeof dll, &e) == BBF_E_UNAVAILABLE);
        {   /* public trust gate (v1.2.0 D-05, A's adapter src/app/bbf_pkg_gate.c) over D's entry verification */
            bbf_trust_gate g;
            /* PH03 CR-D2 (A): the v1.2 member never hands a signed engine package to a host that cannot verify it;
             * the v1.4 member returns it flagged as an engine package */
            CHECK(bbf_pkg_trust_gate(pm, &g, &e) == BBF_OK && g.verify_native_entry(g.user, "bb.mod", dll, sizeof dll, &e) == BBF_E_INCOMPATIBLE && !dll[0]);
            {
                uint32_t fl = 0;
                CHECK(g.verify_native_entry_ex(g.user, "bb.mod", dll, sizeof dll, &fl, &e) == BBF_OK && (fl & BBF_TRUST_ENTRY_ENGINE) && strstr(dll, "mod.dll"));
            }
            CHECK(g.verify_native_entry(g.user, "bb.font", dll, sizeof dll, &e) == BBF_E_UNTRUSTED);   /* data class: never loads */
            CHECK(g.package_state(g.user, "bb.mod", v, sizeof v) == BBF_CAP_INSTALLED && g.package_state(g.user, "x.y", v, sizeof v) == BBF_CAP_NOT_INSTALLED);
            CHECK(bbf_pkg_trust_gate(NULL, &g, &e) == BBF_E_ARG && g.verify_native_entry == NULL);  /* fail closed */
        }
        g_loaded = 1;
        CHECK(bbf_pkg_remove(pm, "bb.mod", NULL, 1, impact, sizeof impact, &e) == BBF_E_BUSY && strstr(impact, "loaded"));
        j = bbf_pkg_list_json(pm, &e);
        CHECK(has(j, "\"loaded\":true"));
        bbf_free(j);
        g_loaded = 0;
        /* tamper the installed DLL: entry verification fails closed and the package is marked broken */
        {
            char p2[1100];
            bbf_pkg_active(pm, "bb.mod", NULL, 0, d, sizeof d);
            snprintf(p2, sizeof p2, "%s/bin/mod.dll", d);
            fx_write_str(p2, "MZ tampered");
            CHECK(bbf_pkg_native_entry(pm, "bb.mod", dll, sizeof dll, &e) == BBF_E_VERIFY);
            CHECK(bbf_pkg_native_entry(pm, "bb.mod", dll, sizeof dll, &e) == BBF_E_VERIFY);   /* stays broken */
        }
        CHECK(bbf_pkg_remove(pm, "bb.mod", NULL, 0, impact, sizeof impact, &e) == BBF_OK);
        CHECK(bbf_pkg_active(pm, "bb.mod", NULL, 0, NULL, 0) == 0);
    }

    /* ---- verify + tamper detection on data */
    CHECK(bbf_pkg_verify(pm, "bb.font", &e) == BBF_OK);
    {
        char p2[1100], *o; size_t on;
        bbf_pkg_active(pm, "bb.font", NULL, 0, d, sizeof d);
        snprintf(p2, sizeof p2, "%s/LICENSE.txt", d);
        o = fx_read(p2, &on);
        fx_write_str(p2, "EVIL");
        CHECK(bbf_pkg_verify(pm, "bb.font", &e) == BBF_E_VERIFY);
        CHECK(bbf_pkg_active(pm, "bb.font", NULL, 0, NULL, 0) == 0);          /* broken is not active-usable */
        fx_write(p2, o, on);
        bbf_free(o);
        CHECK(bbf_pkg_verify(pm, "bb.font", &e) == BBF_OK && bbf_pkg_active(pm, "bb.font", NULL, 0, NULL, 0) == 1);
    }

    /* ---- pins, dependents, rollback */
    CHECK(bbf_pkg_pin(pm, "proj-1", "bb.font", "1.1.0", &e) == BBF_OK);
    CHECK(bbf_pkg_pin(pm, "proj-1", "bb.font", "1.1.0", &e) == BBF_OK);          /* idempotent */
    CHECK(bbf_pkg_pin(pm, "proj-1", "bb.font", "9.9.9", &e) == BBF_E_NOT_FOUND);
    CHECK(bbf_pkg_pin(pm, "proj-1", "bb.font", "1.1", &e) == BBF_E_ARG);
    CHECK(bbf_pkg_remove(pm, "bb.font", "1.1.0", 1, impact, sizeof impact, &e) == BBF_E_BUSY && strstr(impact, "proj-1"));   /* force never overrides a pin */
    CHECK(bbf_pkg__unpin_project(pm, "proj-1") == BBF_OK);
    CHECK(bbf_pkg_remove(pm, "bb.font", NULL, 0, impact, sizeof impact, &e) == BBF_E_DEPENDENCY && strstr(impact, "bb.tpl"));
    CHECK(bbf_pkg_rollback(pm, "bb.font", &e) == BBF_E_STATE);                   /* nothing retained yet */
    CHECK(bbf_pkg_rollback(pm, "bb.unknown", &e) == BBF_E_NOT_FOUND);

    /* ---- offline import of the older version is a downgrade (floor 1.1.0) -> refused */
    CHECK(bbf_pkg_import(pm, g_repo, "bb.font", "1.0.0", NULL, &e) == BBF_E_CONFLICT);
    CHECK(bbf_pkg_import(pm, "\\\\server\\share", "bb.font", "1.0.0", NULL, &e) == BBF_E_FORBIDDEN);   /* F-09 */
    CHECK(bbf_pkg_import(pm, "\\\\?\\GLOBALROOT\\Device\\Mup\\srv\\share", "bb.font", "1.0.0", NULL, &e) == BBF_E_FORBIDDEN);   /* F-21 NT namespace */
    {   /* v1.1.0: extraction refuses non-local archive and destination before opening anything */
        bbf_extract_limits lim; lim.max_total_bytes = 1024; lim.max_file_bytes = 1024; lim.max_files = 4; lim.max_ratio = 10;
        CHECK(bbf_extract_zip_safe("//server/share/a.zip", "x-out", &lim, 0, &e) == BBF_E_FORBIDDEN);
        CHECK(bbf_extract_zip_safe("a.zip", "\\\\server\\share\\out", &lim, 0, &e) == BBF_E_FORBIDDEN);
    }
    CHECK(bbf_pkg_import(pm, g_repo, "bb.font", "1.0", NULL, &e) == BBF_E_ARG);

    bbf_pkg_close(pm);

    /* ---- second manager on the same roots: persisted state, retained previous version, rollback */
    {
        char root2[700];
        bbf_pkgmgr *p2;
        fx_root(root2, sizeof root2, "life2");
        p2 = fx_open(root2, &e);
        trust(p2);
        bbf_pkg__set_transport(p2, &ft.t);
        CHECK(bbf_pkg_catalog_fetch(p2, FX_URL "/catalog.json", &e) == BBF_OK);
        CHECK(bbf_pkg_install(p2, "bb.font", "=1.0.0", NULL, &e) == BBF_OK);
        CHECK(bbf_pkg_install(p2, "bb.font", "^1.0.0", NULL, &e) == BBF_OK);
        CHECK(bbf_pkg_active(p2, "bb.font", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.1.0"));
        CHECK(bbf_pkg_pin(p2, "proj-old", "bb.font", "1.0.0", &e) == BBF_OK);      /* exact pin on the older version */
        CHECK(bbf_pkg_rollback(p2, "bb.font", &e) == BBF_OK);
        CHECK(bbf_pkg_active(p2, "bb.font", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.0.0"));
        CHECK(bbf_pkg_rollback(p2, "bb.font", &e) == BBF_OK);                       /* and forward again */
        CHECK(bbf_pkg_active(p2, "bb.font", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.1.0"));
        CHECK(bbf_pkg_remove(p2, "bb.font", "1.0.0", 0, impact, sizeof impact, &e) == BBF_E_BUSY);   /* pinned old version kept */
        {   /* D-03 GC guard through an external reference provider (fixture for C's bbf_store_package_referenced) */
            pkg_refs r; r.user = NULL; r.referenced = fx_refs;
            CHECK(bbf_pkg__set_refs(p2, &r) == BBF_OK);
            g_ref_mode = 1;
            CHECK(bbf_pkg_remove(p2, "bb.font", "1.1.0", 1, impact, sizeof impact, &e) == BBF_E_BUSY && strstr(impact, "unavailable"));   /* fail-closed */
            g_ref_mode = 2;
            CHECK(bbf_pkg_remove(p2, "bb.font", "1.1.0", 1, impact, sizeof impact, &e) == BBF_E_BUSY && strstr(impact, "referenced"));
            g_ref_mode = 0;
            CHECK(bbf_pkg_active(p2, "bb.font", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.1.0"));
        }
        CHECK(bbf_pkg_remove(p2, "bb.font", "1.1.0", 0, impact, sizeof impact, &e) == BBF_OK);       /* active removed -> fallback */
        bbf_pkg__set_refs(p2, NULL);
        CHECK(bbf_pkg_active(p2, "bb.font", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.0.0"));
        bbf_pkg_close(p2);
        p2 = fx_open(root2, &e);                                                     /* persisted across restart */
        CHECK(p2 && bbf_pkg_active(p2, "bb.font", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.0.0"));
        if (p2) printf("recovery after restart: %s\n", bbf_pkg_recovery_report(p2));
        CHECK(p2 && strstr(bbf_pkg_recovery_report(p2), "clean") != NULL);
        /* signed catalogue revocation: after revoking the data key nothing it signed verifies */
        trust(p2);
        bbf_pkg__set_transport(p2, &ft.t);
        CHECK(bbf_pkg_catalog_load_cached(p2, &e) == BBF_OK);                       /* offline view, re-verified */
        CHECK(fx_catalog(g_repo, &g_cat, 11, far, entries(), "\"revoked_keys\":[\"test-data\"],") == BBF_OK);
        CHECK(bbf_pkg_catalog_fetch(p2, FX_URL "/catalog.json", &e) == BBF_OK);
        CHECK(bbf_pkg_verify(p2, "bb.font", &e) == BBF_E_UNTRUSTED);
        bbf_pkg_close(p2);
        p2 = fx_open(root2, &e);
        trust(p2);                                                                   /* re-adding the key cannot undo it */
        CHECK(bbf_pkg_verify(p2, "bb.font", &e) == BBF_E_UNTRUSTED);
        bbf_pkg_close(p2);
        bbf_rmtree(root2);
    }

    /* ---- catalogue replay / rollback / expiry / tamper on a fresh manager */
    {
        char root3[700], cp[900], *c;
        size_t cn;
        bbf_pkgmgr *p3;
        fx_root(root3, sizeof root3, "life3");
        p3 = fx_open(root3, &e);
        trust(p3);
        bbf_pkg__set_transport(p3, &ft.t);
        CHECK(fx_catalog(g_repo, &g_cat, 20, far, entries(), NULL) == BBF_OK);
        CHECK(bbf_pkg_catalog_fetch(p3, FX_URL "/catalog.json", &e) == BBF_OK);
        CHECK(bbf_pkg_catalog_fetch(p3, FX_URL "/catalog.json", &e) == BBF_OK);     /* same bytes, same serial: fine */
        CHECK(fx_catalog(g_repo, &g_cat, 19, far, entries(), NULL) == BBF_OK);
        CHECK(bbf_pkg_catalog_fetch(p3, FX_URL "/catalog.json", &e) == BBF_E_VERIFY && strstr(e.message, "replay"));
        CHECK(fx_catalog(g_repo, &g_cat, 20, far + 1, entries(), NULL) == BBF_OK);  /* same serial, different bytes */
        CHECK(bbf_pkg_catalog_fetch(p3, FX_URL "/catalog.json", &e) == BBF_E_VERIFY);
        CHECK(fx_catalog(g_repo, &g_cat, 21, bbf_unix_ms() - 1, entries(), NULL) == BBF_OK);
        CHECK(bbf_pkg_catalog_fetch(p3, FX_URL "/catalog.json", &e) == BBF_E_VERIFY && strstr(e.message, "expired"));
        CHECK(fx_catalog(g_repo, &g_data, 22, far, entries(), NULL) == BBF_OK);     /* signed by a non-catalogue key */
        CHECK(bbf_pkg_catalog_fetch(p3, FX_URL "/catalog.json", &e) == BBF_E_UNTRUSTED);
        CHECK(fx_catalog(g_repo, &g_cat, 23, far, entries(), NULL) == BBF_OK);
        snprintf(cp, sizeof cp, "%s/catalog.json", g_repo);
        c = fx_read(cp, &cn);
        c[cn - 3] ^= 1;
        fx_write(cp, c, cn);
        bbf_free(c);
        CHECK(bbf_pkg_catalog_fetch(p3, FX_URL "/catalog.json", &e) != BBF_OK);     /* tampered */
        CHECK(fx_catalog(g_repo, &g_cat, 24, far, entries(), NULL) == BBF_OK);
        CHECK(bbf_pkg_catalog_fetch(p3, FX_URL "/catalog.json", &e) == BBF_OK);

        /* ---- download faults: corrupt payload, interrupted, cancellation, disk-space preflight */
        ft.corrupt_download = 1;
        CHECK(bbf_pkg_install(p3, "bb.font", NULL, NULL, &e) == BBF_E_VERIFY);
        CHECK(bbf_pkg_active(p3, "bb.font", NULL, 0, NULL, 0) == 0);
        ft.corrupt_download = 0;
        ft.fail_mode = 2;
        CHECK(bbf_pkg_install(p3, "bb.font", NULL, NULL, &e) == BBF_E_INTERRUPTED);
        CHECK(bbf_pkg_active(p3, "bb.font", NULL, 0, NULL, 0) == 0);
        ft.fail_mode = 1;
        CHECK(bbf_pkg_install(p3, "bb.font", NULL, NULL, &e) == BBF_E_NETWORK);
        ft.fail_mode = 0;
        {   /* cancel during extraction of the dependency: no partial activation of anything */
            prog p; bbf_progress pr;
            memset(&p, 0, sizeof p);
            p.cancel_at_stage = 1;
            pr.user = &p; pr.report = on_prog; pr.cancel = &p.cancel;
            CHECK(bbf_pkg_install(p3, "bb.tpl", NULL, &pr, &e) == BBF_CANCELLED);
            CHECK(bbf_pkg_active(p3, "bb.tpl", NULL, 0, NULL, 0) == 0 && bbf_pkg_active(p3, "bb.font", NULL, 0, NULL, 0) == 0);
            j = bbf_pkg_list_json(p3, &e);
            CHECK(has(j, "\"packages\":[]"));
            bbf_free(j);
        }
        bbf_pkg__test_set_free_bytes(p3, 1024);
        CHECK(bbf_pkg_install(p3, "bb.font", NULL, NULL, &e) == BBF_E_DISK_FULL);
        bbf_pkg__test_set_free_bytes(p3, -1);
        {   /* closure failure rolls back the dependency it installed: tpl's own archive missing on the server */
            char zp[900], zb[920];
            snprintf(zp, sizeof zp, "%s/bb.tpl-1.0.0.zip", g_repo);
            snprintf(zb, sizeof zb, "%s.bak", zp);
            bbf_rename(zp, zb);
            CHECK(bbf_pkg_install(p3, "bb.tpl", NULL, NULL, &e) == BBF_E_NOT_FOUND);
            CHECK(bbf_pkg_active(p3, "bb.font", NULL, 0, NULL, 0) == 0);
            bbf_rename(zb, zp);
        }
#if defined(BBF_FAULT_INJECTION)
        {   /* disk full while writing the staged payload (A fault injection) */
            char pk[800];
            snprintf(pk, sizeof pk, "%s/packages", root3);
            if (bbf_fault_set(BBF_FAULT_DISK_FULL, pk, 0) == BBF_OK) {
                CHECK(bbf_pkg_install(p3, "bb.font", NULL, NULL, &e) == BBF_E_DISK_FULL);
                bbf_fault_clear_all();
                CHECK(bbf_pkg_active(p3, "bb.font", NULL, 0, NULL, 0) == 0);
            }
        }
#else
        printf("NOT RUN disk-full write fault (BBF_FAULT_INJECTION off in this configuration)\n");
#endif
        CHECK(bbf_pkg_install(p3, "bb.tpl", NULL, NULL, &e) == BBF_OK);              /* everything recovers cleanly */
        CHECK(bbf_pkg_verify(p3, "bb.tpl", &e) == BBF_OK && bbf_pkg_verify(p3, "bb.font", &e) == BBF_OK);
        /* expired catalogue loaded from cache: viewable, never installable */
        bbf_pkg_close(p3);
        p3 = fx_open(root3, &e);
        trust(p3);
        CHECK(bbf_pkg_catalog_load_cached(p3, &e) == BBF_OK);
        CHECK(bbf_pkg_install(p3, "bb.tpl2", NULL, NULL, &e) == BBF_E_UNAVAILABLE || e.code != BBF_OK);
        bbf_pkg_close(p3);
        bbf_rmtree(root3);
    }

    /* ---- offline import of a fresh signed package (no network at all) */
    {
        char root4[700], imp[800], sha[65];
        bbf_pkgmgr *p4;
        fx_entry f[] = { { "a.txt", "offline\n", 8 } };
        fx_root(root4, sizeof root4, "life4");
        snprintf(imp, sizeof imp, "%s/usb", root4);
        bbf_mkdirs(imp);
        fx_package(imp, &g_data, "bb.offline", "2.0.0", "subtitle-template", "", f, 1, sha);
        p4 = fx_open(root4, &e);
        CHECK(bbf_pkg_import(p4, imp, "bb.offline", "2.0.0", NULL, &e) == BBF_E_UNTRUSTED);   /* no key yet */
        trust(p4);
        CHECK(bbf_pkg_import(p4, imp, "bb.offline", "2.0.1", NULL, &e) == BBF_E_NOT_FOUND);
        rc = bbf_pkg_import(p4, imp, "bb.offline", "2.0.0", NULL, &e);
        if (rc) printf("import: %s\n", e.message);
        CHECK(rc == BBF_OK && bbf_pkg_active(p4, "bb.offline", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "2.0.0"));
        {   /* re-import of different bytes under the same version: immutable */
            fx_entry g[] = { { "a.txt", "changed\n", 8 } };
            fx_package(imp, &g_data, "bb.offline", "2.0.0", "subtitle-template", "", g, 1, sha);
            CHECK(bbf_pkg_import(p4, imp, "bb.offline", "2.0.0", NULL, &e) == BBF_E_CONFLICT);
        }
        {   /* tampered archive in the import folder */
            fx_entry g[] = { { "a.txt", "offline\n", 8 } };
            char zp[900];
            fx_package(imp, &g_data, "bb.offline", "2.1.0", "subtitle-template", "", g, 1, sha);
            snprintf(zp, sizeof zp, "%s/bb.offline-2.1.0.zip", imp);
            { size_t n; char *z = fx_read(zp, &n); z[n / 2] ^= 0x33; fx_write(zp, z, n); bbf_free(z); }
            CHECK(bbf_pkg_import(p4, imp, "bb.offline", "2.1.0", NULL, &e) == BBF_E_VERIFY);
        }
        {   /* placeholder: capability declaration only */
            fx_package(imp, &g_data, "bb.ph", "0.1.0", "placeholder", "\"capabilities\":[\"future.engine@1\"],", NULL, 0, sha);
            CHECK(bbf_pkg_import(p4, imp, "bb.ph", "0.1.0", NULL, &e) == BBF_OK);
        }
        bbf_pkg_close(p4);
        bbf_rmtree(root4);
    }
    bbf_rmtree(root);
    return CHECK_DONE("test_pkg_lifecycle");
}
