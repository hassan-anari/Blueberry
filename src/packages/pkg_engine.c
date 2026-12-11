/* N-12 (Phase 03): package-side native module activation. Owner: D-PACKAGES.
 *
 * A native-class package is loadable only when, in addition to the Phase 02 checks (signature by a native-permitted
 * key re-verified at activation, platform/core API/module ABI compatibility, entry binary hash against the signed
 * inventory, INDETERMINATE/broken refusal), its signed payload carries an engine manifest that matches the accepted
 * native contract (contracts/v1 SPEC §9, schemas/native/engine.v1.json EngineManifest, operations.v1.json):
 *   - file "engine.manifest.json" at the payload root, listed in the signed inventory, hash re-checked at activation;
 *   - schema "blueberry.engine_manifest.v1", no unknown keys; module_id == package id; version identical to the
 *     package version; module_abi == BBF_MODULE_ABI == the package manifest's module_abi; core_api equal to the
 *     package manifest's range (which must contain the running core API);
 *   - provides[]: only APPROVED capabilities (the five contract capabilities + director_view@1 in the 1.6.0 candidate; the test-trust library additionally
 *     knows the A-owned test module's capabilities, never the production library), table_abi equal to the approved
 *     table ABI, table_min_size EQUAL to the capability's minimum size on this target, features from the capability's
 *     vocabulary, operations a non-empty subset of the capability's operations (empty for media@1); the set of
 *     provided ids equals the package manifest's "capabilities";
 *   - requires[]: approved capabilities this module does not provide itself; at activation each must be provided by
 *     an ACTIVE, installed, verified package that is one of this package's declared dependencies;
 *   - every dependency is active, installed, not INDETERMINATE, satisfies its signed constraint and - immutable version
 *     binding - is the exact version recorded when this package was installed ("bound"); a dependency rolled back,
 *     updated or reinstalled at another version since then refuses activation (BBF_E_DEPENDENCY) instead of loading
 *     against a version it was never verified with.
 * The same validation runs at install (before the version enters the store) and at every activation. The two
 * descriptor/table checks (bbf_pkg__check_module_desc, bbf_pkg__check_cap_table) are what the host must call after
 * LoadLibrary (proposed trust-gate extension, CR_PROPOSALS.md CR-D2); they re-derive the binding from the signed
 * manifest, so no state survives between gate calls. */
#include "pkg_internal.h"
#include <string.h>

#define PTR ((uint32_t)sizeof(void (*)(void)))
typedef struct cap_def {
    const char *id;
    uint32_t table_abi, nfn;           /* min size = 8 (abi,size) + nfn function pointers (x64: 64 / 40 / 32) */
    const char *features[12];
    const char *ops[8];
    int ops_required;                  /* 1: operations must be a non-empty subset; 0: must be empty (struct table) */
    uint32_t nfn_minor;                /* 1.5.0 interop minor 1: alternative size (8 + nfn_minor pointers), 0 = none */
    const char *minor_feature;         /* the feature a table of the minor size must declare */
} cap_def;
/* contracts/v1/schemas/native/operations.v1.json x-operations + bbf_interop_v1.h *_MIN_SIZE; test_pkg_native checks
 * this table against those files, so a contract change without a matching change here fails CI */
static const cap_def APPROVED[] = {
    /* 1.5.0 (CR-002 I01): media@1 minor size 72 with feature reader_cancel; feature vocabulary additions
     * reader_cancel, pinned_model, semantic_rules, semantic_model, preview_warnings */
    { "media@1", 1, 7, { "probe", "decode_video", "decode_audio", "resample", "hw_decode", "reader_cancel" }, { "probe" }, 0, 8, "reader_cancel" },
    { "asr@1", 1, 4, { "word_timing_native", "confidence", "cancel", "progress", "gpu", "pinned_model" }, { "transcribe", "list_models" }, 1, 0, NULL },
    { "subtitle@1", 1, 3, { "bidi", "word_highlight", "ass_export", "preview", "cancel", "progress", "semantic_rules", "semantic_model", "preview_warnings" },
      { "compose", "render_preview", "import_srt", "export_srt", "export_ass", "export_vtt" }, 1, 0, NULL },
    { "render@1", 1, 3, { "h264", "hevc", "hw_encode", "burn_subtitles", "cancel", "progress" }, { "export" }, 1, 0, NULL },
    { "director@1", 1, 3, { "preview", "shot_list", "gpu", "cancel", "progress", "preview_warnings" }, { "validate_scene", "render_preview", "export_shot_list" }, 1, 0, NULL },
    /* native 1.6.0 ADMISSION CANDIDATE (BB-PRODUCT-ADMISSION02): director_view@1 struct table (no operations), base 8 + 7
     * pointers, interop minor A1 8 + 8 pointers iff feature frame_info (ABI-06 as media@1). Replaces the PR #86
     * engineering ENG_CANDIDATES row / BBF_ENG_DIRECTOR_VIEW switch, which that branch deletes when it rebases here. */
    { "director_view@1", 1, 7, { "frame_info" }, { NULL }, 0, 8, "frame_info" },
};
#ifdef BBF_ENG_DIRECTOR_VIEW
/* PH05-DS-I01 ENGINEERING ADMISSION CANDIDATE (engines/director/studio/candidate/director_view_v1/, CONTRACT_DELTA §9): compiled only
 * into the isolated engineering configuration (-DBB_ENG_DIRECTOR_STUDIO=ON); never into the shared-baseline production
 * library, whose approved table above stays exactly the admitted 1.5.0 set. Struct table (no operations, no features),
 * table ABI 1, minimum size 8 + 7 function pointers. Becomes a row of APPROVED only when the contract owner admits it. */
