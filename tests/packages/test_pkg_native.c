/* N-12: native package enablement obligations. Owner: D-PACKAGES.
 * Synthetic signed packages (test-time keys) and the EXISTING A-owned test module (tests/fixtures/test_module) only;
 * no engine implementation. Evidence classes: contract cross-check, static manifest matrix, install refusal, real
 * host load/unload through the real trust gate (src/app/bbf_pkg_gate.c, unchanged), descriptor/table checks proposed
 * for the host (CR-D2), dependency resolution and immutable bindings, single package-manager owner under contention. */
#include "pkg_fixture.h"
#include "bbf_check.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_interop.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_platform.h"
#include <stdlib.h>
#include <string.h>

/* PH03 A03 R3: the legacy bbf_pkg_native_entry refuses engine packages; these checks use the v1.4 entry point */
static uint32_t g_efl;
static fx_key g_native, g_data;
static char g_base[700];

/* ------------------------------------------------------------------ helpers */
static void base_manifest(pkg_manifest *m, const char *id, const char *ver, const char *const *caps, int ncaps) {
    int i;
    memset(m, 0, sizeof *m);
    bbf_strlcpy(m->id, id, sizeof m->id);
    bbf_strlcpy(m->version, ver, sizeof m->version);
    m->cls = BBF_PKG_NATIVE;
    m->module_abi = 1;
    m->core_api_min = m->core_api_max = 1;
    for (i = 0; i < ncaps; i++) bbf_strlcpy(m->caps[i], caps[i], sizeof m->caps[i]);
    m->ncaps = ncaps;
}
static int parse_str(const char *json, const pkg_manifest *m, bbf_error *e) {
    pkg_engine eng;
    return pkg_engine_parse(json, strlen(json), m, &eng, e);
}

static bbf_pkgmgr *open_pm(const char *root) {
    bbf_error e;
    bbf_pkgmgr *pm = fx_open(root, &e);
    if (!pm) { printf("open failed: %s\n", e.message); return NULL; }
    bbf_pkg_trust_add(pm, g_native.id, g_native.pub, "native", &e);
    bbf_pkg_trust_add(pm, g_data.id, g_data.pub, "data", &e);
    return pm;
}

/* a native package <id>@<ver> in repo with entry bin/<file> (bytes), capabilities caps_json, optional deps and an
 * engine manifest (NULL = none) */
static void native_pkg(const char *repo, const char *id, const char *ver, const char *file, const void *bytes, size_t n,
                       const char *caps_json, const char *deps_json, const char *engine) {
    char extra[1024], ename[300], sha[65];
    fx_entry f[2];
    snprintf(ename, sizeof ename, "bin/%s", file);
    f[0].name = ename; f[0].data = bytes; f[0].len = n;
    f[1].name = "engine.manifest.json"; f[1].data = engine; f[1].len = engine ? strlen(engine) : 0;
    snprintf(extra, sizeof extra, "\"module_abi\":1,\"entry\":\"%s\",\"capabilities\":%s,%s%s%s", ename, caps_json,
             deps_json ? "\"dependencies\":" : "", deps_json ? deps_json : "", deps_json ? "," : "");
    fx_package(repo, &g_native, id, ver, "native_module", extra, f, engine ? 2 : 1, sha);
}

