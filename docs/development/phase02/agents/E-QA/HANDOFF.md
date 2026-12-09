# E-QA handoff — Phase 02

- Role: E-QA (independent QA/security/acceptance). Comment label `[PH02][E-QA]` / `[FROM=E-QA]`.
- Branch: `phase02/qa`. Draft PR → `phase02/integration` (number in PR #11 verdict comment). Never PR/merge into main.
- Baseline main `dc5f729…`. Reviewed integration `0b499421cc89db648535dce2583aa41826ffb998`; contract v1.0.0, executable source `b6e0efc1be17e76dab25fe748ec29d8b5767caf5`.
- Previous verified checkpoint: `3de31674239d9927fd5a3f4feec76618b7ce8b33` (E0 prep). Current SHA: see PR comment.
- Owned paths (OWNERSHIP.md @0b49942): `tests/acceptance/**`, `docs/development/phase02/qa/**`, `docs/development/phase02/agents/E-QA/**`.

## Completed
1. E0 prep (checklist, matrix, baseline tool) — 3de3167.
2. Merged `phase02/integration@0b49942` into `phase02/qa` (normal merge, no conflicts; QA files only in E paths).
3. Full independent G0 review → **G0-GO** on `0b49942` — `docs/development/phase02/qa/G0_VERDICT.md`; evidence `docs/development/phase02/qa/evidence/g0/`.
   - Executed: baseline 36/36; Linux build + CTest 8/8; 13 headers C99/C++11; ABI layout + status values identical to PR #9; negative probe 47/47; URL probe (F-02); ownership 66 files 0 conflicts; A's CI 47942131476 inspected; E-dispatched Windows CI 47943656034 on exact 0b49942 success.
   - Findings: F-01 scope register (P1 A), F-02 URL policy UNC/bracket (P1 A), F-03 Debug assert CI (P1 A), F-04 trust_add production policy (P1 D), F-05/F-06 (P2 A), F-07 Windows LLP64 layout assert (P1 A). No P0.

## Status
G0: **GO** (bound to 0b49942; header change ⇒ re-review). A1 review: **A1-GO (conditional)** on `phase02/core@e3de6c7ca79cb47a20171068b07a7e3cd1821471` — `docs/development/phase02/qa/A1_REVIEW.md`. E1: **IN PROGRESS** — suite `tests/acceptance/` (11 CTest suites, label `acceptance`) committed; status `docs/development/phase02/qa/E1_STATUS.md`. Integration 378ec7b merged (docs-only; headers unchanged).

## Commands
```
python3 docs/development/phase02/agents/E-QA/tools/g0_baseline_check.py --repo . --ref <SHA>
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build
gcc -std=c99 -Iinclude/bbf docs/development/phase02/qa/evidence/g0/negative_probe.c build/src/ui/libbb_ui.a build/src/storage/libbb_storage.a build/src/packages/libbb_packages.a build/libbbf_app.a build/libbbf_core.a build/libbbf_platform.a -lpthread
```
Windows: dispatch `phase02-build.yml` with input `ref=<full SHA>`.

## Next action
On explicit owner request: review a candidate PR on its exact head (run `ctest -L acceptance` + Windows dispatch on that head, classify BLOCKED→real results). Fix only QA-side test mistakes. E1b: crash-injection, signed package fixtures, heavy retention once A1/C1/D1 expose hooks. Re-review contract if `include/bbf/**` changes.

## 2026-12-08 A2 review
A2-NO-GO on `phase02/core@5fe18f3e03e0badec4e039919745746ae5572d04` (PR #17). Blockers: F-15 (empty constraint alternative fails open) and F-16 (`bbf_jobs_list` total truncated above 1024). Contract text items F-13/F-14/F-17/F-18/F-19. See `docs/development/phase02/qa/A2_REVIEW.md`. QA changes are in Draft PR #18 (E-REQ-A2-01, new suites qa_jobs_list and qa_version, storage test fixes). Next: re-review the fixed A2 head only on owner or A request.

## 2026-12-08 A2 delta review (CR-001 r3)
A2-NO-GO on `phase02/core@9e0dfdbebd42601f4108a24be6be669025e3a3e9`. F-13, F-15, F-16 and F-17 are RESOLVED. One blocker remains, **F-21**: NT prefixes are compared case-sensitively and the `Global` alias is not handled, so lower-case and `Global` link targets pass `bbf_path_is_local` and reach SMB. Downstream C/B/D conditions are listed separately. See `docs/development/phase02/qa/A2_R3_REVIEW.md`. QA suite: Draft PR #19 (`92ff7f8`).

## 2026-12-08 A2 final delta (F-21, CR-001 r4)
A2-GO for `phase02/core@70e762dd133fd00942e4a0cbbd9e863bb3078eff`. F-21 is resolved. Evidence: R5 `cd0b70d` (run 47988845236, heavy) and A's run 47986047997. Downstream C, B and D conditions remain open. See `docs/development/phase02/qa/A2_R4_REVIEW.md`. QA suite: F14-19..29 in a new Draft PR.

## 2026-12-08 CR-002 review (continuation session; earlier session hit its usage limit)
- Verified remote `phase02/qa@045c671a1b4f1a741f9bd78143013804c7f29f7b` (Draft PR #23) before continuing; F-23 checkpoint (`9cfa928`, `7077680`) preserved.
- **CR-002-NO-GO** on PR #21 `phase02/core-cr002@3c2f22cf27abfddd26b1f0048e9398ac683d84cc`. Review commit R7b `dfaa4ca` (= 3c2f22c + tests/acceptance@045c671, verified byte-identical), Windows run 48080352920: qa_cr002 69 PASS / 1 FAIL (NH-01) in release, debug-asserts and stubs. Blocking F-24 (R), F-25 (S), F-26 (R); F-27 (R), F-28 (R), F-29 (S) P1; F-30, F-31 (S/Rec) P2; F-32 reassessed to P2 (S/Rec). Document `docs/development/phase02/qa/CR002_REVIEW.md` is reconstructed from remote source + CI logs, not recovered. Evidence `docs/development/phase02/qa/evidence/cr002/`.
- Packages checkpoint: `5105a91` fixes qa_pkg_sign.h:48/:73 format-truncation with checked bounded construction (QA-FIXTURE FAIL on any fixture failure; PKS-03 reporting order). R9 `c44f3eb` = PR #16 `2dd15b1` + suite; run 48083730363 heavy: release/debug-asserts 42 tests 0 failed, packages 33/0, packages_signed 19/0, pkg_isolation PASS; stubs 31/0. See `docs/development/phase02/qa/PACKAGES_CHECKPOINT.md`.
- CR-002 regression acceptance (F-24..F-32) added to `qa_cr002.c`; see `tests/acceptance/README.md`. Validated on the defective head: R10 `55cb749` (3c2f22c + suite@197d176), run 48084951308: qa_cr002 73 PASS / 16 FAIL in all three configs, exactly the expected F-24..F-29 cases; positive controls pass. PW-03 did not reach ACCESS_DENIED on the elevated runner (F-29 covered by SRC-02). Production code untouched.
- Next: wait for A's corrected PR #21 head. Then build a review commit (head + tests/acceptance from the current phase02/qa), dispatch `phase02-build.yml` with `ref=<review SHA>` (release, debug-asserts, stubs) and issue the verdict. No CR-002 GO before that.
- Commands: review commits are created with the Git Data API (tree = candidate tree with `tests/acceptance` replaced; parents = candidate head, QA head), then `POST /actions/workflows/phase02-build.yml/dispatches {"ref":"<candidate branch>","inputs":{"ref":"<review SHA>","heavy":true|false}}`.

## 2026-12-08 — CR-002 r2 review (QA PR #24)

- **Verdict:** **CR-002-GO** on PR #21 @ `78780cef7526c661befd38c27dd3f5a534cdb019` (executable source `bc3cbaf`).
- **Review commit:** R11 `e6c0498b78d6f358e3eedce929c78351aa3d2800`.
- **E's run:** heavy run 48095326609, success. qa_cr002 126/0 in release, debug-asserts and stubs.
- **A's run:** 48092221201, re-read independently. qa_cr002 89/0 confirmed.
- **F-24..F-29:** CLOSED. F-30 and F-31 ACCEPTED; live revocation NOT RUN.
- **F-32:** deferral accepted for the non-elevated threat model only. Mandatory pre-release item TD-F32.
- **New findings:**
  - F-33 (P2, before any release): no elevation guard.
  - F-34 (P3): temp name vs header text, and the C settings sweep.
  - F-35 (P3): partial file truncated before header refusal.
  - F-36 (P3, static): WinHTTP handle window.
- **DEC-011:** interface reviewed; implementation NOT ACCEPTED. Conditions D11-1..9.
- **Details:** `docs/development/phase02/qa/CR002_R2_REVIEW.md`.
- **Next for E:** C/D registry implementation review; manual acceptance items.

## 2026-12-08 — Storage PR #15 / Packages PR #16 focused acceptance (QA PR #25)
Baseline `2baa1ed` (phase02/qa fast-forwarded). Candidates: C `d0d3ac6` (code `494667c`), D `d2748c0` (code `893b80e`).
Review-only combined candidate R12e `60a1ef1` (normal merge tree of C+D + tests/acceptance @ `88cc7fa`), run 48151536628.
Verdicts: Storage **GO** (conditions); Packages **conditional GO on interim-json only**, F-38 (P1) in the pkgreg
configuration; combined real registry **NO-GO** (REQ D-09, REQ D-10, CR-C-06 missing; F-38). qa_registry_real 24/0/1 OPEN
(CR-C-06 reproduced). New: F-38 (P1, D + A), F-39 (P2, D). REQ D-11 WINHTTP gate unresolved (A). Details:
`docs/development/phase02/qa/STORAGE_PACKAGES_REVIEW.md`. Next for E: re-run qa_registry_real once D-09/D-10/CR-C-06 land
and D fixes F-38/F-39; then the import gate and heavy soak on the combined tree.

## CR-003 review (2026-12-09) — verdict **CR-003 NO-GO as written; r2 (text only) required**
- Production: PR #26 head `5304c82e6d4a0f987179a723d549bd7bced0084d` (tested source `e8a58a4f5db57f64e88eae136fe70cff185d53a7`, A heavy 48152665343).
- E candidate R13b `3225f7d461be5d8100a70f22a23566b1a1b855de` (= `5304c82` + tests/acceptance @ `690f8f9`); heavy run **48156013623 success** (release/debug-asserts/stubs; qa_cr003 17/0 each; cr002 126/0; abi 49/0; soak PASS). R13 `e5e8cf0` (run 48155281285) superseded: QA holder bug in RS-06 only.
- Review: `docs/development/phase02/qa/CR003_REVIEW.md`; evidence `docs/development/phase02/qa/evidence/cr003/`; new suite `tests/acceptance/qa_cr003.c`.
- Accepted: F-34, F-35, F-37 (Windows), REQ D-11 text, F-36 correction (P3 residual accepted for Phase 02), v1.3.0 additive.
- Required in r2: CR3-01 (P1, downgrade/older build bypasses membership → verified pin of a removed version; require schema increment + S19), CR3-02 (P2, post-restore verification must be three-valued; indeterminate trust never marks versions not installed — F-39). CR3-03/04 (P3 text).
- Unchanged: combined real registry NO-GO; F-38/F-39 open (D); TD-F32/F-33 mandatory pre-release gate; C bounded retry stays until `settings_live_writer_race` re-runs on the integrated tree.
- Next E step (only on owner request): review r2 text; then C/D implementation against S1–S19 + D11-1..9.
- 2026-12-09 r2 delta re-review: **CR-003-GO on exact head `514ca1f47e8d30af2600cb31a5b8429d571bd1fa`**.
  - The delta is text only: header non-comment tokens are identical, and src/tests/cmake/workflow are identical to `e8a58a4`.
  - Headers: C99 per-header compile 38/38 and C++11 all-headers OK (E, local).
  - CR3-01..04 resolved. CR3-05 (P3 editorial): CR-003.md §3 reconcile cell is stale; the header governs.
  - R13b run 48156013623 reused. F-38/F-39 and downstream conditions preserved. CR-003.md §12.

## Combined C+D implementation acceptance (2026-12-09) — verdict **COMBINED C+D GO** on `b24e0bcbc692613021be6c978582c496c4dd45a0`
- Candidate = D's reproducible `089416a` (tree `83d68e0` = clean merge c255576 + 707ef64) + tests/acceptance @ `phase02/qa@019a1ab`; branch `review/e-qa-cr003-combined-final` (review-only).
- Heavy run **48174241266 success**: release 71/71, debug-asserts 71/71, stubs 40/40; real SQLite pkgreg backend; qa_registry_real 41/0; positive WINHTTP gate; isolation; settings_live_writer_race; soak 300 PASS. Superseded 48173168529 (QA `%zu` compile error).
- qa_registry_real v1.3.0: signed legacy fixture + `"{}"` negative control; CR-C-06 via bbf_pin_add_verified (legacy observation kept); public D-09/D-10 entries; new RR-17c..g (F-39 / pending not stale), RR-18 (unscoped bbf_pkg_pin vs removal), RR-19 (newer schema quarantine).
- F-38 and F-39 closed. Combined real-registry NO-GO replaced by GO. Non-blocking N-1..N-4. Details: `docs/development/phase02/qa/CR003_COMBINED_ACCEPTANCE.md`.
- Preserved: TD-F32/F-33 mandatory pre-release gate; manual/release items NOT RUN; production trust roots empty.
