> **INT03 (2026-12-13): NATIVE-1.7.0-UNIFIED-INSTALLER-ACCEPTED.** Baseline `c0de6494` (gated `13effd27`) forward-merged as `ce5f81e2`. Accepted executable `8046ab8e`. Run 49035401794: core 127/0/0 reproducible, prep P1–P5 PASS, full matrix U1–U9 45/0/0, boundary 0 hits. Installer artifact 16643435758, inner zip SHA-256 `d42598295f71ad6b89dae5946d40ee0215c17d08bef91b6867ffb37cd2872412`. See `UNIFIED_INSTALLER_INT03.md`. The INT02 text below is kept as history.

# PH09-REL-INT02 — HANDOFF

**Status: UNIFIED-INSTALLER-READY-FOR-FINAL-BASELINE**. This is engineering only: unsigned, test trust, not production, not a release. Nothing has been published, activated, promoted or merged to `main`, and no package has been reissued.

- Draft PR [#124](https://github.com/hassan-anari/Blueberry/pull/124), branch `phase09/release-foundation`.
- Full detail, procedure and acceptance matrix: [UNIFIED_INSTALLER_INT02.md](UNIFIED_INSTALLER_INT02.md).
- Earlier handoffs: [HANDOFF_INT01.md](HANDOFF_INT01.md), [HANDOFF_I02.md](HANDOFF_I02.md), [HANDOFF_I01.md](HANDOFF_I01.md).

## 1. Inputs
- Accepted executable `7e32ecc8c1dacecaa576c79a533347cb399742f2`, records `0cff9ec824edf632b36bb87b5526825f2182855a`, lifecycle 127/127.
- Promoted baseline `829e4509701991bff978d1bd4fa7e8f94f33a032` (BB-PRODUCT-INT04), forward-merged without force.

## 2. Commits
| SHA | What |
|---|---|
| `caa01cf9` | Merge of `829e4509`. The `CMakeLists.txt` conflict was resolved additively. Build identity: Media and Subtitle are now test-trust and part of the recipe. `[skip ci]` |
| `c6995894` | Restricted Draft Release acquisition (`tools/release/acquire_installer_packages.py`); legacy artifact read removed; unified matrix covers 9 packages and 4 modules (dispatch-only); prep job; restricted-boundary job; `INSTALL.txt` procedure |
| `166a240b` | Driver pin restored (phase03-build compile) |
| **`c3dbc4848743dae33c8f53dcfffd94d6bedc8065`** | **Verified executable checkpoint**: bounded formatting in the driver (GCC `format-truncation`) |
| this commit | Records only, `[skip ci]` |

Superseded runs:
- `c6995894` / `166a240b`: phase03-build failed to compile `test_rel_unified_pkg` on Windows. The core job passed 127/0/0 on both.

## 3. CI on `c3dbc484` (attempt 1)
| Run | Result |
|---|---|
| phase09-release [48997649077](https://github.com/hassan-anari/Blueberry/actions/runs/48997649077) | success |
| core job 150706577482 | lifecycle **127 PASS / 0 FAIL / 0 NOT RUN** on the merged baseline; REPRODUCIBLE (tree rc 0, deliverable rc 0) |
| prep job 150706577225 | P1–P5 PASS (see below) |
| unified matrix job 150706578966 | **skipped by design** (dispatch-only; final baseline) |
| restricted-boundary 150709148838 | 84 files, 48 restricted digests, **0 hits**; workflow check PASS |
| phase03-build 48997653503 | success (3/3 jobs) |
| phase03-e2e 48997653521, phase03-win-e2e 48997653450, server-ci 48997653444, contracts-v1 48997653546 (PR) / 48997649158 (push), qa-phase03-backend-validation 48997653453 | success |

Prep job checks:
- **P1:** 5 configurations with 5 distinct build ids: core `b16a574b6d7fb2281` (`engineering-unsigned`); director `bc82055ad478169a8`, media `b5c919ab3283687d2`, subtitle `b1b84dc1288b9e648`, integrated `b7b062e5a08df49da` (all `engineering-test-trust`).
- **P2–P4:** the integrated bundle builds and passes the core-only gate. Test-trust zip: 3,403,218 B, SHA-256 `b70e49ddaf193b875bd3020aa7448521be24c73804caf7ef465818935a308282`, no package member, acquisition procedure present. Not uploaded as an artifact in prep.
- **P5:** acquisition from the Draft Releases verified 9 packages and 9 signatures, then the folder was removed.

Artifacts (run 48997649077):
| Artifact | id | digest |
|---|---|---|
| Deliverable `blueberry-ph09-core-win64-c3dbc4848743` | 16626514267 | `sha256:71e387c0…a9b5` |
| Evidence `blueberry-ph09-evidence-1` | 16626672876 | `sha256:a37ffe8f…d575` |
| Prep evidence `blueberry-ph09-unified-prep-evidence-1` | 16626632476 | `sha256:3c14f718…c668` |
| Fixture (test-trust; not a deliverable) `blueberry-ph09-release-fixture-1` | 16626753772 | `sha256:a59ae6aa…b8` |

Core deliverable: `Blueberry-0.2.0-windows-x64-eng-setup.zip`, SHA-256 `38337f3128b2c10de17544e9266d8d8325dc36035646acb34bfcfec2c5a35348`.

## 4. Not run (by instruction)
The final full unified matrix (U1–U9 + B: Director, Media, ASR, Subtitle) waits for the coordinated Native 1.7.0 baseline.

## 5. Next action (final baseline)
1. Once Native 1.7.0 is promoted to `phase03/integration`, forward-merge its exact head (no force).
2. Push, and confirm the core job (127) and the prep job.
3. Dispatch `phase09-release.yml` with `ref=<exact head>` and `unified_matrix=true` on that same head.
4. Record U1–U9 + B. Expect no NOT RUN entries.
5. No signing, publication, activation, promotion or `main` merge without explicit approval.

## 6. Limitations and conditions
- Unsigned engineering builds; production trust roots are empty. Evidence comes from GitHub-hosted Windows runners only.
- Acquisition is owner-only: drafts need push access, and no credential is embedded.
- Legacy pre-I02 installs remain simulated, as in INT01.
- The Subtitle TEST key is pinned from the repository's public evidence and checked against all 3 Subtitle signatures.
