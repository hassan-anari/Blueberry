# PH09-REL-INT02 — Final unified engineering installer preparation

Status: **UNIFIED-INSTALLER-READY-FOR-FINAL-BASELINE** (2026-12-12, +03:30). This is an engineering, test-trust installer path. It is not signed, not a release, not production and not stable. Nothing has been published, promoted, activated or merged to `main`, and no package has been reissued.

The final **full** unified matrix (§4) is deliberately **not run** yet. Edex is preparing the coordinated Native 1.7.0 integration, and the matrix runs once against that final baseline.

## 1. Inputs
| | |
|---|---|
| Accepted release-foundation executable · records | `7e32ecc8c1dacecaa576c79a533347cb399742f2` · `0cff9ec824edf632b36bb87b5526825f2182855a` (127/127 lifecycle, run 48952108485) |
| Promoted baseline (forward-merged, merge commit, no force) | `829e4509701991bff978d1bd4fa7e8f94f33a032` (BB-PRODUCT-INT04: PR #127 + #130, [INT04_COMBINED_PROMOTION.md](../../product/bb-product-i01/INT04_COMBINED_PROMOTION.md)) |
| Canonical inventory | `packaging/distribution/package-inventory.v1.json`, `packaging/distribution/releases.v1.json` |
| Acquisition implementation (one) | `packaging/distribution/recovery/director/stage_from_release.py`, through `acquire_integrated_engineering.py` (pins from `.github/workflows/product-i01-integrated.yml`) |

## 2. Changes (installer only, no product feature)
1. **Forward merge of `829e4509`.** The only conflict was the `BUILD_CONFIG.txt` block in `CMakeLists.txt`. It was resolved additively: the PH09 identity lines are kept and the Subtitle include is added.
2. **Build identity (genuine defect found, fixed).**
   - Before this fix, `BB_TRUST_MODE` became test-trust only for `BB_ENG_DIRECTOR_STUDIO`.
   - `BB_ENG_MEDIA_WORKFLOW` was declared *after* the identity was computed and was missing from the recipe.
   - Result: a Media-only or Subtitle-only build compiles the test-trust package library but was labelled `engineering-unsigned`. Media-on and Media-off builds of one source could share a build id.
   - Fix: any of the three engineering switches now gives `engineering-test-trust`, and both switches are part of the recipe. The Media option is declared before the identity include.
3. **Restricted Draft Release acquisition.**
   - New `tools/release/acquire_installer_packages.py` is a wrapper only. The bytes come from the one acquisition implementation, verified against the release record, the canonical inventory and the gate pins; a mismatch writes nothing.
   - For an *installed* build it adds four things:
     - It refuses a destination inside the installation folder (an extra file there would make the version "damaged" for setup's verifier) or inside the user data root.
     - It writes the Subtitle kit `test_key.json`. This is a public key with a fixed seed, the same value as the repo's subtitle evidence.
     - It checks all 9 signatures against pinned engineering TEST public keys, using the domain `blueberry.package-manifest.v1`.
     - It writes `start-blueberry-engineering.cmd`, which sets `BB_ENG_DIRECTOR_KIT` and `BB_ENG_SUBTITLE_KIT` and starts the launcher.
4. **Legacy artifact dependency removed.**
   - `phase09-release.yml` no longer downloads run 48769611455 / `director-combined-kit`.
   - The unified path never reads an Actions artifact for packages. The token sits in one GET-only step, in jobs with `contents: write`.
   - Tooling comes from a `_trusted` sparse checkout of the workflow commit, with `persist-credentials: false` and no pull_request trigger.
   - A new `restricted-boundary` job scans every artifact of the run (nested zips included) and the workflow trust boundary.
5. **Unified matrix extended to all four modules.**
   - `test_rel_unified_pkg` checks, trusts (test-trust only) and imports 9 accepted packages through `bbf_pkg_import`.
   - It resolves `director_view@1`, `media@1`, `asr@1` and `subtitle@1` through the real native host.
   - `unified_scenarios.py` takes `--eng`, checks that the folder is outside the installation and the data root, expects all 9 packages in the registry, and has no NOT RUN entries left for media or subtitle.
6. **Deliverable text.** `INSTALL.txt` of a test-trust bundle carries the acquisition procedure. The core bundle text is unchanged.

## 3. Engineering deliverable contents
| Deliverable | Contents | Not contained |
|---|---|---|
| Core (`…-eng-setup.zip`, the deliverable) | as accepted in I02/INT01: `blueberry-setup.exe`, `payload/` (`blueberry.exe`, `blueberry-launcher.exe`, `blueberry-setup.exe`, licences), `release-manifest.json`, `INSTALL.txt` | any optional package, test trust |
| Unified engineering test-trust bundle (`…-eng-testtrust-setup.zip`, an engineering test artifact) | the same layout, built with Director + Media + Subtitle and `trust: engineering-test-trust`, `coordination: install.lock/1`, and `INSTALL.txt` with the acquisition procedure; must stay under 8 MiB | any package, manifest/signature, key, credential or model |
| Owner-acquired (local only, never uploaded, cached or committed) | `<dest>/engineering/director` (bb.director 0.8.2, bb.materials.core 1.0.1, bb.assets.interior 1.0.1, combined index), `media/packages/{runtime.ffmpeg-min 8.1.4-bb.4, module.media 1.1.1}`, `asr/module.asr` (module.asr 1.1.0), `subtitle/packages` (bb.subtitle 1.1.0, bb.tpl.core 1.0.0, font.base 1.0.0) + `test_key.json`, `start-blueberry-engineering.cmd` | transcription models (G11), the GPU runtime 0.7.0, semantic runtime/models |

## 4. Installation / import procedure (owner, personal engineering use)
1. Unzip `Blueberry-<v>-windows-x64-eng-testtrust-setup.zip` and run `blueberry-setup.exe install`. This is a per-user install to `%LOCALAPPDATA%\Programs\Blueberry` and needs no admin rights.
2. Acquire the packages. Use a checkout at the build's source SHA and an account with push access, then run: `$env:GH_TOKEN = gh auth token; python tools\release\acquire_installer_packages.py --dest <folder outside both roots>`.
3. Start Blueberry with `<dest>\start-blueberry-engineering.cmd`.
4. Import the packages:
   - Director Studio: **Install engineering packages**.
   - Subtitle Studio: **Install engineering packages**.
   - Packages: import `engineering\media\packages\runtime.ffmpeg-min`, then `module.media`, then `engineering\asr\module.asr`.
5. Updates, repair and rollback are as accepted in I02/INT01. Packages live in the data root's package store and survive all three. Uninstall keeps user data unless `--remove-user-data` is given.

## 5. Acceptance matrix
**Reused, not re-run as a separate acceptance:** lifecycle 127/127 (108 accepted + 3 tamper + 16 S16) at `7e32ecc8`, run 48952108485. The core job still runs on every push. On the merged head it is a regression check of the unchanged installer code, not a new acceptance.

**Targeted preparation checks (this task, job `windows-x64-unified-installer-prep`):**
| ID | Check |
|---|---|
| P1 | Five configurations (core, director, media, subtitle, integrated) give 5 distinct build ids. Core is `engineering-unsigned`; the other 4 are `engineering-test-trust`; all are on channel `engineering`. |
| P2 | The integrated configuration builds (`blueberry`, `launcher`, `setup`) on the merged baseline. |
| P3 | The integrated bundle passes the core-only gate (no optional package). |
| P4 | Deliverable contents: trust and channel, `install.lock/1`, `production`/`release` false, acquisition procedure present, no package member, under 8 MiB. |
| P5 | The owner acquisition procedure, exercised from Draft Releases: 9 packages and 9 signatures verified, folder removed at the end of the step. |
| P6 | Restricted boundary: no restricted byte in any artifact of the run, and the workflow trust check passes. |

**Final full matrix (job `windows-x64-unified-installer-matrix`, dispatch `unified_matrix=true`, run ONLY on the final baseline after Native 1.7.0):**
| ID | Check |
|---|---|
| U1 | Clean per-user install of the integrated N bundle. |
| U2 | Explicit test-trust identity. The unsigned core setup refuses the test-trust bundle (R4). |
| U3 | Core-only bundle. |
| U4 | Acquired folder outside both roots; 9 accepted identities byte-identical; 4 TEST keys; 9 imports through the existing package manager into the installed core. |
| U5 | `--verify` and integrity of every package; registry lists all 9. |
| U6 | Launch, plus `director_view@1`, `media@1`, `asr@1`, `subtitle@1` through the native host. |
| U7 | In-app update N→N+1 (app health check), repair, rollback, with package and module re-checks after each. |
| U8 | Workspace and package store preserved. |
| U9 | Uninstall boundary. |
| B | Restricted boundary over the run. |

## 6. Blockers
None in packaging or installation.

Conditions (not blockers):
- Draft assets are served only to push access, so acquisition is owner-only by design.
- The Subtitle TEST key is pinned from the repository's own public evidence. The product workflow still reads it from retained artifact 16431312166; that is outside the installer path.
- Native 1.7.0 may change the contract version and therefore the build identity, so the final matrix must run on that exact head.
- The Director artifacts retained by INT04 (run 48769611455) are no longer read by this branch's workflows.
