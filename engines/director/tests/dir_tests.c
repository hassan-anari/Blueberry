/* Director engine regression suite (PH05-M01: M1 ABI/contract, M2 scene, M5 catalogue, M6 ingestion, M7 exports,
 * lifecycle, cancellation). usage: dir_tests <repo_root> <module_dll> <out_dir>
 * Every result JSON the engine produces is also written to <out_dir>/results/ for schema validation with the
 * contract toolchain (tools/director/validate_outputs.py). */
#include "dir_testlib.h"
#include "dir_testdl.h"
#include "dir_gpu_rt.h"
#include "dir_assets.h"
#include "dir_engine.h"
#include "dir_scene.h"
#include "dir_render.h"
#include "dir_gpu.h"
#include "../src/core/bb3d_json.h"
#include "../src/core/bb3d_sys.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

static const char *ROOT, *DLL, *OUTDIR;
static char FX[600];       /* contracts/v1/fixtures/native */
static char PACKS[600];    /* engines/director/packs */
static int g_results;

static const bbf_module_desc *D;
static bbf_module_inst *M;
static const bbf_engine_v1 *E;

static char *fx(const char *name) { char p[800]; snprintf(p, sizeof p, "%s/%s", FX, name); return t_read(p, NULL); }
static void save_result(const char *tag, const char *json) {
    char p[800]; snprintf(p, sizeof p, "%s/results/%03d_%s.json", OUTDIR, g_results++, tag);
    if (json) t_write(p, json);
}

/* run a request; returns status; *res owned by caller (free via E->free_mem) */
static int run_req(const char *req, const char *const *paths, int np, volatile int *cancel, char **res, char *err) {
    bbf_progress pg; char e[600]; int st;
    memset(&pg, 0, sizeof pg); pg.cancel = cancel;
    st = E->run(M, req, paths, np, cancel ? &pg : NULL, res, err ? err : e, 600);
    return st;
}
static int json_get_str(const char *json, const char *a, const char *b, char *out, size_t cap) {
    bj_doc d; bj_limits l; const bj_node *n; int r = -1;
    memset(&d, 0, sizeof d); bj_default_limits(&l); l.max_bytes = 64u << 20; l.max_nodes = 1 << 22; l.max_string = 1 << 16;
    if (bj_parse(&d, json, strlen(json), &l)) { bj_free(&d); return -1; }
    n = bj_get(&d, bj_root(&d), a);
    if (n && b) n = bj_get(&d, n, b);
    if (n && n->type == BJ_STR) { snprintf(out, cap, "%s", n->str); r = 0; }
    else if (n && n->type == BJ_BOOL) { snprintf(out, cap, "%s", n->boolean ? "true" : "false"); r = 0; }
    else if (n && n->type == BJ_NULL) { snprintf(out, cap, "null"); r = 0; }
    else if (n && n->type == BJ_NUM) { snprintf(out, cap, "%.17g", n->num); r = 0; }
    bj_free(&d);
    return r;
}
static char *replace(const char *src, const char *from, const char *to) {
    const char *p = strstr(src, from); size_t a, b, c; char *r;
    if (!p) return NULL;
    a = (size_t)(p - src); b = strlen(from); c = strlen(to);
    r = (char *)malloc(strlen(src) - b + c + 1);
    memcpy(r, src, a); memcpy(r + a, to, c); strcpy(r + a + c, p + b);
    return r;
}
/* wrap a scene document into a request */
static char *req_for(const char *op, const char *scene, const char *extra) {
    const char *schema = !strcmp(op, "validate_scene") ? "blueberry.director_validate_request.v1" :
                         !strcmp(op, "export_shot_list") ? "blueberry.director_shot_list_request.v1" : "blueberry.director_preview_request.v1";
    size_t n = strlen(scene) + (extra ? strlen(extra) : 0) + 512; char *r = (char *)malloc(n);
    snprintf(r, n, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"11111111-2222-4333-8444-555555555555\",\"capability\":\"director@1\","
                   "\"operation\":\"%s\",\"input\":{\"schema\":\"%s\",\"scene\":%s%s},\"deadline_ms\":null}", op, schema, scene, extra ? extra : "");
    return r;
}
static char *preview_req(const char *scene, const char *shot, int w, int h) {
    char extra[400];
    snprintf(extra, sizeof extra, ",\"shot_id\":\"%s\",\"width\":%d,\"height\":%d,\"output\":{\"kind\":\"local_file\",\"display_name\":\"preview.png\",\"handle\":\"8d9e0f1a-2b3c-4d8e-8f9a-0b1c2d3e4f61\"}", shot, w, h);
    return req_for("render_preview", scene, extra);
}
static int issue_has(const char *res, const char *pointer, const char *code) {
    char a[600], b[200];
    snprintf(a, sizeof a, "\"pointer\":\"%s\"", pointer); snprintf(b, sizeof b, "\"code\":\"%s\"", code);
    { const char *p = strstr(res, a); return p && strstr(p, b) && (size_t)(strstr(p, b) - p) < 80; }
}

/* ------------------------------------------------------------------ M1: ABI + lifecycle */
static void test_abi(void) {
    const bbf_engine_v1 *t; char *man = NULL; char v[200];
    t_case("abi.min_size_x64", BBF_ENGINE_V1_MIN_SIZE == (sizeof(void *) == 8 ? 32 : 20), "BBF_ENGINE_V1_MIN_SIZE=%d", (int)BBF_ENGINE_V1_MIN_SIZE);
    t_case("abi.entry_refuses_other_abi", bbf_module_entry(2) == NULL && bbf_module_entry(0) == NULL, NULL);
    t_case("abi.desc", D && D->abi == BBF_MODULE_ABI && D->size >= BBF_MODULE_DESC_MIN_SIZE && !strcmp(D->id, "bb.director") && D->core_api_min == BBF_CORE_API_VERSION
           && !strcmp(D->provides, "director@1") && D->create && D->destroy && D->query && D->active_work && D->cancel_all && D->resources, "id=%s version=%s", D ? D->id : "", D ? D->version : "");
    t = (const bbf_engine_v1 *)D->query(M, "director@1");
    t_case("abi.table_header", t && t->abi == BBF_INTEROP_ABI && t->size >= BBF_ENGINE_V1_MIN_SIZE && t->describe && t->run && t->free_mem, "size=%u", t ? t->size : 0u);
    t_case("abi.query_unknown_cap", D->query(M, "director@2") == NULL && D->query(M, "asr@1") == NULL && D->query(M, NULL) == NULL, NULL);
    t_case("abi.describe", E->describe(M, &man) == BBF_OK && man, NULL);
    if (man) {
        save_result("manifest", man);
        t_case("abi.manifest_matches_desc", !json_get_str(man, "module_id", NULL, v, sizeof v) && !strcmp(v, D->id) && !json_get_str(man, "version", NULL, v, sizeof v) && !strcmp(v, D->version)
               && strstr(man, "\"table_min_size\":32") && strstr(man, "\"operations\":[\"validate_scene\",\"render_preview\",\"export_shot_list\"]"), NULL);
        E->free_mem(man);
    }
    {
        bbf_mod_resources r; D->resources(M, &r);
        t_case("abi.resources_idle", r.worker_threads == 0 && r.rendering == 0 && D->active_work(M) == 0, NULL);
    }
    {   /* NULL safety */
        char *res = (char *)1; int st = E->run(NULL, "{}", NULL, 0, NULL, &res, NULL, 0);
        t_case("abi.null_safety", st == BBF_E_ARG && res == NULL && E->run(M, NULL, NULL, 0, NULL, &res, NULL, 0) == BBF_E_ARG && E->describe(NULL, &res) == BBF_E_ARG, NULL);
        D->cancel_all(NULL); D->resources(NULL, NULL); D->destroy(NULL); E->free_mem(NULL);
    }
}

static void test_dll_lifecycle(void) {
    int cycles = 25, ok = 1, i; double rss0 = 0, rss1 = 0; char why[200] = "";
#if defined(_WIN32)
    HMODULE h;
#else
    void *h;
#endif
    for (i = 0; i < cycles && ok; i++) {
        bbf_module_entry_fn ent; const bbf_module_desc *d; bbf_module_inst *m = NULL; const bbf_engine_v1 *t; char *res = NULL, *req, err[300];
#if defined(_WIN32)
        h = (HMODULE)dir_test_dl_open(DLL); ent = h ? (bbf_module_entry_fn)(void *)GetProcAddress(h, BBF_MODULE_ENTRY_SYMBOL) : NULL;
#else
        h = dlopen(DLL, RTLD_NOW | RTLD_LOCAL); ent = h ? (bbf_module_entry_fn)dlsym(h, BBF_MODULE_ENTRY_SYMBOL) : NULL;
#endif
        if (!ent) { snprintf(why, sizeof why, "load/entry failed"); ok = 0; break; }
        d = ent(BBF_MODULE_ABI);
        if (!d || d->create(NULL, "", &m, err, sizeof err) != BBF_OK) { snprintf(why, sizeof why, "create failed"); ok = 0; }
        else {
            char *scene = fx("director-scene-cafe.json");
            t = (const bbf_engine_v1 *)d->query(m, "director@1");
            req = req_for("export_shot_list", scene, NULL);
            if (!t || t->run(m, req, NULL, 0, NULL, &res, err, sizeof err) != BBF_OK || !res) { snprintf(why, sizeof why, "run failed: %s", err); ok = 0; }
            if (res) t->free_mem(res);
            free(req); free(scene);
            if (d->active_work(m) != 0) { snprintf(why, sizeof why, "active_work != 0 after run"); ok = 0; }
            d->destroy(m);
        }
#if defined(_WIN32)
        FreeLibrary(h);
#else
        dlclose(h);
#endif
        if (i == 4) rss0 = t_rss_mb();
        if (i == cycles - 1) rss1 = t_rss_mb();
    }
    t_case("lifecycle.dll_load_create_run_destroy_unload", ok, "%d cycles %s; RSS cycle5 %.1f MB -> cycle%d %.1f MB", cycles, why, rss0, cycles, rss1);
    t_case("lifecycle.dll_rss_bounded", ok && rss1 - rss0 < 8.0, "growth %.2f MB over %d cycles", rss1 - rss0, cycles - 5);
}

/* ------------------------------------------------------------------ contract fixtures */
static void test_fixtures(void) {
    static const char *const ops[] = { "validate-scene", "render-preview", "export-shot-list" };
    char name[200], *req, *res = NULL, st_s[64], v[64], p[800];
    int i;
    snprintf(p, sizeof p, "%s/fixture_preview.png", OUTDIR);
    for (i = 0; i < 3; i++) {
        const char *paths[1] = { p };
        snprintf(name, sizeof name, "op-director-%s-request.json", ops[i]);
        req = fx(name); res = NULL;
        {
            int st = run_req(req, paths, i == 1 ? 1 : 0, NULL, &res, NULL);
            char tag[100]; snprintf(tag, sizeof tag, "fixture_%s_valid", ops[i]); save_result(tag, res);
            json_get_str(res ? res : "{}", "status", NULL, st_s, sizeof st_s);
            t_case(tag, st == BBF_OK && res && !strcmp(st_s, "BBF_OK"), "status=%s", st_s);
            if (i == 0) t_case("fixture.validate_scene_valid_true", res && !json_get_str(res, "output", "valid", v, sizeof v) && !strcmp(v, "true") && strstr(res, "\"issues\":[]"), NULL);
            if (i == 2) {
                char *want = fx("op-director-export-shot-list-result.json");
                /* shot ids, order and cameras must equal the contract fixture's (description text is engine-defined) */
                t_case("fixture.shot_list_matches_contract", res && strstr(res, "{\"shot_id\":\"wide\",\"order\":0,\"camera\":{\"pos\":[0,-3,1.6],\"target\":[0,0.8,1],\"fov_deg\":50}")
                       && strstr(res, "{\"shot_id\":\"close_product\",\"order\":1,\"camera\":{\"pos\":[0.3,-0.6,1.1],\"target\":[0.25,0.8,1],\"fov_deg\":35}")
                       && strstr(res, "\"scene_id\":\"7c8d9e0f-1a2b-4c7d-9e8f-9a0b1c2d3e4f\",\"revision\":2"), NULL);
                free(want);
            }
            if (i == 1) {
                int w = 0, h = 0; char sha[65], got[65] = "";
                t_case("fixture.render_preview_png", res && !t_png_dims(p, &w, &h) && w == 1280 && h == 720, "%dx%d", w, h);
                bb3d_sha256_file(p, sha); json_get_str(res ? res : "{}", "output", NULL, got, sizeof got);
                t_case("fixture.render_preview_sha_matches_file", res && strstr(res, sha) && strstr(res, "\"media_type\":\"image/png\"") && strstr(res, "\"handle\":\"8d9e0f1a-2b3c-4d8e-8f9a-0b1c2d3e4f61\""), NULL);
            }
        }
        if (res) E->free_mem(res);
        free(req);
        snprintf(name, sizeof name, "op-director-%s-request-invalid.json", ops[i]);
        req = fx(name); res = NULL;
        {
            int st = run_req(req, paths, i == 1 ? 1 : 0, NULL, &res, NULL), want = i == 0 ? BBF_OK : BBF_E_FORMAT;
            char tag[100]; snprintf(tag, sizeof tag, "fixture_%s_invalid", ops[i]); save_result(tag, res);
            if (i == 0) t_case(tag, st == BBF_OK && res && strstr(res, "\"valid\":false") && issue_has(res, "/schema", "const"), "validate_scene reports, never throws");
            else t_case(tag, st == want && res && strstr(res, "\"output\":null"), "status %d", st);
        }
        if (res) E->free_mem(res);
        free(req);
    }
}