/* ------------------------------------------------------------------ 1. contract cross-check */
static void t_contract(void) {
    char p[1200], *t;
    cJSON *root, *ops, *c;
    int n = 0;
    snprintf(p, sizeof p, "%s/contracts/v1/schemas/native/operations.v1.json", BB_SOURCE_DIR);
    t = fx_read(p, NULL);
    root = t ? cJSON_Parse(t) : NULL;   /* kept to be freed (LeakSanitizer, CR-002 I01 ASan job) */
    ops = root ? cJSON_GetObjectItemCaseSensitive(root, "x-operations") : NULL;
    CHECK(cJSON_IsObject(ops));
    cJSON_ArrayForEach(c, ops) {
        const cJSON *x, *fe = cJSON_GetObjectItemCaseSensitive(c, "features"), *op = cJSON_GetObjectItemCaseSensitive(c, "operations");
        int nf = 0, no = 0;
        n++;
        CHECK(pkg_cap_min_size(c->string) != 0);
        cJSON_ArrayForEach(x, fe) { nf++; CHECK(pkg_cap_has(c->string, 0, x->valuestring)); }
        cJSON_ArrayForEach(x, op) { no++; if (strcmp(c->string, "media@1")) CHECK(pkg_cap_has(c->string, 1, x->string)); }
        /* the reverse direction: no feature/operation outside the contract (D's table has at most 8 of each) */
        CHECK(!pkg_cap_has(c->string, 0, "not_a_feature") && !pkg_cap_has(c->string, 1, "not_an_op"));
        (void)nf; (void)no;
    }
    CHECK_EQ_INT(n, pkg_cap_approved_count());
    if (sizeof(void *) == 8) {   /* SPEC §9: x64 media@1 64, asr@1 40, the others 32 */
        CHECK_EQ_INT(pkg_cap_min_size("media@1"), 64);
        CHECK_EQ_INT(pkg_cap_min_size("asr@1"), 40);
        CHECK_EQ_INT(pkg_cap_min_size("subtitle@1"), 32);
        CHECK_EQ_INT(pkg_cap_min_size("render@1"), 32);
        CHECK_EQ_INT(pkg_cap_min_size("director@1"), 32);
        CHECK_EQ_INT(pkg_cap_min_size("director_view@1"), 64);   /* native 1.6.0 candidate: base 64, A1 minor 72 */
    }
    cJSON_Delete(root);
    free(t);
    {   /* the contract's own manifest fixtures */
        static const struct { const char *file, *id, *cap; int expect; } fx[] = {
            { "manifest-media.json", "bb.media", "media@1", BBF_OK }, { "manifest-asr.json", "bb.asr", "asr@1", BBF_OK },
            { "manifest-subtitle.json", "bb.subtitle", "subtitle@1", BBF_OK }, { "manifest-render.json", "bb.render", "render@1", BBF_OK },
            { "manifest-director.json", "bb.director", "director@1", BBF_OK },
            { "manifest-bad-capability-id.json", "bb.media", "media@1", BBF_E_FORMAT }, { "manifest-module-abi-2.json", NULL, NULL, BBF_E_INCOMPATIBLE },
        };
        size_t i;
        for (i = 0; i < sizeof fx / sizeof fx[0]; i++) {
            pkg_manifest m;
            bbf_error e;
            cJSON *j;
            const char *cap;
            int rc;
            snprintf(p, sizeof p, "%s/contracts/v1/fixtures/native/%s", BB_SOURCE_DIR, fx[i].file);
            t = fx_read(p, NULL);
            j = t ? cJSON_Parse(t) : NULL;
            CHECK(j != NULL);
            if (!j) { free(t); continue; }
            cap = fx[i].cap ? fx[i].cap : cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(j, "provides"), 0), "id")->valuestring;
            base_manifest(&m, fx[i].id ? fx[i].id : cJSON_GetObjectItemCaseSensitive(j, "module_id")->valuestring,
                          cJSON_GetObjectItemCaseSensitive(j, "version")->valuestring, &cap, 1);
            rc = parse_str(t, &m, &e);
            if (rc != fx[i].expect) printf("contract fixture %s: %s %s\n", fx[i].file, bbf_status_name(rc), e.message);
            CHECK_EQ_INT(rc, fx[i].expect);
            cJSON_Delete(j);
            free(t);
        }
    }
}

