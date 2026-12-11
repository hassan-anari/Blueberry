# BB-PRODUCT-ADMISSION02 — HANDOFF (native 1.6.0 + shared transcript contract admission candidate)

Status token: **READY-FOR-NATIVE-1.6.0-AND-TRANSCRIPT-ADMISSION** (candidate prepared and verified; NOT admitted).
Branch `admission/native-1.6.0-candidate`, Draft PR #115 (base `phase03/integration`), tracking Issue #79.
Recorded 2026-12-11 (Asia/Tehran +03:30). No official admission, package issuance, promotion, signing, activation or merge.

## 1. Checkpoints (remote)

| Commit | Content |
|---|---|
| `77a2c7d0071952354a2004e4a3213aecf532bd33` | native part: N-1..N-13 public forms (set_authority private), 1.6.0 candidate version, director_view@1 + A1, A1 tests [skip ci] |
| `c6956497b9385b8f50ee0709e7aafcd52b66dd5c` | transcript schema + fixtures + reference rules, mirrors, normative delta, Director 0.8.2 inputs, candidate server-ci pin |
| `ae315eb9cd6437645f1c96c5805f05cf99396d14` | merge of the promoted baseline `phase03/integration` `d41a7017` (BB-UX02-INT01, promoted 2026-12-11 05:04; src/ui, tests/ui, i18n, docs only; no overlap) — **exact executable candidate head** |
| this file | docs-only after the executable head |

## 2. Delivered

- Implemented draft contract delta: `CONTRACT_DELTA_1_6_0.md` (normative, §1 set, §2/§5/§6 option (a)/§7 verbatim,
  §4 director_view@1 + A1) and the code/contract files it lists in §10.
- Shared transcript contract candidate: `../transcript-1.0/TRANSCRIPT_REF.md`, `contracts/v1/schemas/native/subtitle_project.v1.json`,
  `contracts/v1/fixtures/transcript/` (jcs 7 vectors, store 14 rows, 25 ref cases, 7 project bodies + 5 edit cases),
  `tools/contracts/transcript_ref.py`, `gen_transcript_conformance.py`.
- Director: A1 compatibility tests (`test_pkg_native` DV-01..06, `test_interop_abi` DV-ABI, contract fixtures
  `manifest-director-view-*.json`), `DIRECTOR_0_8_2_PRODUCER_INPUTS.md` + `director_0_8_2_engine.patch`. Issuance NOT run.

## 3. Consumer handoffs (exact)

### Media — PR #101 (`ph06-ma-i01-media-workflow`, head `7772735432c46154c7cc86cd4af7558ab508cc21`)
1. Digest basis: `src/ui/bb_media_core.c` `body_sha()` (line ~480, `cJSON_PrintUnformatted`) → SHA-256(JCS) with the core
   canonicaliser (`src/core/bbf_jcs.h` `bbf_jcs_sha256`, already linked by the product) for every transcript and part body.
2. Atomic part-set creation: all part documents (`bbf_entity_create` loop, line ~652) and the Media record that names them in
   one `bbf_tx_begin`/`bbf_tx_commit`; on any failure `bbf_tx_rollback`, nothing stored. Retire `parts_state`
   pending/cleaned and the cleanup path for new sets; keep reading existing engineering records unchanged (no conversion).
3. Drop `parts_set_sha256` from every handoff surface (producer-private, not contract).
4. Transcripts immutable: never `bbf_entity_update` a transcript document; parts at rev 1.
5. Hand Subtitle a `transcript_ref` (`subtitle_project.v1.json#/$defs/TranscriptRef`): ordered parts with `document_id`,
   `rev` 1, `revision_sha256` = the `bbf_rev_ref.sha256` returned by create, `body_sha256`, `range_us`.
6. Conformance suite (new, Media-owned): reproduce `jcs.json`, `store.json` `computed`, and every `cases.json` outcome
   (status + reason, rule order R0..R12) through Media's reader/reassembly; reassembled `ok_three_parts` must equal
   `expect.reassembled` byte-for-byte under JCS.
7. Unchanged: ≤ 64 parts, whole segments, oversize segment refused with nothing stored, `entity.snapshot_max_bytes`.

### Subtitle — PR #93 (`phase06/subtitle-studio`, head `4f71889dac13328f9437e832a14363c0420defd7`)
1. Project = `document` `doc_kind "subtitle_doc"`, `schema "blueberry.subtitle_project.v1"` for every length; retire, for
   admission, D-SS-01 A (`subtitle_compose_request.v1` with embedded transcript) and D-SS-02 (part projects + manifest;
   `44c3b108` stays behind its flag, never admitted). The Studio never writes a transcript.
2. Open: read each part with the exact revision (`bbf_entity_revision_get_json`, N-1, `(rev, sha256)`), verify R0..R12,
   reassemble, apply `edits`; any refusal opens nothing.
3. Compose/export: transcript = reassembled + edits; `transcript_sha256` = SHA-256(JCS(that)); `semantic.overrides` =
   project `overrides`. No engine or operation change.
4. Save: exact-base `(rev, sha256)`; oversize project refused truthfully (storage `BBF_E_ARG`), no limit raise.
5. Import idempotent by (`content_id`, `transcript_id`); different body under the same `transcript_id` → `BBF_E_CONFLICT`.
6. Conformance suite (Subtitle-owned): `cases.json` (status + reason), `projects.json` (schema verdicts via the host
   validator, which already agrees: `test_transcript_conformance` TC-05) and `edit_cases`.
7. Existing engineering documents: read-only, no silent upgrade; explicit re-import creates a new project.
8. Long transcripts stay gated until 6 passes in both Media and Subtitle and the combined MA-06 D1 passes on the admission head.

