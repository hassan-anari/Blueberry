/* E-QA TB-003: module ABI 1 negotiation, incompatible rejection, struct versioning, status freeze, allocator,
 * ownership helpers, build identity. Contract: bbf_contract.h, bbf_core.h, bbf_module.h (v1.0.0). */
#include "qa.h"
#include "bbf/bbf_module.h"
#include <stddef.h>

static int c_create(const bbf_host_api *h, const char *dir, bbf_module_inst **o, char *e, size_t el) { (void)h; (void)dir; (void)o; (void)e; (void)el; return 0; }
static void c_destroy(bbf_module_inst *m) { (void)m; }
static const void *c_query(bbf_module_inst *m, const char *c) { (void)m; (void)c; return NULL; }
static int c_active(bbf_module_inst *m) { (void)m; return 0; }
static void c_cancel(bbf_module_inst *m) { (void)m; }
static void c_res(bbf_module_inst *m, bbf_mod_resources *o) { (void)m; (void)o; }

static bbf_module_desc good(void) {
    bbf_module_desc d; memset(&d, 0, sizeof d);
    d.abi = BBF_MODULE_ABI; d.size = (uint32_t)sizeof d; d.id = "qa.abi"; d.version = "1.2.3";
    d.core_api_min = 1; d.core_api_max = 1; d.provides = "qa.abi@1"; d.requires_caps = "";
    d.create = c_create; d.destroy = c_destroy; d.query = c_query; d.active_work = c_active;
    d.cancel_all = c_cancel; d.resources = c_res;
    return d;
}

typedef struct qa_tbl_v2 { uint32_t abi, size; int (*f1)(void); int (*f2)(void); } qa_tbl_v2;

