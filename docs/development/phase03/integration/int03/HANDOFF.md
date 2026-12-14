# PH03-INT03-I01 — Combined Native 1.5.0 Foundation Closure — HANDOFF (checkpoint, NOT final acceptance)

Status: **CHECKPOINT** — implementation pushed; authoritative combined CI pending. Final status
`READY-FOR-COMBINED-NATIVE-1.5.0-ACCEPTANCE` only after the CI below is green on the exact head. Issue #71 stays open.

## Identities (verified before modification, 2026-12-10)
PR #55 head `7e316fb7dca6181dd9e8a860608fcc4b05d85875` (= phase03/integration-candidate) · PR #64 executable `097c4b9`, head
`1a3c8bf2fc2345b2756c7698cb47687545ac9c11` · PR #75 `9817c341939b0f8a4e48f7f5e4f76349262e4b74` · PR #74 executable `44ceb89`,
head `d61c44c63b104f70c1e4266f3451bf008afb9ee7` · PR #61 `8b99c51f40cd63f7b6ee3cb839306be9b01e0312`.

## Incorporation record (branch phase03/integration-candidate, no force-push, histories preserved)
| Commit | What |
|---|---|
| `8dd65e2` | merge PR #74 head `d61c44c` (m0008; m0001–m0007 byte-identical to ae1ebf1, re-verified) — no conflict |
| `172c282` | merge PR #64 head `1a3c8bf` — one conflict, `CONTRACT_DELTA_P1_P2.sha256` = exact union (22 lines), every line `sha256sum -c` OK |
| `00b3970` | C-1 classifier fix + 23/23 self-test + QA G-4 controls gate (17/17 required in CI) |
| `a315667` | O-2/O-3 hardening + regression `t_o2_o3` |
| `1876d22` | shared link-body UAF fix + `test_online_link_lifetime` |
| `feb8e69` | the single native 1.5.0 transition (R-1/R-2/G-1/G-2/R-3/R-4, OD-10 per-member negotiation) |
| `8045f0a` | CI wiring: m0008 + storage targets, exact E2E step counts (Linux UI 11, Windows UI 12, backend 17), head-exact push runs, G-3 close-wait test, G-5 N12-C split |
Merge-tree vs head: push runs on phase03/integration-candidate are head-exact; PR #55 `pull_request` runs are merge-tree
runs (merge of the head into phase03/integration) — record both SHAs per run.

## Dispositions
- **C-1** CLOSED by `00b3970`: QA controls unmodified 097c4b9 15/17, corrected 17/17 (`G4_CONTROLS_INT03.md`); real ASan log
  still classified SANITIZER-DIAGNOSTIC = FAIL/inconclusive (not a pass). Deviation from the QA diff: none in logic; the
  summary rule accepts identical copies (CTest `--output-on-failure` echoes qa_dll output; an "exactly once" rule refused
  the real log — tested and rejected).
- **O-2** FIXED (generation identity at publication). **O-3** FIXED (info only after publication). Mutation: 12 checks FAIL.
- **UAF (M1 report, bbf_app_online.c:687)** REPRODUCED at combined `bb_online_link` (lines 537–550) and FIXED; mutation
  (pre-fix order) SIGSEGV. Evidence for the PR #67 owner: this commit + test; M1 changes NOT imported.
- **Storage**: m0008 sha256 `4821406…8ea9`; test_storage_m0008 279/0; M1 mutation 253/26 (exact replay); QA #61 probe
  unmodified 9/1 (P-04, P-04b PASS; P-00 FAIL by design: schema 8). C-STORAGE acknowledgement (STORAGE_CLOSURE §1) carried;
  independent obligations STORAGE_CLOSURE §5 1–5 remain for the acceptance reviewer.
- **Backend guard**: 10 CR-002 files admitted by name + exact digest; controls edited/new/absent FAIL.

## Local evidence (Linux arm64, zig clang 22, Debug+asserts+fault injection; NON-authoritative)
ctest -LE heavy|ui|e2e: 111/113 — `test_file` FAIL (pre-existing sandbox host effect, STORAGE_CLOSURE §3a);
`qa_packages` Bus error twice under ctest, then 0/25 failures standalone on this head and on the base build — sandbox
flake suspected, **must be confirmed by CI** (listed as open item). contract v1 3994/0 · qa_abi 50/0 (ABI-06, ABI-06b PASS)
· test_ui_live_services 99/0 · test_pkg_cr002_mech 351/0 · close-wait CW-1..3 PASS.

## CI (authoritative) — PENDING
Workflows triggered by the push of this head: phase03-build (W release/debug-asserts/stubs + deliverable), phase03-cr002-linux
(L ASan+UBSan with G-4 gate, L native strict), phase03-e2e (real Linux backend), phase03-win-e2e (Windows TLS), contracts-v1,
server-ci (+ qa-phase03-backend-validation on PR #55). Run IDs: to be recorded here.

## Remaining (exact)
1. Record run IDs/outcomes for every workflow on the exact head; per-job test counts; DLL-13 W/L-native strict PASS; ASan
   classification line; E2E step markers 17/11/12.
2. Download deliverable + evidence artifacts, record SHA-256 and links (separate artifacts).
3. Update Issue #71 checklist; post incorporation/disposition comments on PR #55/#64/#74; handoff to independent acceptance.
4. Fix any CI failure truthfully (no re-baselining).

## Known open items
- qa_packages local Bus error (unconfirmed, see above).
- ASan DLL-13 remains FAIL/inconclusive by design (D-06).