static const cap_def ENG_CANDIDATES[] = {
    { "director_view@1", 1, 7, { NULL }, { NULL }, 0, 0, NULL },
};
#endif
#ifdef BBF_PKG_TEST_TRUST
/* TEST-ONLY vocabulary: the A-owned test module (tests/fixtures/test_module) - never in the production library
 * (test_pkg_f04_artifacts scans for these strings) */
static const cap_def TESTCAPS[] = {
    { "echo@1", 1, 2, { "cancel" }, { "echo" }, 1, 0, NULL },
    { "bb.test.work@1", 1, 3, { "cancel" }, { "set_busy", "set_cooperative", "cancel_calls" }, 1, 0, NULL },
    { "bb.test.interop@1", 1, 1, { "cancel" }, { "ctl" }, 1, 0, NULL },   /* CR-002 I01 engineering fixture */
};
#endif

static const cap_def *cap_find(const char *id) {
    size_t i;
    for (i = 0; i < sizeof APPROVED / sizeof APPROVED[0]; i++) if (!strcmp(APPROVED[i].id, id)) return &APPROVED[i];
#ifdef BBF_ENG_DIRECTOR_VIEW
    for (i = 0; i < sizeof ENG_CANDIDATES / sizeof ENG_CANDIDATES[0]; i++) if (!strcmp(ENG_CANDIDATES[i].id, id)) return &ENG_CANDIDATES[i];
#endif
#ifdef BBF_PKG_TEST_TRUST
    for (i = 0; i < sizeof TESTCAPS / sizeof TESTCAPS[0]; i++) if (!strcmp(TESTCAPS[i].id, id)) return &TESTCAPS[i];
#endif
    return NULL;
}
uint32_t pkg_cap_min_size(const char *id) { const cap_def *c = cap_find(id); return c ? 8u + c->nfn * PTR : 0; }
int pkg_cap_approved_count(void) { return (int)(sizeof APPROVED / sizeof APPROVED[0]); }
const char *pkg_cap_approved_id(int i) { return i >= 0 && i < pkg_cap_approved_count() ? APPROVED[i].id : NULL; }
int pkg_cap_has(const char *id, int ops, const char *name) {
    const cap_def *c = cap_find(id);
    int i;
    if (!c || !name) return 0;
    for (i = 0; i < (ops ? 8 : 12); i++) { const char *x = ops ? c->ops[i] : c->features[i]; if (x && !strcmp(x, name)) return 1; }
    return 0;
}

static int id_pattern(const char *s) {   /* ^[a-z][a-z0-9_]{0,31}@[1-9][0-9]{0,3}$ */
    const char *at = s ? strchr(s, '@') : NULL;
    size_t n, i;
    if (!at || !(s[0] >= 'a' && s[0] <= 'z')) return 0;
    n = (size_t)(at - s);
    if (n < 1 || n > 32) return 0;
    for (i = 1; i < n; i++) if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '_')) return 0;
    at++;
    n = strlen(at);
    if (n < 1 || n > 4 || at[0] < '1' || at[0] > '9') return 0;
    for (i = 1; i < n; i++) if (at[i] < '0' || at[i] > '9') return 0;
    return 1;
}
static int keys_only(const cJSON *o, const char *const *allowed, char *bad, size_t cap) {
    const cJSON *x;
    cJSON_ArrayForEach(x, o) {
        int i, ok = 0;
        for (i = 0; allowed[i]; i++) if (!strcmp(x->string, allowed[i])) ok = 1;
        if (!ok) { bbf_strlcpy(bad, x->string, cap); return 0; }
    }
    return 1;
}
static int str_array(const cJSON *a, int max, int (*valid)(const char *), int unique) {
    const cJSON *x, *y;
    if (!cJSON_IsArray(a) || cJSON_GetArraySize(a) > max) return 0;
    cJSON_ArrayForEach(x, a) {
        if (!cJSON_IsString(x) || (valid && !valid(x->valuestring))) return 0;
        if (unique) for (y = x->next; y; y = y->next) if (cJSON_IsString(y) && !strcmp(x->valuestring, y->valuestring)) return 0;
    }
    return 1;
}
static int name48(const char *s) {   /* ^[a-z][a-z0-9_]{0,47}$ */
    size_t i, n = strlen(s);
    if (n < 1 || n > 48 || s[0] < 'a' || s[0] > 'z') return 0;
    for (i = 1; i < n; i++) if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '_')) return 0;
    return 1;
}
static int intval(const cJSON *v, double lo, double hi) { return cJSON_IsNumber(v) && v->valuedouble == (double)(long long)v->valuedouble && v->valuedouble >= lo && v->valuedouble <= hi; }

