# PH03-W-QA01 — Provenance (independently verified)

Verified by QA on 2026-12-10 from the GitHub API and the downloaded artifact bytes. Nothing was rebuilt to repackage.

## Identities

| Item | Value | Check |
|---|---|---|
| PR | #73 `phase03/content-workspace` → `phase03/integration-candidate`, Draft, open | API |
| PR head (documentation head) | `3a6f727549b68f83761636c81ce604496cc95084` | = PR head sha at review time |
| Executable source | `506236ad3c688b99bdb15957bc9ee3dcf4fd320a` | ancestor of 3a6f727 |
| Delta 506236a..3a6f727 | 4 files, all `docs/development/phase03/workstreams/W01-content-workspace/` (ACCEPTANCE_MATRIX, EVIDENCE_SHA256, HANDOFF, TRACEABILITY) | `git diff --stat` — docs-only confirmed |
| QA branch | `phase03/qa-content-workspace`, created at `3a6f727` | API ref create |
| QA PR | #77 → `phase03/content-workspace`, Draft | API |

## Author run 48509989941

`phase03-build`, `workflow_dispatch`, attempt 1, head_sha `506236ad3c68…`, head_branch `phase03/content-workspace`,
conclusion **success**. Jobs: release 149025527551, debug-asserts 149025528162, stubs 149025528284 — all success.

| Artifact | id | API digest | QA sha256 of downloaded ZIP | Match |
|---|---|---|---|---|
| `blueberry-ph03-win64-506236ad3c68` (product) | 16385876321 | `ec18e5b30d60d1368070bf2400c6e2dec41ed1c709475f6a448fc99a450f3640` | same | ✅ |
| `blueberry-ph03-evidence-debug-asserts-1` | 16387176046 | `eef92323919b4a659615428e8a53750c9ca841089fe303ae036362c354e846be` | same | ✅ |
| `blueberry-ph03-evidence-stubs-1` | 16386140910 | `a9167429cfe2fb26d19cf1ce4fb68e300d1475e10197ad39a6ba7f3bed592bf5` | same | ✅ |

Expiry of all three: 2027-01-09.

### Executable identity

- Inner ZIP `dist/blueberry-ph03-win64-506236ad3c68.zip` sha256 `1ea301fde383c41ebe94b2facdcb079ca21ba71f92bb61ee6a347cb03bc1bd29` = `evidence/SHA256SUMS.txt`.
- `blueberry.exe` sha256 `fc695821ac5f62e9ae59bc3dca9b96e2abdee2bc463578fe10450365c30fe4b6` = `evidence/SHA256SUMS.txt`.
- The exe embeds the ASCII string `506236ad3c688b99bdb15957bc9ee3dcf4fd320a` exactly once; `smoke_version.txt`:
  `blueberry 0.2.0-ph02.dev contract=1.4.0 … platform=windows-x64 channel=engineering source=506236ad…`.

### Reported checks, re-read from the artifacts

| Claim | Evidence | Result |
|---|---|---|
| Release CTest 128/128, skipped 0 | release `ctest-junit.xml` tests=128 failures=0 skipped=0; `100% tests passed out of 128` | ✅ |
| Debug-asserts CTest 128/128, skipped 0 | debug `ctest-junit.xml` tests=128 failures=0 skipped=0 | ✅ |
| Stubs | 61 tests, 0 failures, 8 skipped (listed in `ctest-skipped.txt`, never counted as passed) | ✅ as reported ("PASS") |
| `test_ui_content` 154/0 | release `ctest.log` line `PASS test_ui_content: 154 passed, 0 failed` | ✅ |
| Win32 self-test 35/35, UIA 13/13 | `smoke_gui.txt`: `1622 frames, fonts ok, backend win32, screenshots 35/35 …, uia walks 13/13`, `gui_exit=0` | ✅ |
| 25 screenshot hashes (`EVIDENCE_SHA256.txt`) | `sha256sum -c` in the debug-asserts evidence: **25/25 OK** | ✅ |

### Provenance observations (no relabeling of the author's evidence)

- **P-1 (evidence class).** The two Win32 self-test PLAN screens show **only the "No workspace is open" state**:
  `ui-selftest/PLAN-01_en-dark_1600x1000.png` is byte-identical (sha256 `77ca57c5…`) to the headless
  `ui/W01_PLAN-01_no-workspace_en-dark_1600x1000.png`, and the UIA walks `uia_PLAN-01_en-dark.tsv` /
  `uia_PLAN-04_en-dark.tsv` differ only in the title ("Content board" vs "Content detail"); both carry
  "No workspace is open. Content lives in a workspace and brand." and 43 elements. So the real-window self-test proves
  the routes render in a native window, **not** the populated board, the brief editor or any write on Windows UI.
  Populated/brief/stale/sync screenshots are HEADLESS (CUI software renderer executed on the Windows runner).
- **P-2.** The W01 screenshots in the *release* artifact are not the hashed set: 20 of 21 differ from the debug set
  (random UUIDs/timestamps rendered into the image). `EVIDENCE_SHA256.txt` binds the debug-asserts artifact only, which
  is what HANDOFF.md states. Not a defect; recorded so nobody verifies the wrong artifact.
- **P-3 (artifact separation).** The historical product artifact 16385876321 contains the runnable ZIP **and** the
  release evidence (`dist/` + `evidence/`) in one Actions ZIP. This predates the separation rule of this review; it is
  recorded, not repackaged. The QA workflow publishes its evidence and its runnable reproduction build as separate
  artifacts.
- **Superseded red runs preserved:** 48506771795 (563d830) and 48509109724 (3fa5aa6) — both `phase03-build`
  failure, kept on GitHub; cause per HANDOFF (`-Werror=format-truncation`), fixed by 3fa5aa6 / 506236a.
- Companion runs on 506236a: `contracts-v1` 48509990676 (push) and 48509995673 (PR), `server-ci` 48509995678 — success.


## PH03-W-QA02 provenance (R01)

See DELTA_REVIEW.md §1–§3: a5a3e35 is docs-only over 7a0fa41; five author runs on 7a0fa41 success; artifacts 16404696724 / 16404481761 / 16403836574 / 16403784592 digests verified, runnable exe `ab16a9731837582e89ec0d3585e21eb462569b438cbd197dea50f695d2b50aa4` embeds 7a0fa41; QA run 48555482167 artifacts 16409473804, 16410843411, 16410898705, 16409763626.
