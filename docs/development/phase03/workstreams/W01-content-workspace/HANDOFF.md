# PH03-W01 Content Workspace — HANDOFF

**Status: READY-FOR-TARGETED-W01-DELTA-REVIEW** (PH03-W01-R01 remediation of QA PR #77 findings F-01…F-08 and D-1…D-7,
supported slice only). Draft PR #73 → `phase03/integration-candidate`. No merge, no force-push, no deployment, no engine
activation, no network. G-LIVE and G-OWNER remain open.

## R01 identities

| Item | Value |
|---|---|
| Frozen input of R01 | `3a6f727549b68f83761636c81ce604496cc95084` (executable `506236a`) · QA PR #77 head `be5e3e9bd1faf29f9bbeacfd9688cc124f597ff0` |
| R01 commits | 98abb02 (cp1, `[skip ci]`, unverified) → 56cb46a → ab6e3e3 → 99451a8 → **7a0fa41 (final executable)** → docs-only |
| Final executable source | `7a0fa41aae40cfef470b69b70ecfcd2dbea76017` |
| Authoritative Windows CI | phase03-build 48542322766 success: release 130/130 (skipped 0), debug-asserts 130/130 (skipped 0), stubs 61/61, self-test 35/35, UIA 13/13 |
| W01 CI | phase03-w01-content 48542316864 success (release + debug-asserts): content 154/0, bounds 1277/0, real-window 123/0 (10 captures, UIA 2/2) |
| Contract checks | contracts-v1 48542316683 / 48542325419, server-ci 48542325497: success |
| Runnable artifact (separate) | `blueberry-w01-win64-7a0fa41aae40` id 16404696724 sha256:a48ff086040cd498df308a97568f89bc181d5aa8630c590ba3b89dd8677216bf · blueberry.exe sha256:ab16a9731837582e89ec0d3585e21eb462569b438cbd197dea50f695d2b50aa4 |
| Evidence artifacts | `blueberry-w01-evidence-release-1` id 16404481761 sha256:6d88f55e8607393aec370a94e0befa65af827e33a3a36ea0a5f94f8fd04ce61b · `blueberry-w01-evidence-debug-asserts-1` id 16403836574 sha256:d715c802ad7af1d26c9730fe38f4b7c2f1f932e83b55134e01b113caf08ddcd4 (A-CORE run artifacts in REMEDIATION_R01.md) |
| QA probe (unchanged, be5e3e9) | local Linux headless against 7a0fa41: 19/19 PASS, 0 DEFECT (397/0 checks). Windows QA rerun: QA's own workflow (identity-gated to the QA head) — NOT RUN by the author |

Details (finding → correction → test, design D-1…D-7, evidence classes, superseded runs): `REMEDIATION_R01.md`.
Screenshot hashes: `EVIDENCE_SHA256_R01.txt`. F-03 storage/sync invariant: Issue #79 comment
https://github.com/hassan-anari/Blueberry/issues/79#issuecomment-7584677292 (no shared contract change made).

## R01 files

`src/ui/bb_content.{h,c}`, `src/ui/bb_shell_content.c`, `src/ui/bb_shell.c` (header hooks, no tab bar on PLAN-04, test
hook for the self-test shot list + route paths), `src/ui/bb_shell_priv.h` (internal), `assets/i18n/{en,fa}.json`
(new `cnt.*` strings; FA is a B-UI translation pending owner review), `tests/ui/test_ui_content_bounds.c`,
`tests/ui/test_ui_content_window.c` (Windows only), `tests/ui/CMakeLists.txt`, `.github/workflows/phase03-w01-content.yml`
(W01-owned; `phase03-build.yml` untouched). No public header, ABI, storage, migration, server, contract or Agent file.

## R01 next action

Targeted W01 delta review of PR #73 at executable `7a0fa41` (QA may rerun `qa_w01_content` on Windows with its own
workflow). Then: G-OWNER physical owner GUI acceptance with a populated workspace, G-LIVE backend sync E2E, owner
decisions REQ-W01-01…05, Issue #79 brief uniqueness, FA string review.

---

# History: initial delivery (superseded status, kept for the record)

**Status then: READY-FOR-INDEPENDENT-CONTENT-WORKSPACE-REVIEW** (supported slice complete; unsupported requirements listed below).
Draft PR #73 → `phase03/integration-candidate`. No merge, no force-push, no deployment, no engine activation, no network.

## Identities

