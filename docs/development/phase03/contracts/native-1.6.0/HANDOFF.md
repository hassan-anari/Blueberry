# BB-PRODUCT-ADMISSION03 — HANDOFF (final contract closure: native 1.6.0 + shared transcript contract)

Status token: **READY-FOR-FINAL-COORDINATED-ADMISSION** (prepared and verified; nothing admitted, issued, promoted,
signed, activated or merged). Branch `admission/native-1.6.0-candidate`, Draft PR #115 (base `phase03/integration`),
tracking Issue #79; continues ADMISSION02 (executable `ae315eb9`, records `0f2baeff`). Recorded 2026-12-11
(Asia/Tehran +03:30).

Native 1.6.0 passed independent acceptance and is owner-approved (Issue #79 comment 7616874958, items 1-2); its
architecture, ABI, headers, tables and storage limits are **unchanged** here (the 11 native contract files are
byte-identical to `ae315eb9`). This closure touches only the transcript contract, its fixtures and models, the evidence
claim TC-02, the Director producer base, and the pins.

## A. What changed (ADMISSION03)

| Item | Closure | Where |
|---|---|---|
| B-1 precedence | Exact order: R0a..R0d, R1, R2..R10 **part-major**, R11a..c **pair by pair**, R12a..d **part-major** (a part's segments, then its words; per item a before b, c before d), R13a..d, R14. First failing check decides status AND reason; fixtures also give the rule id | `TRANSCRIPT_REF.md` §3 |
| B-1 word ownership | R12d `word_segment`: a word's `segment_id` must be a segment **of its own part** (was folded into `segment_split` and untested) | §3, `cross_part_segment_reference` |
| B-1 fixtures | 63 cases (was 25): 18 mixed-failure cases (one per precedence boundary), cross-part segment reference, `part_size` (a real 291 KB part), word order (within a part; id across parts); every check R0a..R14 decides ≥ 1 case (enforced by `validate.py`) | `contracts/v1/fixtures/transcript/` |
| B-1 parity | Reference model, **independent model** (no shared code, own JCS) and **C model** (TC-06) give identical status, reason and rule on all 63 cases; 12 precedence mutants: 11 refuted, 1 equivalent (R11b/R11c exclusive), 0 surviving | `transcript_ref.py`, `transcript_ref_independent.py`, `test_transcript_conformance.c`, `../transcript-1.0/admission03/` |
| Contiguous-prefix ambiguity | Completeness commitment `transcript_ref.commitment = {scope, extent_us, part_count}` (producer-written in the parts' transaction, carried verbatim) checked by R13; stored set of (`content_id`, `transcript_id`) must equal the referenced set (R14). `missing_last_part_is_undetectable_without_end` (accepted) → `missing_final_part` (refused) | §2, §3 |
| Subrange vs truncation | A subrange is its own producer transcript (`scope requested_range`, own `transcript_id`, committed extent); prefixes fail R13 (commitment kept) or R14 (commitment rewritten) | `ok_requested_subrange`, `prefix_*`, `missing_*` |
| Media P1-P3 | P1 null confidence = unknown, never low or synthesised; P2 `word_timing` set-wide and reported truthfully, edited timing marked as user-edited; P3 provenance set-wide and reported only for a verified complete set. Accepted cases give `expect.confidence` / `expect.provenance` | §4a |
| TC-02 evidence | ADMISSION02's TC-02 text claimed "a tampered row's stored digest differs from the recomputed one" but no check executed it. Now executed: every row carries `tampered`; untampered rows store exactly the recomputed digest, tampered rows differ | `test_transcript_conformance.c` TC-02 |
| Director producer base | `fd131600` → accepted I04 `dc6ec514` (records `3ed1fea5`); three engine files byte-identical; patch `8f23caf4…` unchanged, applies cleanly; result = `6d4f42ad`'s files | `DIRECTOR_0_8_2_PRODUCER_INPUTS.md` §2, §6 |
| Pins | server-ci pin rewritten; independent QA pin: exact `NATIVE_1_6_0` (11, incl. 3 amended files), `TRANSCRIPT_1_0` (5), native operation table | `NATIVE_1_6_0_PINS.md`, `test_qa_contract_compat.py` |
| Agent transition | Trial merge with #116 `2cf695e0` clean; union patch for the QA guard prepared and verified on the merged tree | `AGENT_PIN_TRANSITION.md`, `qa_pin_agent_1_1_0_union.patch` |

Unchanged: one logical project per user project, JCS digests (three, never interchangeable), atomic persistence,
`entity.snapshot_max_bytes` 262 144, ≤ 64 parts, rev-1 immutability, no new operation, no ABI or storage change. The
readers enumerate with the existing `bbf_entity_list_json` and read with `bbf_entity_revision_get_json` (N-1).

## B. Consumer adoption (exact)

### Media — PR #118 (`ph06-ma-i03-transcript-contract`, tested `edc26286`) on PR #101
Items 1-7 of ADMISSION02 §3 stay done. Add:
8. Write `transcript_ref.commitment` in the same `bbf_tx` as the parts: `scope` (`whole_source`, or `requested_range`
   when the user asked for a range), `extent_us` (`{0, end}` for a whole-source set, the requested range otherwise;
   null only for one whole-source part with a null range), `part_count`.
9. Reader (`src/ui/bb_media_tref.c`): R0c, R12d (`word_segment`, own part), R13a..d, R14 (enumerate the content item's
   transcript documents), in the §3 order; keep null confidence unknown (P1), report `word_timing` and provenance from
   the verified set (P2/P3).
10. Re-vendor `contracts/v1/fixtures/transcript/*`, `subtitle_project.v1.json`, `transcript_ref.py`,
    `gen_transcript_conformance.py` verbatim from this PR's executable head; `ma_conformance` must reproduce status,
    reason and rule of all 63 cases with each case's `store_view`, plus `expect.confidence` / `expect.provenance`.
    Regenerate the producer checkpoint (its `transcript_ref` gains `commitment`).

### Subtitle — PR #93 (`phase06/subtitle-studio`, candidate `5981aa85`)
Items 1-8 of ADMISSION02 §3 stay. Add: copy the ref with its `commitment` verbatim (never rebuild, shorten or
re-commit it); verify R0..R14 before open (a reference with an unreferenced stored part, e.g. an engineering copy under
the same `transcript_id`, is refused `unreferenced_part`); show null confidence as unknown and edited timing as
user-edited; re-vendor the fixtures (blob ids checked in CI) and extend `ss_tref_conformance` to all 63 cases (status,
reason, rule). Long-transcript editing stays gated until Media and Subtitle pass and MA-06 D1 passes on the admission head.

### Director — PR #86 / `phase05/director-admission-candidate`
Producer base `dc6ec514` (§A). Re-merge this PR's final head into the atomic candidate (replaces `0f2baeff` in
`afc47751`); the 0.8.2 switch lands with or after this PR, never #86 at 0.8.1 after it. Issuance remains gated by the
workflow's `issuance-gate` until the #79 authorization comment is named, after the final pins are reconciled.

### W04 (#108), Brand (#110/#114)
Unchanged from ADMISSION02 §3.

## C. Verification

Exact executable head **`e76354bfa2bb93b651224072f1a025902db294aa`** (parent `0f2baeff`; pushed with identical SHA through
the Git Data API). This records commit is docs only (`[skip ci]`).

GitHub CI on `e76354bf` (all success, none cancelled):

| Workflow | Run | Result |
|---|---|---|
| phase03-build (Windows x64 release, debug-asserts, stubs) | 48765675844 | success; every leg: `test_transcript_conformance` 696/0 incl. `TC-06 C model: 63/63 cases (status, reason, rule)`; release + debug-asserts: `_storage` 754/0 |
| contracts-v1 | 48765675678 | success: `gen_transcript_conformance --check` current (63 cases, 29 rows); `validate.py` 4392/0, 14 checks, `transcript` 331/0 (reference = independent model on every case, every check R0a..R14 decides ≥ 1 case) |
| qa-phase03-backend-validation | 48765675666 | **success**, 51 passed (`test_delta_is_exactly_the_pinned_files` with the exact `NATIVE_1_6_0` / `TRANSCRIPT_1_0` pins, `test_native_1_6_0_operation_table_is_additive`); the expected ADMISSION02 failure (48692187306) is closed |
| server-ci (real PostgreSQL) | 48765675837 | success, 196 passed / 1 skipped; guard: `contracts/v1 = baseline 001b5419ecad + approved P-1/P-2 delta (35 files)` |
| phase03-e2e | 48765675740 | success |
| phase03-win-e2e | 48765675765 | success |
| phase03-cr002-linux (dispatch; gcc ASan+UBSan and native strict control) | 48765735616 | success (both jobs) |

Local (Linux aarch64, zig cc, Debug + asserts; not a release platform): full rebuild; `ctest -L "contract|interop|storage"`
41/42 — the one failure is `test_storage_contract` timeout, the same sandbox-environment failure as ADMISSION02's
baseline list. Independent model 63/63 (`../transcript-1.0/admission03/independent_model.out`); precedence mutants 12:
11 refuted, 1 equivalent, 0 surviving (`precedence_mutants.out`); C negative control: swapping R12c/R12d with set-wide
membership in TC-06 → 61/63, test FAIL (restored after).

Pins re-computed independently after the push from the GitHub contents API (raw bytes at `e76354bf`): 16/16 equal to
`NATIVE_1_6_0` + `TRANSCRIPT_1_0`. Director: three engine files at `dc6ec514` = `d5cfeb78…`, `a2d1d399…`, `bb8c944a…`;
`director_0_8_2_engine.patch` `8f23caf4…5db` applies cleanly; patched files = `6d4f42ad`'s.

Agent transition (`AGENT_PIN_TRANSITION.md`): trial merge `e76354bf` + `2cf695e0` textually clean; on it the server-ci
guard passes (41 files), the QA guard without the union patch fails on the 6 new Agent files (fail-closed), with
`qa_pin_agent_1_1_0_union.patch` (SHA-256 `5083aedd180acac30a5a18274f71cb4373d60950a8bd2e90f0e46736e007fa45`, applies
to this head's QA test blob `561c967`) it passes: 36 exact pins, 64 HTTP operations = baseline + the five named;
`validate.py` 4501/0.

## D. Not done / limits

- Not done by instruction: no broad Foundation audit, no package issuance (0.8.2 not produced), no separate baseline
  promotion, no production activation, signing, release or merge; no edit of PR #86, #93, #101, #116 or #118.
- Independent QA review of the exact pin values (`NATIVE_1_6_0_PINS.md`) and of this closure is the remaining
  independent act; this record does not claim it. Formal transcript admission is the owner's on Issue #79.
- Media and Subtitle conformance against the revised fixtures is consumer work (§B); their current readers implement
  R0..R12 only and will refuse nothing under R13/R14 until adopted. MA-06 D1 on the admission head is not run here.
- The commitment detects accidental and naive truncation at any time; a writer that rewrites the commitment AND
  deletes the stored parts would break transcript immutability and Content Domain writer authority (§6), which storage
  enforces; no signature is added (none was asked, and none exists for other documents).
- `test_storage_contract` local timeout (environment); Windows legs are the authority.

---

## History — ADMISSION02 handoff (unchanged record)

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
