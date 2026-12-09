/* G-MEDIA package-architecture acceptance (PH06-G01 G4): imports the two optional packages built by
 * engines/media/packaging/make_packages.py with the REAL D-PACKAGES implementation (test-trust library, fixture key),
 * resolves the module's verified native entry, then loads the module the way the product host will (runtime package
 * directory on the DLL search path, absolute entry path) and probes a file through media@1.
 *
 *   g_media_pkg_import DIST_DIR PUBKEY_HEX MEDIA_FILE
 *
 * Built only inside the root build through engines/media/tests/pkg_import/inject.cmake (CMAKE_PROJECT_INCLUDE), so no
 * shared CMake file changes. Never linked into a product binary (test trust). */
#include "pkg_fixture.h"
#include "bbm_host.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define EXPECT(c, ...) do { if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } else { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(int argc, char **argv) {
    char root[800], rt_dir[1024], mod_dir[1024], dll[1200], ver[64], rdir[1024], bin[1200], err[512];
    bbf_error e;
    bbf_pkgmgr *pm;
    int rc;
    if (argc < 4) { fprintf(stderr, "usage: %s DIST PUBKEY_HEX MEDIA_FILE\n", argv[0]); return 2; }
    snprintf(rt_dir, sizeof rt_dir, "%s/packages/runtime.ffmpeg-min", argv[1]);
    snprintf(mod_dir, sizeof mod_dir, "%s/packages/module.media", argv[1]);

    fx_root(root, sizeof root, "gmedia");
    memset(&e, 0, sizeof e);
    pm = fx_open(root, &e);
    EXPECT(pm != NULL, "package manager open (%s)", e.message);
    if (!pm) return 1;
    /* no trust yet: an engineering package must never install */
    rc = bbf_pkg_import(pm, rt_dir, "runtime.ffmpeg-min", "8.1.4-bb.3", NULL, &e);
    EXPECT(rc == BBF_E_UNTRUSTED, "import without trust refused (%d %s)", rc, e.message);
    rc = bbf_pkg_trust_add(pm, "test-g-media-native", argv[2], "native", &e);
    EXPECT(rc == BBF_OK, "fixture key added for class native (%d %s)", rc, e.message);
    rc = bbf_pkg_import(pm, mod_dir, "module.media", "1.0.1", NULL, &e);
    EXPECT(rc == BBF_E_DEPENDENCY, "module before its runtime refused (%d %s)", rc, e.message);
    rc = bbf_pkg_import(pm, rt_dir, "runtime.ffmpeg-min", "8.1.4-bb.3", NULL, &e);
    EXPECT(rc == BBF_OK, "runtime.ffmpeg-min 8.1.4-bb.3 imported (%d %s)", rc, e.message);
    rc = bbf_pkg_import(pm, mod_dir, "module.media", "1.0.1", NULL, &e);
    EXPECT(rc == BBF_OK, "module.media 1.0.1 imported (%d %s)", rc, e.message);
    EXPECT(bbf_pkg_active(pm, "module.media", ver, sizeof ver, NULL, 0) == 1 && !strcmp(ver, "1.0.1"), "module active");
    EXPECT(bbf_pkg_active(pm, "runtime.ffmpeg-min", ver, sizeof ver, rdir, sizeof rdir) == 1, "runtime active at %s", rdir);
    {
        char prov[128] = "";
        rc = bbf_pkg_provider(pm, "media@1", prov, sizeof prov);
        EXPECT(rc == BBF_OK && !strcmp(prov, "module.media"), "media@1 provider = %s (%d)", prov, rc);
    }
    rc = bbf_pkg_verify(pm, "module.media", &e);
    EXPECT(rc == BBF_OK, "installed module re-verifies against the signed inventory (%d %s)", rc, e.message);
    rc = bbf_pkg_native_entry(pm, "module.media", dll, sizeof dll, &e);
    EXPECT(rc == BBF_OK, "verified native entry %s (%d %s)", dll, rc, e.message);
    if (rc == BBF_OK) {
        bbm_host h;
        char *json = NULL;
        snprintf(bin, sizeof bin, "%s%sbin", rdir, strchr(rdir, '\\') ? "\\" : "/");
        rc = bbm_host_load(&h, dll, bin, err, sizeof err);
        EXPECT(rc == BBF_OK, "installed module loads with the installed runtime (%d %s)", rc, err);
        if (rc == BBF_OK) {
            rc = h.media->probe(h.inst, argv[3], &json, err, sizeof err);
            EXPECT(rc == BBF_OK && json && strstr(json, "blueberry.media_info.v1"), "probe through the installed packages (%d %s)", rc, err);
            if (json) h.media->free_mem(json);
            EXPECT(bbm_host_unload(&h, NULL) == BBF_OK, "unload");
        }
    }
    {   /* removal is refused while another installed package depends on the runtime */
        char impact[512] = "";
        rc = bbf_pkg_remove(pm, "runtime.ffmpeg-min", NULL, 0, impact, sizeof impact, &e);
        EXPECT(rc != BBF_OK, "runtime removal refused while module.media depends on it (%d %s)", rc, impact);
    }
    bbf_pkg_close(pm);
    printf("RESULT %s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