### Director — PR #86 (`phase05/director-studio`, head `2a56eb5e1270`; executable `fd131600` DS-I03)
Rebase onto the admission head; delete `ENG_CANDIDATES` / `BBF_ENG_DIRECTOR_VIEW` and include `bbf/bbf_interop.h` instead of
the candidate header; then, only after Director delta acceptance and the recorded authorization, apply
`director_0_8_2_engine.patch` and run the designated 0.8.2 producer once (`DIRECTOR_0_8_2_PRODUCER_INPUTS.md`).

### W04 — PR #108 (`phase03/plan-board-detail-w04`, head `ecfc27e775db`)
Wrapper files at `ecfc27e7` are byte-identical to `2a41a133` (git blob ids unchanged). On rebase delete the branch's
`bbf_content_policy.{h,c}`, `_stub.c` and the two tests (now on the admission head); any `bbf_store_set_authority` caller
fails to compile/link and `test_storage_authority_writer_private` fails — UI and fixtures read only (`bbf_store_get_authority`).

### Brand — PR #110 (`phase03/brand-profile-w05`, head `2e0fe2631e9c`)
No native change; may call `bbf_store_get_authority` from the admitted header for the `write` gate. R01 delta acceptance
and #112 unchanged.

## 4. Finite integration sequence against the promoted baseline `d41a7017`

| Step | Action | Exit criterion |
|---|---|---|
| 0 | Owner records on #79: native 1.6.0 (number), A1, transcript candidate (CD-2 + JCS), O-7 (a); authorizes or defers the 0.8.2 run | one comment |
| 1 | QA adds the candidate's 16 `contracts/` files to its independent pin (`server/qa_validation/tests/test_qa_contract_compat.py`); scoped merge approval of PR #115 | all gates green on the exact head; merge → baseline B1 |
| 2 | #108 rebase on B1 (drop duplicates, §3); targeted W04 delta acceptance; integrate | W04 suites on combined head |
| 3 | #110 rebase; R01 delta acceptance; integrate | Brand suites |
| 4 | #86 rebase; Director delta acceptance; designated 0.8.2 run (if authorized); B.2 gates | 0.8.2 identity recorded; 0.8.1 + runtime 0.7.0 bytes re-verified |
| 5 | #101 Media items 1–7; Media conformance | conformance + MA suites |
| 6 | #93 Subtitle items 1–8; combined MA-06 D1 with Media on the integration head | long-transcript gate lifted |
| 7 | Consumer switches (PLAN-01/04/03, Studio) | product slice suites |
| 8 | Release/activation stays closed until the R rows (F-07, F-08, signing) close | — |

## 5. Targeted verification

Local (Linux aarch64 sandbox, zig cc / ziglang 0.17.1, Debug, `-DBB_WERROR=ON -DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON`;
not a release platform):
- Targeted suites PASS: `test_status`, `test_abi`, `test_abi_layout`, `test_stubs`, `test_interop_abi` (DV-ABI),
  `test_interop_validate`, `test_pkg_native` + `_pkgreg_fx` (DV-01..06), `test_pkg_production` (+ `_cr002`),
  `test_pkg_cr002_mech`, `test_storage_policy_api`, `test_storage_d1`, `test_storage_revision`, `test_storage_stage`,
  `test_storage_i02r01`, `test_qa_w02_r01r02`, `test_storage_authority_writer_private`, `test_native_mirror_*` (2),
  `test_transcript_conformance` (103 checks), `test_transcript_conformance_storage` (131 checks).
- Contract tooling: `validate.py --native-abi` 4147 assertions, 0 failed, 14 checks (new `transcript` 88);
  `gen_schema_parity --check`, `gen_jcs_vectors --check`, `gen_transcript_conformance --check` current.
- Full `ctest -LE heavy -j8`: baseline `07efc78e` 136/148 and candidate 142/154; the 11 common failures are identical
  sandbox-environment failures (headless UI timeouts, `test_file`, `qa_e03_n12_validation`, `test_storage_contract`
  timeout, `test_pkg_cr002_interop*`); the remaining difference (`test_ui_workspace` timeout on the candidate,
  `qa_registry_real` on the baseline) passes serially on both. Not a substitute for the Windows legs.
- Director patch: applies to `fd131600`; local engine build emits the 0.8.2 manifest shape (72, `frame_info`); `dir_tests`
  206/2, identical to the unpatched build (configuration-expected failures).

GitHub CI on the exact candidate head `ae315eb9` (PR #115):

| Workflow | Run | Result |
|---|---|---|
| server-ci (real PostgreSQL, candidate contract pin) | 48692187277 | success |
| contracts-v1 | 48692187342 | success |
| phase03-e2e | 48692187250 | success |
| phase03-win-e2e | 48692187314 | success |
| phase03-build (Windows x64 release, debug-asserts, stubs) | 48692187248 | success (all three legs) |
| phase03-cr002-linux (dispatch on `ae315eb9`: gcc ASan+UBSan, native strict control, validate.py with executed ABI) | 48692254878 | success (both jobs) |
| qa-phase03-backend-validation | 48692187306 | **failure, expected**: `test_delta_is_exactly_the_pinned_files` — QA's independent contract pin does not yet list the 16 candidate `contracts/` files; QA-owned path, not edited here; closes at step 1 |

## 6. Known limits / not done

- No Windows run of the patched Director engine; no 0.8.2 package; no physical GUI tests.
- Media and Subtitle C conformance suites are consumer work (§3); here only the shared fixtures, reference rules and
  the core/storage canonicalisers plus the host validator are proven.
- `BBF_CONTRACT_VERSION` "1.6.0" and the server-ci pin are candidate values; refusing the admission drops the branch.

## 7. Next action

Owner decision step 0 on Issue #79.