static void scene_case(const char *tag, const char *scene, const char *pointer, const char *code) {
    char *req = req_for("validate_scene", scene, NULL), *res = NULL; int st = run_req(req, NULL, 0, NULL, &res, NULL);
    save_result(tag, res);
    t_case(tag, st == BBF_OK && res && (code ? (strstr(res, "\"valid\":false") && issue_has(res, pointer, code)) : strstr(res, "\"valid\":true") != NULL),
           "%s %s", pointer ? pointer : "", code ? code : "valid");
    if (res) E->free_mem(res);
    free(req);
}
static char *mut(const char *base, const char *from, const char *to) { char *r = replace(base, from, to); if (!r) { printf("mutation anchor missing: %s\n", from); exit(2); } return r; }

/* canonical compact form of the cafe fixture (mutation anchors independent of the fixture's whitespace) */
static char *canon_cafe(void) {
    char *raw = fx("director-scene-cafe.json"), *j; dir_scene s; dir_issues is;
    dir_issues_init(&is); dir_scene_init(&s); dir_scene_parse(&s, raw, strlen(raw), &is);
    j = dir_scene_to_json(&s); dir_scene_free(&s); dir_issues_free(&is); free(raw);
    return j;
}
/* ------------------------------------------------------------------ M2 / M6: scene schema acceptance + rejection */
static void test_scene_validation(void) {
    char *cafe = canon_cafe(), *s;
    scene_case("scene.cafe_valid", cafe, NULL, NULL);
    s = fx("director-absolute-asset-path.json"); scene_case("scene.reject_absolute_asset_path", s, "/objects/0/asset", "pattern"); free(s);
    s = fx("director-axis-convention.json"); scene_case("scene.reject_y_up", s, "/up_axis", "const"); free(s);
    s = fx("director-duplicate-id.json"); scene_case("scene.reject_duplicate_id_object_shot", s, "/shots/0/id", "duplicate_id"); free(s);
    s = fx("director-spike-free-text-id.json"); scene_case("scene.reject_free_text_content_id", s, "/content_id", "pattern"); free(s);
    s = mut(cafe, "\"units\":\"m\"", "\"units\":\"m\",\"lights\":[]"); scene_case("scene.reject_unknown_member", s, "/lights", "unknown_member"); free(s);
    s = mut(cafe, "\"revision\":2", "\"revision\":\"2\""); scene_case("scene.reject_wrong_type", s, "/revision", "type"); free(s);
    s = mut(cafe, "\"scene_id\":\"7c8d9e0f-1a2b-4c7d-9e8f-9a0b1c2d3e4f\"", "\"scene_id\":\"00000000-0000-0000-0000-000000000000\""); scene_case("scene.reject_nil_uuid", s, "/scene_id", "nil_uuid"); free(s);
    s = mut(cafe, "\"scene_id\":\"7c8d9e0f-1a2b-4c7d-9e8f-9a0b1c2d3e4f\"", "\"scene_id\":\"7C8D9E0F-1A2B-4C7D-9E8F-9A0B1C2D3E4F\""); scene_case("scene.reject_uppercase_uuid", s, "/scene_id", "pattern"); free(s);
    s = mut(cafe, "\"parent_revision\":1", "\"parent_revision\":5"); scene_case("scene.reject_revision_chain", s, "/parent_revision", "revision_chain"); free(s);
    s = mut(cafe, "\"anchor\":\"s1\"}", "\"anchor\":\"s1\"},\"x\":1"); /* malformed by design -> unknown member */ scene_case("scene.reject_extra_in_shot", s, "/shots/0/x", "unknown_member"); free(s);
    s = mut(cafe, "\"document_id\":\"6f7a8b9c-0d1e-4f6a-9b7c-8d9e0f1a2b3c\"", "\"document_id\":\"6f7a8b9c-0d1e-4f6a-9b7c-8d9e0f1a2b3d\""); scene_case("scene.reject_script_ref_mismatch", s, "/shots/0/script_ref", "script_ref_mismatch"); free(s);
    s = mut(cafe, "\"target\":[0,0.8,1]", "\"target\":[0,-3,1.6]"); scene_case("scene.reject_degenerate_camera", s, "/shots/0/camera", "degenerate_camera"); free(s);
    s = mut(cafe, "\"fov_deg\":50", "\"fov_deg\":179"); scene_case("scene.reject_fov_bound", s, "/shots/0/camera/fov_deg", "range"); free(s);
    s = mut(cafe, "\"scale\":[1,1,1],\"color\":null},{\"id\":\"product\"", "\"scale\":[0,1,1],\"color\":null},{\"id\":\"product\""); scene_case("scene.reject_zero_scale", s, "/objects/0/scale", "invalid_scale"); free(s);
    s = mut(cafe, "\"width\":6", "\"width\":0"); scene_case("scene.reject_room_zero_width", s, "/room/width", "range"); free(s);
    s = mut(cafe, "\"certainty\":\"estimated\"", "\"certainty\":\"calibrated\""); scene_case("scene.reject_certainty_enum", s, "/room/certainty", "enum"); free(s);
    s = mut(cafe, "\"color\":[0.85,", "\"color\":[1.85,"); scene_case("scene.reject_color_range", s, "/objects/1/color/0", "range"); free(s);
    s = mut(cafe, "\"asset_packages\":[{\"package_id\":\"bb.director.assets.core\",\"version\":\"1.0.0\",\"sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\"}]",
            "\"asset_packages\":[{\"package_id\":\"a\",\"version\":\"1\",\"sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\"},{\"package_id\":\"a\",\"version\":\"2\",\"sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\"}]");
    scene_case("scene.reject_duplicate_package_pin", s, "/asset_packages/1/package_id", "duplicate_package"); free(s);
    s = mut(cafe, "\"provenance\":\"ai_proposal_approved\"", "\"provenance\":\"ai_proposal\""); scene_case("scene.reject_unapproved_ai_provenance", s, "/provenance", "enum"); free(s);
    s = mut(cafe, "\"asset\":\"counter\"", "\"asset\":\"../../etc/passwd\""); scene_case("scene.reject_traversal_asset", s, "/objects/0/asset", "pattern"); free(s);
    s = mut(cafe, "\"asset\":\"counter\"", "\"asset\":\"https://example.com/a.glb\""); scene_case("scene.reject_url_asset", s, "/objects/0/asset", "pattern"); free(s);
    s = mut(cafe, "\"title\":{", "\"title\":{\"de\":\"x\","); scene_case("scene.reject_title_language", s, "/title/de", "unknown_member"); free(s);
    s = mut(cafe, "\"room\":{", "\"room\":7,\"room_\":{"); scene_case("scene.reject_room_type", s, "/room", "type"); free(s);
    {   /* untrusted size: 501 objects */
        char *big; size_t cap = strlen(cafe) + 501 * 120; int i; char *o = (char *)malloc(cap), *q = o;
        q += sprintf(q, "[");
        for (i = 0; i < 501; i++) q += sprintf(q, "%s{\"id\":\"o%d\",\"asset\":\"chair\",\"pos\":[0,0,0],\"rot\":[0,0,0],\"scale\":[1,1,1]}", i ? "," : "", i);
        sprintf(q, "]");
        { char *a = strstr(cafe, "\"objects\":["), *b = strstr(cafe, "\"shots\":"); size_t n1 = (size_t)(a - cafe) + 10; big = (char *)malloc(cap + strlen(o));
          memcpy(big, cafe, n1); strcpy(big + n1, o); strcat(big, ","); strcat(big, b); }
        scene_case("scene.reject_501_objects", big, "/objects", "max_items"); free(big); free(o);
    }
    {   /* malformed JSON inside an otherwise valid envelope cannot even be parsed: no result (request_id unknown) */
        char *res = (char *)1; int st = run_req("{\"schema\":\"blueberry.engine_request.v1\",", NULL, 0, NULL, &res, NULL);
        t_case("request.malformed_json_no_result", st == BBF_E_FORMAT && res == NULL, NULL);
        st = run_req("{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"x\"}", NULL, 0, NULL, &res, NULL);
        t_case("request.bad_request_id_no_result", st == BBF_E_FORMAT && res == NULL, NULL);
        st = run_req("{\"a\":\"\xff\xfe\"}", NULL, 0, NULL, &res, NULL);
        t_case("request.invalid_utf8_rejected", st == BBF_E_FORMAT && res == NULL, NULL);
        {
            char deep[200]; int i; for (i = 0; i < 80; i++) deep[i] = '['; deep[80] = 0;
            st = run_req(deep, NULL, 0, NULL, &res, NULL);
            t_case("request.nesting_bounded", st == BBF_E_FORMAT && res == NULL, NULL);
        }
    }
    {   /* envelope errors with a known request_id -> contract result */
        char *r1 = mut("{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"11111111-2222-4333-8444-555555555555\",\"capability\":\"asr@1\",\"operation\":\"transcribe\",\"input\":{},\"deadline_ms\":null}", "asr@1", "asr@1");
        char *res = NULL; int st = run_req(r1, NULL, 0, NULL, &res, NULL);
        save_result("envelope_unsupported_capability", res);
        t_case("request.unsupported_capability", st == BBF_E_UNSUPPORTED && res && strstr(res, "\"status\":\"BBF_E_UNSUPPORTED\""), NULL);
        if (res) E->free_mem(res); free(r1); res = NULL;
        st = run_req("{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"11111111-2222-4333-8444-555555555555\",\"capability\":\"director@1\",\"operation\":\"render_video\",\"input\":{},\"deadline_ms\":null}", NULL, 0, NULL, &res, NULL);
        save_result("envelope_unsupported_operation", res);
        t_case("request.unsupported_operation", st == BBF_E_UNSUPPORTED && res, NULL);
        if (res) E->free_mem(res); res = NULL;
        st = run_req("{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"11111111-2222-4333-8444-555555555555\",\"capability\":\"director@1\",\"operation\":\"validate_scene\",\"input\":{},\"deadline_ms\":null,\"x\":1}", NULL, 0, NULL, &res, NULL);
        save_result("envelope_extra_member", res);
        t_case("request.envelope_extra_member", st == BBF_E_FORMAT && res && strstr(res, "\"output\":null"), NULL);
        if (res) E->free_mem(res); res = NULL;
        st = run_req("{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"11111111-2222-4333-8444-555555555555\",\"capability\":\"director@1\",\"operation\":\"validate_scene\",\"input\":{\"schema\":\"blueberry.director_validate_request.v1\"},\"deadline_ms\":0}", NULL, 0, NULL, &res, NULL);
        t_case("request.deadline_bound", st == BBF_E_FORMAT && res, NULL);
        if (res) E->free_mem(res);
    }
    free(cafe);
}

/* ------------------------------------------------------------------ M2: deterministic serialisation */
static void test_roundtrip(void) {
    char *cafe = fx("director-scene-cafe.json"); dir_scene a, b; dir_issues is; char *j1, *j2, out[800];
    dir_issues_init(&is); dir_scene_init(&a); dir_scene_init(&b);
    t_case("roundtrip.parse", dir_scene_parse(&a, cafe, strlen(cafe), &is) == 0, "%d issues", is.n);
    j1 = dir_scene_to_json(&a);
    t_case("roundtrip.reparse", j1 && dir_scene_parse(&b, j1, strlen(j1), &is) == 0, NULL);
    j2 = dir_scene_to_json(&b);
    t_case("roundtrip.byte_identical", j1 && j2 && !strcmp(j1, j2), "%u bytes", (unsigned)(j1 ? strlen(j1) : 0));
    t_case("roundtrip.utf8_title_preserved", a.title_fa && b.title_fa && !strcmp(a.title_fa, b.title_fa) && strstr(j1, "\xd9\x85\xd8\xb9\xd8\xb1\xd9\x81\xdb\x8c"), NULL);
    t_case("roundtrip.identities_preserved", !strcmp(b.scene_id, "7c8d9e0f-1a2b-4c7d-9e8f-9a0b1c2d3e4f") && !strcmp(b.content_id, "9c8b7a6d-5e4f-4d3c-8b2a-1f0e9d8c7b6a")
           && b.revision == 2 && b.parent_revision == 1 && b.n_shots == 2 && !strcmp(b.shots[1].id, "close_product") && b.shots[0].sr_rev == 2, NULL);
    {   /* numbers: shortest exact round-trip */
        double v[] = { 0.1, 1.0 / 3.0, -15, 1e-7, 123456.789, 0.85 }; int i, ok = 1;
        for (i = 0; i < 6; i++) { dir_buf bb; char *s; dir_buf_init(&bb); dir_buf_jnum(&bb, v[i]); s = dir_buf_take(&bb); ok &= strtod(s, NULL) == v[i]; free(s); }
        t_case("roundtrip.number_exact", ok, NULL);
    }
    snprintf(out, sizeof out, "%s/results/canonical_cafe.json", OUTDIR); if (j1) t_write(out, j1);
    free(j1); free(j2); free(cafe); dir_scene_free(&a); dir_scene_free(&b); dir_issues_free(&is);
}