int main(void) {
    bbf_error e; bbf_module_desc d; int i;
    qa_begin("abi");

    /* frozen status values (PR #9 + appended), PH02-DEC-002 */
    {
        static const struct { int v; const char *n; } st[] = {
            {0,"BBF_OK"},{1,"BBF_CANCELLED"},{-1,"BBF_E_ARG"},{-2,"BBF_E_IO"},{-3,"BBF_E_NOT_FOUND"},{-4,"BBF_E_FORMAT"},
            {-5,"BBF_E_VERIFY"},{-6,"BBF_E_UNTRUSTED"},{-7,"BBF_E_INCOMPATIBLE"},{-8,"BBF_E_DEPENDENCY"},{-9,"BBF_E_UNSAFE"},
            {-10,"BBF_E_BUSY"},{-11,"BBF_E_STATE"},{-12,"BBF_E_NETWORK"},{-13,"BBF_E_INTERRUPTED"},{-14,"BBF_E_CONFLICT"},
            {-15,"BBF_E_FORBIDDEN"},{-16,"BBF_E_OFFLINE"},{-17,"BBF_E_UNKNOWN_OUTCOME"},{-18,"BBF_E_DB"},{-19,"BBF_E_MODULE"},
            {-20,"BBF_E_UNSUPPORTED"},{-21,"BBF_E_TIMEOUT"},{-22,"BBF_E_DISK_FULL"},{-23,"BBF_E_NOT_IMPLEMENTED"},
            {-24,"BBF_E_UNAVAILABLE"},{-99,"BBF_E_INTERNAL"} };
        int ok = 1;
        for (i = 0; i < (int)(sizeof st / sizeof st[0]); i++)
            if (strcmp(bbf_status_name(st[i].v), st[i].n) != 0 || !bbf_status_is_valid(st[i].v)) { ok = 0; printf("   mismatch %d\n", st[i].v); }
        qa_expect("ABI-01", ok, "27 assigned status values keep their frozen names");
        qa_expect("ABI-02", !bbf_status_is_valid(-25) && !bbf_status_is_valid(2) && !bbf_status_is_valid(-98) &&
                  strcmp(bbf_status_name(-25), "BBF_STATUS_UNKNOWN") == 0, "unassigned values are not valid statuses");
        qa_expect("ABI-03", BBF_CANCELLED != BBF_OK && BBF_E_NOT_IMPLEMENTED != BBF_OK && BBF_E_UNAVAILABLE < 0,
                  "CANCELLED / NOT_IMPLEMENTED / UNAVAILABLE are never success");
    }

    /* PR #9 ABI 1 layout (LP64 and LLP64 share pointer size 8 on x64) — F-07 regression */
    qa_expect("ABI-04", BBF_MODULE_ABI == 1 && BBF_CORE_API_VERSION == 1, "module ABI 1, core API 1");
#if UINTPTR_MAX == 0xFFFFFFFFFFFFFFFFu
    qa_expect("ABI-05", sizeof(bbf_module_desc) == 96 && offsetof(bbf_module_desc, id) == 8 &&
              offsetof(bbf_module_desc, version) == 16 && offsetof(bbf_module_desc, core_api_min) == 24 &&
              offsetof(bbf_module_desc, provides) == 32 && offsetof(bbf_module_desc, requires_caps) == 40 &&
              offsetof(bbf_module_desc, create) == 48 && offsetof(bbf_module_desc, resources) == 88,
              "bbf_module_desc layout equals PR #9 e078bf7 (96 B)");
    /* QA-ABI-06 (PR #9 criterion, unchanged intent; split per QA01 GUARD_AMENDMENTS G-1, applied with the coordinated
     * 1.5.0 transition): the frozen v1 host API is the first 56 bytes */
    qa_expect("ABI-06", BBF_HOST_API_V1_SIZE == 56 && offsetof(bbf_host_api, core_api) == 8 && offsetof(bbf_host_api, log) == 16 &&
              offsetof(bbf_host_api, require) == 24 && offsetof(bbf_host_api, path) == 32 && offsetof(bbf_host_api, locale) == 40 &&
              offsetof(bbf_host_api, network_available) == 48, "bbf_host_api v1 prefix equals PR #9 (56 B)");
    /* QA-ABI-06b (native contract 1.5.0, CR-002 OD-1): appended, size-gated members; tied to minor >= 5 so it cannot pass
     * under 1.4.0 */
    qa_expect("ABI-06b", sizeof(bbf_host_api) == 72 && offsetof(bbf_host_api, module_ctx) == 56 && offsetof(bbf_host_api, services) == 64 &&
              BBF_HOST_API_V1_1_SIZE == 72 && BBF_CONTRACT_VERSION_MINOR >= 5, "bbf_host_api 1.5.0 layout (72 B)");
    qa_expect("ABI-07", sizeof(bbf_mod_resources) == 32 && offsetof(bbf_mod_resources, bytes_reserved) == 16 &&
              offsetof(bbf_mod_resources, rendering) == 24 && sizeof(bbf_progress) == 24 &&
              offsetof(bbf_progress, cancel) == 16, "bbf_mod_resources (32 B) and bbf_progress (24 B) layout");
#else
    qa_blocked("ABI-05", "64-bit layout checks need a 64-bit target");
#endif
    qa_expect("ABI-08", sizeof(bbf_struct_header) == 8 && offsetof(bbf_module_desc, abi) == 0 &&
              offsetof(bbf_module_desc, size) == 4, "{abi,size} header leads versioned structs");

    /* negotiation */
    d = good();
    qa_expect_status("NEG-01", bbf_module_negotiate(&d, BBF_MODULE_ABI, BBF_CORE_API_VERSION, &e), BBF_OK, "valid descriptor");
    qa_expect("NEG-02", e.code == BBF_OK, "error cleared on success");
    qa_expect_status("NEG-03", bbf_module_negotiate(NULL, 1, 1, &e), BBF_E_INCOMPATIBLE, "NULL descriptor (module refused host ABI)");
    qa_expect_status("NEG-04", bbf_module_negotiate(&d, 2, 1, &e), BBF_E_INCOMPATIBLE, "host ABI 2 vs module ABI 1");
    qa_expect("NEG-05", e.code == BBF_E_INCOMPATIBLE && e.message[0] && strcmp(e.domain, "host") == 0, "bbf_error carries domain+message");
    d.abi = 0; qa_expect_status("NEG-06", bbf_module_negotiate(&d, 1, 1, &e), BBF_E_INCOMPATIBLE, "module ABI 0"); d = good();
    qa_expect_status("NEG-07", bbf_module_negotiate(&d, 1, 2, &e), BBF_E_INCOMPATIBLE, "core API above module range");
    d.core_api_min = 2; d.core_api_max = 3;
    qa_expect_status("NEG-08", bbf_module_negotiate(&d, 1, 1, &e), BBF_E_INCOMPATIBLE, "core API below module range"); d = good();
    d.core_api_min = 3; d.core_api_max = 1;
    qa_expect_status("NEG-09", bbf_module_negotiate(&d, 1, 1, &e), BBF_E_INCOMPATIBLE, "inverted range"); d = good();
    d.size = (uint32_t)offsetof(bbf_module_desc, resources);
    qa_expect_status("NEG-10", bbf_module_negotiate(&d, 1, 1, &e), BBF_E_INCOMPATIBLE, "descriptor truncated before resources"); d = good();
    d.size = (uint32_t)sizeof d + 64;
    qa_expect_status("NEG-11", bbf_module_negotiate(&d, 1, 1, &e), BBF_OK, "larger (newer minor) descriptor accepted"); d = good();
    d.id = ""; qa_expect_status("NEG-12", bbf_module_negotiate(&d, 1, 1, &e), BBF_E_FORMAT, "empty id"); d = good();
    d.id = NULL; qa_expect_status("NEG-13", bbf_module_negotiate(&d, 1, 1, &e), BBF_E_FORMAT, "NULL id"); d = good();
    d.version = "not-a-version"; qa_expect_status("NEG-14", bbf_module_negotiate(&d, 1, 1, &e), BBF_E_FORMAT, "garbage version"); d = good();
    d.version = "1.2";
    {   int r = bbf_module_negotiate(&d, 1, 1, &e);
        if (r == BBF_E_FORMAT) qa_pass("NEG-14b", "two-component version 1.2 rejected (strict SemVer)");
        else qa_open("NEG-14b", "F-08: module version \"1.2\" -> %s; contract says SemVer 2.0 but does not state strictness", bbf_status_name(r)); }
    d = good();
    d.version = NULL; qa_expect_status("NEG-15", bbf_module_negotiate(&d, 1, 1, &e), BBF_E_FORMAT, "NULL version"); d = good();
    {
        const char *names[] = { "create", "destroy", "query", "active_work", "cancel_all", "resources" };
        int ok = 1;
        for (i = 0; i < 6; i++) {
            d = good();
            switch (i) { case 0: d.create = NULL; break; case 1: d.destroy = NULL; break; case 2: d.query = NULL; break;
                         case 3: d.active_work = NULL; break; case 4: d.cancel_all = NULL; break; default: d.resources = NULL; }
            if (bbf_module_negotiate(&d, 1, 1, &e) != BBF_E_FORMAT) { ok = 0; printf("   missing %s accepted\n", names[i]); }
        }
        qa_expect("NEG-16", ok, "each missing mandatory entry point is rejected with BBF_E_FORMAT");
    }
    qa_expect_status("NEG-17", bbf_module_negotiate(&d, 1, 1, NULL), BBF_E_FORMAT, "NULL bbf_error tolerated");

    /* capability tables */
    {
        qa_tbl_v2 t; t.abi = 1; t.size = (uint32_t)sizeof t; t.f1 = NULL; t.f2 = NULL;
        qa_expect_status("CAP-01", bbf_cap_table_check(&t, 1, sizeof t, &e), BBF_OK, "table abi+size ok");
        qa_expect_status("CAP-02", bbf_cap_table_check(NULL, 1, 8, &e), BBF_E_UNAVAILABLE, "missing table");
        t.size = 8; qa_expect_status("CAP-03", bbf_cap_table_check(&t, 1, sizeof t, &e), BBF_E_INCOMPATIBLE, "table shorter than required");
        t.size = (uint32_t)sizeof t; t.abi = 2;
        qa_expect_status("CAP-04", bbf_cap_table_check(&t, 1, sizeof t, &e), BBF_E_INCOMPATIBLE, "table ABI 2 when 1 expected");
        t.abi = 1; t.size = 16;
        qa_expect("CAP-05", BBF_STRUCT_HAS(&t, qa_tbl_v2, f1) && !BBF_STRUCT_HAS(&t, qa_tbl_v2, f2) &&
                  !BBF_STRUCT_HAS((qa_tbl_v2 *)NULL, qa_tbl_v2, f1), "BBF_STRUCT_HAS honours producer size and NULL");
    }
    qa_expect("CAP-06", bbf_cap_list_contains("media@1,asr@1", "asr@1") == 1 && bbf_cap_list_contains("media@1", "media@12") == 0 &&
              bbf_cap_list_contains("media@12", "media@1") == 0 && bbf_cap_list_contains("", "media@1") == 0 &&
              bbf_cap_list_contains(NULL, "media@1") == 0 && bbf_cap_list_contains("media@1", NULL) == 0,
              "capability list match is exact (no prefix match), NULL-safe");

    /* allocator and ownership helpers */
    {
        const bbf_allocator *a = bbf_default_allocator();
        void *p; char *s; char buf[4]; size_t n;
        qa_expect("MEM-01", a && a->abi == BBF_ALLOCATOR_ABI && a->size >= sizeof(bbf_allocator) && a->alloc && a->free,
                  "default allocator is a versioned table");
        p = a ? a->alloc(a->user, 64) : NULL; if (p) { memset(p, 0xab, 64); a->free(a->user, p); }
        qa_expect("MEM-02", p != NULL, "default allocator round trip");
        p = bbf_alloc(128); if (p) memset(p, 1, 128); bbf_free(p); bbf_free(NULL);
        qa_expect("MEM-03", p != NULL, "bbf_alloc/bbf_free, bbf_free(NULL) no-op");
        s = bbf_strdup("\xd8\xa8\xd9\x84\xd9\x88\xd8\xa8\xd8\xb1\xdb\x8c"); /* "بلوبری" UTF-8 */
        qa_expect("MEM-04", s && strcmp(s, "\xd8\xa8\xd9\x84\xd9\x88\xd8\xa8\xd8\xb1\xdb\x8c") == 0 && bbf_strdup(NULL) == NULL,
                  "bbf_strdup copies UTF-8 bytes, NULL -> NULL");
        bbf_free(s);
        n = bbf_strlcpy(buf, "abcdef", sizeof buf);
        qa_expect("MEM-05", n == 6 && strcmp(buf, "abc") == 0, "bbf_strlcpy truncates, NUL-terminates, returns source length");
    }
    {
        char longmsg[1200]; memset(longmsg, 'x', sizeof longmsg - 1); longmsg[sizeof longmsg - 1] = 0;
        qa_expect("ERR-01", bbf_err(&e, BBF_E_IO, "qa-domain-that-is-way-longer-than-32-bytes", "%s", longmsg) == BBF_E_IO &&
                  e.code == BBF_E_IO && strlen(e.message) < sizeof e.message && strlen(e.domain) < sizeof e.domain,
                  "bbf_err returns code and truncates domain/message safely");
        qa_expect("ERR-02", bbf_err(NULL, BBF_E_ARG, "qa", "x") == BBF_E_ARG, "bbf_err tolerates NULL error");
        bbf_err_clear(&e); qa_expect("ERR-03", e.code == 0 && e.message[0] == 0, "bbf_err_clear resets");
    }
    /* build identity — truthful engineering channel */
    {
        const bbf_build_info *b = bbf_build();
        qa_expect("BLD-01", b && b->abi == 1 && b->size >= sizeof *b, "build info versioned");
        if (b) {
            qa_expect("BLD-02", strcmp(b->contract_version, BBF_CONTRACT_VERSION) == 0 && b->core_api == BBF_CORE_API_VERSION &&
                      b->module_abi == BBF_MODULE_ABI && bbf_version_valid(b->core_version), "build identity matches headers");
            qa_expect("BLD-03", strcmp(b->channel, "engineering") == 0, "channel is engineering (never release) in Phase 02");
            qa_expect("BLD-04", b->source_sha && (strcmp(b->source_sha, "unknown") == 0 || strlen(b->source_sha) == 40),
                      "source SHA is a full 40-char SHA or explicitly unknown (%s)", b->source_sha ? b->source_sha : "NULL");
            qa_expect("BLD-05", strcmp(b->platform, bbf_build()->platform) == 0 && b->platform[0], "platform tag present (%s)", b->platform);
        }
    }
    /* SemVer (core helpers used by negotiation and packages) */
    qa_expect("VER-01", bbf_version_cmp("1.0.0-alpha", "1.0.0-alpha.1") < 0 && bbf_version_cmp("1.0.0-alpha.1", "1.0.0-beta") < 0 &&
              bbf_version_cmp("1.0.0-rc.1", "1.0.0") < 0 && bbf_version_cmp("1.0.0+b1", "1.0.0+b2") == 0 &&
              bbf_version_cmp("1.2.10", "1.2.9") > 0, "SemVer 2.0 precedence incl. pre-release and build metadata");
    qa_expect("VER-02", !bbf_version_valid("1.2.3-") && !bbf_version_valid("") && !bbf_version_valid("1.2.3.4") &&
              !bbf_version_valid(NULL) && bbf_version_valid("1.2.3-rc.1+build.5"), "version validity: empty, dangling '-', 4 components rejected");
    {   static const char *lax[] = { "1", "1.2", "v1.2.3", "01.2.3", "1.2.3-01" }; int k, acc = 0; char seen[128]; seen[0] = 0;
        for (k = 0; k < 5; k++) if (bbf_version_valid(lax[k])) { acc++; strcat(seen, lax[k]); strcat(seen, " "); }
        if (!acc) qa_pass("VER-02b", "strict SemVer 2.0 validity");
        else qa_open("VER-02b", "F-08: bbf_version_valid accepts non-SemVer-2.0 forms: %s(PR #9 lenient parser; strictness undecided in contract)", seen); }
    qa_expect("VER-03", bbf_version_satisfies("1.4.2", ">=1.2 <2") && !bbf_version_satisfies("2.0.0", ">=1.2 <2") &&
              bbf_version_satisfies("0.9.0", "^1 || ~0.9") && bbf_version_satisfies("3.0.0", "*") &&
              !bbf_version_satisfies("1.0.0", "garbage"), "constraint grammar (AND, ||, ^, ~, *) fails closed on garbage");
    return qa_end();
}
