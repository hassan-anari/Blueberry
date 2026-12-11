# PH07-PUB-I01 — HANDOFF

Status: **READY-FOR-PUBLISHING-COMPOSER-ACCEPTANCE** (self-verified; independent acceptance and merge approval pending).
Branch `phase07/pub-i01-publishing-composer` from baseline `d64b27b4919062ade047cfb8a4f85ea6c2b34fd3`,
Draft PR [#120](https://github.com/hassan-anari/Blueberry/pull/120) into `phase03/integration` (still Draft; not merged).

## Checkpoints (remote, verified)
| Remote SHA | Content | CI |
|---|---|---|
| `a8f201a613b5e31c8b7f967d1c7c8792e7b70ea2` | plan + handoff (no code) | [skip ci] |
| `f07c43bf95da4e49c315f2d43f8c732d4f0e6463` | cp1: bb_publish model, SOC-02/SOC-03 views, router/shell wiring, EN/FA catalog (unverified) | [skip ci] |
| `535da74818acdd3e1b2be732a474786d6416add3` | cp2: test_ui_publish PUB-T01..T13 (209 checks) | [skip ci] |
| `e8c2ec0a53ec59f18e3d23ea401dd1ecfe3a5203` | cp3: Win32 window evidence test, phase07-pub-i01 workflow, phase03-build branch trigger, contract proposals — **final executable source** | all green |
| (this commit; SHA in PR #120 description) | docs only: ACCEPTANCE.md, HANDOFF.md | [skip ci] |

## Completed
- `src/ui/bb_publish.{h,c}` (model, draft body, readiness, verification), `src/ui/bb_shell_publish.c` (SOC-02/SOC-03),
  router/shell/PLAN-04 wiring, EN/FA strings.
- `tests/ui/test_ui_publish.c` (209 checks) and `tests/ui/test_ui_publish_window.c` (34 checks, 16 captures, 6 UIA).
- `.github/workflows/phase07-pub-i01.yml` with separate deliverable and evidence artifacts.
- PLAN.md, CONTRACT_PROPOSALS.md (PUB-CR-01/02, NOT ADMITTED), ACCEPTANCE.md (test matrix per required case).

## Final CI (source `e8c2ec0a53ec59f18e3d23ea401dd1ecfe3a5203`)
| Workflow (event) | Run | Job | Conclusion |
|---|---|---|---|
| phase07-pub-i01 (push, head-exact) | [48777264129](https://github.com/hassan-anari/Blueberry/actions/runs/48777264129) | [PUB-I01 Windows x64 release](https://github.com/hassan-anari/Blueberry/actions/runs/48777264129/job/149956245221) | success |
| | | [PUB-I01 Windows x64 debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48777264129/job/149956244631) | success |
| phase03-build (push, head-exact) | [48777264021](https://github.com/hassan-anari/Blueberry/actions/runs/48777264021) | [Windows x64 release](https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/job/149956244526) — 166/166 ctest | success |
| | | [Windows x64 debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/job/149956244563) — 166/166 ctest | success |
| | | [Windows x64 stubs](https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/job/149956243869) — 70/70 ctest | success |
| phase03-build (pull_request, merge ref 6ffceeff14ca) | [48777270980](https://github.com/hassan-anari/Blueberry/actions/runs/48777270980) | [release](https://github.com/hassan-anari/Blueberry/actions/runs/48777270980/job/149956268042) — 166/166 | success |
| | | [debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48777270980/job/149956267662) | success |
| | | [stubs](https://github.com/hassan-anari/Blueberry/actions/runs/48777270980/job/149956268060) | success |
| phase03-win-e2e (push) | [48777264028](https://github.com/hassan-anari/Blueberry/actions/runs/48777264028) | [Windows desktop <-> real backend over TLS](https://github.com/hassan-anari/Blueberry/actions/runs/48777264028/job/149956244427) | success |
| phase03-win-e2e (pull_request) | [48777271075](https://github.com/hassan-anari/Blueberry/actions/runs/48777271075) | [Windows desktop <-> real backend over TLS](https://github.com/hassan-anari/Blueberry/actions/runs/48777271075/job/149956267514) | success |
| phase03-e2e (pull_request) | [48777271179](https://github.com/hassan-anari/Blueberry/actions/runs/48777271179) | [e2e](https://github.com/hassan-anari/Blueberry/actions/runs/48777271179/job/149956267902) | success |
| server-ci (pull_request) | [48777271261](https://github.com/hassan-anari/Blueberry/actions/runs/48777271261) | [test](https://github.com/hassan-anari/Blueberry/actions/runs/48777271261/job/149956268427), [compose](https://github.com/hassan-anari/Blueberry/actions/runs/48777271261/job/149956268862) | success, success |
| contracts-v1 (push) | [48777264232](https://github.com/hassan-anari/Blueberry/actions/runs/48777264232) | [contracts](https://github.com/hassan-anari/Blueberry/actions/runs/48777264232/job/149956245309) | success |
| contracts-v1 (pull_request) | [48777271147](https://github.com/hassan-anari/Blueberry/actions/runs/48777271147) | [contracts](https://github.com/hassan-anari/Blueberry/actions/runs/48777271147/job/149956267884) | success |
| qa-phase03-backend-validation (pull_request) | [48777271079](https://github.com/hassan-anari/Blueberry/actions/runs/48777271079) | [qa](https://github.com/hassan-anari/Blueberry/actions/runs/48777271079/job/149956267847) | success |

All runs are attempt 1. No reruns, no failures, no source fixes were needed after `e8c2ec0`.

## Artifacts
SHA-256 is the GitHub artifact digest (SHA-256 of the artifact zip). The three PUB-I01 zips were downloaded and
`sha256sum` matched the digest exactly. Retention 30 days (expire 2027-01-10).

**Deliverable (runnable Windows x64 portable engineering build — unsigned, NOT a release):**

| Artifact | URL | SHA-256 (zip) |
|---|---|---|
| `blueberry-pub-i01-win64-e8c2ec0a53ec` (2,956,579 B) | https://github.com/hassan-anari/Blueberry/actions/runs/48777264129/artifacts/16520428180 | `d1a03d874867e1d9a6101cb5932a4041540adfaad929bc26a47d6e29a670f868` |

Contents: `blueberry.exe` (SHA-256 `01f43bb2fb49437ad4435a70c69822727fc799412b6275666ca3dd2616f741e1`, equal to
`runnable_exe.sha256` in the release evidence), `BUILD_CONFIG.txt`, `ENGINEERING_BUILD.txt`, `licenses/` (14 files),
`SHA256SUMS.txt`. No screenshots, logs or evidence. `--version` reports `source=e8c2ec0a53ec59f18e3d23ea401dd1ecfe3a5203`.

**Evidence (separate artifacts):**

| Artifact | URL | SHA-256 (zip) |
|---|---|---|
| `blueberry-pub-i01-evidence-release-1` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264129/artifacts/16521730762 | `1e1609819250191a868a5ce2c7b10d94893f681e6858638142ac47e1bb4123f4` |
| `blueberry-pub-i01-evidence-debug-asserts-1` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264129/artifacts/16518268580 | `bbb29378c4ad5468e0638a111cbd44f9a4b6b9fb1e9ae085c31bab597dc826bb` |

Each holds toolchain/configure/build logs, `ctest-pub.log` + JUnit, `pub_summary.txt`, 18 headless `ui/PUB_*.png`,
16 Win32 captures + 6 UIA walks + `manifest.tsv` in `ui-window-pub/`, the shell self-test (`ui-selftest/`, 55 shots,
17 UIA walks), smoke output and `SHA256SUMS.txt`.

Supporting artifacts of the same source (regression; not PUB-I01 deliverables):

| Run | Artifact | URL | SHA-256 (zip) |
|---|---|---|---|
| phase03-build push | `blueberry-ph03-win64-e8c2ec0a53ec` (phase03 build of the same SHA) | https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/artifacts/16520781583 | `0a57ba650543416a71826472d2ff42b07d5c12307683b8e4fd2ac9ea4d2a630c` |
| phase03-build push | `blueberry-ph03-evidence-release-1` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/artifacts/16521287602 | `063c038a94743f69f14f510e17ee05b38d1766210c73892f0ce705c4c078867d` |
| phase03-build push | `blueberry-ph03-evidence-debug-asserts-1` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/artifacts/16521432943 | `45f574009beffe8c55cc3ad538b20439573ad38a63ce3a215f5f72c54cf299fc` |
| phase03-build push | `blueberry-ph03-evidence-stubs-1` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/artifacts/16519312916 | `f7d4f94e3108d5ea496c648e0a5fd3a2ee59560263209102f8d97029a3aeb341` |
| phase03-win-e2e push | `phase03-win-e2e-evidence` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264028/artifacts/16518694816 | `9791e2c90b4a8bbfb26b3abeb9fa5c3dbde285298c881fe87f1eef06847032a4` |
| phase03-e2e PR | `phase03-e2e-evidence` | https://github.com/hassan-anari/Blueberry/actions/runs/48777271179/artifacts/16519434817 | `9e9eac3e071fa2e342640bda58b8bea9f7ea7443b81191cc12935c9ed6ce5f42` |
| server-ci PR | `server-ci-evidence` | https://github.com/hassan-anari/Blueberry/actions/runs/48777271261/artifacts/16519944197 | `1f8ab4f5b05d30109e575dad827e5ed6e64be710ef0be6eced5ff97dbed7f03c` |
| contracts-v1 push | `contracts-v1-report` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264232/artifacts/16519689053 | `2fc1b02ad71dd5264197d4ef588b7625a14d98800adc8ab4d3f77b19d47e3154` |
| qa-phase03-backend-validation PR | `qa-phase03-backend-validation-evidence` | https://github.com/hassan-anari/Blueberry/actions/runs/48777271079/artifacts/16518748524 | `317de5538ca412d758eec38a7327151d4c38b227f9415468d6ed8487f25b3750` |

## Gated / not admitted
Shown as BLOCKED rows or disabled controls. They are never simulated:
Instagram account connection, upload, scheduling, first comment, Stories publishing (DD-011 / BE-009 / SOC-01),
approval requests to a server (W-5), the server publication record (`PublicationRef`), linked-workspace draft sync,
AI caption suggestions.

Contract proposals, **NOT ADMITTED** (see `CONTRACT_PROPOSALS.md`): **PUB-CR-01** for the `blueberry.publication_draft.v1`
document body, and **PUB-CR-02** for the asset entity ↔ local registry binding by identical id. No `contracts/v1/**`,
public header or native contract version changed. contracts-v1 is green on push and PR.

## Known failures / limitations
No failing check. Limitations:
- Engineering evidence only. The Win32 captures and UIA walks run the shipped shell on a hidden native window in CI;
  they are not the owner GUI gate (G-OWNER stays open). The build is unsigned and not a release.
- Media is synthetic: a generated PNG gradient and opaque "mp4" bytes. Video frames are not decoded in the preview,
  which says so. Cover frame extraction is not implemented.
- The ASan/UBSan run (209/209, `test_ui_publish`) was done on Linux in an earlier sandbox at the cp2/cp3 source. It
  was not repeated in this session; the Windows CI runs above are the authoritative final-source results.
- PR-event runs build the merge ref `6ffceeff14ca` (e8c2ec0 merged into `phase03/integration`). Push runs are head-exact on `e8c2ec0`.
- Drafts are written only in never-linked local workspaces. Linked workspaces show drafts read-only until PUB-CR-01/02
  are admitted.
- Non-blocking findings from reviewing the screenshots (cosmetic, no data, authority or integrity effect; tracked for
  the next UI pass, not fixed here):
  - **PUB-F01:** In the phone preview, the whole caption takes one paragraph direction from its first strong character.
    In a Persian-first mixed caption, the English line shows its final period on the left, and the hashtag line
    reorders Latin tags under the RTL base (for example, `travel #kooch# …#`). The caption editor sets direction per line.
    The saved and copied text is exact in logical order (PUB-T04/T11); only the preview's visual order is affected.
  - **PUB-F02:** At 1600x1000, a long media filename (`travel-promo-final-r2.mp4`) overflows the selected media tile's
    outline. The "File missing" status chip is truncated with an ellipsis, and the full reason appears under the tiles.

## Reproduce
- Windows: `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_WERROR=ON -DBB_FETCH_DEPS=ON` (MSYS2 UCRT64,
  `tools/ci/msys2-ucrt64.lock`), `cmake --build build`, then
  `ctest --test-dir build -R "^(test_ui_publish|test_ui_publish_window|test_ui_content|test_ui_content_bounds|test_ui_router|test_ui_i18n)$" -V`.
- Linux headless (ASan/UBSan, as previously run): `cmake -S . -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"`, build, then `ctest --test-dir build-asan -R test_ui_publish -V`
  (the window test is Windows-only).
- CI: push to the branch (paths in `phase07-pub-i01.yml`) or use workflow_dispatch.

## Next action
Independent acceptance (one focused pass) on `blueberry-pub-i01-win64-e8c2ec0a53ec` plus the evidence artifacts.
If it passes, ask the owner for scoped merge approval into `phase03/integration`. Track PUB-F01 (mixed-direction preview paragraph
direction) and PUB-F02 (media tile filename overflow) in the UI backlog. Raise PUB-CR-01/02 at the next
coordinated contract change. Artifacts expire 2027-01-10; record durable copies before then if needed.