/* ------------------------------------------------------------------ M7: preview + shot list */
static void test_preview(void) {
    char *cafe = canon_cafe(), p[800], *req, *res; const char *paths[1]; int w, h, st; char sha1[65] = "", sha2[65] = "";
    struct { const char *tag; const char *shot; int w, h; } cases[] = {
        { "preview.landscape_1920x1080_wide", "wide", 1920, 1080 }, { "preview.vertical_1080x1920_wide", "wide", 1080, 1920 },
        { "preview.vertical_720x1280_close", "close_product", 720, 1280 }, { "preview.square_min_16", "close_product", 16, 16 } };
    int i;
    for (i = 0; i < 4; i++) {
        double t0;
        snprintf(p, sizeof p, "%s/preview_%d_%dx%d.png", OUTDIR, i, cases[i].w, cases[i].h); paths[0] = p;
        req = preview_req(cafe, cases[i].shot, cases[i].w, cases[i].h); res = NULL;
        t0 = t_now_ms();
        st = run_req(req, paths, 1, NULL, &res, NULL);
        save_result(cases[i].tag, res);
        w = h = 0; t_png_dims(p, &w, &h);
        t_case(cases[i].tag, st == BBF_OK && w == cases[i].w && h == cases[i].h, "%dx%d in %.1f ms", w, h, t_now_ms() - t0);
        if (res) E->free_mem(res);
        free(req);
    }
    /* determinism */
    snprintf(p, sizeof p, "%s/det_a.png", OUTDIR); paths[0] = p; req = preview_req(cafe, "wide", 640, 360); res = NULL; run_req(req, paths, 1, NULL, &res, NULL); bb3d_sha256_file(p, sha1); if (res) E->free_mem(res);
    snprintf(p, sizeof p, "%s/det_b.png", OUTDIR); paths[0] = p; res = NULL; run_req(req, paths, 1, NULL, &res, NULL); bb3d_sha256_file(p, sha2); if (res) E->free_mem(res); free(req);
    t_case("preview.deterministic", sha1[0] && !strcmp(sha1, sha2), "%s", sha1);
    /* errors */
    req = preview_req(cafe, "nope", 320, 180); res = NULL; st = run_req(req, paths, 1, NULL, &res, NULL);
    t_case("preview.unknown_shot_not_found", st == BBF_E_NOT_FOUND && res && strstr(res, "\"output\":null"), NULL); if (res) E->free_mem(res); free(req);
    req = preview_req(cafe, "wide", 320, 180); res = NULL; st = run_req(req, NULL, 0, NULL, &res, NULL);
    t_case("preview.missing_local_path_arg", st == BBF_E_ARG && res, NULL); if (res) E->free_mem(res);
    { char *r2 = mut(req, "\"display_name\":\"preview.png\"", "\"display_name\":\"..\\\\x.png\""); res = NULL; st = run_req(r2, paths, 1, NULL, &res, NULL);
      t_case("preview.reject_path_display_name", st == BBF_E_FORMAT && res, NULL); if (res) E->free_mem(res); free(r2); }
    { char *r2 = mut(req, "\"display_name\":\"preview.png\"", "\"display_name\":\"CON.png\""); res = NULL; st = run_req(r2, paths, 1, NULL, &res, NULL);
      t_case("preview.reject_device_name", st == BBF_E_FORMAT && res, NULL); if (res) E->free_mem(res); free(r2); }
    { char *r2 = mut(req, "\"width\":320", "\"width\":8193"); res = NULL; st = run_req(r2, paths, 1, NULL, &res, NULL);
      t_case("preview.reject_width_bound", st == BBF_E_FORMAT && res, NULL); if (res) E->free_mem(res); free(r2); }
    free(req);
    {   /* shot list determinism + ordering by (order, id) */
        char *sc = mut(cafe, "\"order\":1", "\"order\":0"), *r1, *ra = NULL, *rb = NULL;
        r1 = req_for("export_shot_list", sc, NULL);
        run_req(r1, NULL, 0, NULL, &ra, NULL); run_req(r1, NULL, 0, NULL, &rb, NULL);
        save_result("shot_list_tie_order", ra);
        t_case("shot_list.deterministic", ra && rb && !strcmp(ra, rb), NULL);
        t_case("shot_list.order_then_id", ra && strstr(ra, "close_product") && strstr(ra, "\"wide\"") && strstr(ra, "close_product") < strstr(ra, "\"shot_id\":\"wide\""), NULL);
        t_case("shot_list.preserves_scene_revision", ra && strstr(ra, "\"scene_id\":\"7c8d9e0f-1a2b-4c7d-9e8f-9a0b1c2d3e4f\",\"revision\":2"), NULL);
        if (ra) E->free_mem(ra); if (rb) E->free_mem(rb); free(r1); free(sc);
        sc = mut(cafe, "\"anchor\":\"s1\"", "\"anchor\":\"s1\""); r1 = req_for("export_shot_list", "{\"schema\":\"blueberry.director_scene.v1\"}", NULL); ra = NULL;
        t_case("shot_list.invalid_scene_format", run_req(r1, NULL, 0, NULL, &ra, NULL) == BBF_E_FORMAT && ra && strstr(ra, "scene invalid"), NULL);
        if (ra) E->free_mem(ra); free(r1); free(sc);
    }
    free(cafe);
}

/* ------------------------------------------------------------------ M5: catalogue */
static void test_catalog(void) {
    char *cafe = canon_cafe(), mat[65], ast[65], dir[800], pin[1200], *sc, *res, *req, p[800]; const char *paths[1]; int st, n;
    /* missing asset with no pins: catalogue complete -> unknown_asset; render: placeholder, never fatal */
    { char *s0 = mut(cafe, "\"asset\":\"product_box\"", "\"asset\":\"unicorn_statue\""); char *a = strstr(s0, ",\"asset_packages\":");
      sc = (char *)malloc(strlen(s0) + 32); memcpy(sc, s0, (size_t)(a - s0)); strcpy(sc + (a - s0), ",\"asset_packages\":[]}"); free(s0); }
    scene_case("catalog.unknown_asset_reported", sc, "/objects/1/asset", "unknown_asset");
    snprintf(p, sizeof p, "%s/placeholder.png", OUTDIR); paths[0] = p;
    req = preview_req(sc, "close_product", 640, 360); res = NULL; st = run_req(req, paths, 1, NULL, &res, NULL);
    save_result("catalog_placeholder_render", res);
    t_case("catalog.missing_asset_placeholder_render", st == BBF_OK && res && strstr(res, "placeholder"), "%s", res ? strstr(res, "message") : "");
    if (res) E->free_mem(res); free(req); free(sc);
    /* pinned-but-uninstalled package: incomplete catalogue -> no unknown_asset issue (cannot be decided), render placeholder */
    scene_case("catalog.fixture_pin_not_installed_valid", cafe, NULL, NULL);
    /* real packs */
    n = dir_engine_add_pack_root(M, PACKS);
    t_case("catalog.index_packs", n == 2 && dir_catalog_pack_count(dir_engine_catalog(M)) == 2 && dir_catalog_asset_count(dir_engine_catalog(M)) == 12, "%d packs, %d assets",
           dir_catalog_pack_count(dir_engine_catalog(M)), dir_catalog_asset_count(dir_engine_catalog(M)));
    snprintf(dir, sizeof dir, "%s/bb.materials.core/1.0.1", PACKS); dir_pack_identity(dir, mat);
    snprintf(dir, sizeof dir, "%s/bb.assets.interior/1.0.1", PACKS); dir_pack_identity(dir, ast);
    snprintf(pin, sizeof pin, "\"asset_packages\":[{\"package_id\":\"bb.materials.core\",\"version\":\"1.0.1\",\"sha256\":\"%s\"},{\"package_id\":\"bb.assets.interior\",\"version\":\"1.0.1\",\"sha256\":\"%s\"}]", mat, ast);
    {
        char *a = strstr(cafe, "\"asset_packages\""); char *b = strrchr(cafe, ']'); size_t n1 = (size_t)(a - cafe);
        char *s2 = (char *)malloc(strlen(cafe) + strlen(pin) + 8), *s3, *s4;
        memcpy(s2, cafe, n1); strcpy(s2 + n1, pin); strcat(s2, b + 1);
        s3 = mut(s2, "\"asset\":\"product_box\"", "\"asset\":\"sofa_two_seat\"");
        scene_case("catalog.pinned_pack_asset_valid", s3, NULL, NULL);
        {
            dir_scene sc3; dir_issues is; dir_resolution r;
            dir_issues_init(&is); dir_scene_init(&sc3); dir_scene_parse(&sc3, s3, strlen(s3), &is);
            dir_catalog_resolve(dir_engine_catalog(M), &sc3, &r);
            t_case("catalog.resolves_pack_glb_exact_version", r.complete && r.n_pack == 1 && r.kind[1] == DIR_ASSET_PACK && !strcmp(r.ref[1], "pack:sofa_two_seat@1.0.1") && r.n_pack_dirs == 2
                   && strstr(r.pack_dirs[0], "bb.materials.core"), "dirs=%d ref=%s", r.n_pack_dirs, r.ref[1]);
            dir_resolution_free(&r); dir_scene_free(&sc3); dir_issues_free(&is);
        }
        snprintf(p, sizeof p, "%s/pack_glb_materials.png", OUTDIR); paths[0] = p;
        req = preview_req(s3, "wide", 1280, 720); res = NULL; st = run_req(req, paths, 1, NULL, &res, NULL);
        save_result("catalog_pack_render", res);
        t_case("catalog.render_with_pinned_packs", st == BBF_OK && res && !strstr(res, "placeholder"), NULL);
        if (res) E->free_mem(res); free(req);
        s4 = mut(s3, ast, "0000000000000000000000000000000000000000000000000000000000000000");
        scene_case("catalog.pin_hash_mismatch_reported", s4, "/asset_packages/1/sha256", "package_hash_mismatch");
        req = preview_req(s4, "wide", 320, 180); res = NULL; st = run_req(req, paths, 1, NULL, &res, NULL);
        t_case("catalog.hash_mismatch_never_substitutes", st == BBF_OK && res && strstr(res, "placeholder"), NULL);
        if (res) E->free_mem(res); free(req); free(s4);
        s4 = mut(s3, "\"package_id\":\"bb.assets.interior\",\"version\":\"1.0.1\"", "\"package_id\":\"bb.assets.interior\",\"version\":\"1.1.0\"");
        {
            dir_scene sc4; dir_issues is; dir_resolution r;
            dir_issues_init(&is); dir_scene_init(&sc4); dir_scene_parse(&sc4, s4, strlen(s4), &is);
            dir_catalog_resolve(dir_engine_catalog(M), &sc4, &r);
            t_case("catalog.other_version_not_substituted", r.pin_state[1] == DIR_PIN_VERSION_MISSING && r.kind[1] == DIR_ASSET_PLACEHOLDER, "%s", dir_pin_state_name(r.pin_state[1]));
            dir_resolution_free(&r); dir_scene_free(&sc4); dir_issues_free(&is);
        }
        free(s4);
        s4 = mut(s3, "{\"package_id\":\"bb.materials.core\",\"version\":\"1.0.1\",\"sha256\":\"", "{\"package_id\":\"bb.materials.corx\",\"version\":\"1.0.1\",\"sha256\":\"");
        {   /* dependency closure is exact: interior needs materials.core@1.0.1 even when the scene does not pin it */
            dir_scene sc4; dir_issues is; dir_resolution r;
            dir_issues_init(&is); dir_scene_init(&sc4); dir_scene_parse(&sc4, s4, strlen(s4), &is);
            dir_catalog_resolve(dir_engine_catalog(M), &sc4, &r);
            t_case("catalog.dependency_closure", r.pin_state[1] == DIR_PIN_OK && r.n_pack_dirs == 2 && r.pin_state[0] == DIR_PIN_NOT_INSTALLED, NULL);
            dir_resolution_free(&r); dir_scene_free(&sc4); dir_issues_free(&is);
        }
        free(s4); free(s3); free(s2);
    }
    {   /* indexed lookup at scale: 500-object scene resolves in bounded time */
        dir_scene s; int i; dir_resolution r; double t0;
        dir_scene_init(&s); s.n_objects = 500; s.objects = (dir_object *)calloc(500, sizeof(dir_object));
        for (i = 0; i < 500; i++) snprintf(s.objects[i].asset, sizeof s.objects[i].asset, i % 3 ? "chair" : "sofa_two_seat");
        t0 = t_now_ms(); dir_catalog_resolve(dir_engine_catalog(M), &s, &r);
        t_case("catalog.resolve_500_objects", r.n_objects == 500 && t_now_ms() - t0 < 50, "%.2f ms", t_now_ms() - t0);
        dir_resolution_free(&r); dir_scene_free(&s);
    }
    free(cafe);
}


