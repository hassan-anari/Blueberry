# Proposed guard amendments (PH03-CR002-QA01) — PROPOSALS ONLY, nothing applied

Every proposal below is **not applied** by QA. Original criteria stay authoritative until the owner/E decides; none of
these replaces a failing check with a weaker one. Files named here are E-, F- or A-owned; the owning role applies them
in the coordinated 1.5.0 combined-head change (see `RECONCILIATION_1_5_0.md`).

## G-1 — `tests/acceptance/qa_abi.c` ABI-06: split, do not re-baseline (E-owned)
Original criterion (PR #9 baseline, preserved verbatim in CONTRACT_DELTA §12.11):
`sizeof(bbf_host_api) == 56` and offsets core_api 8, log 16, require 24, path 32, locale 40, network_available 48 —
"bbf_host_api layout equals PR #9 (56 B)".
Implementer edit on #64 (`c714f85`): `BBF_HOST_API_V1_SIZE == 56 && sizeof(bbf_host_api) == 72` + the same offsets.

QA decision: the change of the **total size** is a justified contract consequence (owner OD-1 approved appending
`module_ctx`/`services`; QA independently executed: v1 prefix byte-identical on W and L, `module_ctx` 56, `services` 64,
size 72). The edit as written is **incomplete, not weaker in its v1 part**: it asserts the 1.5.0 total but not the
offsets of the two appended members, and it was made on an E-owned suite under contract identity 1.4.0. Proposed form:
```c
/* ABI-06 (PR #9 criterion, unchanged intent): the frozen v1 host API is the first 56 bytes */
qa_expect("ABI-06", BBF_HOST_API_V1_SIZE == 56 && offsetof(bbf_host_api, core_api) == 8 && offsetof(bbf_host_api, log) == 16 &&
          offsetof(bbf_host_api, require) == 24 && offsetof(bbf_host_api, path) == 32 && offsetof(bbf_host_api, locale) == 40 &&
          offsetof(bbf_host_api, network_available) == 48, "bbf_host_api v1 prefix equals PR #9 (56 B)");
/* ABI-06b (native contract 1.5.0, CR-002 OD-1): appended, size-gated members */
qa_expect("ABI-06b", sizeof(bbf_host_api) == 72 && offsetof(bbf_host_api, module_ctx) == 56 && offsetof(bbf_host_api, services) == 64 &&
          BBF_HOST_API_V1_1_SIZE == 72 && BBF_CONTRACT_VERSION_MINOR >= 5, "bbf_host_api 1.5.0 layout (72 B)");
```
ABI-06b ties the 72-byte layout to contract minor ≥ 5, so it can only pass together with the 1.5.0 transition. It must
land in the same commit as the transition (G-2), never earlier. Naming: references to this check use **QA-ABI-06**;
the acceptance-matrix case about `media@1` cancel is **MX-ABI-06**. Existing IDs are not renumbered.

## G-2 — 1.5.0 version guards cover layouts, not only the version string (F/E-owned)
`contract_1_5_0_transition.patch` changes exactly five assertions (header, `native_abi_test.c` CT_ASSERT on MAJOR/MINOR,
`validate.py` string, `test_status.c` string, `qa_cr003.c` AB-01). None of the authoritative contract guards
(`native_abi_test.c` / `validate.py`, run by contracts-v1) asserts any 1.5.0 layout; only the implementer-owned
`tests/interop/test_interop_abi.c` does. Proposed additions to `tools/contracts/native_abi_test.c` (x64 block):
```c
CT_ASSERT(host_api_v1_prefix, BBF_HOST_API_V1_SIZE == 56 && offsetof(bbf_host_api, module_ctx) == BBF_HOST_API_V1_SIZE);
CT_ASSERT(host_api_1_5, sizeof(bbf_host_api) == 72 && offsetof(bbf_host_api, services) == 64);
CT_ASSERT(media_v1_1, BBF_MEDIA_V1_MIN_SIZE == 64 && offsetof(bbf_media_v1, cancel) == 64 && BBF_MEDIA_V1_1_SIZE == 72);
CT_ASSERT(services_v1, BBF_HOST_SERVICES_V1_SIZE == 96 && offsetof(bbf_host_services_v1, runtime_release) == 88);
CT_ASSERT(gate_prefixes, BBF_TRUST_GATE_V1_SIZE == 32 && BBF_TRUST_GATE_V1_4_SIZE == 56 &&
                         offsetof(bbf_trust_gate, lease_runtime) == 56 && offsetof(bbf_trust_gate, lease_release) == 104 &&
                         BBF_TRUST_GATE_V1_5_SIZE == 112);
/* OD-10 (P03-D-24) at the combined head */
CT_ASSERT(od10, BBF_UI_ACCOUNT_OPS_V1_SIZE == 72 && offsetof(bbf_ui_account_ops, verify_email) == 72 &&
                offsetof(bbf_ui_account_ops, link_workspace) == 80 && offsetof(bbf_ui_account_ops, sync_now) == 88 &&
                offsetof(bbf_ui_account_ops, set_live) == 96 && offsetof(bbf_ui_account_ops, export_start) == 104 &&
                offsetof(bbf_ui_account_ops, status_json) == 112 && sizeof(bbf_ui_account_ops) == 120 &&
                sizeof(bbf_ui_context) == 248);
```
(and the printed JSON should carry these sizes so `validate.py` records them). Exact values: `abi/results/ABI_RESULTS.md`.

## G-3 — deterministic owner close-wait regression check (D/E-owned)
`test_pkg_native` "close while a job waits" sets `release = 1` immediately before `bbf_pkg_close`, so the pre-fix
1 ms bound was only exposed intermittently (Windows quantum). Proposed: add the QA probe `probes/qa_owner_close_wait.c`
(CW-1..3: holder keeps the owner 300 ms after close starts; close must wait; also from a worker; a concurrent waiter
returns OK or closed). It FAILs deterministically on the pre-fix `pkg_owner.c` and PASSes on `3b77cfb` (probes/RESULTS).
Also proposed for D: name the three wait modes (`PKG_WAIT_NEVER 0`, `PKG_WAIT_FOREVER -1`, bounded ms) instead of
literals, so a flag/bound confusion cannot recur.

## G-4 — DLL-13 sanitizer classification rule (`phase03-cr002-linux.yml`, A-owned workflow; criterion E-owned)
The rule classifies whenever `qa_dll` is the only failing test and DLL-13 its only failing check. DLL-13 combines two
conditions (threads/handles/modules flat **and** private growth < 1 MiB), so a thread or handle leak in DLL-13 would also
be classified. Proposed: classify only when the `retention:` line shows threads, handles and modules unchanged **and**
private growth ≤ 8 MiB; print the growth; keep the label "not a pass"; and add a non-sanitizer Linux `qa_dll` run whose
DLL-13 stays strict (QA D4/D5: 4 096 B each). Windows DLL-13 stays authoritative (0 B on `3b77cfb`).

## G-5 — N12-C criterion statement (E-owned; original unchanged)
Keep `bad == 0` (safety) and `ok > 0` (liveness) as they are. Proposed: report them as two named checks
(N12-C-safety, N12-C-liveness) and state that the liveness check is authoritative on the CI runners (Windows x64,
Linux x64 4 vCPU), where both arms show ~90/~500 successful loads per 4 s; on a starved machine (≤ 2 slow vCPU) a
liveness FAIL is recorded as FAIL and classified HARNESS-ENVIRONMENT only with a matched baseline comparison.

## G-6 — CAN-06 and ID-10 restatement (matrix; E/owner decision under Amendment C)
- **CAN-06a (enforceable, keep):** services called with the `module_ctx` of a generation that ended → `BBF_E_STATE`;
  with a fabricated pointer or another host's context → `BBF_E_ARG` (both apply to the `module_ctx` entry points
  `asset_acquire`, `asset_list`, `runtime_acquire`). Lease-object calls (`asset_file_*`, `asset_inventory_json`,
  `runtime_symbol`, `*_release`) after generation end are **not** testable as a refusal: the host force-releases and
  frees those objects at generation end, so a later call is a use-after-free that the magic check cannot make safe
  (documented Amendment C limitation, HANDOFF). *Proposed* for adoption: a `module_ctx` retained from a
  previous generation used after the module was reloaded → `BBF_E_STATE` (currently NOT enforced: the context address is
  reused across generations and `gen` is not checked — REPORT §Q4 F-Q4-1).
- **CAN-06b (not enforceable in-process; reclassified as module contract + documented limitation):** "after the
  call/job returned" (instance-owned leases are valid for the whole generation by Amendment A) and "from an unrelated
  thread" (a module's own threads are legitimate; the host cannot tell them apart). Module obligation instead: join every
  thread before `destroy()` returns (LC-03).
- **ID-10a (enforceable):** fabricated / stale / foreign-host `module_ctx` → refused. **ID-10b (limitation):** module B
  holding module A's genuine `module_ctx` or lease handle is indistinguishable in-process (Amendment C), and the
  lease-object service functions carry no caller identity by ABI design. Owner acknowledgement required; not a pass.
