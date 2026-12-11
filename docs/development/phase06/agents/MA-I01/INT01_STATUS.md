# PH06-MA-INT01: Media final contract and presentation integration (status record)

Branch `ph06-ma-int01-media-final`, based on PR #118 records `b906f16e` (executable `edc26286`). Draft engineering
work; no merge, admission, activation, package issuance or QA-gate edit.

**Status: NOT READY. Blocked on coordinated inputs.**

## Done in this step (I03_DISPOSITIONS §2, owner clarification of 2026-12-11)
- `bb_ma_pins_reconcile` (`src/ui/bb_media_core.c`, declared in `bb_media.h`). It is an idempotent re-pin of the four exact
  package identities (runtime, media, asr, model) of every SUCCEEDED record that has a stored transcript. It is keyed by
  (holder `content`, content_id, package_id, version). Only an unreleased `verified` pin satisfies a key. A missing,
  released, `unverified` or `restored` key gets one `bbf_pin_add_verified`. Superseded `unverified` pins of the key are
  then released. It never touches transcript documents, revisions or the `transcript_ref`. The record `message` is
  cleared only when all four keys are verified. A second pass creates and writes nothing.
- Called at workspace open in `bb_shell_media.c`, after `bb_ma_jobs_recover` / `bb_ma_assets_recover`.
- Test-only hook `bb_ma_test_pin_fault(index, crash)` for the post-commit pin loop.
- `ma_tx_test` TX-07 runs on a real bound package registry: a refused pin at each of the 4 positions; a child killed after
  COMMIT before pin 1 and before pin 4; a child killed by storage's own `storage.pinv.after_commit` crash point, which
  leaves an `unverified` pin; plus the no-fault baseline. Each case checks: the set stays committed and verifiable, the
  re-pin creates exactly the missing pins, the compose digest and `transcript_ref` stay byte-identical, the revision
  count is unchanged, and a second reconcile changes nothing.
- Local evidence (Linux aarch64 gcc 14, Debug, `-Werror`): ma_tx_test 85/0 (`repins=8`; TX-01..TX-06 unchanged: 16/4/2).
  Under ASan+UBSan: ma_core_test 249/0, ma_conformance 178/0, ma_tx_test 85/0, no sanitizer report. CI on this branch
  is the authoritative run.

## Step 2: consumer alignment with PR #115 `e76354bf` (provisional; NOT admitted)
- Imported verbatim from `e76354bf` (byte-identical, no edits): `contracts/v1/fixtures/transcript/{cases,store,projects}.json`
  (`jcs.json` unchanged), `contracts/v1/schemas/native/subtitle_project.v1.json`, `TRANSCRIPT_REF.md`,
  `tools/contracts/{transcript_ref,gen_transcript_conformance}.py`. `gen_transcript_conformance.py --check`: current
  (63 cases, 29 rows). No contract pin, QA pin, server-ci guard or `validate.py` file was touched.
- Verifier (`bb_media_tref.c`): normative precedence R0a..R0d, R1, R2..R10 part-major, R11a..c pair by pair, R12a..d
  part-major (R12d `word_segment`: own part only), R13a..d commitment, R14 stored set. R14 enumerates the real store
  (`bb_ma_set_list_store`: `bbf_entity_list_json` document, deleted included; rev 1 read exactly). It returns the
  deciding rule id. Reassembly `source.range_us` = `commitment.extent_us`.
- Producer: writes `commitment {scope, extent_us, part_count}` once, in the same transaction as the parts. Scope is
  `whole_source` unless the engine transcribed a requested range. The record carries it verbatim. An I03 record from
  before the commitment (edc26286) is emitted without one and refused (R0c), never upgraded.
- P1/P2/P3 now come from the contract: null confidence = unknown (never low); `engine.word_timing` reported as stored
  (set-wide, R8); provenance only for a verified complete set. Media's timestamps and the 1.000 s ASR obligation are
  unchanged.
- ma_conformance: MC-03, the 63 cases over the fixture rows restricted to each `store_view`: status, reason AND rule
  all match, plus for accepted cases the compose digest, counts, range, reassembly and P1-P3 report. MC-04 runs the same
  63 over 26 real workspaces (one per `store_view`). MC-05 adds 3 producer cases: final part dropped (`incomplete_set`),
  prefix re-committed (`unreferenced_part`), commitment-less (`commitment`).