/* ------------------------------------------------------------------ 2. static manifest matrix */
static void t_matrix(void) {
    static const char *asr = "asr@1";
    static const struct { const char *provides, *requires, *patch_from, *patch_to; int expect; const char *what; } cases[] = {
        { "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":40,\"features\":[\"cancel\"],\"operations\":[\"transcribe\"]}]", "[\"media@1\"]", NULL, NULL, BBF_OK, "valid" },
        { "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":32,\"features\":[],\"operations\":[\"transcribe\"]}]", "[]", NULL, NULL, BBF_E_INCOMPATIBLE, "wrong table_min_size" },
        { "[{\"id\":\"asr@1\",\"table_abi\":2,\"table_min_size\":40,\"features\":[],\"operations\":[\"transcribe\"]}]", "[]", NULL, NULL, BBF_E_INCOMPATIBLE, "table_abi 2" },
        { "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":40,\"features\":[\"teleport\"],\"operations\":[\"transcribe\"]}]", "[]", NULL, NULL, BBF_E_UNTRUSTED, "feature outside vocabulary" },
        { "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":40,\"features\":[],\"operations\":[\"compose\"]}]", "[]", NULL, NULL, BBF_E_UNTRUSTED, "undeclared operation" },
        { "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":40,\"features\":[],\"operations\":[]}]", "[]", NULL, NULL, BBF_E_UNTRUSTED, "no operation" },
        { "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":40,\"features\":[],\"operations\":[\"transcribe\",\"transcribe\"]}]", "[]", NULL, NULL, BBF_E_FORMAT, "duplicate operation" },
        { "[{\"id\":\"ocr@1\",\"table_abi\":1,\"table_min_size\":32,\"features\":[],\"operations\":[\"run\"]}]", "[]", NULL, NULL, BBF_E_UNTRUSTED, "unapproved capability" },
        { "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":40,\"features\":[],\"operations\":[\"transcribe\"],\"x\":1}]", "[]", NULL, NULL, BBF_E_FORMAT, "unknown provides key" },
        { "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":40,\"features\":[],\"operations\":[\"transcribe\"]}]", "[\"asr@1\"]", NULL, NULL, BBF_E_FORMAT, "requires itself" },
        { "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":40,\"features\":[],\"operations\":[\"transcribe\"]}]", "[\"ocr@1\"]", NULL, NULL, BBF_E_UNTRUSTED, "requires unapproved" },
        { "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":40,\"features\":[],\"operations\":[\"transcribe\"]}]", "[]", "\"module_id\":\"bb.eng\"", "\"module_id\":\"bb.other\"", BBF_E_UNTRUSTED, "module id differs" },
        { "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":40,\"features\":[],\"operations\":[\"transcribe\"]}]", "[]", "\"version\":\"1.0.0\"", "\"version\":\"1.0.1\"", BBF_E_UNTRUSTED, "version differs" },
        { "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":40,\"features\":[],\"operations\":[\"transcribe\"]}]", "[]", "\"module_abi\":1", "\"module_abi\":2", BBF_E_INCOMPATIBLE, "module abi 2" },
        { "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":40,\"features\":[],\"operations\":[\"transcribe\"]}]", "[]", "\"max\":1}", "\"max\":2}", BBF_E_INCOMPATIBLE, "core range differs" },
        { "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":40,\"features\":[],\"operations\":[\"transcribe\"]}]", "[]", "blueberry.engine_manifest.v1", "blueberry.engine_manifest.v2", BBF_E_FORMAT, "schema" },
        { "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":40,\"features\":[],\"operations\":[\"transcribe\"]}]", "[]", "\"license\":\"MIT\"", "\"license\":\"MIT\",\"auto_update\":true", BBF_E_FORMAT, "unknown top-level key" },
        { "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":40,\"features\":[],\"operations\":[\"transcribe\"]}]", "[]", "\"max_concurrent_jobs\":1", "\"max_concurrent_jobs\":0", BBF_E_FORMAT, "threading" },
        { "[{\"id\":\"media@1\",\"table_abi\":1,\"table_min_size\":64,\"features\":[],\"operations\":[\"probe\"]}]", "[]", NULL, NULL, BBF_E_UNTRUSTED, "media operations must be empty" },
    };
    size_t i;
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char em[2048], patched[2300];
        pkg_manifest m;
        bbf_error e;
        const char *cap = strstr(cases[i].provides, "media@1") ? "media@1" : strstr(cases[i].provides, "ocr@1") ? "ocr@1" : asr;
        int rc;
        base_manifest(&m, "bb.eng", "1.0.0", &cap, 1);
        fx_engine_manifest(em, sizeof em, "bb.eng", "1.0.0", cases[i].provides, cases[i].requires);
        if (cases[i].patch_from) {
            char *at = strstr(em, cases[i].patch_from);
            CHECK(at != NULL);
            if (!at) continue;
            snprintf(patched, sizeof patched, "%.*s%s%s", (int)(at - em), em, cases[i].patch_to, at + strlen(cases[i].patch_from));
        } else bbf_strlcpy(patched, em, sizeof patched);
        rc = parse_str(patched, &m, &e);
        if (rc != cases[i].expect) printf("matrix '%s': %s (%s)\n", cases[i].what, bbf_status_name(rc), e.message);
        CHECK_EQ_INT(rc, cases[i].expect);
    }
    {   /* package capabilities must equal provides */
        char em[2048];
        pkg_manifest m;
        bbf_error e;
        const char *two[2] = { "asr@1", "render@1" };
        base_manifest(&m, "bb.eng", "1.0.0", two, 2);
        fx_engine_manifest(em, sizeof em, "bb.eng", "1.0.0", "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":40,\"features\":[],\"operations\":[\"transcribe\"]}]", "[]");
        CHECK(parse_str(em, &m, &e) == BBF_E_UNTRUSTED);
        CHECK(parse_str("[]", &m, &e) == BBF_E_FORMAT);
    }
}

/* ------------------------------------------------------------------ 3. install refusal */
static void t_install_refusal(void) {
    char root[800], repo[900], em[1024];
    bbf_pkgmgr *pm;
    bbf_error e;
    snprintf(root, sizeof root, "%s/refuse", g_base);
    snprintf(repo, sizeof repo, "%s/repo", root);
    bbf_mkdirs(repo);
    native_pkg(repo, "bb.noeng", "1.0.0", "m.dll", "MZ-dll", 6, "[\"echo@1\"]", NULL, NULL);
    fx_engine_manifest(em, sizeof em, "bb.badeng", "1.0.0", "[{\"id\":\"echo@1\",\"table_abi\":1,\"table_min_size\":16,\"features\":[],\"operations\":[\"echo\"]}]", "[]");
    native_pkg(repo, "bb.badeng", "1.0.0", "m.dll", "MZ-dll", 6, "[\"echo@1\"]", NULL, em);
    pm = open_pm(root);
    CHECK(pm != NULL);
    if (!pm) return;
    CHECK(bbf_pkg_import(pm, repo, "bb.noeng", "1.0.0", NULL, &e) == BBF_E_UNTRUSTED && strstr(e.message, "engine.manifest.json"));
    CHECK(bbf_pkg_import(pm, repo, "bb.badeng", "1.0.0", NULL, &e) == BBF_E_INCOMPATIBLE && strstr(e.message, "table_min_size"));
    CHECK(bbf_pkg_active(pm, "bb.noeng", NULL, 0, NULL, 0) == 0 && bbf_pkg_active(pm, "bb.badeng", NULL, 0, NULL, 0) == 0);
    bbf_pkg_close(pm);
}

