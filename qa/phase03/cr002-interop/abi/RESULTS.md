# Independent ABI results (PH03-CR002-QA01, Q1)

Method: QA-written generator (`gen_abi_probe.py`) parses the struct bodies of each header tree and emits a C99 program
whose `sizeof`/`offsetof`/macro values and size-negotiation truth table are computed by the compiler and printed when
the program **runs**. No value is taken from the implementer's `test_interop_abi.c`. Trees (exact SHAs, checked in the
workflow): frozen v1 fixture (`contracts/v1/native/bbf_interop_v1.h` + baseline headers), baseline `53c92ec`,
candidate `3b77cfb`, INT02 `ae1ebf1` (OD-10). Comparison: `compare_abi.py` against `abi_expected.json` (sources named per
value) + frozen-prefix equality derived member by member + cross-platform identity.

Executed in QA run **48503920295** (artifacts `qa-cr002-abi-linux` 16381362934, `qa-cr002-windows` 16382066645,
comparison `qa-cr002-abi-results` 16383445034): **275 checks, 0 failures** on
- Windows x64: gcc 16.2.0 (MSYS2 UCRT64, locked toolchain of phase03-build), executed on windows-2025;
- Linux x64: gcc 13.3.0 and clang 18.1.3, executed on ubuntu-24.04.
Full table: `results/ABI_RESULTS.md`; raw outputs: `results/<platform>/<tree>.json`. (QA's local sandbox is aarch64; its
runs are not used.)

| Item | Executed W = L | Criterion | QA verdict |
|---|---|---|---|
| `bbf_trust_gate` v1 / v1.4 prefix | 32 / 56; every baseline member at the same offset | ABI-01 | PASS |
| `BBF_TRUST_GATE_V1_5_SIZE` | **112** (lease_runtime 56 … lease_release 104) | ABI-02: 88 "or the recorded corrected value, identical on both" | PASS with recorded correction; justified (3 extra members, CONTRACT_DELTA §12 item 1) — owner acknowledgement of the 4→7 member amendment required |
| `bbf_host_api` | v1 prefix 56 (8/16/24/32/40/48), module_ctx 56, services 64, size 72 | ABI-01/02 | PASS |
| `bbf_host_services_v1` | 96, 11 members at 8…88 | ABI-02 | PASS |
| `bbf_media_v1` | frozen prefix 64 = fixture; cancel 64; V1_1 72 | ABI-01/02 | PASS |
| engine / asr / pcm_source | 32 / 40 / 40 = frozen fixture | ABI-01 | PASS |
| `bbf_module_desc` | 96, unchanged vs baseline | qa_abi ABI-05 | PASS |
| asset_ref / asset_info / asset_view / runtime_info / engine_call | 56 / 48 / 96 / 40 / 56 | recorded values | PASS (W = L) |
| Size negotiation (`BBF_TABLE_HAS` on 1.5 trees, `BBF_STRUCT_HAS` otherwise) | every member of every {abi,size} table: absent at end−1, present at end (111 candidate members, 53 INT02 members) | ABI-03 | PASS on W and L (matrix ABI-03 requires L; W added) |
| OD-10 `bbf_ui_account_ops` (INT02) | old prefix 72; verify_email 72, link_workspace 80, sync_now 88, set_live 96, export_start 104, status_json 112; size 120 | P03-D-24 | PASS |
| `bbf_ui_context` | 248 (V1 224; 224/232/240) on baseline, candidate and INT02 | P03-D-24 | PASS |
| Contract identity on the reviewed branch | 1.4.0 / minor 4 while the 1.5.0 layouts are present | transition not applied (by instruction) | recorded: layouts ahead of the version identity until the coordinated step |

What this does not cover: run-time behaviour of size negotiation inside the host (ABI-04/05/07, REC-06 — author evidence
in the `cr002_*` markers; E acceptance pending), host-side `media.cancel` use (MX-ABI-06 host side: NOT RUN, no media
test engine).