/* parse + validate an engine manifest against its package manifest (static checks, no registry access) */
int pkg_engine_parse(const char *bytes, size_t n, const pkg_manifest *m, pkg_engine *out, bbf_error *err) {
    static const char *const TOP[] = { "schema", "module_id", "version", "module_abi", "core_api", "provides", "requires", "optional_packages", "threading", "license", NULL };
    static const char *const TOP15[] = { "schema", "module_id", "version", "module_abi", "core_api", "provides", "requires", "optional_packages", "threading", "license", "consumes", NULL };
    static const char *const PROV[] = { "id", "table_abi", "table_min_size", "features", "operations", NULL };
    static const char *const CORE[] = { "min", "max", NULL };
    static const char *const OPT[] = { "package_id", "purpose", "version", NULL };   /* version: 1.5.0, optional */
    static const char *const THR[] = { "max_concurrent_jobs", "uses_gpu", NULL };
    cJSON *j = NULL;
    const cJSON *v, *x, *ca;
    char bad[64];
    int rc = BBF_E_FORMAT, i;
    memset(out, 0, sizeof *out);
#define FAIL(code, ...) do { rc = bbf_err(err, code, "pkg", __VA_ARGS__); goto done; } while (0)
    if (!bytes || !n || n > 65536) FAIL(BBF_E_FORMAT, "%s: engine manifest missing or larger than 64 KiB", m->id);
    j = cJSON_ParseWithLength(bytes, n);
    if (!cJSON_IsObject(j)) FAIL(BBF_E_FORMAT, "%s: engine manifest is not a JSON object", m->id);
    if (!keys_only(j, TOP15, bad, sizeof bad)) FAIL(BBF_E_FORMAT, "%s: engine manifest: unknown key \"%s\"", m->id, bad);
    for (i = 0; TOP[i]; i++) if (!cJSON_GetObjectItemCaseSensitive(j, TOP[i])) FAIL(BBF_E_FORMAT, "%s: engine manifest: \"%s\" required", m->id, TOP[i]);
    v = cJSON_GetObjectItemCaseSensitive(j, "schema");
    if (!cJSON_IsString(v) || strcmp(v->valuestring, "blueberry.engine_manifest.v1")) FAIL(BBF_E_FORMAT, "%s: unknown engine manifest schema", m->id);
    v = cJSON_GetObjectItemCaseSensitive(j, "module_id");
    if (!cJSON_IsString(v) || strlen(v->valuestring) > 64 || !pkg_id_valid(v->valuestring)) FAIL(BBF_E_FORMAT, "%s: engine manifest: invalid module_id", m->id);
    if (strcmp(v->valuestring, m->id)) FAIL(BBF_E_UNTRUSTED, "%s: engine manifest names module \"%s\" (must equal the package id)", m->id, v->valuestring);
    bbf_strlcpy(out->module_id, v->valuestring, sizeof out->module_id);
    v = cJSON_GetObjectItemCaseSensitive(j, "version");
    if (!cJSON_IsString(v) || !bbf_version_identical(v->valuestring, m->version)) FAIL(BBF_E_UNTRUSTED, "%s@%s: engine manifest version differs from the package version", m->id, m->version);
    v = cJSON_GetObjectItemCaseSensitive(j, "module_abi");
    if (!intval(v, 1, 1e6) || (uint32_t)v->valuedouble != BBF_MODULE_ABI || (uint32_t)v->valuedouble != m->module_abi)
        FAIL(BBF_E_INCOMPATIBLE, "%s: engine manifest module_abi must equal %d and the package manifest", m->id, BBF_MODULE_ABI);
    ca = cJSON_GetObjectItemCaseSensitive(j, "core_api");
    if (!cJSON_IsObject(ca) || !keys_only(ca, CORE, bad, sizeof bad) || !intval(cJSON_GetObjectItemCaseSensitive(ca, "min"), 1, 1e6) ||
        !intval(cJSON_GetObjectItemCaseSensitive(ca, "max"), 1, 1e6)) FAIL(BBF_E_FORMAT, "%s: engine manifest core_api {min,max} required", m->id);
    out->core_min = (uint32_t)cJSON_GetObjectItemCaseSensitive(ca, "min")->valuedouble;
    out->core_max = (uint32_t)cJSON_GetObjectItemCaseSensitive(ca, "max")->valuedouble;
    if (out->core_min > out->core_max || out->core_min != m->core_api_min || out->core_max != m->core_api_max)
        FAIL(BBF_E_INCOMPATIBLE, "%s: engine manifest core_api must equal the package manifest's range", m->id);
    v = cJSON_GetObjectItemCaseSensitive(j, "provides");
    if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) < 1 || cJSON_GetArraySize(v) > PKG_ENGINE_MAX_CAPS) FAIL(BBF_E_FORMAT, "%s: engine manifest provides: 1..%d entries", m->id, PKG_ENGINE_MAX_CAPS);
    cJSON_ArrayForEach(x, v) {
        const cJSON *id = cJSON_GetObjectItemCaseSensitive(x, "id"), *ta = cJSON_GetObjectItemCaseSensitive(x, "table_abi"),
                    *ms = cJSON_GetObjectItemCaseSensitive(x, "table_min_size"), *fe = cJSON_GetObjectItemCaseSensitive(x, "features"),
                    *op = cJSON_GetObjectItemCaseSensitive(x, "operations"), *y;
        const cap_def *cd;
        pkg_engine_cap *pc = &out->provides[out->nprov];
        int k;
        if (!cJSON_IsObject(x) || !keys_only(x, PROV, bad, sizeof bad)) FAIL(BBF_E_FORMAT, "%s: provides entry: unknown key", m->id);
        if (!cJSON_IsString(id) || !ta || !ms || !fe || !op) FAIL(BBF_E_FORMAT, "%s: provides entry incomplete", m->id);
        cd = cap_find(id->valuestring);
        if (!cd) FAIL(id_pattern(id->valuestring) ? BBF_E_UNTRUSTED : BBF_E_FORMAT, "%s: capability \"%s\" is not an approved capability", m->id, id->valuestring);
        for (k = 0; k < out->nprov; k++) if (!strcmp(out->provides[k].id, cd->id)) FAIL(BBF_E_FORMAT, "%s: capability %s provided twice", m->id, cd->id);
        if (!intval(ta, 1, 1e6) || (uint32_t)ta->valuedouble != cd->table_abi) FAIL(BBF_E_INCOMPATIBLE, "%s: %s table_abi must be %u", m->id, cd->id, (unsigned)cd->table_abi);
        if (!intval(ms, 8, 1e6) || ((uint32_t)ms->valuedouble != 8u + cd->nfn * PTR && !(cd->nfn_minor && (uint32_t)ms->valuedouble == 8u + cd->nfn_minor * PTR)))
            FAIL(BBF_E_INCOMPATIBLE, "%s: %s table_min_size must equal %u on this target", m->id, cd->id, (unsigned)(8u + cd->nfn * PTR));
        if (!str_array(fe, 64, name48, 1)) FAIL(BBF_E_FORMAT, "%s: %s features: unique names required", m->id, cd->id);
        cJSON_ArrayForEach(y, fe) if (!pkg_cap_has(cd->id, 0, y->valuestring)) FAIL(BBF_E_UNTRUSTED, "%s: %s feature \"%s\" is not in the capability's vocabulary", m->id, cd->id, y->valuestring);
        if (!str_array(op, 32, name48, 1)) FAIL(BBF_E_FORMAT, "%s: %s operations: unique names required", m->id, cd->id);
        if (cd->ops_required && !cJSON_GetArraySize(op)) FAIL(BBF_E_UNTRUSTED, "%s: %s must declare at least one operation", m->id, cd->id);
        if (!cd->ops_required && cJSON_GetArraySize(op)) FAIL(BBF_E_UNTRUSTED, "%s: %s is a struct table: operations must be empty", m->id, cd->id);
        cJSON_ArrayForEach(y, op) if (!pkg_cap_has(cd->id, 1, y->valuestring)) FAIL(BBF_E_UNTRUSTED, "%s: %s operation \"%s\" is not declared by the contract", m->id, cd->id, y->valuestring);
        if (cd->nfn_minor) {   /* 1.5.0: the minor size and its feature go together (CONTRACT_DELTA §4) */
            int has = 0;
            cJSON_ArrayForEach(y, fe) if (!strcmp(y->valuestring, cd->minor_feature)) has = 1;
            if (has != ((uint32_t)ms->valuedouble == 8u + cd->nfn_minor * PTR))
                FAIL(BBF_E_INCOMPATIBLE, "%s: %s feature %s requires table_min_size %u (and only then)", m->id, cd->id, cd->minor_feature, (unsigned)(8u + cd->nfn_minor * PTR));
        }
        if (cJSON_GetArraySize(op) > PKG_ENGINE_MAX_NAMES || cJSON_GetArraySize(fe) > PKG_ENGINE_MAX_NAMES) FAIL(BBF_E_FORMAT, "%s: %s: too many operations/features", m->id, cd->id);
        bbf_strlcpy(pc->id, cd->id, sizeof pc->id);
        pc->table_abi = cd->table_abi;
        pc->min_size = (uint32_t)ms->valuedouble;
        pc->nops = 0;
        cJSON_ArrayForEach(y, op) bbf_strlcpy(pc->ops[pc->nops++], y->valuestring, sizeof pc->ops[0]);
        pc->nfeats = 0;
        cJSON_ArrayForEach(y, fe) bbf_strlcpy(pc->feats[pc->nfeats++], y->valuestring, sizeof pc->feats[0]);
        out->nprov++;
    }
    {   /* native 1.6.0 candidate: director_view@1 is provided only together with director@1 by the same module */
        int dv = 0, d1 = 0, k;
        for (k = 0; k < out->nprov; k++) { if (!strcmp(out->provides[k].id, "director_view@1")) dv = 1; if (!strcmp(out->provides[k].id, "director@1")) d1 = 1; }
        if (dv && !d1) FAIL(BBF_E_UNTRUSTED, "%s: director_view@1 is provided only together with director@1", m->id);
    }
    /* package manifest capabilities == provided ids (the registry's provider lookup uses the package manifest) */
    if (m->ncaps != out->nprov) FAIL(BBF_E_UNTRUSTED, "%s: package capabilities (%d) differ from the engine manifest's provides (%d)", m->id, m->ncaps, out->nprov);
    for (i = 0; i < m->ncaps; i++) {
        int k, f = 0;
        for (k = 0; k < out->nprov; k++) if (!strcmp(m->caps[i], out->provides[k].id)) f = 1;
        if (!f) FAIL(BBF_E_UNTRUSTED, "%s: package capability %s is not provided by the engine manifest", m->id, m->caps[i]);
    }
    v = cJSON_GetObjectItemCaseSensitive(j, "requires");
    if (!str_array(v, PKG_ENGINE_MAX_CAPS, NULL, 1)) FAIL(BBF_E_FORMAT, "%s: requires: unique capability ids (<= %d)", m->id, PKG_ENGINE_MAX_CAPS);
    cJSON_ArrayForEach(x, v) {
        int k;
        if (!cap_find(x->valuestring)) FAIL(BBF_E_UNTRUSTED, "%s: required capability \"%s\" is not approved", m->id, x->valuestring);
        for (k = 0; k < out->nprov; k++) if (!strcmp(out->provides[k].id, x->valuestring)) FAIL(BBF_E_FORMAT, "%s: requires its own capability %s", m->id, x->valuestring);
        bbf_strlcpy(out->requires[out->nreq++], x->valuestring, sizeof out->requires[0]);
    }
    v = cJSON_GetObjectItemCaseSensitive(j, "optional_packages");
    if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) > PKG_ENGINE_MAX_OPT) FAIL(BBF_E_FORMAT, "%s: optional_packages: array (<= 32)", m->id);
    cJSON_ArrayForEach(x, v) {
        const cJSON *p = cJSON_GetObjectItemCaseSensitive(x, "package_id"), *u = cJSON_GetObjectItemCaseSensitive(x, "purpose");
        static const char *const PURPOSE[] = { "model", "runtime", "assets", "templates", "language_pack" };
        int k, ok = 0;
        if (!cJSON_IsObject(x) || !keys_only(x, OPT, bad, sizeof bad) || !cJSON_IsString(p) || !pkg_id_valid(p->valuestring) || !cJSON_IsString(u))
            FAIL(BBF_E_FORMAT, "%s: optional_packages entry invalid", m->id);
        for (k = 0; k < 5; k++) if (!strcmp(u->valuestring, PURPOSE[k])) ok = 1;
        if (!ok) FAIL(BBF_E_FORMAT, "%s: optional package purpose \"%s\" unknown", m->id, u->valuestring);
        {
            const cJSON *ov = cJSON_GetObjectItemCaseSensitive(x, "version");
            pkg_engine_opt *o = &out->opt[out->nopt];
            if (ov && (!cJSON_IsString(ov) || !ov->valuestring[0] || strlen(ov->valuestring) >= sizeof o->version))
                FAIL(BBF_E_FORMAT, "%s: optional package version must be an exact version string", m->id);
            for (k = 0; k < out->nopt; k++) if (!strcmp(out->opt[k].package_id, p->valuestring)) FAIL(BBF_E_FORMAT, "%s: optional package %s listed twice", m->id, p->valuestring);
            bbf_strlcpy(o->package_id, p->valuestring, sizeof o->package_id);
            bbf_strlcpy(o->purpose, u->valuestring, sizeof o->purpose);
            bbf_strlcpy(o->version, ov ? ov->valuestring : "", sizeof o->version);
            out->nopt++;
        }
    }
    v = cJSON_GetObjectItemCaseSensitive(j, "consumes");   /* 1.5.0, optional: asset kinds this module may lease */
    if (v) {
        if (!str_array(v, PKG_ENGINE_MAX_NAMES, NULL, 1)) FAIL(BBF_E_FORMAT, "%s: consumes: unique package kinds (<= %d)", m->id, PKG_ENGINE_MAX_NAMES);
        cJSON_ArrayForEach(x, v) {
            int c = bbf_pkg_class_of(x->valuestring);
            if (strlen(x->valuestring) >= 48 || (c != BBF_PKG_DATA && c != BBF_PKG_MODEL && c != BBF_PKG_ASSET))
                FAIL(BBF_E_UNTRUSTED, "%s: consumes \"%s\": only data, model or asset package kinds may be consumed", m->id, x->valuestring);
            bbf_strlcpy(out->consumes[out->nconsumes++], x->valuestring, sizeof out->consumes[0]);
        }
    }
    v = cJSON_GetObjectItemCaseSensitive(j, "threading");
    if (!cJSON_IsObject(v) || !keys_only(v, THR, bad, sizeof bad) || !intval(cJSON_GetObjectItemCaseSensitive(v, "max_concurrent_jobs"), 1, 64) ||
        !cJSON_IsBool(cJSON_GetObjectItemCaseSensitive(v, "uses_gpu"))) FAIL(BBF_E_FORMAT, "%s: threading {max_concurrent_jobs 1..64, uses_gpu} required", m->id);
    v = cJSON_GetObjectItemCaseSensitive(j, "license");
    if (!cJSON_IsString(v) || !v->valuestring[0] || strlen(v->valuestring) > 128) FAIL(BBF_E_FORMAT, "%s: engine manifest license required", m->id);
    rc = BBF_OK;
