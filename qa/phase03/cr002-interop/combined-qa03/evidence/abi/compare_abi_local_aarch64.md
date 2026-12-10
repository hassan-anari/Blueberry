| Platform | Check | Got | Expected | Result | Source |
|---|---|---|---|---|---|
| local-aarch64 | cand: pointer_bits | 64 | 64 | PASS |  |
| local-aarch64 | cand: sizeof(bbf_media_v1) | 72 | 72 | PASS | ABI-02 design/recorded: media@1 v1.1 = 72 |
| local-aarch64 | cand: sizeof(bbf_engine_v1) | 32 | 32 | PASS | ABI-01 frozen |
| local-aarch64 | cand: sizeof(bbf_asr_v1) | 40 | 40 | PASS | ABI-01 frozen |
| local-aarch64 | cand: sizeof(bbf_host_api) | 72 | 72 | PASS | ABI-02 BBF_HOST_API_V1_1_SIZE 72 (design computed, recorded) |
| local-aarch64 | cand: sizeof(bbf_host_services_v1) | 96 | 96 | PASS | ABI-02 design computed, recorded |
| local-aarch64 | cand: sizeof(bbf_trust_gate) | 112 | 112 | PASS | ABI-02 recorded corrected value (design 88), CONTRACT_DELTA 12.12 |
| local-aarch64 | cand: sizeof(bbf_module_desc) | 96 | 96 | PASS | qa_abi ABI-05 PR #9 frozen |
| local-aarch64 | cand: sizeof(bbf_ui_account_ops) | 120 | 72 | FAIL | 1.4.0 OD-8 layout on the CR-002 branch (OD-10 not imported) |
| local-aarch64 | cand: sizeof(bbf_ui_context) | 248 | 248 | PASS | P03-D-24 context 248 |
| local-aarch64 | cand: BBF_MEDIA_V1_MIN_SIZE | 64 | 64 | PASS | ABI-01 |
| local-aarch64 | cand: BBF_MEDIA_V1_1_SIZE | 72 | 72 | PASS | ABI-02 |
| local-aarch64 | cand: BBF_ENGINE_V1_MIN_SIZE | 32 | 32 | PASS | ABI-01 |
| local-aarch64 | cand: BBF_ASR_V1_MIN_SIZE | 40 | 40 | PASS | ABI-01 |
| local-aarch64 | cand: BBF_HOST_API_V1_SIZE | 56 | 56 | PASS | ABI-01 / qa_abi ABI-06 original 56 |
| local-aarch64 | cand: BBF_HOST_API_V1_1_SIZE | 72 | 72 | PASS | ABI-02 |
| local-aarch64 | cand: BBF_HOST_SERVICES_V1_SIZE | 96 | 96 | PASS | ABI-02 |
| local-aarch64 | cand: BBF_TRUST_GATE_V1_SIZE | 32 | 32 | PASS | ABI-01 gate v1 32 |
| local-aarch64 | cand: BBF_TRUST_GATE_V1_4_SIZE | 56 | 56 | PASS | ABI-01 gate v1.4 56 |
| local-aarch64 | cand: BBF_TRUST_GATE_V1_5_SIZE | 112 | 112 | PASS | ABI-02 recorded corrected (design 88) |
| local-aarch64 | cand: BBF_MODULE_ABI | 1 | 1 | PASS | unchanged |
| local-aarch64 | cand: BBF_CORE_API_VERSION | 1 | 1 | PASS | unchanged |
| local-aarch64 | cand: BBF_INTEROP_ABI | 1 | 1 | PASS | unchanged |
| local-aarch64 | cand: BBF_INTEROP_MINOR | 1 | 1 | PASS | 1.5.0 interop minor 1 |
| local-aarch64 | cand: BBF_CONTRACT_VERSION_MINOR | 5 | 4 | FAIL | reviewed branch: transition NOT applied (1.4.0) |
| local-aarch64 | cand: offsetof(bbf_media_v1, cancel) | 64 | 64 | PASS | CONTRACT_DELTA 4 |
| local-aarch64 | cand: offsetof(bbf_host_api, module_ctx) | 56 | 56 | PASS | CONTRACT_DELTA 5 |
| local-aarch64 | cand: offsetof(bbf_host_api, services) | 64 | 64 | PASS | CONTRACT_DELTA 5 |
| local-aarch64 | cand: offsetof(bbf_host_services_v1, host_free) | 8 | 8 | PASS |  |
| local-aarch64 | cand: offsetof(bbf_host_services_v1, asset_acquire) | 16 | 16 | PASS |  |
| local-aarch64 | cand: offsetof(bbf_host_services_v1, asset_file_open) | 24 | 24 | PASS |  |
| local-aarch64 | cand: offsetof(bbf_host_services_v1, asset_file_read) | 32 | 32 | PASS |  |
| local-aarch64 | cand: offsetof(bbf_host_services_v1, asset_file_close) | 40 | 40 | PASS |  |
| local-aarch64 | cand: offsetof(bbf_host_services_v1, asset_inventory_json) | 48 | 48 | PASS |  |
| local-aarch64 | cand: offsetof(bbf_host_services_v1, asset_list) | 56 | 56 | PASS |  |
| local-aarch64 | cand: offsetof(bbf_host_services_v1, runtime_acquire) | 64 | 64 | PASS |  |
| local-aarch64 | cand: offsetof(bbf_host_services_v1, runtime_symbol) | 72 | 72 | PASS |  |
| local-aarch64 | cand: offsetof(bbf_host_services_v1, asset_release) | 80 | 80 | PASS |  |
| local-aarch64 | cand: offsetof(bbf_host_services_v1, runtime_release) | 88 | 88 | PASS |  |
| local-aarch64 | cand: offsetof(bbf_trust_gate, verify_native_entry) | 16 | 16 | PASS | v1 |
| local-aarch64 | cand: offsetof(bbf_trust_gate, package_state) | 24 | 24 | PASS | v1 (ends at 32) |
| local-aarch64 | cand: offsetof(bbf_trust_gate, verify_native_entry_ex) | 32 | 32 | PASS | v1.4 |
| local-aarch64 | cand: offsetof(bbf_trust_gate, verify_descriptor) | 40 | 40 | PASS | v1.4 |
| local-aarch64 | cand: offsetof(bbf_trust_gate, verify_table) | 48 | 48 | PASS | v1.4 (ends at 56) |
| local-aarch64 | cand: offsetof(bbf_trust_gate, lease_runtime) | 56 | 56 | PASS | v1.5 design |
| local-aarch64 | cand: offsetof(bbf_trust_gate, lease_asset) | 64 | 64 | PASS | v1.5 design |
| local-aarch64 | cand: offsetof(bbf_trust_gate, lease_file) | 72 | 72 | PASS | v1.5 design |
| local-aarch64 | cand: offsetof(bbf_trust_gate, lease_inventory) | 80 | 80 | PASS | v1.5 implementation amendment |
| local-aarch64 | cand: offsetof(bbf_trust_gate, list_assets) | 88 | 88 | PASS | v1.5 implementation amendment |
| local-aarch64 | cand: offsetof(bbf_trust_gate, binding_json) | 96 | 96 | PASS | v1.5 implementation amendment |
| local-aarch64 | cand: offsetof(bbf_trust_gate, lease_release) | 104 | 104 | PASS | v1.5 design (design offset 80) |
| local-aarch64 | cand: negotiation truth table (117 members, end-1 absent / end present) | [] | [] | PASS |  |
| local-aarch64 | intc: pointer_bits | 64 | 64 | PASS |  |
| local-aarch64 | intc: sizeof(bbf_ui_account_ops) | 120 | 120 | PASS | P03-D-24 new size 120 |
| local-aarch64 | intc: sizeof(bbf_ui_context) | 248 | 248 | PASS | P03-D-24 context 248 |
| local-aarch64 | intc: BBF_UI_ACCOUNT_OPS_V1_SIZE | 72 | 72 | PASS | P03-D-24 old prefix 72 |
| local-aarch64 | intc: BBF_UI_CONTEXT_V1_SIZE | 224 | 224 | PASS | 1.4.0 context v1 prefix (unchanged by OD-10) |
| local-aarch64 | intc: BBF_CONTRACT_VERSION_MINOR | 5 | 4 | FAIL | INT02 stays 1.4.0 until combined 1.5.0 |
| local-aarch64 | intc: offsetof(bbf_ui_account_ops, user) | 8 | 8 | PASS | 1.4.0 |
| local-aarch64 | intc: offsetof(bbf_ui_account_ops, state) | 16 | 16 | PASS | 1.4.0 |
| local-aarch64 | intc: offsetof(bbf_ui_account_ops, current_json) | 24 | 24 | PASS | 1.4.0 |
| local-aarch64 | intc: offsetof(bbf_ui_account_ops, sign_in) | 32 | 32 | PASS | 1.4.0 |
| local-aarch64 | intc: offsetof(bbf_ui_account_ops, register_account) | 40 | 40 | PASS | 1.4.0 |
| local-aarch64 | intc: offsetof(bbf_ui_account_ops, sign_out) | 48 | 48 | PASS | 1.4.0 |
| local-aarch64 | intc: offsetof(bbf_ui_account_ops, recover) | 56 | 56 | PASS | 1.4.0 |
| local-aarch64 | intc: offsetof(bbf_ui_account_ops, sync_json) | 64 | 64 | PASS | 1.4.0 (ends at 72) |
| local-aarch64 | intc: offsetof(bbf_ui_account_ops, verify_email) | 72 | 72 | PASS | OD-10 |
| local-aarch64 | intc: offsetof(bbf_ui_account_ops, link_workspace) | 80 | 80 | PASS | OD-10 |
| local-aarch64 | intc: offsetof(bbf_ui_account_ops, sync_now) | 88 | 88 | PASS | OD-10 |
| local-aarch64 | intc: offsetof(bbf_ui_account_ops, set_live) | 96 | 96 | PASS | OD-10 |
| local-aarch64 | intc: offsetof(bbf_ui_account_ops, export_start) | 104 | 104 | PASS | OD-10 |
| local-aarch64 | intc: offsetof(bbf_ui_account_ops, status_json) | 112 | 112 | PASS | OD-10 (ends at 120) |
| local-aarch64 | intc: offsetof(bbf_ui_context, workspace_ops) | 224 | 224 | PASS | 1.4.0 OD-6 |
| local-aarch64 | intc: offsetof(bbf_ui_context, account_ops) | 232 | 232 | PASS | 1.4.0 OD-8 |
| local-aarch64 | intc: offsetof(bbf_ui_context, recovery_ops) | 240 | 240 | PASS | 1.4.0 OD-9 (ends at 248) |
| local-aarch64 | intc: negotiation truth table (117 members, end-1 absent / end present) | [] | [] | PASS |  |
| local-aarch64 | prefix frozen(64)->cand(72) bbf_media_v1: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | contracts/v1 frozen media@1 vs candidate |
| local-aarch64 | prefix frozen(32)->cand(32) bbf_engine_v1: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS |  |
| local-aarch64 | prefix frozen(40)->cand(40) bbf_asr_v1: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS |  |
| local-aarch64 | prefix frozen(40)->cand(40) bbf_pcm_source_v1: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS |  |
| local-aarch64 | prefix base(56)->cand(112) bbf_trust_gate: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | v1.4 gate of 53c92ec is a prefix of the v1.5 gate |
| local-aarch64 | prefix base(56)->cand(72) bbf_host_api: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | PR #9 host_api (56) is a prefix of the 1.5.0 host_api |
| local-aarch64 | prefix base(96)->cand(96) bbf_module_desc: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | unchanged |
| local-aarch64 | prefix base(72)->cand(120) bbf_ui_account_ops: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | OD-8 unchanged on the CR-002 branch |
| local-aarch64 | prefix base(248)->cand(248) bbf_ui_context: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | unchanged |
| local-aarch64 | prefix cand(120)->intc(120) bbf_ui_account_ops: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | OD-8 72 B prefix of the OD-10 table |
| local-aarch64 | prefix intc(112)->cand(112) bbf_trust_gate: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | INT02 head has the v1.4 gate: prefix of v1.5 |
| local-aarch64 | prefix intc(72)->cand(72) bbf_host_api: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | INT02 head has the PR #9 host_api: prefix of 1.5.0 |
| local-aarch64 | prefix cand(248)->intc(248) bbf_ui_context: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | identical |

ABI-QA-SUMMARY checks=89 fail=3 platforms=local-aarch64
