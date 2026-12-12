# PH09-REL-INT03 — Native 1.7.0 unified engineering installer

**Status: NATIVE-1.7.0-UNIFIED-INSTALLER-ACCEPTED** (engineering acceptance). Recorded 2026-12-13.

No production signing, publication, activation, package reissue, promotion, retargeting or `main` merge. Semantic activation (PH06-SEM-ACT01) and Resource Admission (BB-CORE-RA01) are **not** implemented here, and the installer acceptance does not depend on them.

## 1. Exact SHAs
| Role | SHA |
|---|---|
| Promoted baseline (BB-PRODUCT-INT05 records, `phase03/integration`) | `c0de64948a03d074f7ad5817adcf0e39ba2f88e2` |
| Gated executable of that baseline | `13effd277224b245f7a737d44ebba1bb1cf953ad` (ancestor of `c0de6494`, verified) |
| Previous records head (INT02) | `f1851a16b9fce0d94200d8d57fccaf4a9f846827` |
| Forward merge (parents `f1851a16` + `c0de6494`, no conflicts, no force) | `ce5f81e2b849f20186006a47c127c0fb14679a7f` (superseded, see section 2) |
| **Installer candidate / accepted executable** | **`8046ab8e5b9bbe40c92240cc69e719508c182ede`** |
| Records | this commit (`[skip ci]`, docs only) |

Between `829e4509` and `c0de6494`, the nine accepted package identities, their release records, the gate pins and the acquisition implementation are unchanged. The additions are Semantic only: `runtime.semantic-ort` and `bb.semantic.shenavasanj-fp32`. They are out of installer scope; they are not acquired or embedded, and they are covered by the restricted-boundary scan. The contract is now `1.7.0`.

## 2. Superseded run and fix
- Run 49033289802 on `ce5f81e2` was a dispatch with `unified_matrix=true`.
- The core job failed at the build-identity step. Its assertion was hard-coded to contract `1.6.0`, but the build was correctly stamped `1.7.0`.
- Prep, the full matrix (45/0/0) and the boundary job all succeeded in that run. The run is superseded and is not acceptance evidence.
- Fix `8046ab8e` (workflow only): the step now requires `contract == 1.7.0` and cross-checks it against `BBF_CONTRACT_VERSION` in `include/bbf/bbf_contract.h`. The result is recorded as `source_contract` in `build-identity.json`.
- Push-triggered phase09-release runs on both heads were cancelled by the concurrency group in favour of the dispatch. This is expected.

## 3. Acceptance run — phase09-release 49035401794 (workflow_dispatch, `unified_matrix=true`, head `8046ab8e`, success)
| Job | id | Result |
|---|---|---|
| Core-only distribution (reproducible build, installer, lifecycle) | 150829041964 | **127 PASS / 0 FAIL / 0 NOT RUN**; REPRODUCIBLE (tree + deliverable); core-only gate PASS; identity A=B, A≠T, contract 1.7.0 = source |
| Unified targeted preparation | 150829041550 | P1–P5 PASS; 5 configurations, 5 distinct ids; 9 packages, 9 signatures |
| **Unified FULL matrix** | 150829041872 | **45 PASS / 0 FAIL / 0 NOT RUN** |
| Restricted boundary | 150832014021 | 105 files, 51 restricted digests, **0 hits**; workflow check PASS (0 findings) |

The other workflows on `8046ab8e` all passed: phase03-build 49035390283, phase03-e2e 49035390243, phase03-win-e2e 49035390263, server-ci 49035390373, contracts-v1 49035390310 / 49035385081, and qa-phase03-backend-validation 49035390256.

### U1–U9 (matrix job 150829041872, GitHub-hosted Windows runner)
| Step | Checks | Result |
|---|---|---|
| U1 clean install | clean per-user install into an empty profile (`%LOCALAPPDATA%\Programs\Blueberry`) | PASS |
| U2 identity/trust | bundle labelled test-trust; the unsigned setup refuses the test-trust bundle (exit 3); the receipt and runtime are test-trust; build `b745972ca979e3650`, contract 1.7.0, signed=no | PASS (4) |
| U3 core-only payload | the core-only gate holds on the unified bundle (no package, manifest, key or model; Semantic runtime listed as excluded) | PASS |
| U4 acquisition + import | the folder is outside the installation and data roots; the 9 packages are byte-identical to the accepted identities; the 4 TEST keys are accepted; 9 imports return BBF_OK; driver 24 cases, 0 failed | PASS (13) |
| U5 registry | 9 active and verified; product registry diagnosis `current`; 9/9 listed | PASS (11) |
| U6 modules | launch; `director_view@1`, `media@1`, `asr@1`, `subtitle@1` resolved through the native host | PASS (5) |
| U7 update / repair / rollback | in-app update to 0.2.1 staged and confirmed by health check; repair intact; rollback to 0.2.0; packages and modules re-checked after each step | PASS (7) |
| U8 preservation | user workspace (3 files) and installed package store (160 files) preserved | PASS (2) |
| U9 uninstall | `uninstall --remove-user-data` removes the program and the requested data | PASS |

The uninstall and removal boundaries on the core installer come from the same run's lifecycle job:
- S9: uninstall is refused while the app is running.
- S10: uninstall keeps user data by default.
- S12: `--remove-user-data` works, and uninstall is idempotent.
- S14: uninstall removes app-owned files and backups.
- S15: uninstall refuses a foreign receipt, a missing receipt and link containment.
- S16.R3: no data is removed after a partial program removal.