done:
#undef FAIL
    cJSON_Delete(j);
    if (rc != BBF_OK) memset(out, 0, sizeof *out);
    return rc;
}

/* reads + hash-checks engine.manifest.json of a payload against the signed inventory, then parses it */
int pkg_engine_load(const pkg_manifest *m, const char *payload_dir, pkg_engine *out, bbf_error *err) {
    char p[PKG_PATH_MAX], h[65];
    char *d = NULL;
    size_t n = 0;
    int i, listed = -1, rc;
    memset(out, 0, sizeof *out);
    for (i = 0; i < m->nfiles; i++) if (!strcmp(m->files[i].path, PKG_ENGINE_MANIFEST)) listed = i;
    if (listed < 0) return bbf_err(err, BBF_E_UNTRUSTED, "pkg", "%s: native package without a signed %s (activation obligations, N-12)", m->id, PKG_ENGINE_MANIFEST);
    if (bbf_path_join(p, sizeof p, payload_dir, PKG_ENGINE_MANIFEST) != BBF_OK) return bbf_err(err, BBF_E_ARG, "pkg", "path too long");
    if ((rc = pkg_path_local(p, "engine manifest", err)) != BBF_OK) return rc;
    if (bbf_read_file(p, &d, &n) != BBF_OK) return bbf_err(err, BBF_E_VERIFY, "pkg", "%s: %s missing", m->id, PKG_ENGINE_MANIFEST);
    if (bbf_sha256_hex(d, n, h) != BBF_OK || n != m->files[listed].bytes || strcmp(h, m->files[listed].sha256)) {
        bbf_free(d);
        return bbf_err(err, BBF_E_VERIFY, "pkg", "%s: %s does not match the signed inventory", m->id, PKG_ENGINE_MANIFEST);
    }
    rc = pkg_engine_parse(d, n, m, out, err);
    bbf_free(d);
    return rc;
}

