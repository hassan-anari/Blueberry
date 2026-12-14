# PH03-W04-INT01 — Planning final integration candidate (record)

**Return: `READY-FOR-PLANNING-PROMOTION`**. This is an engineering integration candidate only. It does not promote, admit a contract, change the contract version, or activate anything.

| | |
|---|---|
| Accepted scope | PR #108 executable `ecfc27e775dbe1667b7d644f5cf2b8e7668fb21a`, records `49db483068ce644167a4be6e6e925f60438a5ba9` |
| Acceptance | PH03-W04-QA02 FINAL-PLANNING-CLOSURE-VERDICT, PR #108 comment 7614711129 (ACCEPTED / INTEGRATE) |
| Promoted baseline | `phase03/integration` = `d41a7017fbd09ace46e2f3471980006852e2eaba` (BB-UX02-INT01), unchanged at candidate time |
| Candidate branch | `integration/w04-planning-int01` |
| Merge commit | `a30857137e5eab261a48536c76bb1c55d487f7d1` (parents `d41a7017`, `49db4830`; `--no-ff`, no history rewrite) |
| Native admission | PR #115 (`0f2baeff`, Draft). **Not admitted**: Issue #79 has no recorded 1.6.0 admission |

## 1. Mechanical resolution
- There is one textual conflict: `src/ui/CMakeLists.txt`, the `bb_ui STATIC` source list.
  - It is resolved add-only by taking #108's line, which is the baseline list plus `bb_content_policy.c`.
  - Calendar (`bb_shell_calendar.c`, `bb_calendar.c`) and the Shared UX kit (`bb_ui_kit.c`) are kept.
- Every other path merged without conflict.
- The merge tree differs from `49db4830` only by the baseline's BB-UX02 / INT01 records and evidence (docs and JPEGs).
  - Under `src`, `include`, `tests`, `cmake`, `contracts`, `server`, `assets` and `.github`, it is identical to `ecfc27e7`.
  - So the executable code is the accepted code.

