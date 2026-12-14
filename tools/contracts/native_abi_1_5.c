/* Native contract 1.5.0 authoritative layout guard (PH03-INT03; QA01 GUARD_AMENDMENTS G-2, RECONCILIATION_1_5_0 R-3,
 * owner decision D-01: trust gate v1.5 = 112 B). Second translation unit of tools/contracts/native_abi_test: it includes
 * the REAL public headers (include/bbf), which cannot share a unit with the contracts/v1 fixture header. Every value is
 * asserted at compile time for 64-bit targets and printed as "layout_1_5" so validate.py records and re-checks it. */
#include <stddef.h>
#include <stdio.h>
#include "bbf/bbf_contract.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_interop.h"
#include "bbf/bbf_module.h"
#include "bbf/bbf_ui.h"

void native_abi_1_5_print(void);

#define CT15(name, cond) typedef char ct15_assert_##name[(cond) ? 1 : -1]
/* 1.6.0 and 1.7.0 (additive steps): every 1.5.0 layout below is carried unchanged; the guard pins 1.5.0, 1.6.0 or 1.7.0 */
CT15(version, BBF_CONTRACT_VERSION_MAJOR == 1 && (BBF_CONTRACT_VERSION_MINOR >= 5 && BBF_CONTRACT_VERSION_MINOR <= 7) && BBF_CONTRACT_VERSION_PATCH == 0);
#if defined(__SIZEOF_POINTER__) ? (__SIZEOF_POINTER__ == 8) : (defined(_WIN64) || defined(__x86_64__) || defined(__aarch64__))
/* CR-002 host API (OD-1): v1 prefix 56 unchanged, module_ctx/services appended */
CT15(host_api_v1_prefix, BBF_HOST_API_V1_SIZE == 56 && offsetof(bbf_host_api, module_ctx) == BBF_HOST_API_V1_SIZE);
CT15(host_api_1_5, sizeof(bbf_host_api) == 72 && offsetof(bbf_host_api, services) == 64 && BBF_HOST_API_V1_1_SIZE == 72);
/* media@1 v1.1 cancel */
CT15(media_v1_1, BBF_MEDIA_V1_MIN_SIZE == 64 && offsetof(bbf_media_v1, cancel) == 64 && BBF_MEDIA_V1_1_SIZE == 72);
/* host services v1 (96 B) */
CT15(services_v1, BBF_HOST_SERVICES_V1_SIZE == 96 && offsetof(bbf_host_services_v1, host_free) == 8 &&
                  offsetof(bbf_host_services_v1, asset_acquire) == 16 && offsetof(bbf_host_services_v1, asset_file_open) == 24 &&
                  offsetof(bbf_host_services_v1, asset_file_read) == 32 && offsetof(bbf_host_services_v1, asset_file_close) == 40 &&
                  offsetof(bbf_host_services_v1, asset_inventory_json) == 48 && offsetof(bbf_host_services_v1, asset_list) == 56 &&
                  offsetof(bbf_host_services_v1, runtime_acquire) == 64 && offsetof(bbf_host_services_v1, runtime_symbol) == 72 &&
                  offsetof(bbf_host_services_v1, asset_release) == 80 && offsetof(bbf_host_services_v1, runtime_release) == 88);
/* trust gate prefixes and the approved v1.5 offsets (D-01: 112 B) */
CT15(gate_prefixes, BBF_TRUST_GATE_V1_SIZE == 32 && BBF_TRUST_GATE_V1_4_SIZE == 56 && BBF_TRUST_GATE_V1_5_SIZE == 112);
CT15(gate_v1_5, offsetof(bbf_trust_gate, lease_runtime) == 56 && offsetof(bbf_trust_gate, lease_asset) == 64 &&
                offsetof(bbf_trust_gate, lease_file) == 72 && offsetof(bbf_trust_gate, lease_inventory) == 80 &&
                offsetof(bbf_trust_gate, list_assets) == 88 && offsetof(bbf_trust_gate, binding_json) == 96 &&
                offsetof(bbf_trust_gate, lease_release) == 104 && sizeof(bbf_trust_gate) == 112);