/* activation-time dependency resolution + immutable bindings (registry state; caller holds the pm owner) */
int pkg_engine_resolve(bbf_pkgmgr *pm, const pkg_manifest *m, const pkg_engine *eng, bbf_error *err) {
    cJSON *self = pkg_reg_ver(pm, m->id, m->version), *deps = cJSON_GetObjectItemCaseSensitive(self, "dependencies");
    int i, k;
    for (i = 0; i < m->ndeps; i++) {
        const char *a = pkg_reg_active(pm, m->deps[i].id);
        cJSON *dv = a ? pkg_reg_ver(pm, m->deps[i].id, a) : NULL, *st = dv ? cJSON_GetObjectItemCaseSensitive(dv, "state") : NULL, *d;
        const char *bound = NULL;
        cJSON_ArrayForEach(d, deps) {
            const cJSON *di = cJSON_GetObjectItemCaseSensitive(d, "id"), *b = cJSON_GetObjectItemCaseSensitive(d, "bound");
            if (cJSON_IsString(di) && !strcmp(di->valuestring, m->deps[i].id) && cJSON_IsString(b)) bound = b->valuestring;
        }
        if (!a || !cJSON_IsString(st) || strcmp(st->valuestring, "installed") || pkg_is_indet(pm, m->deps[i].id, a))
            return bbf_err(err, BBF_E_DEPENDENCY, "pkg", "%s@%s needs %s %s: not active and verified", m->id, m->version, m->deps[i].id, m->deps[i].constraint);
        if (!bbf_version_satisfies(a, m->deps[i].constraint))
            return bbf_err(err, BBF_E_DEPENDENCY, "pkg", "%s@%s needs %s %s, active is %s", m->id, m->version, m->deps[i].id, m->deps[i].constraint, a);
        if (bound && !bbf_version_identical(bound, a))
            return bbf_err(err, BBF_E_DEPENDENCY, "pkg", "%s@%s was installed against %s@%s; active is %s (immutable binding: reinstall %s to rebind)",
                           m->id, m->version, m->deps[i].id, bound, a, m->id);
    }
    for (k = 0; k < eng->nreq; k++) {   /* each required capability from a declared, active dependency */
        int found = 0;
        for (i = 0; i < m->ndeps && !found; i++) {
            const char *a = pkg_reg_active(pm, m->deps[i].id);
            cJSON *c, *dv = a ? pkg_reg_ver(pm, m->deps[i].id, a) : NULL;
            cJSON_ArrayForEach(c, cJSON_GetObjectItemCaseSensitive(dv, "capabilities"))
                if (cJSON_IsString(c) && !strcmp(c->valuestring, eng->requires[k])) found = 1;
        }
        if (!found) return bbf_err(err, BBF_E_DEPENDENCY, "pkg", "%s@%s requires capability %s, which no declared dependency provides", m->id, m->version, eng->requires[k]);
    }
    return BBF_OK;
}