/* ------------------------------------------------------------------ M6: untrusted (manual or AI-derived) scene input
 * The engine validates scenes; it never approves proposals. Approval, consent, digest binding, location provenance and
 * persistence are host obligations (TB-014, IR-04, IR-10). Every case here feeds the engine a scene as an attacker or a
 * faulty model could produce it and checks (a) validate_scene reports it with a pointer and code, never throws, and
 * (b) render_preview refuses it without touching the output path. */
static int m6_reject_count;
static void sha_of(const char *path, char out[65]) { out[0] = 0; bb3d_sha256_file(path, out); }
/* Rejection without mutation: a sentinel file at the output path must be byte-identical after a refused render. */
static void m6_reject(const char *tag, const char *scene, const char *pointer, const char *code) {
    char *req = req_for("validate_scene", scene, NULL), *res = NULL, p[800], before[65], after[65], tagv[120], err[600] = ""; const char *paths[1];
    int st = run_req(req, NULL, 0, NULL, &res, err), ok;
    snprintf(tagv, sizeof tagv, "m6_%s", tag); save_result(tagv, res);
    if (code) ok = st == BBF_OK && res && strstr(res, "\"valid\":false") && issue_has(res, pointer, code);
    else ok = st == BBF_E_FORMAT && res == NULL && err[0];   /* not parseable as JSON: no envelope can echo the request; status + message only */
    if (res) E->free_mem(res); free(req);
    snprintf(p, sizeof p, "%s/m6_sentinel.png", OUTDIR); paths[0] = p;
    t_write(p, "sentinel: previously accepted output"); sha_of(p, before);
    req = preview_req(scene, "wide", 320, 180); res = NULL; st = run_req(req, paths, 1, NULL, &res, NULL);
    sha_of(p, after);
    snprintf(tagv, sizeof tagv, "m6.%s", tag);
    t_case(tagv, ok && st == BBF_E_FORMAT && !strcmp(before, after), "%s %s; render refused (status %d), output untouched", pointer ? pointer : "", code ? code : err, st);
    if (res) E->free_mem(res); free(req);
    m6_reject_count++;
}
static void m6_accept(const char *tag, const char *scene) {
    char *req = req_for("validate_scene", scene, NULL), *res = NULL, tagv[120]; int st = run_req(req, NULL, 0, NULL, &res, NULL);
    snprintf(tagv, sizeof tagv, "m6.%s", tag);
    t_case(tagv, st == BBF_OK && res && strstr(res, "\"valid\":true"), "%s", res && strstr(res, "\"issues\"") ? strstr(res, "\"issues\"") : "");
    if (res) E->free_mem(res); free(req);
}
static char *run_out(const char *req, const char *path) {
    const char *paths[1] = { path }; char *res = NULL, *copy = NULL; int st = run_req(req, path ? paths : NULL, path ? 1 : 0, NULL, &res, NULL);
    if (st == BBF_OK && res) copy = strdup(res);
    if (res) E->free_mem(res);
    return copy;
}
static char *with_pins(const char *scene, const char *pins) {   /* replace the asset_packages array */
    const char *a = strstr(scene, "\"asset_packages\""); const char *b = strrchr(scene, ']'); size_t n1 = (size_t)(a - scene);
    char *r = (char *)malloc(strlen(scene) + strlen(pins) + 32);
    memcpy(r, scene, n1); sprintf(r + n1, "\"asset_packages\":%s", pins); strcat(r, b + 1);
    return r;
}