| Item | Value |
|---|---|
| Base (frozen input) | `ae1ebf1bd69102f6d6ca37c857a4d0865cbc554c` |
| Branch | `phase03/content-workspace` |
| Final executable source revision | `506236ad3c688b99bdb15957bc9ee3dcf4fd320a` |
| Later commits | docs-only (this handoff, acceptance/traceability records, evidence hashes) |
| Windows CI (green) | run 48509989941 — https://github.com/hassan-anari/Blueberry/actions/runs/48509989941 |
| Jobs | release 149025527551 PASS (128/128 CTest, skipped=0, self-test 35/35 screenshots, UIA 13/13); debug-asserts 149025528162 PASS (128/128, skipped=0, 35/35, 13/13); stubs 149025528284 PASS |
| Artifacts | `blueberry-ph03-win64-506236ad3c68` id 16385876321 sha256:ec18e5b30d60d1368070bf2400c6e2dec41ed1c709475f6a448fc99a450f3640 · `blueberry-ph03-evidence-debug-asserts-1` id 16387176046 sha256:eef92323919b4a659615428e8a53750c9ca841089fe303ae036362c354e846be · `blueberry-ph03-evidence-stubs-1` id 16386140910 sha256:a9167429cfe2fb26d19cf1ce4fb68e300d1475e10197ad39a6ba7f3bed592bf5 |
| Screenshots | in the debug-asserts evidence artifact: `evidence/ui/W01_*.png` (21, headless real-storage, rendered on the Windows runner) and `evidence/ui-selftest/PLAN-0*.png` (4, real Win32 window); SHA-256 in `EVIDENCE_SHA256.txt` |
| Superseded red runs (kept) | 48506771795 and 48509109724: GCC `-Werror=format-truncation` in new W01 code / test, fixed by 3fa5aa6 and 506236a |

## Checkpoints (all verified on GitHub)

e4e350e/3aacc90 (cp0 handoff skeleton) → 5ca209c (cp1 implementation matrix) → d430b0f (cp2 board + detail source) →
70a3c15 (cp3 real-storage test) → 563d830 (cp4 i18n/history/self-test shots) → 3fa5aa6 (GCC fix + Agent binding) →
506236a (test GCC fix; final executable) → docs-only.

## What changed

- `src/ui/bb_content.{h,c}` (new, B-UI internal): content model over `bbf_storage_sync.h` 1.4.0 on `bbf_ui_context.workspace/.scope`; JSON readers; brief merge preserving unknown members; revision-aware brief save.
- `src/ui/bb_shell_content.c` (new): PLAN-01 board, PLAN-04 detail.
- `src/ui/bb_router.c`: PLAN-01, PLAN-04 AVAILABLE. `src/ui/bb_shell.c`: dispatch + 4 Windows self-test shots. `bb_shell_priv.h`: internal declarations. `src/ui/CMakeLists.txt`: two sources.
- `assets/i18n/{en,fa}.json`: `cnt.*` keys (FA from the approved prototype where present, otherwise B-UI translation pending owner review).
- `tests/ui/test_ui_content.c` (new, real storage, W01-T01..T13); `tests/ui/test_ui_router.c`: availability 11 → 13 (+ PLAN-01/PLAN-04 asserted, PLAN-02 still NOT_IMPLEMENTED).
- No public header, ABI, storage, migration, Agent, server or contract file changed.

## Records

`IMPLEMENTATION_MATRIX.md` (finite scope, REQ-W01-01..05) · `ACCEPTANCE_MATRIX.md` · `TRACEABILITY.md` · `AGENT_BINDING.md` + `agent_anchors.json` · `EVIDENCE_SHA256.txt`.

## Unsupported / not run (explicit)

- Stage transitions with prerequisite evaluation, stage settings, pillar/assignee/due filters, checklist/dependencies/series, compare/restore, files/relink/external master, bundle export, Contributor read-only role: no admitted interface → shown unavailable; REQ-W01-01..05 in the implementation matrix.
- Approval / Share for review: deferred to Phase 04 (P03-D-26).
- Director / Subtitle Studio / Publish: routes not implemented → disabled with reason.
- Sync after offline edit: proven at storage level only (test drives `push_begin` + exact accepted `push_result`, no server). Live backend sync E2E: NOT RUN in this slice (needs the account/transport composition and a server; INT02 E2E harness scope).
- Physical owner GUI test: NOT RUN (Windows CI window self-test only).
- Layout fidelity: uses existing CUI components/tokens; PLAN-04 header step-row thumbnails/media and card thumbnails/assignee avatars from the design are absent because no admitted data backs them.

## Local engineering signal (not a substitute for CI)

Linux headless, zig cc 0.17.1: `test_ui_content` 154/0; full CTest 125/127 (`test_ui_overlay` timeout only under parallel load, PASS alone; `test_file` sandbox filesystem permission case — both PASS on Windows CI).

## Reproduce

```
cmake -S . -B build -G Ninja -DBB_FETCH_DEPS=ON -DBB_DEPS_DIR=$PWD/deps-cache
cmake --build build --target test_ui_content && ./build/tests/ui/test_ui_content
# Windows CI: gh workflow run phase03-build.yml -f ref=506236ad3c688b99bdb15957bc9ee3dcf4fd320a
```

## Next action

Independent Content Workspace review of PR #73 at `506236a`. Owner decisions needed for REQ-W01-01..05 before PLAN-01 transitions/stage settings or PLAN-04 compare/restore/undo can be built.
