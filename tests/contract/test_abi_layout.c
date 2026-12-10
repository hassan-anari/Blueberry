/* Contract test (F-07): compile-time layout of the module ABI 1 structs on the target ABI. On every 64-bit target
 * (Windows LLP64 and Linux LP64) the layout must equal PR #9 @ e078bf7 as measured by E on LP64 (G0 verdict X05):
 * bbf_module_desc 96 B, bbf_host_api 56, bbf_mod_resources 32, bbf_progress 24, field offsets below.
 * A mismatch fails the BUILD (negative array size), so the Windows CI build itself is the evidence. Owner: A-CORE. */
#include "bbf/bbf_module.h"
#include "bbf/bbf_pkgreg.h"   /* v1.3.0 (PH02-CR-003): new versioned struct */
#include "bbf_check.h"

#define BB_STATIC_ASSERT(name, cond) typedef char bb_static_assert_##name[(cond) ? 1 : -1]

#if UINTPTR_MAX == 0xffffffffffffffffu
#define BB_PTR64 1
BB_STATIC_ASSERT(desc_size, sizeof(bbf_module_desc) == 96);
BB_STATIC_ASSERT(desc_abi, offsetof(bbf_module_desc, abi) == 0);
BB_STATIC_ASSERT(desc_sz, offsetof(bbf_module_desc, size) == 4);
BB_STATIC_ASSERT(desc_id, offsetof(bbf_module_desc, id) == 8);
BB_STATIC_ASSERT(desc_version, offsetof(bbf_module_desc, version) == 16);
BB_STATIC_ASSERT(desc_cmin, offsetof(bbf_module_desc, core_api_min) == 24);
BB_STATIC_ASSERT(desc_cmax, offsetof(bbf_module_desc, core_api_max) == 28);
BB_STATIC_ASSERT(desc_provides, offsetof(bbf_module_desc, provides) == 32);
BB_STATIC_ASSERT(desc_requires, offsetof(bbf_module_desc, requires_caps) == 40);
BB_STATIC_ASSERT(desc_create, offsetof(bbf_module_desc, create) == 48);
BB_STATIC_ASSERT(desc_destroy, offsetof(bbf_module_desc, destroy) == 56);
BB_STATIC_ASSERT(desc_query, offsetof(bbf_module_desc, query) == 64);
BB_STATIC_ASSERT(desc_active, offsetof(bbf_module_desc, active_work) == 72);
BB_STATIC_ASSERT(desc_cancel, offsetof(bbf_module_desc, cancel_all) == 80);
BB_STATIC_ASSERT(desc_resources, offsetof(bbf_module_desc, resources) == 88);
BB_STATIC_ASSERT(host_size, BBF_HOST_API_V1_SIZE == 56);            /* frozen v1 prefix */
BB_STATIC_ASSERT(host_size15, sizeof(bbf_host_api) == 72);           /* 1.5.0 (CR-002 I01): + module_ctx, services */
BB_STATIC_ASSERT(host_ctx, offsetof(bbf_host_api, module_ctx) == 56);
BB_STATIC_ASSERT(host_services, offsetof(bbf_host_api, services) == 64);
BB_STATIC_ASSERT(host_core_api, offsetof(bbf_host_api, core_api) == 8);
BB_STATIC_ASSERT(host_log, offsetof(bbf_host_api, log) == 16);
BB_STATIC_ASSERT(host_require, offsetof(bbf_host_api, require) == 24);
BB_STATIC_ASSERT(host_path, offsetof(bbf_host_api, path) == 32);
BB_STATIC_ASSERT(host_locale, offsetof(bbf_host_api, locale) == 40);
BB_STATIC_ASSERT(host_net, offsetof(bbf_host_api, network_available) == 48);
BB_STATIC_ASSERT(res_size, sizeof(bbf_mod_resources) == 32);
BB_STATIC_ASSERT(res_threads, offsetof(bbf_mod_resources, worker_threads) == 8);
BB_STATIC_ASSERT(res_handles, offsetof(bbf_mod_resources, open_handles) == 12);
BB_STATIC_ASSERT(res_bytes, offsetof(bbf_mod_resources, bytes_reserved) == 16);
BB_STATIC_ASSERT(res_render, offsetof(bbf_mod_resources, rendering) == 24);
BB_STATIC_ASSERT(prog_size, sizeof(bbf_progress) == 24);
BB_STATIC_ASSERT(prog_report, offsetof(bbf_progress, report) == 8);
BB_STATIC_ASSERT(prog_cancel, offsetof(bbf_progress, cancel) == 16);
BB_STATIC_ASSERT(status_width, sizeof(bbf_status) == 4);
/* v1.3.0 (PH02-CR-003): bbf_pkgreg_installed_change, append-only from here on */
BB_STATIC_ASSERT(pic_size, sizeof(bbf_pkgreg_installed_change) == 56);
BB_STATIC_ASSERT(pic_abi, offsetof(bbf_pkgreg_installed_change, abi) == 0);
BB_STATIC_ASSERT(pic_sz, offsetof(bbf_pkgreg_installed_change, size) == 4);
BB_STATIC_ASSERT(pic_reset, offsetof(bbf_pkgreg_installed_change, reset) == 8);
BB_STATIC_ASSERT(pic_rm_id, offsetof(bbf_pkgreg_installed_change, remove_id) == 16);
BB_STATIC_ASSERT(pic_rm_ver, offsetof(bbf_pkgreg_installed_change, remove_version) == 24);
BB_STATIC_ASSERT(pic_add_id, offsetof(bbf_pkgreg_installed_change, add_id) == 32);
BB_STATIC_ASSERT(pic_add_ver, offsetof(bbf_pkgreg_installed_change, add_version) == 40);
BB_STATIC_ASSERT(pic_valid, offsetof(bbf_pkgreg_installed_change, mark_valid) == 48);
/* v1.2.0 structs are unchanged by v1.3.0 */
BB_STATIC_ASSERT(pcr_size, sizeof(bbf_pkgreg_commit_req) == 88);
BB_STATIC_ASSERT(pri_size, sizeof(bbf_pkgreg_info) == 544);
#else
#define BB_PTR64 0
#endif

int main(void) {
    CHECK(BB_PTR64 == 1);   /* Phase 02 targets are 64-bit only (windows-x64); a 32-bit build is a defect */
    printf("abi_layout pointer_bits=%u platform=%s\n", (unsigned)(sizeof(void *) * 8),
#if defined(_WIN32)
           "windows"
#else
           "other"
#endif
    );
    return CHECK_DONE("test_abi_layout");
}