/* ------------------------------------------------------------------ 3b. director_view@1 + A1 under ABI-06 (native 1.6.0 candidate)
 * BB-PRODUCT-ADMISSION02 C: the A1 interop minor (frame_info, 8 + 8 pointers) is the established media@1 shape.
 *  DV-01 manifest: table_min_size == BBF_DIRECTOR_VIEW_V1_MIN_SIZE, no feature            -> accepted (base)
 *  DV-02 manifest: table_min_size == BBF_DIRECTOR_VIEW_V1_INFO_SIZE + feature frame_info -> accepted (A1)
 *  DV-03 manifest: minor size without frame_info / frame_info at the base size           -> BBF_E_INCOMPATIBLE
 *  DV-04 manifest: operations on a struct table, feature outside the vocabulary, table_abi 2, director_view@1 without
 *        director@1 in the same module -> refused
 *  DV-05 table (ABI-06b): a table reaching frame_info while the signed manifest declares the base size is refused
 *        (the accepted bb.director 0.8.1 shape: size 72, manifest 64, no feature) -> BBF_E_INCOMPATIBLE
 *  DV-06 table: base table under a base manifest, A1 table under an A1 manifest -> BBF_OK; A1 manifest + base table
 *        (below the signed minimum) and a table below the base -> BBF_E_INCOMPATIBLE */
typedef struct dv_table { uint32_t abi, size; void (*fn[8])(void); } dv_table;
static void dv_nop(void) {}
static void t_director_view_a1(void) {
    static const char *const caps[] = { "director@1", "director_view@1" };
    static const char *const DIR = "{\"id\":\"director@1\",\"table_abi\":1,\"table_min_size\":32,\"features\":[\"preview\"],\"operations\":[\"validate_scene\"]}";
    char prov[1024], em[2048], root[800], repo[900];
    unsigned base = (unsigned)BBF_DIRECTOR_VIEW_V1_MIN_SIZE, a1 = (unsigned)BBF_DIRECTOR_VIEW_V1_INFO_SIZE;
    pkg_manifest m;
    bbf_pkgmgr *pm;
    bbf_error e;
    dv_table t;
    size_t k;
    struct { const char *dv; unsigned size; int want; const char *what; } V[] = {
        { "\"features\":[],\"operations\":[]", 0, BBF_OK, "DV-01 base" },
        { "\"features\":[\"frame_info\"],\"operations\":[]", 1, BBF_OK, "DV-02 A1" },
        { "\"features\":[],\"operations\":[]", 1, BBF_E_INCOMPATIBLE, "DV-03 minor size without frame_info" },
        { "\"features\":[\"frame_info\"],\"operations\":[]", 0, BBF_E_INCOMPATIBLE, "DV-03 frame_info at the base size" },
        { "\"features\":[],\"operations\":[\"render\"]", 0, BBF_E_UNTRUSTED, "DV-04 operations on a struct table" },
        { "\"features\":[\"gpu\"],\"operations\":[]", 0, BBF_E_UNTRUSTED, "DV-04 feature outside the vocabulary" },
    };
    CHECK_EQ_INT((int)pkg_cap_min_size("director_view@1"), (int)base);
    CHECK(pkg_cap_has("director_view@1", 0, BBF_DIRECTOR_VIEW_V1_FEATURE_FRAME_INFO) && !pkg_cap_has("director_view@1", 1, "render"));
    CHECK(a1 == base + (unsigned)sizeof(void (*)(void)));
    if (sizeof(void *) == 8) CHECK(base == 64 && a1 == 72);
    base_manifest(&m, "bb.director", "0.8.2", caps, 2);
    for (k = 0; k < sizeof V / sizeof V[0]; k++) {
        int rc;
        snprintf(prov, sizeof prov, "[%s,{\"id\":\"director_view@1\",\"table_abi\":1,\"table_min_size\":%u,%s}]", DIR, V[k].size ? a1 : base, V[k].dv);
        fx_engine_manifest(em, sizeof em, "bb.director", "0.8.2", prov, "[]");
        rc = parse_str(em, &m, &e);
        if (rc != V[k].want) printf("%s: %s %s\n", V[k].what, bbf_status_name(rc), e.message);
        CHECK_EQ_INT(rc, V[k].want);
    }
    snprintf(prov, sizeof prov, "[%s,{\"id\":\"director_view@1\",\"table_abi\":2,\"table_min_size\":%u,\"features\":[],\"operations\":[]}]", DIR, base);
    fx_engine_manifest(em, sizeof em, "bb.director", "0.8.2", prov, "[]");
    CHECK_EQ_INT(parse_str(em, &m, &e), BBF_E_INCOMPATIBLE);   /* DV-04 table_abi 2 */
    {   /* DV-04 director_view@1 without director@1 in the same module */
        static const char *const solo[] = { "director_view@1" };
        pkg_manifest ms;
        base_manifest(&ms, "bb.director", "0.8.2", solo, 1);
        snprintf(prov, sizeof prov, "[{\"id\":\"director_view@1\",\"table_abi\":1,\"table_min_size\":%u,\"features\":[],\"operations\":[]}]", base);
        fx_engine_manifest(em, sizeof em, "bb.director", "0.8.2", prov, "[]");
        CHECK_EQ_INT(parse_str(em, &ms, &e), BBF_E_UNTRUSTED);
    }
    /* DV-05/06: installed signed packages, synthetic tables (no engine binary is loaded) */
    snprintf(root, sizeof root, "%s/dview", g_base);
    snprintf(repo, sizeof repo, "%s/repo", root);
    bbf_mkdirs(repo);
    snprintf(prov, sizeof prov, "[%s,{\"id\":\"director_view@1\",\"table_abi\":1,\"table_min_size\":%u,\"features\":[],\"operations\":[]}]", DIR, base);
    fx_engine_manifest(em, sizeof em, "bb.test.dvbase", "1.0.0", prov, "[]");
    native_pkg(repo, "bb.test.dvbase", "1.0.0", "m.dll", "MZ-dv-base", 10, "[\"director@1\",\"director_view@1\"]", NULL, em);
    snprintf(prov, sizeof prov, "[%s,{\"id\":\"director_view@1\",\"table_abi\":1,\"table_min_size\":%u,\"features\":[\"frame_info\"],\"operations\":[]}]", DIR, a1);
    fx_engine_manifest(em, sizeof em, "bb.test.dva1", "1.0.0", prov, "[]");
    native_pkg(repo, "bb.test.dva1", "1.0.0", "m.dll", "MZ-dv-a1", 8, "[\"director@1\",\"director_view@1\"]", NULL, em);
    pm = open_pm(root);
    CHECK(pm != NULL);
    if (!pm) return;
    CHECK_EQ_INT(bbf_pkg_import(pm, repo, "bb.test.dvbase", "1.0.0", NULL, &e), BBF_OK);
    CHECK_EQ_INT(bbf_pkg_import(pm, repo, "bb.test.dva1", "1.0.0", NULL, &e), BBF_OK);
    memset(&t, 0, sizeof t);
    for (k = 0; k < 8; k++) t.fn[k] = dv_nop;
    t.abi = 1;
    t.size = base;
    CHECK_EQ_INT(bbf_pkg__check_cap_table(pm, "bb.test.dvbase", "director_view@1", &t, &e), BBF_OK);              /* DV-06 */
    t.size = a1;
    CHECK_EQ_INT(bbf_pkg__check_cap_table(pm, "bb.test.dvbase", "director_view@1", &t, &e), BBF_E_INCOMPATIBLE);  /* DV-05 (0.8.1 shape) */
    CHECK(strstr(e.message, "frame_info") != NULL);
    CHECK_EQ_INT(bbf_pkg__check_cap_table(pm, "bb.test.dva1", "director_view@1", &t, &e), BBF_OK);                /* DV-06 */
    t.size = base;
    CHECK_EQ_INT(bbf_pkg__check_cap_table(pm, "bb.test.dva1", "director_view@1", &t, &e), BBF_E_INCOMPATIBLE);    /* DV-06 below A1 */
    t.size = base - (uint32_t)sizeof(void (*)(void));
    CHECK_EQ_INT(bbf_pkg__check_cap_table(pm, "bb.test.dvbase", "director_view@1", &t, &e), BBF_E_INCOMPATIBLE);  /* DV-06 below base */
    t.size = base; t.abi = 2;
    CHECK_EQ_INT(bbf_pkg__check_cap_table(pm, "bb.test.dvbase", "director_view@1", &t, &e), BBF_E_INCOMPATIBLE);  /* table_abi 2 */
    bbf_pkg_close(pm);
    printf("director_view_a1=checked base=%u a1=%u\n", base, a1);
}

