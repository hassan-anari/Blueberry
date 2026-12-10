| Platform | Check | Got | Expected | Result | Source |
|---|---|---|---|---|---|
| windows-gcc | cand: pointer_bits | 64 | 64 | PASS |  |
| windows-gcc | cand: sizeof(bbf_media_v1) | 72 | 72 | PASS | ABI-02 design/recorded: media@1 v1.1 = 72 |
| windows-gcc | cand: sizeof(bbf_engine_v1) | 32 | 32 | PASS | ABI-01 frozen |
| windows-gcc | cand: sizeof(bbf_asr_v1) | 40 | 40 | PASS | ABI-01 frozen |
| windows-gcc | cand: sizeof(bbf_host_api) | 72 | 72 | PASS | ABI-02 BBF_HOST_API_V1_1_SIZE 72 (design computed, recorded) |
| windows-gcc | cand: sizeof(bbf_host_services_v1) | 96 | 96 | PASS | ABI-02 design computed, recorded |
| windows-gcc | cand: sizeof(bbf_trust_gate) | 112 | 112 | PASS | ABI-02 recorded corrected value (design 88), CONTRACT_DELTA 12.12 |
| windows-gcc | cand: sizeof(bbf_module_desc) | 96 | 96 | PASS | qa_abi ABI-05 PR #9 frozen |
| windows-gcc | cand: sizeof(bbf_ui_account_ops) | 72 | 72 | PASS | 1.4.0 OD-8 layout on the CR-002 branch (OD-10 not imported) |
| windows-gcc | cand: sizeof(bbf_ui_context) | 248 | 248 | PASS | P03-D-24 context 248 |
| windows-gcc | cand: BBF_MEDIA_V1_MIN_SIZE | 64 | 64 | PASS | ABI-01 |
| windows-gcc | cand: BBF_MEDIA_V1_1_SIZE | 72 | 72 | PASS | ABI-02 |
| windows-gcc | cand: BBF_ENGINE_V1_MIN_SIZE | 32 | 32 | PASS | ABI-01 |
| windows-gcc | cand: BBF_ASR_V1_MIN_SIZE | 40 | 40 | PASS | ABI-01 |
| windows-gcc | cand: BBF_HOST_API_V1_SIZE | 56 | 56 | PASS | ABI-01 / qa_abi ABI-06 original 56 |
| windows-gcc | cand: BBF_HOST_API_V1_1_SIZE | 72 | 72 | PASS | ABI-02 |
| windows-gcc | cand: BBF_HOST_SERVICES_V1_SIZE | 96 | 96 | PASS | ABI-02 |
| windows-gcc | cand: BBF_TRUST_GATE_V1_SIZE | 32 | 32 | PASS | ABI-01 gate v1 32 |
| windows-gcc | cand: BBF_TRUST_GATE_V1_4_SIZE | 56 | 56 | PASS | ABI-01 gate v1.4 56 |
| windows-gcc | cand: BBF_TRUST_GATE_V1_5_SIZE | 112 | 112 | PASS | ABI-02 recorded corrected (design 88) |
| windows-gcc | cand: BBF_MODULE_ABI | 1 | 1 | PASS | unchanged |
| windows-gcc | cand: BBF_CORE_API_VERSION | 1 | 1 | PASS | unchanged |
| windows-gcc | cand: BBF_INTEROP_ABI | 1 | 1 | PASS | unchanged |
| windows-gcc | cand: BBF_INTEROP_MINOR | 1 | 1 | PASS | 1.5.0 interop minor 1 |
| windows-gcc | cand: BBF_CONTRACT_VERSION_MINOR | 4 | 4 | PASS | reviewed branch: transition NOT applied (1.4.0) |
| windows-gcc | cand: offsetof(bbf_media_v1, cancel) | 64 | 64 | PASS | CONTRACT_DELTA 4 |
| windows-gcc | cand: offsetof(bbf_host_api, module_ctx) | 56 | 56 | PASS | CONTRACT_DELTA 5 |
| windows-gcc | cand: offsetof(bbf_host_api, services) | 64 | 64 | PASS | CONTRACT_DELTA 5 |
| windows-gcc | cand: offsetof(bbf_host_services_v1, host_free) | 8 | 8 | PASS |  |
| windows-gcc | cand: offsetof(bbf_host_services_v1, asset_acquire) | 16 | 16 | PASS |  |
| windows-gcc | cand: offsetof(bbf_host_services_v1, asset_file_open) | 24 | 24 | PASS |  |
| windows-gcc | cand: offsetof(bbf_host_services_v1, asset_file_read) | 32 | 32 | PASS |  |
| windows-gcc | cand: offsetof(bbf_host_services_v1, asset_file_close) | 40 | 40 | PASS |  |
| windows-gcc | cand: offsetof(bbf_host_services_v1, asset_inventory_json) | 48 | 48 | PASS |  |
| windows-gcc | cand: offsetof(bbf_host_services_v1, asset_list) | 56 | 56 | PASS |  |
| windows-gcc | cand: offsetof(bbf_host_services_v1, runtime_acquire) | 64 | 64 | PASS |  |
| windows-gcc | cand: offsetof(bbf_host_services_v1, runtime_symbol) | 72 | 72 | PASS |  |
| windows-gcc | cand: offsetof(bbf_host_services_v1, asset_release) | 80 | 80 | PASS |  |
| windows-gcc | cand: offsetof(bbf_host_services_v1, runtime_release) | 88 | 88 | PASS |  |
| windows-gcc | cand: offsetof(bbf_trust_gate, verify_native_entry) | 16 | 16 | PASS | v1 |
| windows-gcc | cand: offsetof(bbf_trust_gate, package_state) | 24 | 24 | PASS | v1 (ends at 32) |
| windows-gcc | cand: offsetof(bbf_trust_gate, verify_native_entry_ex) | 32 | 32 | PASS | v1.4 |
| windows-gcc | cand: offsetof(bbf_trust_gate, verify_descriptor) | 40 | 40 | PASS | v1.4 |
| windows-gcc | cand: offsetof(bbf_trust_gate, verify_table) | 48 | 48 | PASS | v1.4 (ends at 56) |
| windows-gcc | cand: offsetof(bbf_trust_gate, lease_runtime) | 56 | 56 | PASS | v1.5 design |
| windows-gcc | cand: offsetof(bbf_trust_gate, lease_asset) | 64 | 64 | PASS | v1.5 design |
| windows-gcc | cand: offsetof(bbf_trust_gate, lease_file) | 72 | 72 | PASS | v1.5 design |
| windows-gcc | cand: offsetof(bbf_trust_gate, lease_inventory) | 80 | 80 | PASS | v1.5 implementation amendment |
| windows-gcc | cand: offsetof(bbf_trust_gate, list_assets) | 88 | 88 | PASS | v1.5 implementation amendment |
| windows-gcc | cand: offsetof(bbf_trust_gate, binding_json) | 96 | 96 | PASS | v1.5 implementation amendment |
| windows-gcc | cand: offsetof(bbf_trust_gate, lease_release) | 104 | 104 | PASS | v1.5 design (design offset 80) |
| windows-gcc | cand: negotiation truth table (111 members, end-1 absent / end present) | [] | [] | PASS |  |
| windows-gcc | intc: pointer_bits | 64 | 64 | PASS |  |
| windows-gcc | intc: sizeof(bbf_ui_account_ops) | 120 | 120 | PASS | P03-D-24 new size 120 |
| windows-gcc | intc: sizeof(bbf_ui_context) | 248 | 248 | PASS | P03-D-24 context 248 |
| windows-gcc | intc: BBF_UI_ACCOUNT_OPS_V1_SIZE | 72 | 72 | PASS | P03-D-24 old prefix 72 |
| windows-gcc | intc: BBF_UI_CONTEXT_V1_SIZE | 224 | 224 | PASS | 1.4.0 context v1 prefix (unchanged by OD-10) |
| windows-gcc | intc: BBF_CONTRACT_VERSION_MINOR | 4 | 4 | PASS | INT02 stays 1.4.0 until combined 1.5.0 |
| windows-gcc | intc: offsetof(bbf_ui_account_ops, user) | 8 | 8 | PASS | 1.4.0 |
| windows-gcc | intc: offsetof(bbf_ui_account_ops, state) | 16 | 16 | PASS | 1.4.0 |
| windows-gcc | intc: offsetof(bbf_ui_account_ops, current_json) | 24 | 24 | PASS | 1.4.0 |
| windows-gcc | intc: offsetof(bbf_ui_account_ops, sign_in) | 32 | 32 | PASS | 1.4.0 |
| windows-gcc | intc: offsetof(bbf_ui_account_ops, register_account) | 40 | 40 | PASS | 1.4.0 |
| windows-gcc | intc: offsetof(bbf_ui_account_ops, sign_out) | 48 | 48 | PASS | 1.4.0 |
| windows-gcc | intc: offsetof(bbf_ui_account_ops, recover) | 56 | 56 | PASS | 1.4.0 |
| windows-gcc | intc: offsetof(bbf_ui_account_ops, sync_json) | 64 | 64 | PASS | 1.4.0 (ends at 72) |
| windows-gcc | intc: offsetof(bbf_ui_account_ops, verify_email) | 72 | 72 | PASS | OD-10 |
| windows-gcc | intc: offsetof(bbf_ui_account_ops, link_workspace) | 80 | 80 | PASS | OD-10 |
| windows-gcc | intc: offsetof(bbf_ui_account_ops, sync_now) | 88 | 88 | PASS | OD-10 |
| windows-gcc | intc: offsetof(bbf_ui_account_ops, set_live) | 96 | 96 | PASS | OD-10 |
| windows-gcc | intc: offsetof(bbf_ui_account_ops, export_start) | 104 | 104 | PASS | OD-10 |
| windows-gcc | intc: offsetof(bbf_ui_account_ops, status_json) | 112 | 112 | PASS | OD-10 (ends at 120) |
| windows-gcc | intc: offsetof(bbf_ui_context, workspace_ops) | 224 | 224 | PASS | 1.4.0 OD-6 |
| windows-gcc | intc: offsetof(bbf_ui_context, account_ops) | 232 | 232 | PASS | 1.4.0 OD-8 |
| windows-gcc | intc: offsetof(bbf_ui_context, recovery_ops) | 240 | 240 | PASS | 1.4.0 OD-9 (ends at 248) |
| windows-gcc | intc: negotiation truth table (53 members, end-1 absent / end present) | [] | [] | PASS |  |
| windows-gcc | prefix frozen(64)->cand(72) bbf_media_v1: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | contracts/v1 frozen media@1 vs candidate |
| windows-gcc | prefix frozen(32)->cand(32) bbf_engine_v1: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS |  |
| windows-gcc | prefix frozen(40)->cand(40) bbf_asr_v1: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS |  |
| windows-gcc | prefix frozen(40)->cand(40) bbf_pcm_source_v1: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS |  |
| windows-gcc | prefix base(56)->cand(112) bbf_trust_gate: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | v1.4 gate of 53c92ec is a prefix of the v1.5 gate |
| windows-gcc | prefix base(56)->cand(72) bbf_host_api: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | PR #9 host_api (56) is a prefix of the 1.5.0 host_api |
| windows-gcc | prefix base(96)->cand(96) bbf_module_desc: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | unchanged |
| windows-gcc | prefix base(72)->cand(72) bbf_ui_account_ops: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | OD-8 unchanged on the CR-002 branch |
| windows-gcc | prefix base(248)->cand(248) bbf_ui_context: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | unchanged |
| windows-gcc | prefix cand(72)->intc(120) bbf_ui_account_ops: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | OD-8 72 B prefix of the OD-10 table |
| windows-gcc | prefix intc(56)->cand(112) bbf_trust_gate: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | INT02 head has the v1.4 gate: prefix of v1.5 |
| windows-gcc | prefix intc(56)->cand(72) bbf_host_api: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | INT02 head has the PR #9 host_api: prefix of 1.5.0 |
| windows-gcc | prefix cand(248)->intc(248) bbf_ui_context: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | identical |
| linux-gcc | cand: pointer_bits | 64 | 64 | PASS |  |
| linux-gcc | cand: sizeof(bbf_media_v1) | 72 | 72 | PASS | ABI-02 design/recorded: media@1 v1.1 = 72 |
| linux-gcc | cand: sizeof(bbf_engine_v1) | 32 | 32 | PASS | ABI-01 frozen |
| linux-gcc | cand: sizeof(bbf_asr_v1) | 40 | 40 | PASS | ABI-01 frozen |
| linux-gcc | cand: sizeof(bbf_host_api) | 72 | 72 | PASS | ABI-02 BBF_HOST_API_V1_1_SIZE 72 (design computed, recorded) |
| linux-gcc | cand: sizeof(bbf_host_services_v1) | 96 | 96 | PASS | ABI-02 design computed, recorded |
| linux-gcc | cand: sizeof(bbf_trust_gate) | 112 | 112 | PASS | ABI-02 recorded corrected value (design 88), CONTRACT_DELTA 12.12 |
| linux-gcc | cand: sizeof(bbf_module_desc) | 96 | 96 | PASS | qa_abi ABI-05 PR #9 frozen |
| linux-gcc | cand: sizeof(bbf_ui_account_ops) | 72 | 72 | PASS | 1.4.0 OD-8 layout on the CR-002 branch (OD-10 not imported) |
| linux-gcc | cand: sizeof(bbf_ui_context) | 248 | 248 | PASS | P03-D-24 context 248 |
| linux-gcc | cand: BBF_MEDIA_V1_MIN_SIZE | 64 | 64 | PASS | ABI-01 |
| linux-gcc | cand: BBF_MEDIA_V1_1_SIZE | 72 | 72 | PASS | ABI-02 |
| linux-gcc | cand: BBF_ENGINE_V1_MIN_SIZE | 32 | 32 | PASS | ABI-01 |
| linux-gcc | cand: BBF_ASR_V1_MIN_SIZE | 40 | 40 | PASS | ABI-01 |
| linux-gcc | cand: BBF_HOST_API_V1_SIZE | 56 | 56 | PASS | ABI-01 / qa_abi ABI-06 original 56 |
| linux-gcc | cand: BBF_HOST_API_V1_1_SIZE | 72 | 72 | PASS | ABI-02 |
| linux-gcc | cand: BBF_HOST_SERVICES_V1_SIZE | 96 | 96 | PASS | ABI-02 |
| linux-gcc | cand: BBF_TRUST_GATE_V1_SIZE | 32 | 32 | PASS | ABI-01 gate v1 32 |
| linux-gcc | cand: BBF_TRUST_GATE_V1_4_SIZE | 56 | 56 | PASS | ABI-01 gate v1.4 56 |
| linux-gcc | cand: BBF_TRUST_GATE_V1_5_SIZE | 112 | 112 | PASS | ABI-02 recorded corrected (design 88) |
| linux-gcc | cand: BBF_MODULE_ABI | 1 | 1 | PASS | unchanged |
| linux-gcc | cand: BBF_CORE_API_VERSION | 1 | 1 | PASS | unchanged |
| linux-gcc | cand: BBF_INTEROP_ABI | 1 | 1 | PASS | unchanged |
| linux-gcc | cand: BBF_INTEROP_MINOR | 1 | 1 | PASS | 1.5.0 interop minor 1 |
| linux-gcc | cand: BBF_CONTRACT_VERSION_MINOR | 4 | 4 | PASS | reviewed branch: transition NOT applied (1.4.0) |
| linux-gcc | cand: offsetof(bbf_media_v1, cancel) | 64 | 64 | PASS | CONTRACT_DELTA 4 |
| linux-gcc | cand: offsetof(bbf_host_api, module_ctx) | 56 | 56 | PASS | CONTRACT_DELTA 5 |
| linux-gcc | cand: offsetof(bbf_host_api, services) | 64 | 64 | PASS | CONTRACT_DELTA 5 |
| linux-gcc | cand: offsetof(bbf_host_services_v1, host_free) | 8 | 8 | PASS |  |
| linux-gcc | cand: offsetof(bbf_host_services_v1, asset_acquire) | 16 | 16 | PASS |  |
| linux-gcc | cand: offsetof(bbf_host_services_v1, asset_file_open) | 24 | 24 | PASS |  |
| linux-gcc | cand: offsetof(bbf_host_services_v1, asset_file_read) | 32 | 32 | PASS |  |
| linux-gcc | cand: offsetof(bbf_host_services_v1, asset_file_close) | 40 | 40 | PASS |  |
| linux-gcc | cand: offsetof(bbf_host_services_v1, asset_inventory_json) | 48 | 48 | PASS |  |
| linux-gcc | cand: offsetof(bbf_host_services_v1, asset_list) | 56 | 56 | PASS |  |
| linux-gcc | cand: offsetof(bbf_host_services_v1, runtime_acquire) | 64 | 64 | PASS |  |
| linux-gcc | cand: offsetof(bbf_host_services_v1, runtime_symbol) | 72 | 72 | PASS |  |
| linux-gcc | cand: offsetof(bbf_host_services_v1, asset_release) | 80 | 80 | PASS |  |
| linux-gcc | cand: offsetof(bbf_host_services_v1, runtime_release) | 88 | 88 | PASS |  |
| linux-gcc | cand: offsetof(bbf_trust_gate, verify_native_entry) | 16 | 16 | PASS | v1 |
| linux-gcc | cand: offsetof(bbf_trust_gate, package_state) | 24 | 24 | PASS | v1 (ends at 32) |
| linux-gcc | cand: offsetof(bbf_trust_gate, verify_native_entry_ex) | 32 | 32 | PASS | v1.4 |
| linux-gcc | cand: offsetof(bbf_trust_gate, verify_descriptor) | 40 | 40 | PASS | v1.4 |
| linux-gcc | cand: offsetof(bbf_trust_gate, verify_table) | 48 | 48 | PASS | v1.4 (ends at 56) |
| linux-gcc | cand: offsetof(bbf_trust_gate, lease_runtime) | 56 | 56 | PASS | v1.5 design |
| linux-gcc | cand: offsetof(bbf_trust_gate, lease_asset) | 64 | 64 | PASS | v1.5 design |
| linux-gcc | cand: offsetof(bbf_trust_gate, lease_file) | 72 | 72 | PASS | v1.5 design |
| linux-gcc | cand: offsetof(bbf_trust_gate, lease_inventory) | 80 | 80 | PASS | v1.5 implementation amendment |
| linux-gcc | cand: offsetof(bbf_trust_gate, list_assets) | 88 | 88 | PASS | v1.5 implementation amendment |
| linux-gcc | cand: offsetof(bbf_trust_gate, binding_json) | 96 | 96 | PASS | v1.5 implementation amendment |
| linux-gcc | cand: offsetof(bbf_trust_gate, lease_release) | 104 | 104 | PASS | v1.5 design (design offset 80) |
| linux-gcc | cand: negotiation truth table (111 members, end-1 absent / end present) | [] | [] | PASS |  |
| linux-gcc | intc: pointer_bits | 64 | 64 | PASS |  |
| linux-gcc | intc: sizeof(bbf_ui_account_ops) | 120 | 120 | PASS | P03-D-24 new size 120 |
| linux-gcc | intc: sizeof(bbf_ui_context) | 248 | 248 | PASS | P03-D-24 context 248 |
| linux-gcc | intc: BBF_UI_ACCOUNT_OPS_V1_SIZE | 72 | 72 | PASS | P03-D-24 old prefix 72 |
| linux-gcc | intc: BBF_UI_CONTEXT_V1_SIZE | 224 | 224 | PASS | 1.4.0 context v1 prefix (unchanged by OD-10) |
| linux-gcc | intc: BBF_CONTRACT_VERSION_MINOR | 4 | 4 | PASS | INT02 stays 1.4.0 until combined 1.5.0 |
| linux-gcc | intc: offsetof(bbf_ui_account_ops, user) | 8 | 8 | PASS | 1.4.0 |
| linux-gcc | intc: offsetof(bbf_ui_account_ops, state) | 16 | 16 | PASS | 1.4.0 |
| linux-gcc | intc: offsetof(bbf_ui_account_ops, current_json) | 24 | 24 | PASS | 1.4.0 |
| linux-gcc | intc: offsetof(bbf_ui_account_ops, sign_in) | 32 | 32 | PASS | 1.4.0 |
| linux-gcc | intc: offsetof(bbf_ui_account_ops, register_account) | 40 | 40 | PASS | 1.4.0 |
| linux-gcc | intc: offsetof(bbf_ui_account_ops, sign_out) | 48 | 48 | PASS | 1.4.0 |
| linux-gcc | intc: offsetof(bbf_ui_account_ops, recover) | 56 | 56 | PASS | 1.4.0 |
| linux-gcc | intc: offsetof(bbf_ui_account_ops, sync_json) | 64 | 64 | PASS | 1.4.0 (ends at 72) |
| linux-gcc | intc: offsetof(bbf_ui_account_ops, verify_email) | 72 | 72 | PASS | OD-10 |
| linux-gcc | intc: offsetof(bbf_ui_account_ops, link_workspace) | 80 | 80 | PASS | OD-10 |
| linux-gcc | intc: offsetof(bbf_ui_account_ops, sync_now) | 88 | 88 | PASS | OD-10 |
| linux-gcc | intc: offsetof(bbf_ui_account_ops, set_live) | 96 | 96 | PASS | OD-10 |
| linux-gcc | intc: offsetof(bbf_ui_account_ops, export_start) | 104 | 104 | PASS | OD-10 |
| linux-gcc | intc: offsetof(bbf_ui_account_ops, status_json) | 112 | 112 | PASS | OD-10 (ends at 120) |
| linux-gcc | intc: offsetof(bbf_ui_context, workspace_ops) | 224 | 224 | PASS | 1.4.0 OD-6 |
| linux-gcc | intc: offsetof(bbf_ui_context, account_ops) | 232 | 232 | PASS | 1.4.0 OD-8 |
| linux-gcc | intc: offsetof(bbf_ui_context, recovery_ops) | 240 | 240 | PASS | 1.4.0 OD-9 (ends at 248) |
| linux-gcc | intc: negotiation truth table (53 members, end-1 absent / end present) | [] | [] | PASS |  |
| linux-gcc | prefix frozen(64)->cand(72) bbf_media_v1: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | contracts/v1 frozen media@1 vs candidate |
| linux-gcc | prefix frozen(32)->cand(32) bbf_engine_v1: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS |  |
| linux-gcc | prefix frozen(40)->cand(40) bbf_asr_v1: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS |  |
| linux-gcc | prefix frozen(40)->cand(40) bbf_pcm_source_v1: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS |  |
| linux-gcc | prefix base(56)->cand(112) bbf_trust_gate: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | v1.4 gate of 53c92ec is a prefix of the v1.5 gate |
| linux-gcc | prefix base(56)->cand(72) bbf_host_api: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | PR #9 host_api (56) is a prefix of the 1.5.0 host_api |
| linux-gcc | prefix base(96)->cand(96) bbf_module_desc: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | unchanged |
| linux-gcc | prefix base(72)->cand(72) bbf_ui_account_ops: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | OD-8 unchanged on the CR-002 branch |
| linux-gcc | prefix base(248)->cand(248) bbf_ui_context: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | unchanged |
| linux-gcc | prefix cand(72)->intc(120) bbf_ui_account_ops: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | OD-8 72 B prefix of the OD-10 table |
| linux-gcc | prefix intc(56)->cand(112) bbf_trust_gate: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | INT02 head has the v1.4 gate: prefix of v1.5 |
| linux-gcc | prefix intc(56)->cand(72) bbf_host_api: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | INT02 head has the PR #9 host_api: prefix of 1.5.0 |
| linux-gcc | prefix cand(248)->intc(248) bbf_ui_context: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | identical |
| linux-clang | cand: pointer_bits | 64 | 64 | PASS |  |
| linux-clang | cand: sizeof(bbf_media_v1) | 72 | 72 | PASS | ABI-02 design/recorded: media@1 v1.1 = 72 |
| linux-clang | cand: sizeof(bbf_engine_v1) | 32 | 32 | PASS | ABI-01 frozen |
| linux-clang | cand: sizeof(bbf_asr_v1) | 40 | 40 | PASS | ABI-01 frozen |
| linux-clang | cand: sizeof(bbf_host_api) | 72 | 72 | PASS | ABI-02 BBF_HOST_API_V1_1_SIZE 72 (design computed, recorded) |
| linux-clang | cand: sizeof(bbf_host_services_v1) | 96 | 96 | PASS | ABI-02 design computed, recorded |
| linux-clang | cand: sizeof(bbf_trust_gate) | 112 | 112 | PASS | ABI-02 recorded corrected value (design 88), CONTRACT_DELTA 12.12 |
| linux-clang | cand: sizeof(bbf_module_desc) | 96 | 96 | PASS | qa_abi ABI-05 PR #9 frozen |
| linux-clang | cand: sizeof(bbf_ui_account_ops) | 72 | 72 | PASS | 1.4.0 OD-8 layout on the CR-002 branch (OD-10 not imported) |
| linux-clang | cand: sizeof(bbf_ui_context) | 248 | 248 | PASS | P03-D-24 context 248 |
| linux-clang | cand: BBF_MEDIA_V1_MIN_SIZE | 64 | 64 | PASS | ABI-01 |
| linux-clang | cand: BBF_MEDIA_V1_1_SIZE | 72 | 72 | PASS | ABI-02 |
| linux-clang | cand: BBF_ENGINE_V1_MIN_SIZE | 32 | 32 | PASS | ABI-01 |
| linux-clang | cand: BBF_ASR_V1_MIN_SIZE | 40 | 40 | PASS | ABI-01 |
| linux-clang | cand: BBF_HOST_API_V1_SIZE | 56 | 56 | PASS | ABI-01 / qa_abi ABI-06 original 56 |
| linux-clang | cand: BBF_HOST_API_V1_1_SIZE | 72 | 72 | PASS | ABI-02 |
| linux-clang | cand: BBF_HOST_SERVICES_V1_SIZE | 96 | 96 | PASS | ABI-02 |
| linux-clang | cand: BBF_TRUST_GATE_V1_SIZE | 32 | 32 | PASS | ABI-01 gate v1 32 |
| linux-clang | cand: BBF_TRUST_GATE_V1_4_SIZE | 56 | 56 | PASS | ABI-01 gate v1.4 56 |
| linux-clang | cand: BBF_TRUST_GATE_V1_5_SIZE | 112 | 112 | PASS | ABI-02 recorded corrected (design 88) |
| linux-clang | cand: BBF_MODULE_ABI | 1 | 1 | PASS | unchanged |
| linux-clang | cand: BBF_CORE_API_VERSION | 1 | 1 | PASS | unchanged |
| linux-clang | cand: BBF_INTEROP_ABI | 1 | 1 | PASS | unchanged |
| linux-clang | cand: BBF_INTEROP_MINOR | 1 | 1 | PASS | 1.5.0 interop minor 1 |
| linux-clang | cand: BBF_CONTRACT_VERSION_MINOR | 4 | 4 | PASS | reviewed branch: transition NOT applied (1.4.0) |
| linux-clang | cand: offsetof(bbf_media_v1, cancel) | 64 | 64 | PASS | CONTRACT_DELTA 4 |
| linux-clang | cand: offsetof(bbf_host_api, module_ctx) | 56 | 56 | PASS | CONTRACT_DELTA 5 |
| linux-clang | cand: offsetof(bbf_host_api, services) | 64 | 64 | PASS | CONTRACT_DELTA 5 |
| linux-clang | cand: offsetof(bbf_host_services_v1, host_free) | 8 | 8 | PASS |  |
| linux-clang | cand: offsetof(bbf_host_services_v1, asset_acquire) | 16 | 16 | PASS |  |
| linux-clang | cand: offsetof(bbf_host_services_v1, asset_file_open) | 24 | 24 | PASS |  |
| linux-clang | cand: offsetof(bbf_host_services_v1, asset_file_read) | 32 | 32 | PASS |  |
| linux-clang | cand: offsetof(bbf_host_services_v1, asset_file_close) | 40 | 40 | PASS |  |
| linux-clang | cand: offsetof(bbf_host_services_v1, asset_inventory_json) | 48 | 48 | PASS |  |
| linux-clang | cand: offsetof(bbf_host_services_v1, asset_list) | 56 | 56 | PASS |  |
| linux-clang | cand: offsetof(bbf_host_services_v1, runtime_acquire) | 64 | 64 | PASS |  |
| linux-clang | cand: offsetof(bbf_host_services_v1, runtime_symbol) | 72 | 72 | PASS |  |
| linux-clang | cand: offsetof(bbf_host_services_v1, asset_release) | 80 | 80 | PASS |  |
| linux-clang | cand: offsetof(bbf_host_services_v1, runtime_release) | 88 | 88 | PASS |  |
| linux-clang | cand: offsetof(bbf_trust_gate, verify_native_entry) | 16 | 16 | PASS | v1 |
| linux-clang | cand: offsetof(bbf_trust_gate, package_state) | 24 | 24 | PASS | v1 (ends at 32) |
| linux-clang | cand: offsetof(bbf_trust_gate, verify_native_entry_ex) | 32 | 32 | PASS | v1.4 |
| linux-clang | cand: offsetof(bbf_trust_gate, verify_descriptor) | 40 | 40 | PASS | v1.4 |
| linux-clang | cand: offsetof(bbf_trust_gate, verify_table) | 48 | 48 | PASS | v1.4 (ends at 56) |
| linux-clang | cand: offsetof(bbf_trust_gate, lease_runtime) | 56 | 56 | PASS | v1.5 design |
| linux-clang | cand: offsetof(bbf_trust_gate, lease_asset) | 64 | 64 | PASS | v1.5 design |
| linux-clang | cand: offsetof(bbf_trust_gate, lease_file) | 72 | 72 | PASS | v1.5 design |
| linux-clang | cand: offsetof(bbf_trust_gate, lease_inventory) | 80 | 80 | PASS | v1.5 implementation amendment |
| linux-clang | cand: offsetof(bbf_trust_gate, list_assets) | 88 | 88 | PASS | v1.5 implementation amendment |
| linux-clang | cand: offsetof(bbf_trust_gate, binding_json) | 96 | 96 | PASS | v1.5 implementation amendment |
| linux-clang | cand: offsetof(bbf_trust_gate, lease_release) | 104 | 104 | PASS | v1.5 design (design offset 80) |
| linux-clang | cand: negotiation truth table (111 members, end-1 absent / end present) | [] | [] | PASS |  |
| linux-clang | intc: pointer_bits | 64 | 64 | PASS |  |
| linux-clang | intc: sizeof(bbf_ui_account_ops) | 120 | 120 | PASS | P03-D-24 new size 120 |
| linux-clang | intc: sizeof(bbf_ui_context) | 248 | 248 | PASS | P03-D-24 context 248 |
| linux-clang | intc: BBF_UI_ACCOUNT_OPS_V1_SIZE | 72 | 72 | PASS | P03-D-24 old prefix 72 |
| linux-clang | intc: BBF_UI_CONTEXT_V1_SIZE | 224 | 224 | PASS | 1.4.0 context v1 prefix (unchanged by OD-10) |
| linux-clang | intc: BBF_CONTRACT_VERSION_MINOR | 4 | 4 | PASS | INT02 stays 1.4.0 until combined 1.5.0 |
| linux-clang | intc: offsetof(bbf_ui_account_ops, user) | 8 | 8 | PASS | 1.4.0 |
| linux-clang | intc: offsetof(bbf_ui_account_ops, state) | 16 | 16 | PASS | 1.4.0 |
| linux-clang | intc: offsetof(bbf_ui_account_ops, current_json) | 24 | 24 | PASS | 1.4.0 |
| linux-clang | intc: offsetof(bbf_ui_account_ops, sign_in) | 32 | 32 | PASS | 1.4.0 |
| linux-clang | intc: offsetof(bbf_ui_account_ops, register_account) | 40 | 40 | PASS | 1.4.0 |
| linux-clang | intc: offsetof(bbf_ui_account_ops, sign_out) | 48 | 48 | PASS | 1.4.0 |
| linux-clang | intc: offsetof(bbf_ui_account_ops, recover) | 56 | 56 | PASS | 1.4.0 |
| linux-clang | intc: offsetof(bbf_ui_account_ops, sync_json) | 64 | 64 | PASS | 1.4.0 (ends at 72) |
| linux-clang | intc: offsetof(bbf_ui_account_ops, verify_email) | 72 | 72 | PASS | OD-10 |
| linux-clang | intc: offsetof(bbf_ui_account_ops, link_workspace) | 80 | 80 | PASS | OD-10 |
| linux-clang | intc: offsetof(bbf_ui_account_ops, sync_now) | 88 | 88 | PASS | OD-10 |
| linux-clang | intc: offsetof(bbf_ui_account_ops, set_live) | 96 | 96 | PASS | OD-10 |
| linux-clang | intc: offsetof(bbf_ui_account_ops, export_start) | 104 | 104 | PASS | OD-10 |
| linux-clang | intc: offsetof(bbf_ui_account_ops, status_json) | 112 | 112 | PASS | OD-10 (ends at 120) |
| linux-clang | intc: offsetof(bbf_ui_context, workspace_ops) | 224 | 224 | PASS | 1.4.0 OD-6 |
| linux-clang | intc: offsetof(bbf_ui_context, account_ops) | 232 | 232 | PASS | 1.4.0 OD-8 |
| linux-clang | intc: offsetof(bbf_ui_context, recovery_ops) | 240 | 240 | PASS | 1.4.0 OD-9 (ends at 248) |
| linux-clang | intc: negotiation truth table (53 members, end-1 absent / end present) | [] | [] | PASS |  |
| linux-clang | prefix frozen(64)->cand(72) bbf_media_v1: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | contracts/v1 frozen media@1 vs candidate |
| linux-clang | prefix frozen(32)->cand(32) bbf_engine_v1: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS |  |
| linux-clang | prefix frozen(40)->cand(40) bbf_asr_v1: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS |  |
| linux-clang | prefix frozen(40)->cand(40) bbf_pcm_source_v1: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS |  |
| linux-clang | prefix base(56)->cand(112) bbf_trust_gate: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | v1.4 gate of 53c92ec is a prefix of the v1.5 gate |
| linux-clang | prefix base(56)->cand(72) bbf_host_api: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | PR #9 host_api (56) is a prefix of the 1.5.0 host_api |
| linux-clang | prefix base(96)->cand(96) bbf_module_desc: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | unchanged |
| linux-clang | prefix base(72)->cand(72) bbf_ui_account_ops: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | OD-8 unchanged on the CR-002 branch |
| linux-clang | prefix base(248)->cand(248) bbf_ui_context: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | unchanged |
| linux-clang | prefix cand(72)->intc(120) bbf_ui_account_ops: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | OD-8 72 B prefix of the OD-10 table |
| linux-clang | prefix intc(56)->cand(112) bbf_trust_gate: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | INT02 head has the v1.4 gate: prefix of v1.5 |
| linux-clang | prefix intc(56)->cand(72) bbf_host_api: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | INT02 head has the PR #9 host_api: prefix of 1.5.0 |
| linux-clang | prefix cand(248)->intc(248) bbf_ui_context: members/offsets/order equal, size not smaller | ([], True, True) | ([], True, True) | PASS | identical |
| windows-gcc vs linux-gcc | base: identical layouts, macros and negotiation | True | True | PASS |  |
| windows-gcc vs linux-clang | base: identical layouts, macros and negotiation | True | True | PASS |  |
| windows-gcc vs linux-gcc | cand: identical layouts, macros and negotiation | True | True | PASS |  |
| windows-gcc vs linux-clang | cand: identical layouts, macros and negotiation | True | True | PASS |  |
| windows-gcc vs linux-gcc | frozen: identical layouts, macros and negotiation | True | True | PASS |  |
| windows-gcc vs linux-clang | frozen: identical layouts, macros and negotiation | True | True | PASS |  |
| windows-gcc vs linux-gcc | intc: identical layouts, macros and negotiation | True | True | PASS |  |
| windows-gcc vs linux-clang | intc: identical layouts, macros and negotiation | True | True | PASS |  |

ABI-QA-SUMMARY checks=275 fail=0 platforms=windows-gcc,linux-gcc,linux-clang