/* comma list (desc->provides / requires_caps) equals the given set exactly */
static int list_equals(const char *list, const char (*ids)[64], int n) {
    char tok[64];
    const char *p = list ? list : "";
    int count = 0, i;
    while (*p) {
        size_t l = strcspn(p, ",");
        int f = 0;
        if (!l || l >= sizeof tok) return 0;
        memcpy(tok, p, l); tok[l] = 0;
        for (i = 0; i < n; i++) if (!strcmp(ids[i], tok)) f = 1;
        if (!f) return 0;
        count++;
        p += l;
        if (*p == ',') p++;
    }
    return count == n;
}

/* the active version's verified binding (signature + engine manifest re-derived; never cached) */
static int active_binding(bbf_pkgmgr *pm, const char *id, pkg_manifest *m, pkg_engine *eng, char *dir, size_t dcap, bbf_error *err) {
    char ver[PKG_VER_MAX], payload[PKG_PATH_MAX];
    int rc;
    if (!id || !pkg_reg_active(pm, id)) return bbf_err(err, BBF_E_UNAVAILABLE, "pkg", "%s is not installed", id ? id : "");
    bbf_strlcpy(ver, pkg_reg_active(pm, id), sizeof ver);
    if ((rc = pkg_indet_gate(pm, id, ver, err)) != BBF_OK) return rc;
    if ((rc = pkg_load_installed(pm, id, ver, m, dir, dcap, err)) != BBF_OK) return rc;
    if (m->cls != BBF_PKG_NATIVE) { pkg_manifest_free(m); return bbf_err(err, BBF_E_UNTRUSTED, "pkg", "%s is not a native package", id); }
    bbf_path_join(payload, sizeof payload, dir, "payload");
    if ((rc = pkg_engine_load(m, payload, eng, err)) != BBF_OK) { pkg_manifest_free(m); return rc; }
    return BBF_OK;
}