- Producer checkpoint regenerated: compose digest unchanged (`be765b99…`); only `transcript_ref` bytes changed (the
  commitment). `check_checkpoint.py` against the e76354bf reference model: 0 failures.
- Local (Linux gcc 14 Debug -Werror): ma_conformance 577/0 (cases 63/63, store_cases 63/63, producer 20, checkpoint
  ok); ma_core_test 249/0; ma_tx_test 85/0 (`repins=8`, re-pin behaviour and TX-07 unchanged).
- Step 1 CI run 48765164806 (479dec29): all four jobs success, Windows included (TX-07 85/0, ma_func F09a-c, ctest
  146/146). No Windows regression.

## Subtitle compatibility (MA-06 D1)
#93 head `b7c8739a` (candidate `5981aa85`) verifies R0..R12 of the earlier candidate (`bb_ss_tref.c`). It has no
commitment check, no R13/R14 and no 63-case run. No #93 checkpoint consumes the e76354bf contract yet. The combined
D1 run against a final-contract-compatible Subtitle checkpoint is therefore blocked on Subtitle's own alignment (owned
by Subtitle; Media does not patch it). The existing MA-06 handoff (pinned 44c3b108, no consumer patch) still runs as
a regression gate.

## Unchanged by instruction
- P1: null confidence stays unknown. The `low_confidence_threshold` wording waits on the final #115 contract.
- P2: timestamps are preserved exactly; no relabel. The 22 words at 1.000 s stay a targeted ASR (H-ASR) obligation.
  Timing-quality metadata waits on the final #115 contract.
- The package identities in `pins.json` and the I03 evidence (`EVIDENCE_I03.md`, run 48755713484) are untouched.

## Pending (blocking READY-FOR-MEDIA-FINAL-COMBINED-ACCEPTANCE)
1. #115 final contract and the owner's recorded admission on #79: B-1, deterministic R11/R12 precedence, and the
   authoritative complete-part-set verification (P3). Media adopts them verbatim, then reruns ma_conformance on the
   regenerated fixtures. The server-ci contract guard and the QA pin test stay failing until then; neither is waived.
2. #117 delivery: its Windows run green, then merge onto this branch with no functional reversion.
3. Forward-integration of the promoted `phase03/integration`, then the combined MA-06 D1 run on #93's compatible
   checkpoint and the real 60-minute run.

## Step 3: PR #117 presentation delta (local aaf6827)
- Merged #117 records 4781b174 (executable b8978b95) with no change to it. There was one conflict, in `tests/media_workflow/ma_targets.cmake`, resolved by keeping both blocks.
- Local Linux results (gcc Debug, -Werror):
  - ma_conformance 577/0 (`--dump checkpoint`, as CI runs it)
  - ma_core_test 249/0
  - ma_tx_test 85/0 (repins 8)
  - ma_present_test 114/0
- The contrast and keyboard gates (text 4.5:1, non-text 3:1, K1–K8, 71 captures) are carried exactly as #117 defines them.

## Step 4: forward-merge of the promoted baseline d64b27b4 (Agent + Shared UX #109 + Calendar)
Conflicts and how each was resolved:
- **i18n en/fa:** union of both key sets. 1229 keys, no duplicates.
- **`bb_shell.c` header, actions, view and selftest hooks:** Media and Calendar both kept. The Media page prepare runs after the shared scroll reset.
- **`bb_shell_jobs.c`:** I04 drawer structure kept, with Shared UX adopted:
  - `bb_ui_kit.h` included.
  - Generic failed rows use `bb_status_text`.
  - Empty states use `bb_status_sentence_s`.
  - The Media engineering code stays only in the Details line.
- **`test_ui_router.c`:** uses the baseline's integrated-route list. Under BB_ENG_MEDIA_WORKFLOW, MEDIA-01 and MEDIA-02 are AVAILABLE and the count is n+2.
- **`test_ui_content_bounds.c`:** takes the baseline's set-difference identity fix (O-1), which supersedes the Media sleep workaround.

Unchanged by this merge:
- No contract, QA pin, server-ci guard or package pin was touched. Pin reconciliation is QA02-C1 plus the coordinated Native integration.

Local results on a fresh build (`build-int`):
- 0 errors and 0 warnings.
- Media suites as in step 3.
- ctest: 156/158 pass. The two non-passes are environment-only, not regressions:
  - `test_file:140`: hardlink append in the sandbox filesystem. It also failed on the pre-merge binary.
  - `test_ui_overlay`: hit the 300 s timeout under -j6 load. It passes alone in 171 s.