static void test_m6_untrusted(void) {
    char *cafe = canon_cafe(), *s, *t, *nopins, mat[65], ast[65], dir[800], pins[600], big[24000]; int i;
    nopins = with_pins(cafe, "[]");
    snprintf(dir, sizeof dir, "%s/bb.materials.core/1.0.1", PACKS); dir_pack_identity(dir, mat);
    snprintf(dir, sizeof dir, "%s/bb.assets.interior/1.0.1", PACKS); dir_pack_identity(dir, ast);

    /* strict structure */
    s = mut(cafe, "\"units\":\"m\"", "\"units\":\"m\",\"proposal_id\":\"x\""); m6_reject("reject_unknown_member_proposal_id", s, "/proposal_id", "unknown_member"); free(s);
    s = mut(cafe, "\"provenance\":\"ai_proposal_approved\",", ""); m6_reject("reject_missing_provenance", s, "/provenance", "required"); free(s);
    s = mut(cafe, "blueberry.director_scene.v1", "blueberry.director_scene.v2"); m6_reject("reject_other_schema_version", s, "/schema", "const"); free(s);
    s = mut(cafe, "{\"id\":\"counter\",", "{\"id\":\"counter\",\"id\":\"evil\","); m6_reject("reject_duplicate_json_key", s, NULL, NULL); free(s);
    {   char deep[700]; for (i = 0; i < 300; i++) deep[i] = '['; for (; i < 600; i++) deep[i] = ']'; deep[600] = 0;
        s = mut(cafe, "\"units\":\"m\"", "\"units\":\"m\",\"nest\":"); t = (char *)malloc(strlen(s) + 700);
        { char *q = strstr(s, "\"nest\":") + 7; size_t k = (size_t)(q - s); memcpy(t, s, k); strcpy(t + k, deep); strcat(t, q); }
        m6_reject("reject_deep_nesting", t, NULL, NULL); free(s); free(t); }
    memset(big, 'a', 20000); big[20000] = 0;
    {   char *rep = (char *)malloc(20100); snprintf(rep, 20100, "\"en\":\"%s\"", big);
        s = mut(cafe, "\"en\":\"Product demo in a small cafe\"", rep); m6_reject("reject_oversized_string", s, NULL, NULL); free(s); free(rep); }

    /* invalid asset references */
    s = mut(cafe, "\"asset\":\"counter\"", "\"asset\":\"C:\\\\models\\\\counter.glb\""); m6_reject("reject_asset_windows_path", s, "/objects/0/asset", "pattern"); free(s);
    s = mut(cafe, "\"asset\":\"counter\"", "\"asset\":\"counter.glb\""); m6_reject("reject_asset_file_name", s, "/objects/0/asset", "pattern"); free(s);
    s = mut(cafe, "\"asset\":\"counter\"", "\"asset\":\"Counter\""); m6_reject("reject_asset_uppercase", s, "/objects/0/asset", "pattern"); free(s);
    s = mut(cafe, "\"asset\":\"counter\"", "\"asset\":\"\""); m6_reject("reject_asset_empty", s, "/objects/0/asset", "pattern"); free(s);
    s = mut(cafe, "\"asset\":\"counter\"", "\"asset\":7"); m6_reject("reject_asset_type", s, "/objects/0/asset", "type"); free(s);
    s = mut(nopins, "\"asset\":\"product_box\"", "\"asset\":\"sofa_two_seat\"");     /* pack asset without a pin: packs are never implicit */
    scene_case("m6.pack_asset_without_pin_reported", s, "/objects/1/asset", "unknown_asset");
    {   char p[800], *req = preview_req(s, "wide", 320, 180), *res; snprintf(p, sizeof p, "%s/m6_unpinned_pack_asset.png", OUTDIR); res = run_out(req, p);
        t_case("m6.pack_asset_without_pin_not_loaded", res && strstr(res, "placeholder"), "render draws a placeholder; the installed pack is not used implicitly");
        free(res); free(req); }
    free(s);

    /* dimensions and transforms */
    s = mut(cafe, "\"width\":6", "\"width\":100.5"); m6_reject("reject_room_width_over_100", s, "/room/width", "range"); free(s);
    s = mut(cafe, "\"depth\":5", "\"depth\":-5"); m6_reject("reject_room_negative_depth", s, "/room/depth", "range"); free(s);
    s = mut(cafe, "\"height\":3", "\"height\":51"); m6_reject("reject_room_height_over_50", s, "/room/height", "range"); free(s);
    s = mut(cafe, "\"scale\":[1,1,1],\"color\":null},{\"id\":\"product\"", "\"scale\":[101,1,1],\"color\":null},{\"id\":\"product\"");
    m6_reject("reject_scale_over_100", s, "/objects/0/scale", "invalid_scale"); free(s);
    s = mut(cafe, "\"scale\":[1,1,1],\"color\":null},{\"id\":\"product\"", "\"scale\":[-1,1,1],\"color\":null},{\"id\":\"product\"");
    m6_reject("reject_mirrored_scale", s, "/objects/0/scale", "invalid_scale"); free(s);
    s = mut(cafe, "\"pos\":[0,0.9,0]", "\"pos\":[0,100000,0]"); m6_reject("reject_position_out_of_bounds", s, "/objects/0/pos/1", "out_of_bounds"); free(s);
    s = mut(cafe, "\"pos\":[0,0.9,0]", "\"pos\":[1e308,0.9,0]"); m6_reject("reject_position_huge_finite", s, "/objects/0/pos/0", "out_of_bounds"); free(s);
    s = mut(cafe, "\"rot\":[-15,0,0]", "\"rot\":[-15,0,1000000]"); m6_reject("reject_rotation_out_of_bounds", s, "/objects/1/rot/2", "out_of_bounds"); free(s);
    s = mut(cafe, "\"target\":[0,0.8,1]", "\"target\":[0,0.8,2000]"); m6_reject("reject_camera_target_out_of_bounds", s, "/shots/0/camera/target/2", "out_of_bounds"); free(s);
    s = mut(cafe, "\"fov_deg\":35", "\"fov_deg\":1"); m6_reject("reject_fov_exclusive_min", s, "/shots/1/camera/fov_deg", "range"); free(s);
    s = mut(cafe, "\"pos\":[0,0.9,0]", "\"pos\":[0,0.9]"); m6_reject("reject_vec2_position", s, "/objects/0/pos", "min_items"); free(s);
    s = mut(cafe, "\"pos\":[0,0.9,0]", "\"pos\":[0,\"0.9\",0]"); m6_reject("reject_string_coordinate", s, "/objects/0/pos/1", "type"); free(s);
    {   char *req = preview_req(cafe, "wide", 320, 15), *res = NULL; const char *paths[1]; char p[800];
        snprintf(p, sizeof p, "%s/m6_h15.png", OUTDIR); paths[0] = p; remove(p);
        t_case("m6.reject_preview_height_15", run_req(req, paths, 1, NULL, &res, NULL) == BBF_E_FORMAT && !t_exists(p), NULL);
        if (res) E->free_mem(res); free(req); }

    /* non-finite numbers: JSON has no NaN/Infinity; overflowing literals are refused by the parser, never clamped */
    s = mut(cafe, "\"pos\":[0,0.9,0]", "\"pos\":[0,NaN,0]"); m6_reject("reject_nan_token", s, NULL, NULL); free(s);
    s = mut(cafe, "\"pos\":[0,0.9,0]", "\"pos\":[0,Infinity,0]"); m6_reject("reject_infinity_token", s, NULL, NULL); free(s);
    s = mut(cafe, "\"pos\":[0,0.9,0]", "\"pos\":[0,-Infinity,0]"); m6_reject("reject_negative_infinity_token", s, NULL, NULL); free(s);
    s = mut(cafe, "\"pos\":[0,0.9,0]", "\"pos\":[0,1e999,0]"); m6_reject("reject_overflow_literal", s, NULL, NULL); free(s);
    s = mut(cafe, "\"width\":6", "\"width\":-1e400"); m6_reject("reject_negative_overflow_literal", s, NULL, NULL); free(s);

    /* malformed identifiers and duplicate identities */
    s = mut(cafe, "{\"id\":\"counter\"", "{\"id\":\"Counter\""); m6_reject("reject_id_uppercase", s, "/objects/0/id", "pattern"); free(s);
    s = mut(cafe, "{\"id\":\"counter\"", "{\"id\":\"1counter\""); m6_reject("reject_id_leading_digit", s, "/objects/0/id", "pattern"); free(s);
    s = mut(cafe, "{\"id\":\"counter\"", "{\"id\":\"c234567890123456789012345678901234567890123456789\""); m6_reject("reject_id_49_chars", s, "/objects/0/id", "pattern"); free(s);
    s = mut(cafe, "{\"id\":\"counter\"", "{\"id\":\"\xd1\x81ounter\""); m6_reject("reject_id_cyrillic_homoglyph", s, "/objects/0/id", "pattern"); free(s);
    s = mut(cafe, "{\"id\":\"counter\"", "{\"id\":\"coun ter\""); m6_reject("reject_id_space", s, "/objects/0/id", "pattern"); free(s);
    s = mut(cafe, "{\"id\":\"counter\"", "{\"id\":\"counter\\u0000x\""); m6_reject("reject_id_embedded_nul", s, NULL, NULL); free(s);
    s = mut(cafe, "{\"id\":\"ring_light\"", "{\"id\":\"counter\""); m6_reject("reject_duplicate_object_id", s, "/objects/2/id", "duplicate_id"); free(s);
    s = mut(cafe, "{\"id\":\"close_product\"", "{\"id\":\"wide\""); m6_reject("reject_duplicate_shot_id", s, "/shots/1/id", "duplicate_id"); free(s);
    s = mut(cafe, "\"scene_id\":\"7c8d9e0f-1a2b-4c7d-9e8f-9a0b1c2d3e4f\"", "\"scene_id\":\"7c8d9e0f-1a2b-4c7d-9e8f-9a0b1c2d3e4\"");
    m6_reject("reject_truncated_uuid", s, "/scene_id", "pattern"); free(s);

    /* missing or incompatible version pins */
    {   static const char *const bad[] = { "^1.0.0", "1.0", "v1.0.0", "latest", "", "01.0.0", "1.0.0 ", "1.0.x", ">=1.0.0", "1.0.0-01" };
        for (i = 0; i < (int)(sizeof bad / sizeof bad[0]); i++) {
            char tag[80], rep[200]; snprintf(rep, sizeof rep, "\"version\":\"%s\"", bad[i]); snprintf(tag, sizeof tag, "reject_pin_version_%d", i);
            s = mut(cafe, "\"version\":\"1.0.0\"", rep); m6_reject(tag, s, "/asset_packages/0/version", "version_not_exact"); free(s);
        }
    }
    s = mut(cafe, "\"version\":\"1.0.0\"", "\"version\":\"1.0.0-rc.1+build.5\""); m6_accept("accept_exact_prerelease_pin_syntax", s); free(s);
    s = mut(cafe, ",\"version\":\"1.0.0\"", ""); m6_reject("reject_pin_missing_version", s, "/asset_packages/0/version", "required"); free(s);
    s = mut(cafe, "\"sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\"}]", "\"sha256\":\"E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855\"}]");
    m6_reject("reject_pin_sha_uppercase", s, "/asset_packages/0/sha256", "pattern"); free(s);
    snprintf(pins, sizeof pins, "[{\"package_id\":\"bb.materials.core\",\"version\":\"1.0.1\",\"sha256\":\"%s\"},{\"package_id\":\"bb.assets.interior\",\"version\":\"2.0.0\",\"sha256\":\"%s\"}]", mat, ast);
    {   char *s2 = with_pins(cafe, pins), *s3 = mut(s2, "\"asset\":\"product_box\"", "\"asset\":\"sofa_two_seat\""), *req, *res; char p[800];
        snprintf(p, sizeof p, "%s/m6_incompatible_pin.png", OUTDIR);
        req = preview_req(s3, "wide", 320, 180); res = run_out(req, p);
        t_case("m6.incompatible_pin_never_substituted", res && strstr(res, "placeholder"), "installed 1.0.1, pinned 2.0.0 -> placeholder, %s", res ? strstr(res, "\"message\"") : "render failed");
        free(res); free(req); free(s3); free(s2); }

    /* explicit uncertainty: room.certainty is the only uncertainty the contract carries; preserved, never upgraded */
    {   static const char *const cert[] = { "measured", "estimated", "unknown" };
        for (i = 0; i < 3; i++) {
            char rep[80], tag[80]; dir_scene sc; dir_issues is; char *j;
            snprintf(rep, sizeof rep, "\"certainty\":\"%s\"", cert[i]); s = mut(cafe, "\"certainty\":\"estimated\"", rep);
            dir_issues_init(&is); dir_scene_init(&sc); dir_scene_parse(&sc, s, strlen(s), &is); j = dir_scene_to_json(&sc);
            snprintf(tag, sizeof tag, "m6.certainty_%s_preserved", cert[i]);
            t_case(tag, is.n == 0 && j && !strcmp(j, s) && strstr(j, rep), "canonical round trip byte-identical");
            free(j); dir_scene_free(&sc); dir_issues_free(&is); free(s);
        }
    }
    s = mut(cafe, ",\"certainty\":\"estimated\"", ""); m6_reject("reject_missing_certainty", s, "/room/certainty", "required"); free(s);
    s = mut(cafe, "\"certainty\":\"estimated\"", "\"certainty\":null"); m6_reject("reject_null_certainty", s, "/room/certainty", "type"); free(s);

    /* rejection without mutation of the accepted scene; determinism of valid proposal-derived data */
    {
        char *s2 = with_pins(cafe, "[]"), *accepted, *bad, *reord, *req, *v1, *v2, *l1, *l2, *l3, *r1, *r2, *r3, pa[800], pb[800], pc[800], ha[65], hb[65], hc[65];
        snprintf(pins, sizeof pins, "[{\"package_id\":\"bb.materials.core\",\"version\":\"1.0.1\",\"sha256\":\"%s\"},{\"package_id\":\"bb.assets.interior\",\"version\":\"1.0.1\",\"sha256\":\"%s\"}]", mat, ast);
        free(s2); s2 = with_pins(cafe, pins); accepted = mut(s2, "\"asset\":\"product_box\"", "\"asset\":\"sofa_two_seat\""); free(s2);
        /* proposal for the next revision with one invalid object */
        s2 = mut(accepted, "\"revision\":2,\"parent_revision\":1", "\"revision\":3,\"parent_revision\":2"); bad = mut(s2, "\"pos\":[0,0.9,0]", "\"pos\":[0,0.9,1e300]"); free(s2);
        /* the same accepted scene, as a different serialisation: members reordered + whitespace */
        s2 = mut(accepted, "{\"id\":\"counter\",\"asset\":\"counter\",", "{ \"asset\" : \"counter\" ,\n \"id\":\"counter\",");
        reord = mut(s2, "\"provenance\":\"ai_proposal_approved\",", ""); free(s2);
        s2 = reord; reord = mut(s2, "{\"schema\":\"blueberry.director_scene.v1\",", "{\n\t\"provenance\" :\"ai_proposal_approved\", \"schema\":\"blueberry.director_scene.v1\","); free(s2);
        m6_accept("accepted_proposal_derived_scene_valid", accepted);
        req = req_for("validate_scene", accepted, NULL); v1 = run_out(req, NULL); free(req);
        req = req_for("export_shot_list", accepted, NULL); l1 = run_out(req, NULL); free(req);
        snprintf(pa, sizeof pa, "%s/m6_accepted_a.png", OUTDIR); req = preview_req(accepted, "wide", 640, 360); r1 = run_out(req, pa); free(req); sha_of(pa, ha);
        m6_reject("reject_next_revision_proposal", bad, "/objects/0/pos/2", "out_of_bounds");
        {   char *res = NULL; const char *paths[1] = { pa }; req = preview_req(bad, "wide", 640, 360);
            t_case("m6.rejected_proposal_leaves_accepted_preview", run_req(req, paths, 1, NULL, &res, NULL) == BBF_E_FORMAT && (sha_of(pa, hb), !strcmp(ha, hb)), "accepted preview %0.12s unchanged", ha);
            if (res) E->free_mem(res); free(req); }
        req = req_for("validate_scene", accepted, NULL); v2 = run_out(req, NULL); free(req);
        req = req_for("export_shot_list", accepted, NULL); l2 = run_out(req, NULL); free(req);
        snprintf(pb, sizeof pb, "%s/m6_accepted_b.png", OUTDIR); req = preview_req(accepted, "wide", 640, 360); r2 = run_out(req, pb); free(req); sha_of(pb, hb);
        t_case("m6.accepted_scene_unchanged_after_rejection", v1 && v2 && l1 && l2 && r1 && r2 && !strcmp(v1, v2) && !strcmp(l1, l2) && !strcmp(r1, r2) && !strcmp(ha, hb),
               "validation, shot list and preview (%0.12s) identical before/after", hb);
        req = req_for("export_shot_list", reord, NULL); l3 = run_out(req, NULL); free(req);
        snprintf(pc, sizeof pc, "%s/m6_accepted_reordered.png", OUTDIR); req = preview_req(reord, "wide", 640, 360); r3 = run_out(req, pc); free(req); sha_of(pc, hc);
        t_case("m6.deterministic_across_serialisations", l3 && l1 && !strcmp(l1, l3) && r3 && !strcmp(ha, hc), "reordered members + whitespace: same shot list and preview bytes");
        t_case("m6.validation_is_not_approval", v1 && strstr(v1, "{\"schema\":\"blueberry.director_validation.v1\",\"valid\":true,\"issues\":[]}") != NULL
               && !strstr(v1, "approv") && !strstr(v1, "consent"), "validation output carries only schema/valid/issues; no approval claim");
        { bbf_mod_resources rr; D->resources(M, &rr); t_case("m6.no_state_retained", rr.worker_threads == 0 && rr.rendering == 0 && rr.bytes_reserved == 0 && D->active_work(M) == 0, NULL); }
        free(v1); free(v2); free(l1); free(l2); free(l3); free(r1); free(r2); free(r3); free(accepted); free(bad); free(reord);
    }
    printf("  m6: %d rejection cases\n", m6_reject_count);
    free(nopins); free(cafe);
}

/* ------------------------------------------------------------------ cancellation, deadlines, concurrency, memory */
typedef struct { volatile int *flag; int delay_ms; double set_at; } canceller;
static void *cancel_thread(void *a) { canceller *c = (canceller *)a; t_sleep_ms(c->delay_ms); c->set_at = t_now_ms(); *c->flag = 1; return NULL; }
typedef struct { volatile int go; int delay_ms; double set_at; } call_all;
static void *cancel_all_thread(void *a) { call_all *c = (call_all *)a; t_sleep_ms(c->delay_ms); c->set_at = t_now_ms(); D->cancel_all(M); return NULL; }
typedef struct { const char *req; const char *path; int st; } runner;
static void *run_thread(void *a) { runner *r = (runner *)a; const char *paths[1] = { r->path }; char *res = NULL; r->st = run_req(r->req, paths, 1, NULL, &res, NULL); if (res) E->free_mem(res); return NULL; }