/* frozen engine tables and the new interop structs */
CT15(engine_tables, sizeof(bbf_engine_v1) == 32 && sizeof(bbf_asr_v1) == 40 && sizeof(bbf_pcm_source_v1) == 40);
CT15(new_structs, sizeof(bbf_asset_ref) == 56 && sizeof(bbf_asset_info) == 48 && sizeof(bbf_asset_view) == 96 &&
                  sizeof(bbf_runtime_info) == 40 && sizeof(bbf_engine_call) == 56);
/* OD-10 (P03-D-24): prefix 72, six appended members, new size 120; context unchanged 248 */
CT15(od10_prefix, BBF_UI_ACCOUNT_OPS_V1_SIZE == 72 && offsetof(bbf_ui_account_ops, sync_json) == 64);
CT15(od10_members, offsetof(bbf_ui_account_ops, verify_email) == 72 && offsetof(bbf_ui_account_ops, link_workspace) == 80 &&
                   offsetof(bbf_ui_account_ops, sync_now) == 88 && offsetof(bbf_ui_account_ops, set_live) == 96 &&
                   offsetof(bbf_ui_account_ops, export_start) == 104 && offsetof(bbf_ui_account_ops, status_json) == 112 &&
                   sizeof(bbf_ui_account_ops) == 120);
CT15(ui_context, sizeof(bbf_ui_context) == 248 && BBF_UI_CONTEXT_V1_SIZE == 224 && offsetof(bbf_ui_context, workspace_ops) == 224 &&
                 offsetof(bbf_ui_context, account_ops) == 232 && offsetof(bbf_ui_context, recovery_ops) == 240);
#endif

void native_abi_1_5_print(void) {
#define O(T, m) (unsigned)offsetof(T, m)
    printf("  \"layout_1_5\": {\"host_api\": [%u, %u, %u, %u], \"media_v1_1\": [%u, %u, %u], \"services_v1\": [%u, %u, %u],\n",
           (unsigned)BBF_HOST_API_V1_SIZE, O(bbf_host_api, module_ctx), O(bbf_host_api, services), (unsigned)sizeof(bbf_host_api),
           (unsigned)BBF_MEDIA_V1_MIN_SIZE, O(bbf_media_v1, cancel), (unsigned)BBF_MEDIA_V1_1_SIZE,
           (unsigned)BBF_HOST_SERVICES_V1_SIZE, O(bbf_host_services_v1, host_free), O(bbf_host_services_v1, runtime_release));
    printf("    \"trust_gate\": [%u, %u, %u, %u, %u, %u, %u, %u, %u, %u, %u],\n",
           (unsigned)BBF_TRUST_GATE_V1_SIZE, (unsigned)BBF_TRUST_GATE_V1_4_SIZE, (unsigned)BBF_TRUST_GATE_V1_5_SIZE,
           O(bbf_trust_gate, lease_runtime), O(bbf_trust_gate, lease_asset), O(bbf_trust_gate, lease_file),
           O(bbf_trust_gate, lease_inventory), O(bbf_trust_gate, list_assets), O(bbf_trust_gate, binding_json),
           O(bbf_trust_gate, lease_release), (unsigned)sizeof(bbf_trust_gate));
    printf("    \"account_ops\": [%u, %u, %u, %u, %u, %u, %u, %u], \"ui_context\": [%u, %u, %u, %u, %u]},\n",
           (unsigned)BBF_UI_ACCOUNT_OPS_V1_SIZE, O(bbf_ui_account_ops, verify_email), O(bbf_ui_account_ops, link_workspace),
           O(bbf_ui_account_ops, sync_now), O(bbf_ui_account_ops, set_live), O(bbf_ui_account_ops, export_start),
           O(bbf_ui_account_ops, status_json), (unsigned)sizeof(bbf_ui_account_ops),
           (unsigned)BBF_UI_CONTEXT_V1_SIZE, O(bbf_ui_context, workspace_ops), O(bbf_ui_context, account_ops),
           O(bbf_ui_context, recovery_ops), (unsigned)sizeof(bbf_ui_context));
#undef O
}

/* native 1.6.0 admission candidate: interop-minor sizes from the REAL headers (media@1 1.5.0, director_view@1 A1) */
void native_abi_1_6_minor_print(void);
void native_abi_1_6_minor_print(void) {
    printf("  \"minor_sizes\": {\"media@1\": %u, \"director_view@1\": %u},\n", (unsigned)BBF_MEDIA_V1_1_SIZE,
           (unsigned)BBF_DIRECTOR_VIEW_V1_INFO_SIZE);
}