## 2. Board disposition (PLAN-01 at 1600 px)
- The integration disposition is **horizontal board scrolling at 1600×1000**.
- The shared readable 240 px column floor (`bb_layout_board_column`, 240–320 px) is preserved, and no local override is added.
- The accepted edge fade (`bb_board_begin` `.fade_edges = true`, the one-line #109-file delta) is kept.
- With the sidebar expanded, five columns are fully visible and Scheduled sits behind the faded edge.
- R01 owner item (1) is closed by this disposition: no 205 px floor.

## 3. Native 1.6.0 compatibility — one canonical wrapper set
- **Now (not admitted):** the only N-7..N-13 wrapper implementation on the candidate is #108's engineering-candidate set:
  - `include/bbf/bbf_content_policy.h`
  - `src/storage/bbf_content_policy.c`
  - `src/storage/bbf_content_policy_stub.c`
  - their tests
  - `BBF_CONTRACT_VERSION` stays 1.5.0.
- No product code calls `bbf_store_set_authority` or tests `BBF_CONTENT_POLICY_CANDIDATE`.
- **Once admission is recorded on #79 (to be applied by whichever of #115 / the Planning promotion lands second):**
  1. Take #115's admitted versions of the seven add/add files. #108's duplicate candidate wrappers drop out, leaving one canonical set:
     - `include/bbf/bbf_content_policy.h`
     - `src/storage/bbf_content_policy.c`
     - `src/storage/bbf_content_policy_stub.c`
     - `src/storage/CMakeLists.txt`
     - `tests/storage/CMakeLists.txt`
     - `tests/storage/test_storage_policy_api.c`
     - `tests/storage/test_storage_policy_stub.c`
  2. Apply [`INT01_ADMISSION_ADOPTION.patch`](INT01_ADMISSION_ADOPTION.patch):
     - `tests/ui/test_ui_plan_w04.c` sets authority through the storage-private `bb_store_set_authority`, via `src/storage/bb_stg_policy.h`. This is the same pattern as `test_ui_content.c` / `test_ui_calendar.c`.
     - The `src/ui/bb_content_policy.h` comment now names the admitted 1.6.0 forms.
  3. Re-run phase03-build (release, debug-asserts, stubs), phase03-w01-content and phase03-cr002-linux on that head.
- **Pre-verified locally (trial, never pushed):** candidate `a3085713` + merge of #115 `0f2baeff` + steps 1–2 (local commit `b0754bbc`).
  - gcc 14 Debug+asserts: `test_ui_plan_w04`, `test_storage_policy_api`, `test_storage_d1` and `test_storage_authority_writer_private` all pass.
  - Stub configuration: `test_storage_policy_stub`, `test_storage_revision_stub` and `test_storage_authority_writer_private` all pass.

## 4. Records correction
- `R01_CLOSURE.md` §A is corrected (QA02 Q2-2).
  - The Win32 window captures `W04-PLAN-04_restored_*` do not show the D-1 note or Undo, because the fixture restores before navigating.
  - The D-1 evidence is the headless restored captures plus the P06 a11y-tree assertions.
- §D artifact row: `ui-window-w04/` holds 13 PNG captures + 3 UIA TSVs + manifest, not "15 captures".
- The PR #108 R01 comment carries the same overstatement. This record and `R01_CLOSURE.md` supersede it.

## 5. Preserved behaviour
- No stage, revision, restore, Undo, approval, authority or scope code changed in INT01. They are byte-identical to the accepted `ecfc27e7`.
- Contract 1.5.0, `contracts/` and the server are unchanged.

## 6. Targeted local regressions on candidate `a3085713`
Linux aarch64, gcc 14.4, TZ=Asia/Tehran. CI on Windows is authoritative.

| Configuration | Tests | Result |
|---|---|---|
| Debug + asserts | `test_ui_plan_w04` 132/132 (EN `Restored ⁦r2⁩ as new revision ⁦r8⁩`, FA `⁦r2⁩ به‌عنوان نسخهٔ تازهٔ ⁦r13⁩ بازگردانی شد`, board 1600/1280 `scroll=1 colw=240`), `test_ui_content_bounds` 1280/1280 (`issue90 … same=1`), `test_ui_content`, `test_ui_foundation`, `test_ui_i18n`, `test_storage_policy_api`, `test_storage_revision`, `test_storage_stage`, `test_storage_i02r01`, `test_storage_d1` | all pass |
| ASan + UBSan (`-fno-sanitize-recover=undefined`, LSan on) + asserts | same 10 tests | 10/10 pass, zero sanitizer reports |
| Stubs (`BB_FETCH_DEPS=OFF`) | full stub CTest | 67/68. `test_storage_policy_stub` and `test_storage_revision_stub` pass. The only failure is `test_file`, the known sandbox hard-link limitation (passes on Windows; R01 §D) |

## 7. Gates reserved for the final promotion head
Run full combined CI on the exact promotion head: phase03-build, phase03-win-e2e, phase03-e2e, qa-phase03-backend-validation, contracts-v1 and server-ci. Also run phase03-w01-content (W01+W04 window evidence + UIA) and phase03-cr002-linux (G-4 classification of `qa_dll` DLL-13 unchanged).
- Promote by fast-forward of `phase03/integration` from `d41a7017` only. Do not force.
- If the baseline has moved, re-merge first.

## 8. Issue #90 — closure on promotion
Post this on #90 at promotion, then close it as completed:

> Fixed by PR #108 (exact-id B05, `bb_content_last_created()`, first landed in `1b27e95e`), promoted to `phase03/integration` at `<promoted SHA>`. Determinism is by construction: no ordering, sleeps or retries. Evidence: `issue90 … same=1` on Windows w01 release 48689410372, the Linux ASan leg 48689431069, INT01 local Debug and ASan, and the promotion-head runs `<run ids>`.

## 9. Obligations carried forward (unchanged, open)
- **PLAN-03:** handoff only. Batch atomicity option a/b is the owner's decision (`PLAN03_HANDOFF.md`).
- **W-5:** linked approval stays unavailable (`linked_approval_unavailable`). Restore/Undo are unavailable in linked workspaces.
- **Module entries:** PLAN-04's Director, Subtitles, Media and Publish entries stay truthfully disabled. They switch to exact-UUID launch only when #86 / #93 land.
- O-1..O-6, O-7 clock persistence, and the schema 9 / m0009 release decisions.
- F-4 scope.
- The QA02 observations Q2-1 (cui focus-scroll) and Q2-3 (`bb_tpl2` isolate truncation).
- BB-UX02 records the edge-fade line as an owned kit change (UX02 O-1..O-5, L-1..L-3 unchanged).