static void test_cancel(void) {
    char *cafe = fx("director-scene-cafe.json"), *req, *res, p[800]; const char *paths[1]; int st; volatile int flag; pthread_t th; double t_end;
    snprintf(p, sizeof p, "%s/cancelled.png", OUTDIR); paths[0] = p; remove(p);
    req = preview_req(cafe, "wide", 4096, 4096);
    flag = 1; res = NULL; st = run_req(req, paths, 1, &flag, &res, NULL);
    save_result("cancel_before_start", res);
    t_case("cancel.before_start", st == BBF_CANCELLED && res && strstr(res, "\"status\":\"BBF_CANCELLED\"") && bb3d_file_size(p) < 0, NULL);
    if (res) E->free_mem(res);
    {
        canceller c; c.flag = &flag; c.delay_ms = 60; flag = 0; res = NULL;
        pthread_create(&th, NULL, cancel_thread, &c);
        st = run_req(req, paths, 1, &flag, &res, NULL); t_end = t_now_ms();
        pthread_join(th, NULL);
        t_case("cancel.during_render_bounded", st == BBF_CANCELLED && bb3d_file_size(p) < 0 && t_end - c.set_at < 250, "latency %.1f ms (contract <= 250)", t_end - c.set_at);
        if (res) E->free_mem(res);
    }
    {
        call_all c; c.delay_ms = 60; res = NULL;
        pthread_create(&th, NULL, cancel_all_thread, &c);
        st = run_req(req, paths, 1, NULL, &res, NULL); t_end = t_now_ms();
        pthread_join(th, NULL);
        t_case("cancel.cancel_all_bounded", st == BBF_CANCELLED && bb3d_file_size(p) < 0 && t_end - c.set_at < 250, "latency %.1f ms", t_end - c.set_at);
        if (res) E->free_mem(res);
        { char *small = preview_req(cafe, "wide", 128, 128); res = NULL; st = run_req(small, paths, 1, NULL, &res, NULL); free(small); }   /* cancel_all affects only work in flight */
        t_case("cancel.cancel_all_not_sticky", st == BBF_OK, "next run status %s", dir_status_name(st));
        if (res) E->free_mem(res);
        remove(p);
    }
    free(req);
    {
        char *r2 = preview_req(cafe, "wide", 8192, 8192), *r3 = mut(r2, "\"deadline_ms\":null", "\"deadline_ms\":5"); res = NULL;
        st = run_req(r3, paths, 1, NULL, &res, NULL);
        save_result("deadline_timeout", res);
        t_case("deadline.timeout_reported", st == BBF_E_TIMEOUT && res && strstr(res, "BBF_E_TIMEOUT") && bb3d_file_size(p) < 0, NULL);
        if (res) E->free_mem(res); free(r2); free(r3);
    }
    {   /* two concurrent jobs (max_concurrent_jobs 2) + active_work accounting */
        runner a, b; pthread_t ta, tb; char pa[800], pb[800]; int peak = 0, i;
        char *r2 = preview_req(cafe, "wide", 1920, 1080);
        snprintf(pa, sizeof pa, "%s/conc_a.png", OUTDIR); snprintf(pb, sizeof pb, "%s/conc_b.png", OUTDIR);
        a.req = r2; a.path = pa; b.req = r2; b.path = pb;
        pthread_create(&ta, NULL, run_thread, &a); pthread_create(&tb, NULL, run_thread, &b);
        for (i = 0; i < 400; i++) { int aw = D->active_work(M); if (aw > peak) peak = aw; t_sleep_ms(2); }
        pthread_join(ta, NULL); pthread_join(tb, NULL);
        { char s1[65], s2[65]; bb3d_sha256_file(pa, s1); bb3d_sha256_file(pb, s2);
          t_case("concurrency.two_jobs", a.st == BBF_OK && b.st == BBF_OK && !strcmp(s1, s2) && peak >= 1 && D->active_work(M) == 0, "peak active_work %d", peak); }
        free(r2);
    }
    {   /* result memory + repeated cycles */
        double r0, r1; int i, ok = 1; char *r2 = req_for("validate_scene", cafe, NULL);
        for (i = 0; i < 20; i++) { res = NULL; run_req(r2, NULL, 0, NULL, &res, NULL); if (res) E->free_mem(res); }
        r0 = t_rss_mb();
        for (i = 0; i < 300; i++) { res = NULL; if (run_req(r2, NULL, 0, NULL, &res, NULL) != BBF_OK) ok = 0; if (res) E->free_mem(res); }
        r1 = t_rss_mb();
        t_case("memory.300_validate_cycles", ok && r1 - r0 < 4.0, "RSS %.1f -> %.1f MB", r0, r1);
        free(r2);
        r2 = preview_req(cafe, "close_product", 1280, 720);
        for (i = 0; i < 5; i++) { res = NULL; run_req(r2, paths, 1, NULL, &res, NULL); if (res) E->free_mem(res); }
        r0 = t_rss_mb();
        for (i = 0; i < 40; i++) { res = NULL; if (run_req(r2, paths, 1, NULL, &res, NULL) != BBF_OK) ok = 0; if (res) E->free_mem(res); }
        r1 = t_rss_mb();
        t_case("memory.40_render_cycles", ok && r1 - r0 < 16.0, "RSS %.1f -> %.1f MB", r0, r1);
        free(r2);
    }
    {   /* progress reporting monotonic */
        free(cafe); cafe = fx("director-scene-cafe.json");
    }
    free(cafe);
}

/* ------------------------------------------------------------------ PH05-M02 remediation regressions (F1 F3 F5 F6 F7 F11) */
static char g_host_pkgroot[900];
static const char *m02_host_path(int k) { return k == 2 ? g_host_pkgroot : ""; }   /* 2 = BBF_ROOT_PACKAGES */
static void m02_host_log(int l, const char *id, const char *m) { (void)l; (void)id; (void)m; }
static void m02_host(bbf_host_api *h) { memset(h, 0, sizeof *h); h->abi = BBF_MODULE_ABI; h->size = (uint32_t)sizeof *h; h->core_api = BBF_CORE_API_VERSION; h->log = m02_host_log; h->path = m02_host_path; }
/* <store>/<id>/<dirver>/{manifest.json (names id@manver), manifest.sig?, payload/<pack>} like bbf_pkg's committed install */
static void m02_store_version(const char *store, const char *id, const char *dirver, const char *manver, int with_sig) {
    char d[1200], p[1300], m[400], src[900];
    snprintf(src, sizeof src, "%s/%s/%s", PACKS, id, DIR_TEST_PACK_VER);
    snprintf(d, sizeof d, "%s/%s/%s", store, id, dirver);
    snprintf(p, sizeof p, "%s/payload", d); t_copy_tree(src, p);
    snprintf(m, sizeof m, "{\"schema\":1,\"id\":\"%s\",\"version\":\"%s\"}\n", id, manver);
    snprintf(p, sizeof p, "%s/manifest.json", d); t_write(p, m);
    if (with_sig) { snprintf(p, sizeof p, "%s/manifest.sig", d); t_write(p, "{\"alg\":\"ed25519\",\"key_id\":\"test-director-ci\",\"sig\":\"00\"}\n"); }
}
static char *m02_pinned_scene(void) {
    char *cafe = canon_cafe(), *s2, *s3, mat[65], ast[65], dir[800], pins[600];
    snprintf(dir, sizeof dir, "%s/bb.materials.core/%s", PACKS, DIR_TEST_PACK_VER); dir_pack_identity(dir, mat);
    snprintf(dir, sizeof dir, "%s/bb.assets.interior/%s", PACKS, DIR_TEST_PACK_VER); dir_pack_identity(dir, ast);
    snprintf(pins, sizeof pins, "[{\"package_id\":\"bb.materials.core\",\"version\":\"%s\",\"sha256\":\"%s\"},{\"package_id\":\"bb.assets.interior\",\"version\":\"%s\",\"sha256\":\"%s\"}]",
             DIR_TEST_PACK_VER, mat, DIR_TEST_PACK_VER, ast);
    s2 = with_pins(cafe, pins); s3 = mut(s2, "\"asset\":\"product_box\"", "\"asset\":\"sofa_two_seat\""); free(s2); free(cafe);
    return s3;
}
/* fresh instance (host may be NULL) renders the pinned scene; returns status, result message flags and output hash */
static int m02_render(const bbf_host_api *host, const char *pkgdir, const char *extra_root, const char *scene, const char *out, int *placeholder, char hex[65]) {
    bbf_module_inst *m = NULL; const bbf_engine_v1 *t; char err[300], *req, *res = NULL, part[1300]; const char *paths[1]; int st;
    hex[0] = 0; *placeholder = -1;
    if (D->create(host, pkgdir, &m, err, sizeof err) != BBF_OK) return -100;
    if (extra_root) dir_engine_add_pack_root(m, extra_root);
    t = (const bbf_engine_v1 *)D->query(m, "director@1");
    req = preview_req(scene, "wide", 640, 360); paths[0] = out;
    st = t->run(m, req, paths, 1, NULL, &res, err, sizeof err);
    if (res) { *placeholder = strstr(res, "placeholder") != NULL; t->free_mem(res); }
    if (st == BBF_OK) bb3d_sha256_file(out, hex);
    snprintf(part, sizeof part, "%s.part", out);
    if (t_exists(part)) st = -200;
    if (D->active_work(m) != 0) st = -300;
    D->destroy(m); free(req);
    return st;
}
typedef struct { const char *req; const char *path; int st; char *res; } holder;
static void *hold_thread(void *a) { holder *h = (holder *)a; const char *paths[1] = { h->path }; h->res = NULL; h->st = run_req(h->req, paths, 1, NULL, &h->res, NULL); return NULL; }