Removal of a single optional package is not a separate U step. Package removal stays covered by the accepted package-manager suites.

## 4. Artifact provenance (run 49035401794)
| Artifact | id | Artifact digest | Content |
|---|---|---|---|
| **Unified engineering installer** `blueberry-ph09-unified-ENGINEERING-TEST-TRUST-win64-8046ab8e…` | 16643435758 | `sha256:a33878e80cd905bd26536db830888db7f2472f44ad1b0f114529bba7e1c4614d` | `Blueberry-0.2.0-windows-x64-eng-testtrust-setup.zip`, 3,658,234 B, SHA-256 `d42598295f71ad6b89dae5946d40ee0215c17d08bef91b6867ffb37cd2872412` (identical in the prep and matrix jobs); 20 members; build `b745972ca979e3650`; expires 2026-12-26 UTC |
| Core deliverable `blueberry-ph09-core-win64-8046ab8e5b9b` | 16643515025 | `sha256:1ceb7b721d83a466d20a64fd25bfe6f438dad6d8ec305d250d4d94d4bc1289e3` | `Blueberry-0.2.0-windows-x64-eng-setup.zip`, 3,393,942 B, SHA-256 `f6a0de87f9571d4d3ec87535542a9998e024295769256b007d1c2d5f12595e3e`; build `b2b95702f9f7d3ef2`, `engineering-unsigned` |
| Core evidence `blueberry-ph09-evidence-1` | 16643146677 | `sha256:62883d0059b1087e6074bfcd6ddca1b33d6d9e478a47fb0b7c9c17905dc9a622` | |
| Prep evidence | 16643196766 | `sha256:32526e272047ff0674f776028c26109a8fb079ec7e71d17045a2b31671dbe878` | |
| Unified matrix evidence | 16642928579 | `sha256:7b8c25184fd8dd4edd27e94a167758661f32ac826e21dff8482c79614490ef9a` | |
| Fixture (test-trust N+1, not a deliverable) | 16642687804 | `sha256:9a47f959f16988bc5e60ed3d2270247150aa9bc665b6d085a5d4c6b4b69b0b09` | |

Other build ids (prep P1):
- Director `b47595037914e2ccd`
- Media `be7567445617c100c`
- Subtitle `b002d291b5789ffbb`
- Integrated `b745972ca979e3650`
- Core `b2b95702f9f7d3ef2`

Every unified build carries `contract=1.7.0` and `source=8046ab8e…`.

### Accepted package identities (acquired from the Draft Releases; signature verified)
| Package | SHA-256 (archive) | TEST key |
|---|---|---|
| bb.director 0.8.2 | `e2aec990…a9485` | test-director-ci |
| bb.materials.core 1.0.1 | `8f97d808…5543e4f` | test-director-ci |
| bb.assets.interior 1.0.1 | `37ef1d9c…f12c` | test-director-ci |
| runtime.ffmpeg-min 8.1.4-bb.4 | `6921126d…893b50` | test-g-media-native |
| module.media 1.1.1 | `3da78ea4…c5ff4` | test-g-media-native |
| module.asr 1.1.0 | `a06bbf07…e21af` | test-h-asr-native |
| bb.subtitle 1.1.0 | `ac5dd636…0c9` | test-bb-subtitle-ci |
| bb.tpl.core 1.0.0 | `e34e7d08…5fc4` | test-bb-subtitle-ci |
| font.base 1.0.0 | `6a8db242…a61` | test-bb-subtitle-ci |

## 5. Installation (owner, personal engineering use; Windows 10/11 x64)
1. Download artifact 16643435758 from run 49035401794 and check the inner zip SHA-256 `d42598295f71…2412`.
2. Unzip it and run `blueberry-setup.exe install`. This is a per-user install with no admin rights; upgrade, repair and uninstall are the same as for the accepted I02 installer.
3. Acquire the optional packages, from a checkout at `8046ab8e` with an account that has push access:
   `$env:GH_TOKEN = gh auth token; python tools\release\acquire_installer_packages.py --dest <folder outside the install and data roots>`
   The script verifies all 9 identities and signatures, writes the Subtitle `test_key.json`, and writes `start-blueberry-engineering.cmd`.
4. Start Blueberry with `<dest>\start-blueberry-engineering.cmd`, then import the packages in Package Manager. Packages install on demand and nothing initializes eagerly.
5. To remove it, run `blueberry-setup.exe uninstall`, adding `--remove-user-data` if you also want the data removed. The acquired folder is the owner's to delete.

The core-only `…-eng-setup.zip` (artifact 16643515025) is the unsigned base installer. It has no test trust and cannot load optional packages.

## 6. Conditions and limitations
- These are unsigned engineering builds using engineering TEST keys. They are not production, stable or published; there is no Authenticode, and the production trust roots are empty.
- The evidence comes from GitHub-hosted Windows runners only. No physical Windows 10/11 pilot has run, and the legacy pre-I02 upgrade is still simulated.
- Acquisition is owner-only, because Draft Release assets need push access.
- The Director label text in `BUILD_CONFIG.txt` still names the native 1.6.0 APPROVED row as its admission history. This is cosmetic and comes from the baseline's CMake.
- Follow-up after BB-CORE-RA01 / PH06-SEM-ACT01 integrate:
  1. Forward-merge them.
  2. Re-run core plus prep.
  3. Re-run the matrix only if the installer delta touches setup, packaging or identity.
  4. Add the Semantic-specific scenarios.
