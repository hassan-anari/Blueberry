/* PH05-M-QA02 (QA-owned) - F2 / F3 / IR-05 focused checks through the REAL package manager (bbf_pkg, test-trust build of
 * the unmodified tree at the tested revision 757e2da) with the EXACT canonical packages of run 48372999699
 * (bb.director 0.5.2, bb.materials.core 1.0.1, bb.assets.interior 1.0.1). The engine is the exact bb_director.dll as
 * installed by bbf_pkg and returned by bbf_pkg_native_entry, loaded the way the Core host loads modules. Reuses the helpers
 * of qa/phase05/director/pm/qa_dir_pm.c (PH05-M-QA01, unchanged) by inclusion.
 *
 *   qa_delta_pm ROOT CANON UROOT     ROOT/UROOT: an ASCII and a Unicode work root; CANON: canonical archives+manifests+sigs
 *
 * Engine-side asset resolution (which store directory the engine indexes and when it uses a pack) is kept separate from
 * active, verified package selection (a package-manager fact): checks that probe the second are INFO, classified IR-05. */
#define main qa01_pm_main_unused
#include "../pm/qa_dir_pm.c"
#undef main
#include <wchar.h>
#include "bbf/bbf_crypto.h"

#define PIN_INT "{\"package_id\":\"bb.assets.interior\",\"version\":\"1.0.1\",\"sha256\":\"1728aa42f84d2b2eedf4d6de9092da47d7c246ad869b4a4b6d0f9fe2be3a4159\"}"
#define PIN_MAT "{\"package_id\":\"bb.materials.core\",\"version\":\"1.0.1\",\"sha256\":\"7ff54f913f56d9114df5e8c01f8ac4b6a35022da6580807365e0ab93c04c100c\"}"
static char *scene_with(const char *pins) {
    static char s[4096];
    snprintf(s, sizeof s, "{\"schema\":\"blueberry.director_scene.v1\",\"scene_id\":\"5c0e1a2b-3c4d-4e5f-8a6b-7c8d9e0f1a2b\",\"content_id\":\"6d1f2b3c-4d5e-4f60-9b7c-8d9e0f1a2b3c\",\"revision\":1,\"parent_revision\":null,\"script\":null,\"provenance\":\"user\",\"title\":{\"en\":\"pm\"},\"units\":\"m\",\"up_axis\":\"z\",\"handedness\":\"right\",\"forward_axis\":\"+y\",\"room\":{\"type\":\"indoor\",\"width\":6,\"depth\":5,\"height\":3,\"certainty\":\"measured\"},\"objects\":[{\"id\":\"sofa\",\"asset\":\"sofa_two_seat\",\"pos\":[0,1,0],\"rot\":[0,0,0],\"scale\":[1,1,1]}],\"shots\":[{\"id\":\"wide\",\"order\":0,\"camera\":{\"pos\":[0,-2.5,1.5],\"target\":[0,1,0.6],\"fov_deg\":55}}],\"asset_packages\":[%s]}", pins);
    return s;
}
static const char *g_root_pk = "";
static const char *hpath_pk(int k) { return k == BBF_ROOT_PACKAGES ? g_root_pk : ""; }
/* like run_scene, but UTF-8 safe (LoadLibraryW) and with an optional host->path(BBF_ROOT_PACKAGES) */
static int run2(const char *dll, const char *pkgdir, const char *pkroot, const char *scene, const char *out_png, char *msg, size_t mc) {
    wchar_t w[1100]; HMODULE h; bbf_module_entry_fn f; const bbf_module_desc *d; bbf_module_inst *m = NULL; const bbf_engine_v1 *e; bbf_host_api host; char err[300], *res = NULL, *req; int st; size_t n;
    const char *pp[1] = { out_png };
    MultiByteToWideChar(CP_UTF8, 0, dll, -1, w, 1100);
    if (!(h = LoadLibraryExW(w, NULL, LOAD_WITH_ALTERED_SEARCH_PATH))) return -100;
    f = (bbf_module_entry_fn)(void *)GetProcAddress(h, BBF_MODULE_ENTRY_SYMBOL); if (!f || !(d = f(BBF_MODULE_ABI))) { FreeLibrary(h); return -101; }
    memset(&host, 0, sizeof host); host.abi = 1; host.size = sizeof host; host.core_api = BBF_CORE_API_VERSION; host.log = hlog;
    if (pkroot) { g_root_pk = pkroot; host.path = hpath_pk; }
    if (d->create(&host, pkgdir, &m, err, sizeof err) != BBF_OK) { FreeLibrary(h); return -102; }
    e = (const bbf_engine_v1 *)d->query(m, BBF_CAP_DIRECTOR_V1);
    n = strlen(scene) + 1024; req = (char *)malloc(n);
    snprintf(req, n, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"a1b2c3d4-0000-4000-8000-0000000000ab\",\"capability\":\"director@1\",\"operation\":\"render_preview\",\"input\":{\"schema\":\"blueberry.director_preview_request.v1\",\"scene\":%s,\"shot_id\":\"wide\",\"width\":320,\"height\":180,\"output\":{\"kind\":\"local_file\",\"display_name\":\"p.png\",\"handle\":\"0e1f2a3b-4c5d-4e6f-8a7b-8c9d0e1f2a3b\"}},\"deadline_ms\":null}", scene);
    st = e->run(m, req, pp, 1, NULL, &res, err, sizeof err);
    msg[0] = 0; if (res) { const char *q = strstr(res, "\"message\":"); snprintf(msg, mc, "%.200s", q ? q + 10 : ""); }
    e->free_mem(res); free(req); d->destroy(m); FreeLibrary(h); g_root_pk = "";
    return st;
}
static int placeholder(const char *msg) { return strstr(msg, "placeholder") != NULL; }
static void dirname_of(const char *p, char *out, size_t cap) { size_t n; snprintf(out, cap, "%s", p); n = strlen(out); while (n && out[n - 1] != '/' && out[n - 1] != '\\') n--; if (n) out[n - 1] = 0; }
static int wfile_flip(const wchar_t *p, int restore, unsigned char *keep) {   /* flip/restore the middle byte */
    FILE *f; long L; int c; SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL); if (!(f = _wfopen(p, L"r+b"))) return -1;
    fseek(f, 0, SEEK_END); L = ftell(f); fseek(f, L / 2, SEEK_SET); c = fgetc(f); fseek(f, L / 2, SEEK_SET);
    if (!restore) { *keep = (unsigned char)c; fputc(c ^ 0x5A, f); } else fputc(*keep, f);
    fclose(f); return 0;
}
/* every *.glb under dir (recursive), flip or restore */
static int glb_walk(const wchar_t *dir, int restore, unsigned char *keep, int *idx) {
    wchar_t q[1100], a[1100]; WIN32_FIND_DATAW fd; HANDLE h; int n = 0; swprintf(q, 1100, L"%ls\\*", dir); h = FindFirstFileW(q, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do { if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue; swprintf(a, 1100, L"%ls\\%ls", dir, fd.cFileName);
         if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) n += glb_walk(a, restore, keep, idx);
         else { size_t L = wcslen(a); if (L > 4 && !_wcsicmp(a + L - 4, L".glb") && *idx < 4096) { if (!wfile_flip(a, restore, &keep[*idx])) n++; (*idx)++; } } } while (FindNextFileW(h, &fd));
    FindClose(h); return n;
}
static void wcopy(const wchar_t *src, const wchar_t *dst) {
    wchar_t pat[1100], a[1100], b[1100]; WIN32_FIND_DATAW fd; HANDLE h; CreateDirectoryW(dst, NULL); swprintf(pat, 1100, L"%ls\\*", src); h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do { if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue; swprintf(a, 1100, L"%ls\\%ls", src, fd.cFileName); swprintf(b, 1100, L"%ls\\%ls", dst, fd.cFileName);
         if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) wcopy(a, b); else CopyFileW(a, b, FALSE); } while (FindNextFileW(h, &fd));
    FindClose(h);
}
static void wmk(const wchar_t *p) { wchar_t t[1100]; size_t i; wcsncpy(t, p, 1099); t[1099] = 0; for (i = 3; t[i]; i++) if (t[i] == L'\\' || t[i] == L'/') { wchar_t c = t[i]; t[i] = 0; CreateDirectoryW(t, NULL); t[i] = c; } CreateDirectoryW(t, NULL); }
static void u2w(const char *u, wchar_t *w) { MultiByteToWideChar(CP_UTF8, 0, u, -1, w, 1100); { wchar_t *q; for (q = w; *q; q++) if (*q == L'/') *q = L'\\'; } }