static void test_m02(void) {
    char *scene = m02_pinned_scene(), ref[65], hex[65], p[1300], store[1100], pkgdir[1300], base[1100]; int st, ph; bbf_host_api host;
    /* reference: development layout (engines/director/packs) */
    snprintf(p, sizeof p, "%s/m02_ref.png", OUTDIR);
    st = m02_render(NULL, "", PACKS, scene, p, &ph, ref);
    t_case("m02.reference_dev_layout_render", st == BBF_OK && ph == 0, "st %d placeholder %d", st, ph);

    /* F3: real bbf_pkg store layout, engine package_dir = <store>/bb.director/<v>/payload (as the Core host passes it) */
    snprintf(base, sizeof base, "%s/m02 pm root/packages", OUTDIR); snprintf(store, sizeof store, "%s/store", base);
    m02_store_version(store, "bb.materials.core", DIR_TEST_PACK_VER, DIR_TEST_PACK_VER, 1);
    m02_store_version(store, "bb.assets.interior", DIR_TEST_PACK_VER, DIR_TEST_PACK_VER, 1);
    snprintf(pkgdir, sizeof pkgdir, "%s/bb.director/0.5.1/payload", store);
    snprintf(p, sizeof p, "%s/m02_store.png", OUTDIR);
    st = m02_render(NULL, pkgdir, NULL, scene, p, &ph, hex);
    /* PH05-M-ADOPT01 (CR-002 R-6/T5, OD-10): the F3 interim store scan is REMOVED. A pre-1.5 (legacy) host table no longer
     * finds packs in the package store by layout; products resolve packs only through host asset leases (dir_host). */
    t_case("adopt.f3_store_scan_removed_legacy_host", st == BBF_OK && ph == 1, "st %d placeholder %d (store layout not indexed)", st, ph);
    {   char pd2[1400]; snprintf(pd2, sizeof pd2, "%s\\", pkgdir);   /* trailing separator, Windows style */
        snprintf(p, sizeof p, "%s/m02_store_sep.png", OUTDIR); st = m02_render(NULL, pd2, NULL, scene, p, &ph, hex);
        t_case("adopt.f3_store_scan_removed_trailing_separator", st == BBF_OK && ph == 1, "st %d placeholder %d", st, ph); }
    snprintf(g_host_pkgroot, sizeof g_host_pkgroot, "%s", base); m02_host(&host);
    snprintf(p, sizeof p, "%s/m02_hostroot.png", OUTDIR);
    st = m02_render(&host, "", NULL, scene, p, &ph, hex);
    /* a native contract 1.5.0 host table without services (old trust gate): pinned packs are UNAVAILABLE, never searched
     * through path(BBF_ROOT_PACKAGES) */
    t_case("adopt.v15_host_without_services_pinned_unavailable", st == BBF_E_UNAVAILABLE && !t_exists(p), "host size %u services NULL: st %d", (unsigned)host.size, st);
    {   /* never substituted: an unsigned (uncommitted) store version, or one whose committed manifest names another
         * version, is not indexed; a pin for a version that is not in the store is never served by another one */
        char s2[1100], pd2[1300];
        snprintf(s2, sizeof s2, "%s/m02 unsigned/store", OUTDIR);
        m02_store_version(s2, "bb.materials.core", DIR_TEST_PACK_VER, DIR_TEST_PACK_VER, 1);
        m02_store_version(s2, "bb.assets.interior", DIR_TEST_PACK_VER, DIR_TEST_PACK_VER, 0);
        snprintf(pd2, sizeof pd2, "%s/bb.director/0.5.1/payload", s2); snprintf(p, sizeof p, "%s/m02_unsigned.png", OUTDIR);
        st = m02_render(NULL, pd2, NULL, scene, p, &ph, hex);
        t_case("m02.f3_store_version_without_committed_manifest_ignored", st == BBF_OK && ph == 1, "st %d placeholder %d", st, ph);
        snprintf(s2, sizeof s2, "%s/m02 mismatch/store", OUTDIR);
        m02_store_version(s2, "bb.materials.core", DIR_TEST_PACK_VER, DIR_TEST_PACK_VER, 1);
        m02_store_version(s2, "bb.assets.interior", DIR_TEST_PACK_VER, "9.9.9", 1);
        snprintf(pd2, sizeof pd2, "%s/bb.director/0.5.1/payload", s2); snprintf(p, sizeof p, "%s/m02_mismatch.png", OUTDIR);
        st = m02_render(NULL, pd2, NULL, scene, p, &ph, hex);
        t_case("m02.f3_store_manifest_identity_mismatch_ignored", st == BBF_OK && ph == 1, "st %d placeholder %d", st, ph);
        {   char *other = mut(scene, "\"package_id\":\"bb.assets.interior\",\"version\":\"" DIR_TEST_PACK_VER "\"", "\"package_id\":\"bb.assets.interior\",\"version\":\"1.0.0\"");
            snprintf(p, sizeof p, "%s/m02_otherver.png", OUTDIR);
            st = m02_render(NULL, pkgdir, NULL, other, p, &ph, hex);
            t_case("m02.f3_store_other_version_not_substituted", st == BBF_OK && ph == 1, "pin 1.0.0, store has %s: st %d placeholder %d", DIR_TEST_PACK_VER, st, ph); free(other); }
        snprintf(p, sizeof p, "%s/m02_notstore.png", OUTDIR);   /* package_dir not in the store shape and no host: nothing found */
        { char pd3[1300]; snprintf(pd3, sizeof pd3, "%s/bb.director/0.5.1/payload", base); st = m02_render(NULL, pd3, NULL, scene, p, &ph, hex); }
        t_case("m02.f3_no_store_shape_no_inference", st == BBF_OK && ph == 1, "st %d placeholder %d", st, ph);
    }

    /* F1 U001/U002: identical content under ASCII and Persian / mixed-Unicode directory and file names (packages root,
     * engine package_dir and output) */
    {   static const char *const names[] = { "u001 ascii", "u002 \xD9\xBE\xD9\x88\xD8\xB4\xD9\x87", "u003 \xD9\xBE\xD9\x88\xD8\xB4\xD9\x87\xE2\x80\x8C\xD9\x87\xD8\xA7 mixed \xC3\xBC\xC3\xB1\xC3\xAF \xE2\x9C\x93 \xE6\x96\x87" };
        static const char *const files[] = { "out.png", "\xD8\xAE\xD8\xB1\xD9\x88\xD8\xAC\xDB\x8C.png", "\xD8\xB5\xD8\xAD\xD9\x86\xD9\x87-\xC3\xBC-\xE2\x9C\x93.png" };
        int i;
        for (i = 0; i < 3; i++) {
            char root[1100], st2[1200], pd[1400], tag[64], src[900], dst[1400];
            /* PH05-M-ADOPT01: legacy development layout <root>/packages/<id>/<version>/ under the Unicode root (the store
             * scan is removed; the installed-store Unicode case runs through the real package manager + host in dir_host) */
            snprintf(root, sizeof root, "%s/%s", OUTDIR, names[i]); snprintf(st2, sizeof st2, "%s/packages", root);
            snprintf(src, sizeof src, "%s/bb.materials.core/%s", PACKS, DIR_TEST_PACK_VER); snprintf(dst, sizeof dst, "%s/bb.materials.core/%s", st2, DIR_TEST_PACK_VER); t_copy_tree(src, dst);
            snprintf(src, sizeof src, "%s/bb.assets.interior/%s", PACKS, DIR_TEST_PACK_VER); snprintf(dst, sizeof dst, "%s/bb.assets.interior/%s", st2, DIR_TEST_PACK_VER); t_copy_tree(src, dst);
            snprintf(pd, sizeof pd, "%s/bb.director/0.6.0", st2); bb3d_mkdirs(pd);
            snprintf(p, sizeof p, "%s/%s", root, files[i]); bb3d_remove(p);
            st = m02_render(NULL, pd, NULL, scene, p, &ph, hex);
            snprintf(tag, sizeof tag, "m02.f1_u00%d_%s", i + 1, i == 0 ? "ascii_control" : i == 1 ? "persian_dir_and_file" : "mixed_unicode_dir_and_file");
            t_case(tag, st == BBF_OK && ph == 0 && !strcmp(hex, ref) && bb3d_file_size(p) > 0, "st %d placeholder %d, output %s reference (%s)", st, ph, strcmp(hex, ref) ? "differs from" : "byte-identical to", p);
        }
        {   /* invalid UTF-8 path is refused like an unwritable path (BBF_E_IO), never written under a mangled name */
            char bad[1200]; snprintf(bad, sizeof bad, "%s/bad\xC3(\xFF.png", OUTDIR);
            snprintf(p, sizeof p, "%s/u002 \xD9\xBE\xD9\x88\xD8\xB4\xD9\x87/packages/bb.director/0.6.0", OUTDIR);
            st = m02_render(NULL, p, NULL, scene, bad, &ph, hex);
#if defined(_WIN32)
            t_case("m02.f1_invalid_utf8_path_refused", st == BBF_E_IO, "st %d", st);
#else
            t_case("m02.f1_invalid_utf8_path_refused", 1, "POSIX: byte paths, not applicable (st %d)", st);
#endif
        }
    }

    /* F5 D010: active_work counts result buffers still held by the host */
    {   char *man = NULL, *res = NULL, *res2 = NULL, *req; const char *paths[1]; volatile int flag = 1; int aw0 = D->active_work(M), aw1, aw2, aw3, aw4;
        E->describe(M, &man); aw1 = D->active_work(M);
        req = req_for("validate_scene", scene, NULL); run_req(req, NULL, 0, NULL, &res, NULL); aw2 = D->active_work(M); free(req);
        snprintf(p, sizeof p, "%s/m02_cancel.png", OUTDIR); paths[0] = p;
        req = preview_req(scene, "wide", 640, 360); st = run_req(req, paths, 1, &flag, &res2, NULL); aw3 = D->active_work(M); free(req);
        E->free_mem(man); E->free_mem(res); E->free_mem(res2); E->free_mem(NULL); aw4 = D->active_work(M);
        t_case("m02.f5_d010_active_work_counts_retained_buffers", aw0 == 0 && aw1 == 1 && aw2 == 2 && aw3 == 3 && st == BBF_CANCELLED && aw4 == 0,
               "idle %d, +manifest %d, +result %d, +cancelled result %d, after free_mem %d", aw0, aw1, aw2, aw3, aw4);
        {   bbf_mod_resources rr; char *r3 = NULL; E->describe(M, &r3); D->resources(M, &rr);
            t_case("m02.f5_resources_open_handles_include_buffers", rr.open_handles == 1 && rr.worker_threads == 0, "open_handles %d", rr.open_handles);
            E->free_mem(r3); }
        {   /* concurrency: two calls finish, results held -> 2; a host following the contract would not destroy/unload */
            holder a, b; pthread_t ta, tb; char pa[1300], pb[1300]; char *r2 = preview_req(scene, "wide", 320, 180); int held, after;
            snprintf(pa, sizeof pa, "%s/m02_ca.png", OUTDIR); snprintf(pb, sizeof pb, "%s/m02_cb.png", OUTDIR);
            a.req = r2; a.path = pa; b.req = r2; b.path = pb;
            pthread_create(&ta, NULL, hold_thread, &a); pthread_create(&tb, NULL, hold_thread, &b);
            pthread_join(ta, NULL); pthread_join(tb, NULL);
            held = D->active_work(M); E->free_mem(a.res); after = D->active_work(M); E->free_mem(b.res);
            t_case("m02.f5_concurrent_results_retained", a.st == BBF_OK && b.st == BBF_OK && held == 2 && after == 1 && D->active_work(M) == 0, "held %d, after one free %d", held, after);
            free(r2); }
        {   /* buffers are module-wide: a second instance's outstanding buffer keeps the DLL busy for every instance */
            bbf_module_inst *m2 = NULL; char err[200], *mm = NULL; const bbf_engine_v1 *t2; int a1, a2;
            D->create(NULL, "", &m2, err, sizeof err); t2 = (const bbf_engine_v1 *)D->query(m2, "director@1");
            t2->describe(m2, &mm); a1 = D->active_work(M); a2 = D->active_work(m2); t2->free_mem(mm);
            t_case("m02.f5_module_wide_buffer_accounting", a1 == 1 && a2 == 1 && D->active_work(M) == 0 && D->active_work(m2) == 0, "instance A %d, instance B %d", a1, a2);
            D->destroy(m2); }
    }

    /* F6 D037/X01: nil UUID request_id -> BBF_E_FORMAT, no result; nil output handle -> E_FORMAT result (valid envelope) */
    {   char *req = req_for("validate_scene", scene, NULL), *bad = mut(req, "11111111-2222-4333-8444-555555555555", "00000000-0000-0000-0000-000000000000"), *res = (char *)1, err[300];
        st = E->run(M, bad, NULL, 0, NULL, &res, err, sizeof err);
        t_case("m02.f6_d037_nil_request_id_refused_no_result", st == BBF_E_FORMAT && res == NULL && D->active_work(M) == 0, "st %s, result %s", dir_status_name(st), res ? "present" : "none");
        free(bad); free(req);
        req = preview_req(scene, "wide", 64, 64); bad = mut(req, "8d9e0f1a-2b3c-4d8e-8f9a-0b1c2d3e4f61", "00000000-0000-0000-0000-000000000000"); res = NULL;
        { const char *paths[1]; snprintf(p, sizeof p, "%s/m02_nilhandle.png", OUTDIR); paths[0] = p; bb3d_remove(p); st = run_req(bad, paths, 1, NULL, &res, NULL); }
        save_result("m02_nil_output_handle", res);
        t_case("m02.f6_nil_output_handle_refused", st == BBF_E_FORMAT && res && strstr(res, "\"output\":null") && strstr(res, "11111111-2222-4333-8444-555555555555") && !t_exists(p), NULL);
        if (res) E->free_mem(res); free(bad); free(req);
        req = req_for("validate_scene", scene, NULL); bad = mut(req, "11111111-2222-4333-8444-555555555555", "00000000-0000-0000-0000-000000000001"); res = NULL;
        st = run_req(bad, NULL, 0, NULL, &res, NULL);
        save_result("m02_near_nil_request_id", res);
        t_case("m02.f6_valid_uuid_still_accepted", st == BBF_OK && res && strstr(res, "00000000-0000-0000-0000-000000000001"), NULL);
        if (res) E->free_mem(res); free(bad); free(req);
    }

    /* F7 C020-C022: deadline_ms enforced inside a long render (4096^2), no output, no .part, no retained work */
    {   static const int dl[] = { 1, 100, 400 }; int i; char *base_req = preview_req(scene, "wide", 4096, 4096);
        for (i = 0; i < 3; i++) {
            char rep[64], tag[64], part[1400], *req, *res = NULL; const char *paths[1]; double t0, el;
            snprintf(rep, sizeof rep, "\"deadline_ms\":%d", dl[i]); req = mut(base_req, "\"deadline_ms\":null", rep);
            snprintf(p, sizeof p, "%s/m02_deadline_%d.png", OUTDIR, dl[i]); snprintf(part, sizeof part, "%s.part", p); paths[0] = p; bb3d_remove(p);
            t0 = t_now_ms(); st = run_req(req, paths, 1, NULL, &res, NULL); el = t_now_ms() - t0;
            snprintf(tag, sizeof tag, "m02.f7_c02%d_deadline_%d_ms", i, dl[i]); save_result(tag + 4, res);
            t_case(tag, st == BBF_E_TIMEOUT && res && strstr(res, "\"output\":null") && !t_exists(p) && !t_exists(part) && el <= dl[i] + 250.0,
                   "status %s after %.0f ms (deadline %d ms, bound deadline + 250 ms)", dir_status_name(st), el, dl[i]);
            if (res) E->free_mem(res); free(req);
        }
        t_case("m02.f7_no_retained_work_after_timeouts", D->active_work(M) == 0, NULL);
        {   char *req = mut(base_req, "\"deadline_ms\":null", "\"deadline_ms\":86400000"), *res = NULL; const char *paths[1]; char *small = mut(req, "\"width\":4096,\"height\":4096", "\"width\":320,\"height\":180");
            snprintf(p, sizeof p, "%s/m02_deadline_generous.png", OUTDIR); paths[0] = p;
            st = run_req(small, paths, 1, NULL, &res, NULL);
            t_case("m02.f7_generous_deadline_completes", st == BBF_OK && bb3d_file_size(p) > 0, NULL);
            if (res) E->free_mem(res); free(req); free(small); }
        free(base_req);
    }

    /* F11: host table {abi,size} is checked; NULL host (no services) stays accepted */
    {   bbf_module_inst *m = (bbf_module_inst *)1; char err[300]; bbf_host_api h; int a, b, c;
        m02_host(&h); h.abi = 2; a = D->create(&h, "", &m, err, sizeof err);
        t_case("m02.f11_host_abi2_refused", a == BBF_E_INCOMPATIBLE && m == NULL, "%s", err);
        m02_host(&h); h.size = 8; m = (bbf_module_inst *)1; b = D->create(&h, "", &m, err, sizeof err);
        t_case("m02.f11_host_short_table_refused", b == BBF_E_INCOMPATIBLE && m == NULL, "%s", err);
        m02_host(&h); m = NULL; c = D->create(&h, "", &m, err, sizeof err);
        t_case("m02.f11_host_abi1_accepted", c == BBF_OK && m != NULL, NULL); if (m) D->destroy(m);
        m = NULL; c = D->create(NULL, "", &m, err, sizeof err);
        t_case("m02.f11_null_host_accepted_no_services", c == BBF_OK && m != NULL, NULL); if (m) D->destroy(m);
    }
    free(scene);
}

static double g_last_frac = -1; static int g_prog_ok = 1, g_prog_n;
static void on_prog(void *u, double f, const char *stage) { (void)u; (void)stage; if (f < g_last_frac) g_prog_ok = 0; g_last_frac = f; g_prog_n++; }
static void test_progress(void) {
    char *cafe = fx("director-scene-cafe.json"), *req = preview_req(cafe, "wide", 640, 360), *res = NULL, p[800], e[300]; const char *paths[1]; bbf_progress pg; volatile int c = 0; int st;
    snprintf(p, sizeof p, "%s/progress.png", OUTDIR); paths[0] = p;
    pg.user = NULL; pg.report = on_prog; pg.cancel = &c;
    st = E->run(M, req, paths, 1, &pg, &res, e, sizeof e);
    t_case("progress.monotonic", st == BBF_OK && g_prog_ok && g_prog_n >= 4 && g_last_frac == 1.0, "%d reports", g_prog_n);
    if (res) E->free_mem(res); free(req); free(cafe);
}

