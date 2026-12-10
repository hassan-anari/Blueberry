# Combined native 1.5.0 reconciliation requirements (PH03-CR002-QA01, Q2)

Inputs: #64 `contract_1_5_0_transition.patch` (at `91fee53`, not applied), #55 INT02 docs head
`ae1ebf1bd69102f6d6ca37c857a4d0865cbc554c` (P03-D-24, `OD10_CONTRACT_PROPOSAL.md`), issue #71 (ODR-01/-07, combined
acceptance). QA did **not** apply the transition anywhere. `git apply --check` of the patch succeeds on `3b77cfb` and on
`ae1ebf1` (checked locally, nothing committed).

## R-1 Exactly one version step
- One coordinated change on `phase03/integration-candidate` sets `BBF_CONTRACT_VERSION "1.5.0"`, `_MINOR 5`, `_PATCH 0`,
  containing **both** the CR-002 interop additions and the six OD-10 members (P03-D-24: no standalone INT02 bump,
  no 1.4.1). INT02 stays 1.4.0 and #64 stays 1.4.0 until that change.
- The patch's history comment says "Not included: the PR #55 Phase 03 OD-10 interface candidate". At the combined head
  this sentence **must be replaced** by the OD-10 entry (six members, 72 → 120 B, size-gated) — applying the patch text
  unchanged would record a false history.
- `bbf_ui.h` OD-10 block comment ("PROPOSED … pending owner adoption") must say adopted in 1.5.0 (P03-D-24).