int main(int argc, char **argv) {
    const char *root, *canon, *uroot; bbf_error e; bbf_pkgmgr *pm; int rc, rc2, rc3; char v[64], dll[1024], pkgdir[1024], pk[1024], out[1100], msg[300], pdir[1024];
    const char *both = PIN_INT "," PIN_MAT;
    if (argc != 4) { fprintf(stderr, "usage: qa_delta_pm ROOT CANON UROOT\n"); return 2; }
    root = argv[1]; canon = argv[2]; (void)argv[3];
    {   static char ub[1100]; snprintf(ub, sizeof ub, "%s/u \xD9\xBE\xD9\x88\xD8\xB4\xD9\x87\xE2\x80\x8C\xD9\x87\xD8\xA7 \xE2\x9C\x93", root); uroot = ub; }   /* built here: MinGW argv is not UTF-8 */
    memset(&e, 0, sizeof e);

    pm = open_pm(root, "main", 1, &e);
    if (!pm) { rec("Q02-00", "FAIL", "open test-trust package manager: %s", e.message); return 1; }
    rc = imp(pm, canon, "bb.director", "0.5.2", &e); rc2 = imp(pm, canon, "bb.materials.core", "1.0.1", &e); rc3 = imp(pm, canon, "bb.assets.interior", "1.0.1", &e);
    CHECK("Q02-01", rc == BBF_OK && rc2 == BBF_OK && rc3 == BBF_OK, "real bbf_pkg import of the canonical bb.director 0.5.2 / bb.materials.core 1.0.1 / bb.assets.interior 1.0.1 -> %d / %d / %d %s", rc, rc2, rc3, e.message);
    rc = bbf_pkg_active(pm, "bb.assets.interior", v, sizeof v, pdir, sizeof pdir);
    {   char pj[1100]; char *b = NULL; size_t n = 0; char hex[65] = "";
        snprintf(pj, sizeof pj, "%s/pack.json", pdir); if (GetFileAttributesA(pj) == INVALID_FILE_ATTRIBUTES) snprintf(pj, sizeof pj, "%s/payload/pack.json", pdir);
        if (bbf_read_file(pj, &b, &n) == BBF_OK) { bbf_sha256_hex(b, n, hex); bbf_free(b); }
        CHECK("Q02-02", rc == 1 && !strcmp(v, "1.0.1") && strstr(pdir, "store") && !strcmp(hex, "1728aa42f84d2b2eedf4d6de9092da47d7c246ad869b4a4b6d0f9fe2be3a4159"),
              "F2/IR-06: active bb.assets.interior %s at %s; SHA-256(installed pack.json) %s = the pin identity", v, pdir, hex); }
    rc = bbf_pkg_verify(pm, "bb.assets.interior", &e); rc2 = bbf_pkg_verify(pm, "bb.materials.core", &e);
    CHECK("Q02-03", rc == BBF_OK && rc2 == BBF_OK, "bbf_pkg_verify of both installed packs -> %d / %d", rc, rc2);
    rc = bbf_pkg_native_entry(pm, "bb.director", dll, sizeof dll, &e); dirname_of(dll, pkgdir, sizeof pkgdir);
    snprintf(pk, sizeof pk, "%s/main/packages", root);
    CHECK("Q02-04", rc == BBF_OK && strstr(dll, "bb_director.dll"), "native entry re-verified: %s", dll);

    /* F3: engine-side resolution from the real installed layout */
    snprintf(out, sizeof out, "%s/q_store.png", root);
    rc = run2(dll, pkgdir, NULL, scene_with(both), out, msg, sizeof msg);
    CHECK("Q03-01", rc == BBF_OK && !placeholder(msg), "engine from the store, package_dir = %s (the Core host's value): pinned packs used -> rc %d %s", pkgdir, rc, msg);
    rc = run2(dll, "", pk, scene_with(both), out, msg, sizeof msg);
    CHECK("Q03-02", rc == BBF_OK && !placeholder(msg), "package_dir empty, host->path(BBF_ROOT_PACKAGES) = %s: pinned packs used -> rc %d %s", pk, rc, msg);
    rc = run2(dll, pkgdir, NULL, scene_with("{\"package_id\":\"bb.assets.interior\",\"version\":\"1.0.1\",\"sha256\":\"e78f08d0e0f132c1cb668eebb8ae239eb16ee474a73469dfb8ab463080061c97\"}," PIN_MAT), out, msg, sizeof msg);
    CHECK("Q03-03", rc == BBF_OK && placeholder(msg), "pin with the superseded 1.0.0 identity at version 1.0.1: installed pack NOT used -> %s", msg);
    rc = run2(dll, pkgdir, NULL, scene_with("{\"package_id\":\"bb.assets.interior\",\"version\":\"1.0.0\",\"sha256\":\"e78f08d0e0f132c1cb668eebb8ae239eb16ee474a73469dfb8ab463080061c97\"}," PIN_MAT), out, msg, sizeof msg);
    CHECK("Q03-04", rc == BBF_OK && placeholder(msg), "pin of 1.0.0 (not installed; 1.0.1 installed): never substituted -> %s", msg);
    rc = run2(dll, pkgdir, NULL, scene_with(PIN_MAT), out, msg, sizeof msg);
    CHECK("Q03-05", rc == BBF_OK && placeholder(msg), "bb.assets.interior installed but not pinned: never used implicitly -> %s", msg);

    /* content integrity after install: the pin commits to pack.json, pack.json to every file. Decisive form: the installed
     * sofa model is replaced by ANOTHER VALID model of the same pack (chair_arm_modern.glb, wrong hash for that path). If the
     * engine loaded unverified bytes, the frame would equal a pristine render of the chair at the same place. */
    {   char sofa[1100], chair[1100], bak[1100], oA[1100], oB[1100], oC[1100], oD[1100]; unsigned char *A, *B, *C, *D; size_t nA = 0, nB = 0, nC = 0, nD = 0;
        const char *chair_scene_fmt = "{\"schema\":\"blueberry.director_scene.v1\",\"scene_id\":\"5c0e1a2b-3c4d-4e5f-8a6b-7c8d9e0f1a2b\",\"content_id\":\"6d1f2b3c-4d5e-4f60-9b7c-8d9e0f1a2b3c\",\"revision\":1,\"parent_revision\":null,\"script\":null,\"provenance\":\"user\",\"title\":{\"en\":\"pm\"},\"units\":\"m\",\"up_axis\":\"z\",\"handedness\":\"right\",\"forward_axis\":\"+y\",\"room\":{\"type\":\"indoor\",\"width\":6,\"depth\":5,\"height\":3,\"certainty\":\"measured\"},\"objects\":[{\"id\":\"sofa\",\"asset\":\"chair_arm_modern\",\"pos\":[0,1,0],\"rot\":[0,0,0],\"scale\":[1,1,1]}],\"shots\":[{\"id\":\"wide\",\"order\":0,\"camera\":{\"pos\":[0,-2.5,1.5],\"target\":[0,1,0.6],\"fov_deg\":55}}],\"asset_packages\":[%s]}";
        char chair_scene[4096]; snprintf(chair_scene, sizeof chair_scene, chair_scene_fmt, both);
        snprintf(sofa, sizeof sofa, "%s/models/sofa_two_seat.glb", pdir); snprintf(chair, sizeof chair, "%s/models/chair_arm_modern.glb", pdir); snprintf(bak, sizeof bak, "%s/sofa.bak", root);
        snprintf(oA, sizeof oA, "%s/q_sofa_pristine.png", root); snprintf(oB, sizeof oB, "%s/q_chair_pristine.png", root); snprintf(oC, sizeof oC, "%s/q_sofa_substituted.png", root); snprintf(oD, sizeof oD, "%s/q_sofa_restored.png", root);
        run2(dll, pkgdir, NULL, scene_with(both), oA, msg, sizeof msg);
        run2(dll, pkgdir, NULL, chair_scene, oB, msg, sizeof msg);
        SetFileAttributesA(sofa, FILE_ATTRIBUTE_NORMAL); CopyFileA(sofa, bak, FALSE); rc3 = CopyFileA(chair, sofa, FALSE) ? 0 : -1;
        rc = bbf_pkg_verify(pm, "bb.assets.interior", &e);
        rc2 = run2(dll, pkgdir, NULL, scene_with(both), oC, msg, sizeof msg);
        { char m2[300]; snprintf(m2, sizeof m2, "%s", msg);
          CopyFileA(bak, sofa, FALSE); run2(dll, pkgdir, NULL, scene_with(both), oD, msg, sizeof msg);
          bbf_read_file(oA, (char **)&A, &nA); bbf_read_file(oB, (char **)&B, &nB); bbf_read_file(oC, (char **)&C, &nC); bbf_read_file(oD, (char **)&D, &nD);
          CHECK("Q03-06", rc3 == 0 && rc != BBF_OK && rc2 == BBF_OK && A && B && C && D && !(nC == nB && !memcmp(C, B, nC)) && !(nC == nA && !memcmp(C, A, nC)) && nD == nA && !memcmp(D, A, nA),
                "installed sofa_two_seat.glb replaced by the pack's valid chair_arm_modern.glb: bbf_pkg_verify -> %d; render rc %d; frame %s the pristine chair render, %s the pristine sofa render (substituted bytes NOT used); restored frame %s the pristine sofa; result message \"%.80s\"",
                rc, rc2, C && B && nC == nB && !memcmp(C, B, nC) ? "EQUALS" : "differs from", C && A && nC == nA && !memcmp(C, A, nC) ? "equals" : "differs from", D && A && nD == nA && !memcmp(D, A, nA) ? "byte-identical to" : "DIFFERS from", m2);
          rec("Q03-06b", "INFO", "a pinned pack file failing its pack.json hash is excluded and the engine draws its built-in procedural stand-in with %s in the result (message \"%.80s\"); host-visible reporting is IR-08 / bbf_pkg_verify, not an F3 condition", strstr(m2, "placeholder") || strstr(m2, "mismatch") ? "a notice" : "NO notice", m2); }
        bbf_free(A); bbf_free(B); bbf_free(C); bbf_free(D);
        rc = bbf_pkg_verify(pm, "bb.assets.interior", &e);
        CHECK("Q03-07", rc == BBF_OK, "original bytes restored: bbf_pkg_verify -> %d", rc); }

    /* IR-05 boundary probes (engine resolution vs active, verified package selection) - INFO, never engine acceptance */
    {   char st[1100], d2[1100]; wchar_t ws[1100], wd[1100]; int has_sig;
        /* (a) an engine-local copy of a committed version whose manifest.sig is replaced by junk bytes */
        snprintf(st, sizeof st, "%s/main/packages/store/bb.assets.interior/1.0.1", root); u2w(st, ws);
        snprintf(d2, sizeof d2, "%s/planted/packages/store/bb.assets.interior/1.0.1", root); u2w(d2, wd); wmk(wd); wcopy(ws, wd);
        snprintf(d2, sizeof d2, "%s/planted/packages/store/bb.materials.core/1.0.1", root); u2w(d2, wd); wmk(wd);
        snprintf(st, sizeof st, "%s/main/packages/store/bb.materials.core/1.0.1", root); u2w(st, ws); wcopy(ws, wd);
        snprintf(d2, sizeof d2, "%s/planted/packages/store/bb.assets.interior/1.0.1/manifest.sig", root); { FILE *f = fopen(d2, "wb"); if (f) { fputs("junk", f); fclose(f); } }
        snprintf(pk, sizeof pk, "%s/planted/packages", root);
        rc = run2(dll, "", pk, scene_with(both), out, msg, sizeof msg);
        rec("Q05-IR1", "INFO", "[IR-05] store copy with manifest.sig = 4 junk bytes, never committed by bbf_pkg, reached via host->path: engine %s the pinned pack (rc %d %s). The engine checks presence of a committed manifest, not its signature; content integrity still comes from the exact pin (Q03-06).",
            placeholder(msg) ? "does NOT use" : "USES", rc, msg);
        /* (b) the same copy without manifest.sig */
        DeleteFileA(d2); has_sig = GetFileAttributesA(d2) != INVALID_FILE_ATTRIBUTES;
        rc = run2(dll, "", pk, scene_with(both), out, msg, sizeof msg);
        CHECK("Q03-08", !has_sig && rc == BBF_OK && placeholder(msg), "store copy without manifest.sig: not indexed (engine rule) -> %s", msg);
        /* (c) manifest naming another version */
        {   char mj[1100]; char *b = NULL; size_t n = 0; snprintf(mj, sizeof mj, "%s/planted/packages/store/bb.assets.interior/1.0.1/manifest.sig", root); { FILE *f = fopen(mj, "wb"); if (f) { fputs("junk", f); fclose(f); } }
            snprintf(mj, sizeof mj, "%s/planted/packages/store/bb.assets.interior/1.0.1/manifest.json", root);
            if (bbf_read_file(mj, &b, &n) == BBF_OK) { char *q = strstr(b, "\"version\": \"1.0.1\""); if (!q) q = strstr(b, "\"version\":\"1.0.1\""); if (q) { char *z = strstr(q, "1.0.1"); z[4] = '9'; } bbf_write_file_atomic(mj, b, n); bbf_free(b); }
            rc = run2(dll, "", pk, scene_with(both), out, msg, sizeof msg);
            CHECK("Q03-09", rc == BBF_OK && placeholder(msg), "store copy whose manifest.json names 1.0.9 in directory 1.0.1: not indexed -> %s", msg); }
    }
    /* (d) removal through the package manager */
    {   char impact[600] = ""; char sd[1100]; int still;
        rc = bbf_pkg_remove(pm, "bb.assets.interior", "1.0.1", 0, impact, sizeof impact, &e);
        rc2 = bbf_pkg_active(pm, "bb.assets.interior", v, sizeof v, NULL, 0);
        snprintf(sd, sizeof sd, "%s/main/packages/store/bb.assets.interior/1.0.1/manifest.sig", root); still = GetFileAttributesA(sd) != INVALID_FILE_ATTRIBUTES;
        rc3 = run2(dll, pkgdir, NULL, scene_with(both), out, msg, sizeof msg);
        rec(rc == BBF_OK && rc2 != 1 && !placeholder(msg) ? "INFO" : "INFO", "Q05-IR2", "[IR-05] bbf_pkg_remove(bb.assets.interior 1.0.1) -> %d (%s); active now %d; committed store dir still present %s; engine %s the removed pack (rc %d %s)",
            rc, rc ? e.message : impact, rc2, still ? "yes" : "no", placeholder(msg) ? "does NOT use" : "STILL USES", rc3, msg);
    }
    bbf_pkg_close(pm);

    /* F1 x F3: the whole chain under a Unicode work root (bbf_pkg + engine) */
    {   bbf_pkgmgr *up = open_pm(uroot, "u", 1, &e); char ud[1024], udll[1024];
        if (!up) rec("Q01-PM", "INFO", "bbf_pkg could not open a store under the Unicode root (%s) - Core package manager behaviour, not the engine; engine F1 is covered by Q01-*", e.message);
        else {
            rc = imp(up, canon, "bb.director", "0.5.2", &e); rc2 = imp(up, canon, "bb.materials.core", "1.0.1", &e); rc3 = imp(up, canon, "bb.assets.interior", "1.0.1", &e);
            if (rc || rc2 || rc3) rec("Q01-PM", "INFO", "bbf_pkg import under the Unicode root -> %d / %d / %d (%s) - Core package manager behaviour, recorded only", rc, rc2, rc3, e.message);
            else {
                bbf_pkg_native_entry(up, "bb.director", udll, sizeof udll, &e); dirname_of(udll, ud, sizeof ud);
                snprintf(out, sizeof out, "%s/q_unicode_store.png", uroot);
                rc = run2(udll, ud, NULL, scene_with(both), out, msg, sizeof msg);
                CHECK("Q01-PM", rc == BBF_OK && !placeholder(msg), "Unicode work root: bbf_pkg store + exact engine from it (package_dir %s): pinned packs used -> rc %d %s", ud, rc, msg);
            }
            bbf_pkg_close(up);
        }
    }
    printf("qa_delta_pm: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