int bbf_pkg__check_module_desc(bbf_pkgmgr *pm, const char *package_id, const bbf_module_desc *d, bbf_error *err) {
    pkg_manifest m;
    pkg_engine eng;
    char dir[PKG_PATH_MAX], ids[PKG_ENGINE_MAX_CAPS][64];
    int rc, i;
    if (!pkg_handle_live(pm) || !d) return bbf_err(err, BBF_E_ARG, "pkg", "bad arguments");
    if ((rc = pkg_owner_enter(pm, err)) != BBF_OK) return rc;
    /* 1.5.0 (CR-002 I01, RT-2): the activation lease keeps EVERY binary of the package held for the whole load
     * generation (was: released here); the host releases it after FreeLibrary (lease sweep) */
    if ((rc = active_binding(pm, package_id, &m, &eng, dir, sizeof dir, err)) != BBF_OK) { pkg_owner_leave(pm); return rc; }
    /* O7/R2: the dependency binding is re-resolved at every descriptor check (also the host's pre-READY re-check) */
    if ((rc = pkg_engine_resolve(pm, &m, &eng, err)) != BBF_OK) { pkg_manifest_free(&m); pkg_owner_leave(pm); return rc; }
    rc = bbf_module_negotiate(d, BBF_MODULE_ABI, pm->core_api, err);
    if (rc == BBF_OK && strcmp(d->id, eng.module_id)) rc = bbf_err(err, BBF_E_UNTRUSTED, "pkg", "%s: module descriptor id \"%s\" differs from the signed engine manifest", package_id, d->id);
    if (rc == BBF_OK && !bbf_version_identical(d->version, m.version)) rc = bbf_err(err, BBF_E_UNTRUSTED, "pkg", "%s: module version %s differs from the installed package version %s", package_id, d->version, m.version);
    if (rc == BBF_OK && (d->core_api_min != eng.core_min || d->core_api_max != eng.core_max)) rc = bbf_err(err, BBF_E_INCOMPATIBLE, "pkg", "%s: module core API range differs from the signed manifest", package_id);
    for (i = 0; i < eng.nprov; i++) bbf_strlcpy(ids[i], eng.provides[i].id, sizeof ids[i]);
    if (rc == BBF_OK && !list_equals(d->provides, (const char (*)[64])ids, eng.nprov)) rc = bbf_err(err, BBF_E_UNTRUSTED, "pkg", "%s: module provides \"%s\", the signed manifest declares other capabilities", package_id, d->provides ? d->provides : "");
    if (rc == BBF_OK && !list_equals(d->requires_caps, (const char (*)[64])eng.requires, eng.nreq)) rc = bbf_err(err, BBF_E_UNTRUSTED, "pkg", "%s: module requires_caps differ from the signed manifest", package_id);
    pkg_manifest_free(&m);
    pkg_owner_leave(pm);
    return rc;
}

int bbf_pkg__check_cap_table(bbf_pkgmgr *pm, const char *package_id, const char *cap_id, const void *table, bbf_error *err) {
    pkg_manifest m;
    pkg_engine eng;
    char dir[PKG_PATH_MAX];
    int rc, i;
    if (!pkg_handle_live(pm) || !cap_id) return bbf_err(err, BBF_E_ARG, "pkg", "bad arguments");
    if ((rc = pkg_owner_enter(pm, err)) != BBF_OK) return rc;
    if ((rc = active_binding(pm, package_id, &m, &eng, dir, sizeof dir, err)) != BBF_OK) { pkg_owner_leave(pm); return rc; }
    rc = bbf_err(err, BBF_E_UNTRUSTED, "pkg", "%s does not declare capability %s", package_id, cap_id);
    for (i = 0; i < eng.nprov; i++)
        if (!strcmp(eng.provides[i].id, cap_id)) {
            bbf_err_clear(err);
            rc = bbf_cap_table_check(table, eng.provides[i].table_abi, eng.provides[i].min_size, err);
            {   /* final I01, ACCEPTANCE_MATRIX ABI-06: a table that reaches the interop-minor member (media@1 cancel at 64)
                 * while its signed manifest declares only the base size is refused: the host must never be offered a
                 * member the signed binding does not cover (CONTRACT_DELTA §12.14) */
                const cap_def *cd = cap_find(cap_id);
                uint32_t tsz = 0;
                if (rc == BBF_OK && table) memcpy(&tsz, (const unsigned char *)table + sizeof(uint32_t), sizeof tsz);
                if (rc == BBF_OK && cd && cd->nfn_minor && tsz >= 8u + cd->nfn_minor * PTR && eng.provides[i].min_size != 8u + cd->nfn_minor * PTR)
                    rc = bbf_err(err, BBF_E_INCOMPATIBLE, "pkg", "%s: capability %s table size %u covers %s but the signed manifest declares table_min_size %u",
                                 package_id, cap_id, (unsigned)tsz, cd->minor_feature, (unsigned)eng.provides[i].min_size);
            }
            /* O5: one function pointer per signed operation, after the {abi,size} header, none NULL */
            if (rc == BBF_OK) {
                size_t off = 2 * sizeof(uint32_t), k;
                off = (off + sizeof(void *) - 1) / sizeof(void *) * sizeof(void *);
                for (k = 0; rc == BBF_OK && k < (size_t)eng.provides[i].nops; k++) {
                    void *fp = NULL;
                    if (off + (k + 1) * sizeof(void *) > eng.provides[i].min_size) break;   /* only what the signed minimum covers */
                    memcpy(&fp, (const unsigned char *)table + off + k * sizeof(void *), sizeof fp);
                    if (!fp) rc = bbf_err(err, BBF_E_INCOMPATIBLE, "pkg", "%s: capability %s table entry %u is NULL", package_id, cap_id, (unsigned)k);
                }
            }
        }
    pkg_manifest_free(&m);
    pkg_owner_leave(pm);
    return rc;
}