## R-2 Exact version assertions (all five, same commit; each must read 1.5.0/minor 5)
| File | Current (both branches) | Required |
|---|---|---|
| `include/bbf/bbf_contract.h` | `"1.4.0"`, MINOR 4 | `"1.5.0"`, MINOR 5 + history entry per R-1 |
| `tools/contracts/native_abi_test.c` | `CT_ASSERT(contract_major, … MINOR == 4)` | `== 5` |
| `tools/contracts/validate.py` (`check_native`) | `abi["contract_version"] == "1.4.0"` (line 478 on #64, 494 on INT02) | `"1.5.0"` |
| `tests/contract/test_status.c:53` | `"1.4.0"` | `"1.5.0"` |
| `tests/acceptance/qa_cr003.c` AB-01 (E-owned) | `"1.4.0"`, MINOR 4 | `"1.5.0"`, MINOR 5 |
Automatic followers (no edit, must still pass): smoke step / `qa.h` reading the header; `bbf_build()->contract_version`.
Other `1.4.0` literals in tests (`qa_version.c`, `test_activation.c`, `test_upd_update.c`) are package/app versions,
not the contract version, and must **not** change.

## R-3 Exact ABI values to assert at the combined head (x64; QA-executed on Windows gcc 16.2.0 UCRT64, Linux gcc 13.3, Linux clang 18.1 — identical)
CR-002:
| Item | Value |
|---|---|
| `bbf_trust_gate` v1 / v1.4 / v1.5 | 32 / 56 / **112** (design 88; +`lease_inventory` 80, `list_assets` 88, `binding_json` 96) |
| gate v1.5 offsets | `lease_runtime` 56, `lease_asset` 64, `lease_file` 72, `lease_inventory` 80, `list_assets` 88, `binding_json` 96, `lease_release` 104 |
| `bbf_host_api` | v1 56 (offsets 8/16/24/32/40/48 unchanged), `module_ctx` 56, `services` 64, size 72 = `BBF_HOST_API_V1_1_SIZE` |
| `bbf_host_services_v1` | 96; `host_free` 8, `asset_acquire` 16, `asset_file_open` 24, `asset_file_read` 32, `asset_file_close` 40, `asset_inventory_json` 48, `asset_list` 56, `runtime_acquire` 64, `runtime_symbol` 72, `asset_release` 80, `runtime_release` 88 |
| `bbf_media_v1` | min 64 (frozen), `cancel` 64, `BBF_MEDIA_V1_1_SIZE` 72 |
| engine / asr / pcm_source | 32 / 40 / 40, frozen fixture offsets |
| new structs | `asset_ref` 56, `asset_info` 48, `asset_view` 96, `runtime_info` 40, `engine_call` 56 |
OD-10 (P03-D-24):
| Member of `bbf_ui_account_ops` | Offset |
|---|---|
| abi / size / user / state / current_json / sign_in / register_account / sign_out / recover / sync_json (1.4.0) | 0 / 4 / 8 / 16 / 24 / 32 / 40 / 48 / 56 / 64 |
| **old prefix** `BBF_UI_ACCOUNT_OPS_V1_SIZE` | **72** |
| `verify_email` / `link_workspace` / `sync_now` / `set_live` / `export_start` / `status_json` | **72 / 80 / 88 / 96 / 104 / 112** |
| **new size** `sizeof(bbf_ui_account_ops)` | **120** |
| `bbf_ui_context` (unchanged by OD-10) | **248**; `BBF_UI_CONTEXT_V1_SIZE` 224; `workspace_ops` 224, `account_ops` 232, `recovery_ops` 240 |
Required checks: every member offset above executed on W and L (G-2), old-size (72) context accepted with the OD-10
actions shown unavailable (`sync.online_unavailable`) and never called, size-negotiation truth table (end−1 absent / end
present) for each OD-10 member, exact version checks per R-2.

## R-4 Guards that must change with the version (not before)
- QA-ABI-06 split (GUARD_AMENDMENTS G-1) in the same commit; ABI-06b must not pass under 1.4.0.
- `native_abi_test.c` layout CT_ASSERTs for CR-002 and OD-10 (G-2) — today the contracts-v1 guard checks none of them.
- E-QA backend guard `server/qa_validation/tests/test_qa_contract_compat.py::test_delta_is_exactly_the_pinned_files`
  (INT02, patch `81d4de6f`): admit exactly the 10 CR-002 contract files by name **and** exact SHA-256 (ODR-07; no
  pattern). QA-computed digests at `3b77cfb` (identical to #64's re-pinned `CONTRACT_DELTA_P1_P2.sha256` lines):
```
3abb7c286d63c81eb4181314bfa7f874d9871e2464744183e7efcfc4d8bbc7ab  contracts/v1/fixtures/native/index.json
6bcdadc4188b8b00453f085545950dfc1a1309ccb4ba576c241e866d822d7919  contracts/v1/fixtures/native/op-asr-transcribe-request-pinned-invalid.json
06b18e0fc7c719adb00b4e58c8be2ded983ca431d6840e34ad46a54951d13f85  contracts/v1/fixtures/native/op-asr-transcribe-request-pinned.json
92e7565810648c6668f9e9ee1562e550b2feb59f4f4f89fcd7afbcdfeedcfcf2  contracts/v1/fixtures/native/runtime-manifest-ffmpeg.json
23b8c747aecd53c9c37114ea85554ab7104460a2ba70a11867a09a851e941e7a  contracts/v1/fixtures/native/runtime-manifest-interface.json
c05acf7f6dba5f980d11addd211ad434032fff51eeba06cc56cc430dd9625ce5  contracts/v1/fixtures/native/runtime-manifest-shadow-invalid.json
5f797b2105e2ea630a806dd17989d2944e78e55ec8282794cff088a7039a1c8d  contracts/v1/fixtures/native/runtime-manifest-vcrt-system-invalid.json
452a6cb45a4eff81fd8ee1ff6baaec120fe70ff3075cef9ad8bcb52e91aa5ac9  contracts/v1/schemas/native/engine.v1.json
0bdcb27aa2ab7591d92b8580277020c44a0190dc03749c4fe1c8d7a44dc3cd56  contracts/v1/schemas/native/operations.v1.json
e37889948016a7f3e24ad66790c9d18c1e84e5277f0fbd6189da647a79ecbc70  contracts/v1/schemas/native/runtime.v1.json
```
  These digests are valid only if the files are unchanged at the combined head; any later edit needs a new independent
  digest review. The F-owned pin file must carry the union (INT02 O-OD2 2 files + CR-002 10 files), every earlier pin
  unchanged; `contract_delta.py 001b5419…` must pass.

## R-5 Combined acceptance (unchanged obligations, #71)
Native 1.5.0 + N-12/N-13 re-acceptance + storage + contract parity + backend guards (50/50 plus the CR-002 admission) +
Windows TLS + Linux real backend + relevant delta suites, on the exact combined head; #64 mechanism acceptance after its
NOT RUN / PARTIAL cases are completed. No engine activation before that.