/* ------------------------------------------------------------------ 4. real host lifecycle with the test module */
static const char *const TEST_PROVIDES =
    "[{\"id\":\"echo@1\",\"table_abi\":1,\"table_min_size\":24,\"features\":[\"cancel\"],\"operations\":[\"echo\"]},"
    "{\"id\":\"bb.test.work@1\",\"table_abi\":1,\"table_min_size\":32,\"features\":[],\"operations\":[\"set_busy\",\"set_cooperative\",\"cancel_calls\"]}]";

typedef struct echo_v1 { uint32_t abi, size; char *(*echo)(bbf_module_inst *m, const char *s); void (*free_mem)(void *p); } echo_v1;
typedef const bbf_module_desc *(*variant_fn)(const char *name);

static void t_host_lifecycle(void) {
    char root[800], repo[900], em[2048], dll[1024], v[64], *bin;
    size_t n = 0;
    bbf_pkgmgr *pm;
    bbf_error e;
    bbf_jobs_config jc;
    bbf_jobs *js;
    bbf_host_config hc;
    bbf_trust_gate g;
    bbf_host *h;
    bbf_mod_info mi;
    bbf_module_inst *inst = NULL;
    const echo_v1 *ec;
    snprintf(root, sizeof root, "%s/host", g_base);
    snprintf(repo, sizeof repo, "%s/repo", root);
    bbf_mkdirs(repo);
    bin = fx_read(BB_TEST_MODULE_PATH, &n);
    CHECK(bin && n > 0);
    if (!bin) return;
    fx_engine_manifest(em, sizeof em, "bb.test.echo", "1.0.0", TEST_PROVIDES, "[]");
    native_pkg(repo, "bb.test.echo", "1.0.0", BB_TEST_MODULE_FILE, bin, n, "[\"echo@1\",\"bb.test.work@1\"]", NULL, em);
    fx_engine_manifest(em, sizeof em, "bb.test.echo", "1.0.1", TEST_PROVIDES, "[]");
    native_pkg(repo, "bb.test.echo", "1.0.1", BB_TEST_MODULE_FILE, bin, n, "[\"echo@1\",\"bb.test.work@1\"]", NULL, em);
    free(bin);
    pm = open_pm(root);
    CHECK(pm != NULL);
    if (!pm) return;
    CHECK(bbf_pkg_import(pm, repo, "bb.test.echo", "1.0.0", NULL, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 1;
    js = bbf_jobs_new(&jc, &e);
    CHECK(bbf_pkg_trust_gate(pm, &g, &e) == BBF_OK);   /* A's adapter, unchanged */
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1);
    hc.jobs = js; hc.trust = &g; hc.locale = "en";
    h = bbf_host_new(&hc, &e);
    CHECK(h != NULL);
    if (!h) { bbf_pkg_close(pm); return; }
    bbf_pkg_set_loaded_query(pm, (int (*)(void *, const char *))NULL, NULL);
    CHECK(bbf_host_declare(h, "bb.test.echo", "bb.test.echo", NULL) == BBF_OK);
    CHECK(bbf_host_load(h, "bb.test.echo", &e) == BBF_OK);
    if (e.code) printf("host load: %s\n", e.message);
    ec = (const echo_v1 *)bbf_host_require(h, "echo@1", &inst, &e);
    CHECK(ec && inst);
    if (ec) { char *s = ec->echo(inst, "n12"); CHECK(s && !strcmp(s, "echo:n12")); ec->free_mem(s); }
    /* CR-D2 checks the host must perform: descriptor and table against the signed binding */
    CHECK(bbf_pkg_native_entry_ex(pm, "bb.test.echo", dll, sizeof dll, &g_efl, &e) == BBF_OK);
    {
        void *lib = bbf_dl_open(dll, &e);
        variant_fn vf = NULL;
        void *sym = lib ? bbf_dl_sym(lib, "bb_test_module_variant") : NULL;
        CHECK(lib && sym);
        if (sym) memcpy(&vf, &sym, sizeof vf);
        if (vf) {
            CHECK(bbf_pkg__check_module_desc(pm, "bb.test.echo", vf("ok"), &e) == BBF_OK);
            CHECK(bbf_pkg__check_module_desc(pm, "bb.test.echo", vf("abi2"), &e) == BBF_E_INCOMPATIBLE);
            CHECK(bbf_pkg__check_module_desc(pm, "bb.test.echo", vf("core-future"), &e) == BBF_E_INCOMPATIBLE);
            CHECK(bbf_pkg__check_module_desc(pm, "bb.test.echo", vf("bad-version"), &e) == BBF_E_FORMAT);
            CHECK(bbf_pkg__check_module_desc(pm, "bb.test.echo", vf("no-destroy"), &e) == BBF_E_FORMAT);
        }
        if (lib) bbf_dl_close(lib);
    }
    {
        static const struct { uint32_t abi, size; void *a, *b; } small = { 1, 16, NULL, NULL };
        char *bj = bbf_pkg__native_binding_json(pm, "bb.test.echo", &e);
        CHECK(ec && bbf_pkg__check_cap_table(pm, "bb.test.echo", "echo@1", ec, &e) == BBF_OK);
        CHECK(bbf_pkg__check_cap_table(pm, "bb.test.echo", "echo@1", &small, &e) == BBF_E_INCOMPATIBLE);   /* below the declared minimum */
        CHECK(bbf_pkg__check_cap_table(pm, "bb.test.echo", "asr@1", ec, &e) == BBF_E_UNTRUSTED);          /* not declared */
        CHECK(bj && strstr(bj, "\"table_min_size\":24") && strstr(bj, "\"version\":\"1.0.0\""));
        bbf_free(bj);
    }
    CHECK(bbf_host_unload(h, "bb.test.echo", 2000, &e) == BBF_OK);
    /* immutable version binding: 1.0.1 carries the same binary whose descriptor says 1.0.0 */
    CHECK(bbf_pkg_import(pm, repo, "bb.test.echo", "1.0.1", NULL, &e) == BBF_OK);
    CHECK(bbf_pkg_active(pm, "bb.test.echo", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.0.1"));
    {
        void *lib;
        variant_fn vf = NULL;
        void *sym;
        CHECK(bbf_pkg_native_entry_ex(pm, "bb.test.echo", dll, sizeof dll, &g_efl, &e) == BBF_OK);
        lib = bbf_dl_open(dll, &e);
        sym = lib ? bbf_dl_sym(lib, "bb_test_module_variant") : NULL;
        if (sym) memcpy(&vf, &sym, sizeof vf);
        CHECK(vf && bbf_pkg__check_module_desc(pm, "bb.test.echo", vf("ok"), &e) == BBF_E_UNTRUSTED && strstr(e.message, "version"));
        if (lib) bbf_dl_close(lib);
    }
    CHECK(bbf_pkg_rollback(pm, "bb.test.echo", &e) == BBF_OK);
    CHECK(bbf_pkg_active(pm, "bb.test.echo", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.0.0"));
    CHECK(bbf_host_load(h, "bb.test.echo", &e) == BBF_OK);
    CHECK(bbf_host_unload(h, "bb.test.echo", 2000, &e) == BBF_OK);
    /* failure: tampered binary after unload -> gate refuses, version marked broken, host FAILED, nothing loaded */
    {
        char p[1200];
        CHECK(bbf_pkg_native_entry_ex(pm, "bb.test.echo", dll, sizeof dll, &g_efl, &e) == BBF_OK);
        bbf_strlcpy(p, dll, sizeof p);
        CHECK(fx_write(p, "MZ tampered", 11) == BBF_OK);
        CHECK(bbf_host_load(h, "bb.test.echo", &e) == BBF_E_VERIFY);
        BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
        CHECK(bbf_host_info_by_id(h, "bb.test.echo", &mi) == BBF_OK && mi.state == BBF_MOD_FAILED);
        CHECK(!bbf_host_is_loaded(h, "bb.test.echo"));
        CHECK(bbf_pkg_active(pm, "bb.test.echo", NULL, 0, NULL, 0) == 0);   /* broken: never active */
    }
    bbf_host_free(h);
    bbf_jobs_free(js);
    bbf_pkg_close(pm);
}

/* ------------------------------------------------------------------ 5. dependency resolution + immutable bindings */
static void t_dependencies(void) {
    char root[800], repo[900], em[2048], v[64], dll[1024];
    bbf_pkgmgr *pm;
    bbf_error e;
    static const char *MEDIA = "[{\"id\":\"media@1\",\"table_abi\":1,\"table_min_size\":64,\"features\":[\"probe\"],\"operations\":[]}]";
    static const char *ASR = "[{\"id\":\"asr@1\",\"table_abi\":1,\"table_min_size\":40,\"features\":[\"cancel\"],\"operations\":[\"transcribe\"]}]";
    static const char *DEP = "[{\"id\":\"bb.media.eng\",\"version\":\"^1.0.0\"}]";
    if (sizeof(void *) != 8) return;   /* the minimum sizes in these synthetic manifests are the x64 values */
    snprintf(root, sizeof root, "%s/deps", g_base);
    snprintf(repo, sizeof repo, "%s/repo", root);
    bbf_mkdirs(repo);
    fx_engine_manifest(em, sizeof em, "bb.media.eng", "1.0.0", MEDIA, "[]");
    native_pkg(repo, "bb.media.eng", "1.0.0", "media.dll", "MZ-media-1.0.0", 14, "[\"media@1\"]", NULL, em);
    fx_engine_manifest(em, sizeof em, "bb.media.eng", "1.1.0", MEDIA, "[]");
    native_pkg(repo, "bb.media.eng", "1.1.0", "media.dll", "MZ-media-1.1.0", 14, "[\"media@1\"]", NULL, em);
    fx_engine_manifest(em, sizeof em, "bb.asr.eng", "1.0.0", ASR, "[\"media@1\"]");
    native_pkg(repo, "bb.asr.eng", "1.0.0", "asr.dll", "MZ-asr", 6, "[\"asr@1\"]", DEP, em);
    fx_engine_manifest(em, sizeof em, "bb.asr.orphan", "1.0.0", ASR, "[\"render@1\"]");
    native_pkg(repo, "bb.asr.orphan", "1.0.0", "asr.dll", "MZ-asr", 6, "[\"asr@1\"]", DEP, em);
    pm = open_pm(root);
    CHECK(pm != NULL);
    if (!pm) return;
    CHECK(bbf_pkg_import(pm, repo, "bb.asr.eng", "1.0.0", NULL, &e) == BBF_E_DEPENDENCY);   /* dependency first */
    CHECK(bbf_pkg_import(pm, repo, "bb.media.eng", "1.0.0", NULL, &e) == BBF_OK);
    CHECK(bbf_pkg_import(pm, repo, "bb.asr.eng", "1.0.0", NULL, &e) == BBF_OK);
    CHECK(bbf_pkg_import(pm, repo, "bb.asr.orphan", "1.0.0", NULL, &e) == BBF_OK);
    CHECK(bbf_pkg_native_entry_ex(pm, "bb.asr.eng", dll, sizeof dll, &g_efl, &e) == BBF_OK);
    CHECK(bbf_pkg_native_entry_ex(pm, "bb.asr.orphan", dll, sizeof dll, &g_efl, &e) == BBF_E_DEPENDENCY && strstr(e.message, "render@1"));
    /* the dependency moves to 1.1.0: asr was verified against 1.0.0 -> refused until reinstalled/rolled back */
    CHECK(bbf_pkg_import(pm, repo, "bb.media.eng", "1.1.0", NULL, &e) == BBF_OK);
    CHECK(bbf_pkg_active(pm, "bb.media.eng", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.1.0"));
    CHECK(bbf_pkg_native_entry_ex(pm, "bb.asr.eng", dll, sizeof dll, &g_efl, &e) == BBF_E_DEPENDENCY && strstr(e.message, "immutable binding"));
    CHECK(bbf_pkg_active(pm, "bb.asr.eng", NULL, 0, NULL, 0) == 1);   /* still installed, not broken */
    CHECK(bbf_pkg_rollback(pm, "bb.media.eng", &e) == BBF_OK);
    CHECK(bbf_pkg_native_entry_ex(pm, "bb.asr.eng", dll, sizeof dll, &g_efl, &e) == BBF_OK);
    {
        char *bj = bbf_pkg__native_binding_json(pm, "bb.asr.eng", &e);
        CHECK(bj && strstr(bj, "\"requires\":[\"media@1\"]") && strstr(bj, "\"active\":\"1.0.0\""));
        /* BB-CORE-RA01 (RA-2): the signed threading declaration reaches the host through the verified binding */
        CHECK(bj && strstr(bj, "\"threading\":{\"max_concurrent_jobs\":1,\"uses_gpu\":false}"));
        bbf_free(bj);
    }
    bbf_pkg_close(pm);
}

/* ------------------------------------------------------------------ 6. single owner */
typedef struct hold_arg { bbf_pkgmgr *pm; volatile int release, held; } hold_arg;
static void hold_thread(void *p) { hold_arg *a = (hold_arg *)p; bbf_pkg__test_hold_owner(a->pm, &a->release, &a->held); }
typedef struct list_arg { bbf_pkgmgr *pm; volatile int done; int ok; } list_arg;
static void list_thread(void *p) {
    list_arg *a = (list_arg *)p;
    bbf_error e;
    char *s = bbf_pkg_list_json(a->pm, &e);
    a->ok = s != NULL;
    bbf_free(s);
    a->done = 1;
}
static void t_single_owner(void) {
    char root[800], dll[512], v[64];
    bbf_pkgmgr *pm;
    bbf_error e;
    bbf_trust_gate g;
    hold_arg ha;
    list_arg la;
    bbf_thread *th, *tl;
    int i;
    double t0;
    snprintf(root, sizeof root, "%s/owner", g_base);
    pm = open_pm(root);
    CHECK(pm != NULL);
    if (!pm) return;
    CHECK(bbf_thread_is_main() == 1);
    CHECK(bbf_pkg_trust_gate(pm, &g, &e) == BBF_OK);
    memset(&ha, 0, sizeof ha);
    ha.pm = pm;
    th = bbf_thread_start(hold_thread, &ha);
    CHECK(th != NULL);
    for (i = 0; i < 2000 && ha.held != 1; i++) bbf_sleep_ms(1);
    CHECK(ha.held == 1);   /* a host/UI job owns the package manager */
    t0 = bbf_now();
    CHECK(g.verify_native_entry(g.user, "bb.test.echo", dll, sizeof dll, &e) == BBF_E_BUSY && !dll[0]);   /* main never waits */
    CHECK(g.package_state(g.user, "bb.test.echo", v, sizeof v) == BBF_CAP_BUSY);   /* PH03 CR-D3 (A): busy, not "not installed" */
    CHECK(bbf_pkg_list_json(pm, &e) == NULL && e.code == BBF_E_BUSY);
    CHECK(bbf_now() - t0 < 1.0);
    memset(&la, 0, sizeof la);
    la.pm = pm;
    tl = bbf_thread_start(list_thread, &la);   /* another job waits its turn */
    bbf_sleep_ms(50);
    CHECK(la.done == 0);
    ha.release = 1;
    bbf_thread_join(th);
    for (i = 0; i < 4000 && !la.done; i++) bbf_sleep_ms(1);
    CHECK(la.done == 1 && la.ok == 1);
    bbf_thread_join(tl);
    {   /* uncontended main-thread calls work again; re-entrant internal calls are not blocked */
        char *s = bbf_pkg_list_json(pm, &e);
        CHECK(s != NULL);
        bbf_free(s);
        CHECK(g.verify_native_entry(g.user, "bb.absent", dll, sizeof dll, &e) == BBF_E_UNAVAILABLE);
    }
    {   /* close while a job waits: the waiter sees a retired handle, never freed memory */
        memset(&ha, 0, sizeof ha);
        ha.pm = pm;
        th = bbf_thread_start(hold_thread, &ha);
        for (i = 0; i < 2000 && ha.held != 1; i++) bbf_sleep_ms(1);
        memset(&la, 0, sizeof la);
        la.pm = pm;
        tl = bbf_thread_start(list_thread, &la);
        bbf_sleep_ms(30);
        ha.release = 1;
        bbf_pkg_close(pm);   /* waits for the holder (close may wait on any thread) */
        bbf_thread_join(th);
        bbf_thread_join(tl);
        CHECK(la.done == 1);   /* either it ran before close or saw a closed handle */
    }
}

int main(void) {
    bbf_error e;
    bbf_platform_init(&e);
    fx_key_make(&g_native, "test-native", 12);
    fx_key_make(&g_data, "test-data", 11);
    fx_root(g_base, sizeof g_base, "native");
    t_contract();
    t_matrix();
    t_install_refusal();
    t_director_view_a1();
    t_host_lifecycle();
    t_dependencies();
    t_single_owner();
    return CHECK_DONE("test_pkg_native");
}