/* the verified binding as JSON (owned, bbf_free): what the host checks a loaded module against */
char *bbf_pkg__native_binding_json(bbf_pkgmgr *pm, const char *package_id, bbf_error *err) {
    pkg_manifest m;
    pkg_engine eng;
    char dir[PKG_PATH_MAX], *s = NULL, *o = NULL;
    cJSON *j, *a;
    int i;
    if (!pkg_handle_live(pm)) { bbf_err(err, BBF_E_ARG, "pkg", "NULL handle"); return NULL; }
    if (pkg_owner_enter(pm, err) != BBF_OK) return NULL;
    if (active_binding(pm, package_id, &m, &eng, dir, sizeof dir, err) != BBF_OK) { pkg_owner_leave(pm); return NULL; }
    j = cJSON_CreateObject();
    cJSON_AddStringToObject(j, "package_id", m.id);
    cJSON_AddStringToObject(j, "version", m.version);
    cJSON_AddStringToObject(j, "module_id", eng.module_id);
    cJSON_AddNumberToObject(j, "module_abi", m.module_abi);
    cJSON_AddNumberToObject(j, "core_api_min", eng.core_min);
    cJSON_AddNumberToObject(j, "core_api_max", eng.core_max);
    a = cJSON_AddArrayToObject(j, "provides");
    for (i = 0; i < eng.nprov; i++) {
        cJSON *c = cJSON_CreateObject();
        cJSON_AddStringToObject(c, "id", eng.provides[i].id);
        cJSON_AddNumberToObject(c, "table_abi", eng.provides[i].table_abi);
        cJSON_AddNumberToObject(c, "table_min_size", eng.provides[i].min_size);
        {   /* 1.5.0: the host dispatches only signed operations and sends feature-gated members only for signed features */
            cJSON *oa = cJSON_AddArrayToObject(c, "operations"), *f = cJSON_AddArrayToObject(c, "features");
            int k;
            for (k = 0; k < eng.provides[i].nops; k++) cJSON_AddItemToArray(oa, cJSON_CreateString(eng.provides[i].ops[k]));
            for (k = 0; k < eng.provides[i].nfeats; k++) cJSON_AddItemToArray(f, cJSON_CreateString(eng.provides[i].feats[k]));
        }
        cJSON_AddItemToArray(a, c);
    }
    a = cJSON_AddArrayToObject(j, "consumes");
    for (i = 0; i < eng.nconsumes; i++) cJSON_AddItemToArray(a, cJSON_CreateString(eng.consumes[i]));
    a = cJSON_AddArrayToObject(j, "optional_packages");
    for (i = 0; i < eng.nopt; i++) {
        cJSON *c = cJSON_CreateObject();
        cJSON_AddStringToObject(c, "package_id", eng.opt[i].package_id);
        cJSON_AddStringToObject(c, "purpose", eng.opt[i].purpose);
        cJSON_AddStringToObject(c, "version", eng.opt[i].version);
        cJSON_AddItemToArray(a, c);
    }
    a = cJSON_AddArrayToObject(j, "requires");
    for (i = 0; i < eng.nreq; i++) cJSON_AddItemToArray(a, cJSON_CreateString(eng.requires[i]));
    a = cJSON_AddArrayToObject(j, "dependencies");
    for (i = 0; i < m.ndeps; i++) {
        cJSON *c = cJSON_CreateObject();
        const char *act = pkg_reg_active(pm, m.deps[i].id);
        cJSON_AddStringToObject(c, "id", m.deps[i].id);
        cJSON_AddStringToObject(c, "constraint", m.deps[i].constraint);
        cJSON_AddStringToObject(c, "active", act ? act : "");
        cJSON_AddItemToArray(a, c);
    }
    pkg_manifest_free(&m);
    pkg_owner_leave(pm);
    s = cJSON_PrintUnformatted(j);
    cJSON_Delete(j);
    if (s) { size_t n = strlen(s); o = (char *)bbf_alloc(n + 1); if (o) memcpy(o, s, n + 1); cJSON_free(s); }
    return o;
}

/* ---- PH03 CR-D2 public adoption (A-CORE): thin wrappers over the approved D checks (owner-serialised) */
int bbf_pkg_check_module_desc(bbf_pkgmgr *pm, const char *id, const bbf_module_desc *desc, bbf_error *err) { return bbf_pkg__check_module_desc(pm, id, desc, err); }
int bbf_pkg_check_cap_table(bbf_pkgmgr *pm, const char *id, const char *cap_id, const void *table, bbf_error *err) { return bbf_pkg__check_cap_table(pm, id, cap_id, table, err); }
char *bbf_pkg_native_binding_json(bbf_pkgmgr *pm, const char *id, bbf_error *err) { return bbf_pkg__native_binding_json(pm, id, err); }