/* PH05-M02 R2: the refused GPU-open paths (no backend installed = the CPU-only product path, a missing file, a DLL without the
 * backend symbol) must release every resource. Run 48365714262's cpu control showed +497 handles over 500 refused opens
 * (dir_gpu_open freed the handle object without destroying its winpthreads mutex). Bounded: 3 x 300 refused opens, the
 * OS handle count (Windows) / committed private bytes must not grow. Linux reports the private-bytes part only. */
static long handle_count(void) {
#if defined(_WIN32)
    DWORD n = 0; GetProcessHandleCount(GetCurrentProcess(), &n); return (long)n;
#else
    return 0;
#endif
}
/* attribution of the R2 finding: the ownership pattern of the pre-fix refused-open path (initialise a pthread mutex, free
 * its storage without pthread_mutex_destroy) reproduced in isolation, and the corrected pattern. On Windows/winpthreads the
 * first keeps one kernel handle per iteration; this is what the cpu control measured. Linux: no handles, reported only. */
static void test_mutex_ownership_attribution(void) {
    long h0, h1, h2; int i;
    h0 = handle_count();
    for (i = 0; i < 300; i++) { pthread_mutex_t *m = (pthread_mutex_t *)calloc(1, sizeof *m); pthread_mutex_init(m, NULL); pthread_mutex_lock(m); pthread_mutex_unlock(m); free(m); }
    h1 = handle_count();
    for (i = 0; i < 300; i++) { pthread_mutex_t *m = (pthread_mutex_t *)calloc(1, sizeof *m); pthread_mutex_init(m, NULL); pthread_mutex_lock(m); pthread_mutex_unlock(m); pthread_mutex_destroy(m); free(m); }
    h2 = handle_count();
    printf("INFO attribution.mutex_init_free_without_destroy: handles %+ld over 300 (pre-fix pattern); with destroy %+ld over 300\n", h1 - h0, h2 - h1);
    if (t_log) fprintf(t_log, "INFO attribution.mutex_init_free_without_destroy: handles %+ld over 300 (pre-fix pattern); with destroy %+ld over 300\n", h1 - h0, h2 - h1);
    t_case("gpu.mutex_ownership_corrected_pattern_releases_handles", h2 - h1 <= 2, "destroy before free: %+ld handles over 300", h2 - h1);
}
static void test_gpu_refusal_resources(void) {
    const char *paths[3]; char missing[700]; const char *names[3] = {"none_installed", "missing_file", "dll_without_backend_symbol"}; int k, i;
    snprintf(missing, sizeof missing, "%s/no_such_gpu_backend.dll", OUTDIR);
    paths[0] = NULL; paths[1] = missing; paths[2] = DLL;
    for (k = 0; k < 3; k++) {
        char why[300]; long h0, h1; double p0, p1; int refused = 0;
        for (i = 0; i < 5; i++) { dir_gpu *g = dir_test_gpu_open_path(paths[k], NULL, 0, 64, 64, 2000, why, sizeof why); if (g) dir_gpu_close(g, 2000); }   /* warm-up */
        h0 = handle_count(); p0 = t_private_mb();
        for (i = 0; i < 300; i++) { dir_gpu *g = dir_test_gpu_open_path(paths[k], NULL, 0, 64, 64, 2000, why, sizeof why); if (g) dir_gpu_close(g, 2000); else refused++; }
        h1 = handle_count(); p1 = t_private_mb();
        { char tag[96]; snprintf(tag, sizeof tag, "gpu.refused_open_releases_resources.%s", names[k]);
          t_case(tag, refused == 300 && h1 - h0 <= 2 && p1 - p0 < 1.0 && dir_gpu_threads_alive() == 0,
                 "300 refused opens (%s): handles %ld -> %ld (%+ld), private %.2f -> %.2f MB, gpu threads %d", why, h0, h1, h1 - h0, p0, p1, dir_gpu_threads_alive()); }
    }
}

/* PH05-M-GPU01: the engine's runtime route (dir_gpu_rt.c) against scripted host services: identity checks that never
 * trust the DLL, status pass-through, exactly-once release on every refusal, and the module-ctx it presents. The real
 * host/package-manager path is dir_host_gpu (Windows CI). */
typedef struct { int st; const char *ver, *abi; int symbol_ok; int acquired, released, symbol_calls; void *ctx_seen; } fake_rt;
static fake_rt g_frt;
static int frt_acquire(void *ctx, const char *id, bbf_runtime_lease **out, bbf_runtime_info *info, bbf_error *err) {
    g_frt.ctx_seen = ctx;
    if (strcmp(id, "bb.director.gpu.r3d")) return BBF_E_ARG;
    if (g_frt.st != BBF_OK) { if (err) snprintf(err->message, sizeof err->message, "scripted refusal"); return g_frt.st; }
    *out = (bbf_runtime_lease *)&g_frt; g_frt.acquired++;
    info->runtime_id = id; info->version = g_frt.ver; info->manifest_sha256 = "0"; info->interface_abi = g_frt.abi;
    return BBF_OK;
}
static const bb3d_gpu_backend *frt_get_bad(void) { static bb3d_gpu_backend b; memset(&b, 0, sizeof b); b.api_version = 1; return &b; }
static void *frt_symbol(bbf_runtime_lease *l, const char *lib, const char *sym) {
    (void)l; g_frt.symbol_calls++;
    if (strcmp(lib, "bb3d_gpu_r3d.dll") || strcmp(sym, "bb3d_gpu_get_backend")) return NULL;
    return g_frt.symbol_ok ? (void *)frt_get_bad : NULL;
}
static void frt_release(bbf_runtime_lease *l) { if (l == (bbf_runtime_lease *)&g_frt) g_frt.released++; }
static int frt_asset_acq(void *c, const bbf_asset_ref *r, bbf_asset_lease **o, bbf_asset_info *i, bbf_error *e) { (void)c; (void)r; (void)o; (void)i; (void)e; return BBF_E_UNAVAILABLE; }
static int frt_fopen(bbf_asset_lease *l, const char *p, bbf_asset_file **o, bbf_asset_view *v, bbf_error *e) { (void)l; (void)p; (void)o; (void)v; (void)e; return BBF_E_UNAVAILABLE; }
static int frt_fread(bbf_asset_file *f, uint64_t off, void *d, size_t c, size_t *g, bbf_error *e) { (void)f; (void)off; (void)d; (void)c; (void)g; (void)e; return BBF_E_UNAVAILABLE; }
static void frt_fclose(bbf_asset_file *f) { (void)f; }
static int frt_inv(bbf_asset_lease *l, char **o, bbf_error *e) { (void)l; (void)o; (void)e; return BBF_E_UNAVAILABLE; }
static int frt_list(void *c, const char *k, char **o, bbf_error *e) { (void)c; (void)k; (void)o; (void)e; return BBF_E_UNAVAILABLE; }
static void frt_arel(bbf_asset_lease *l) { (void)l; }
static void frt_hfree(void *c, void *p) { (void)c; free(p); }
static void test_gpu_runtime_route(void) {
    static const bbf_host_services_v1 SVC = { 1, (uint32_t)sizeof(bbf_host_services_v1), frt_hfree, frt_asset_acq, frt_fopen, frt_fread, frt_fclose,
                                              frt_inv, frt_list, frt_acquire, frt_symbol, frt_arel, frt_release };
    dir_asset_src src; char why[400]; int st; dir_gpu *g; int ctx = 7;
    struct { const char *tag; int st; const char *ver, *abi; int symbol_ok; int want; int want_released; } C[] = {
        { "gpu_rt.not_installed_unavailable",        BBF_E_UNAVAILABLE, NULL, NULL, 0, BBF_E_UNAVAILABLE, 0 },
        { "gpu_rt.not_declared_forbidden",           BBF_E_FORBIDDEN,   NULL, NULL, 0, BBF_E_FORBIDDEN, 0 },
        { "gpu_rt.wrong_bound_version_dependency",   BBF_E_DEPENDENCY,  NULL, NULL, 0, BBF_E_DEPENDENCY, 0 },
        { "gpu_rt.tampered_verify",                  BBF_E_VERIFY,      NULL, NULL, 0, BBF_E_VERIFY, 0 },
        { "gpu_rt.closure_unsafe",                   BBF_E_UNSAFE,      NULL, NULL, 0, BBF_E_UNSAFE, 0 },
        { "gpu_rt.generation_ended_state",           BBF_E_STATE,       NULL, NULL, 0, BBF_E_STATE, 0 },
        { "gpu_rt.leased_other_version_refused",     BBF_OK, "0.7.1", "bb3d_gpu@2", 1, BBF_E_INCOMPATIBLE, 1 },
        { "gpu_rt.interface_abi_v1_refused",         BBF_OK, "0.7.0", "bb3d_gpu@1", 1, BBF_E_INCOMPATIBLE, 1 },
        { "gpu_rt.no_interface_refused",             BBF_OK, "0.7.0", NULL,         1, BBF_E_INCOMPATIBLE, 1 },
        { "gpu_rt.symbol_missing_refused",           BBF_OK, "0.7.0", "bb3d_gpu@2", 0, BBF_E_INCOMPATIBLE, 1 },
        { "gpu_rt.backend_api_v1_refused",           BBF_OK, "0.7.0", "bb3d_gpu@2", 1, BBF_E_INCOMPATIBLE, 1 },
    };
    size_t k;
    src.svc = &SVC; src.module_ctx = &ctx;
    for (k = 0; k < sizeof C / sizeof C[0]; k++) {
        memset(&g_frt, 0, sizeof g_frt); g_frt.st = C[k].st; g_frt.ver = C[k].ver; g_frt.abi = C[k].abi; g_frt.symbol_ok = C[k].symbol_ok;
        g = dir_gpu_open_runtime(&src, NULL, 0, 64, 64, 2000, &st, why, sizeof why);
        t_case(C[k].tag, !g && st == C[k].want && g_frt.released == C[k].want_released && g_frt.ctx_seen == (void *)&ctx && dir_gpu_runtime_leases_live() == 0 && dir_gpu_backends_held() == 0,
               "st %d released %d: %s", st, g_frt.released, why);
        if (g) dir_gpu_close(g, 2000);
    }
    g = dir_gpu_open_runtime(NULL, NULL, 0, 64, 64, 2000, &st, why, sizeof why);
    t_case("gpu_rt.no_services_unavailable", !g && st == BBF_E_UNAVAILABLE, "%s", why);
    t_case("gpu_rt.manifest_binds_exact_runtime_version", strstr(dir_engine_manifest_json(), "{\"package_id\":\"bb.director.gpu.r3d\",\"purpose\":\"runtime\",\"version\":\"" DIR_GPU_RUNTIME_VERSION "\"}") != NULL, NULL);
    t_case("gpu_rt.product_build_does_not_expose_director_view", D->query(M, "director_view@1") == NULL, NULL);
}

int main(int argc, char **argv) {
    char p[800], err[300];
    t_utf8_args(&argc, &argv);
    if (argc < 4) { fprintf(stderr, "usage: dir_tests <repo_root> <module_dll> <out_dir>\n"); return 2; }
    ROOT = argv[1]; DLL = argv[2]; OUTDIR = argv[3];
    snprintf(FX, sizeof FX, "%s/contracts/v1/fixtures/native", ROOT);
    snprintf(PACKS, sizeof PACKS, "%s/engines/director/packs", ROOT);
    bb3d_mkdirs(OUTDIR); snprintf(p, sizeof p, "%s/results", OUTDIR); bb3d_mkdirs(p);
    snprintf(p, sizeof p, "%s/dir_tests.txt", OUTDIR); t_open_log(p);
    D = bbf_module_entry(BBF_MODULE_ABI);
    if (!D || D->create(NULL, "", &M, err, sizeof err) != BBF_OK) { printf("create failed\n"); return 2; }
    E = (const bbf_engine_v1 *)D->query(M, "director@1");
    printf("director engine %s %s build=%s\n", D->id, D->version, dir_engine_build_info());
    test_abi();
    test_fixtures();
    test_scene_validation();
    test_roundtrip();
    test_preview();
    test_catalog();
    test_m6_untrusted();
    test_cancel();
    test_progress();
    test_m02();
    test_mutex_ownership_attribution();
    test_gpu_refusal_resources();
    test_gpu_runtime_route();
    test_dll_lifecycle();
    t_case("lifecycle.active_work_zero_before_destroy", D->active_work(M) == 0, NULL);
    D->destroy(M);
    return t_summary("dir_tests");
}
