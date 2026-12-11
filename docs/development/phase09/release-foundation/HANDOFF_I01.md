# PH09-REL-I01 — HANDOFF

**Status: READY-FOR-RELEASE-FOUNDATION-ACCEPTANCE** (engineering foundation only — unsigned, not a release, not published,
not deployed, not merged). Draft PR [#124](https://github.com/hassan-anari/Blueberry/pull/124), branch
`phase09/release-foundation`, base `phase03/integration` @ `33631e176d03702f22b77a5499a60167804af8bd` (frozen input).

## Source identity

| | SHA |
|---|---|
| Final executable source SHA (CI-verified) | `780ff3a7398ffa669c7fe82539ed95957b1bdf72` |
| Final head | docs-only commit on top of `780ff3a7` (this HANDOFF, RELEASE_ENGINEERING §4 wording); no executable/source/workflow change after `780ff3a7`. The exact head SHA is recorded in the PR description. |

Commits on the branch (oldest first): `1f31f892` plan (checkpoint 1, [skip ci]) · `1ef049af` blueberry-setup, build identity,
release tooling, inventory (checkpoint 2, [skip ci]) · `08ae3329` phase09-release workflow, fixtures · `694329d0` in-app
update of the real installed build (S13) · `569d889b` GCC format-truncation fix, docs · `394cc438` licence inventory /
sha256 listing fixes · `7d456e4c` health-probed confirmed upgrades, uninstall fence, broken-entry negative fixture ·
`780ff3a7` **uninstall in-use fence fixed** (process scan + image-section write probe) and S5b harness assertion fix ·
docs-only finalisation commit.

## CI on the final executable SHA `780ff3a7`

| Workflow | Event | Run | Conclusion |
|---|---|---|---|
| phase09-release | push | [48816871378](https://github.com/hassan-anari/Blueberry/actions/runs/48816871378) (job [150095337059](https://github.com/hassan-anari/Blueberry/actions/runs/48816871378/job/150095337059)) | **success** (all 19 steps) |
| phase03-build | pull_request | [48816881686](https://github.com/hassan-anari/Blueberry/actions/runs/48816881686) (stubs, release, debug-asserts jobs) | success |
| phase03-win-e2e | pull_request | [48816881602](https://github.com/hassan-anari/Blueberry/actions/runs/48816881602) | success |
| phase03-e2e | pull_request | [48816881569](https://github.com/hassan-anari/Blueberry/actions/runs/48816881569) | success |
| server-ci | pull_request | [48816881683](https://github.com/hassan-anari/Blueberry/actions/runs/48816881683) | success |
| contracts-v1 | pull_request / push | [48816881580](https://github.com/hassan-anari/Blueberry/actions/runs/48816881580) / [48816871440](https://github.com/hassan-anari/Blueberry/actions/runs/48816871440) | success / success |
| qa-phase03-backend-validation | pull_request | [48816881705](https://github.com/hassan-anari/Blueberry/actions/runs/48816881705) | success |

Previous run on `7d456e4c` ([48814758840](https://github.com/hassan-anari/Blueberry/actions/runs/48814758840)) failed lifecycle S9/S10/S5b — superseded; kept as history (see S9 below).

## Artifacts (run 48816871378, attempt 1; separate artifacts per AGENTS.md; expire 2027-01-10)

| Kind | Artifact | ID / URL | Artifact zip SHA-256 |
|---|---|---|---|
| **Deliverable** | `blueberry-ph09-core-win64-780ff3a7398f` | 16540418302 — https://github.com/hassan-anari/Blueberry/actions/runs/48816871378/artifacts/16540418302 | `4866f8ac2c4553273fa868ec035c6d609571d6a38e867d7b97766d183557ba07` |
| Evidence | `blueberry-ph09-evidence-1` | 16539497738 — https://github.com/hassan-anari/Blueberry/actions/runs/48816871378/artifacts/16539497738 | `4ad93b89c3875379e1fd9952797586abeb08e358c513280e65ec93bd3a9e9fff` |
| Evidence (controlled release fixture, not a deliverable) | `blueberry-ph09-release-fixture-1` | 16540057268 — https://github.com/hassan-anari/Blueberry/actions/runs/48816871378/artifacts/16540057268 | `66a1dd187d2ae60ae6b2831c0446de49d397570e6a178a7e87ce9daea4ac9138` |

Deliverable contents: exactly one file, `Blueberry-0.2.0-windows-x64-eng-setup.zip` (3,089,676 bytes), SHA-256
`6cfc6422ae470629ec90a6946147c5b8aa74a29cc2133db98b861c7c62a972f9` — identical to `evidence/SHA256SUMS.txt` and
`provenance.json`, and byte-identical between build A and build B (`reproducibility-deliverable.json`: REPRODUCIBLE).
Inner files (`SHA256SUMS-bundle-files.txt`): `blueberry-setup.exe` `ec095e6b890939fe934b4d1cf1fc82e2cd6fd4d20291a70d75884b7a7680049f`,
`release-manifest.json` `f0b145c4a3180febcac17303e4a3e0f98c4ce1805b645a309105c50fed19818a`,
`payload/blueberry.exe` `6b752fc48a429376db2a1d46d01a5c98ad0c6368452da0ce95f770451113dde3`,
`payload/blueberry-launcher.exe` `6cd261c6da9012dfad100ee122cfaa93fd3a2d8ea95b37f0f05415a9f202adb8`.
In-app update payloads (fixture only): `Blueberry-core-windows-x64-0.2.0.zip` `6f2897bf0c8b258035984a0d438d47c051b65c18dd89de7648f10b4eef877520`,
`Blueberry-core-windows-x64-0.2.1.zip` `dc8374d2879641c8f655d941c47c26014e30036635606c82efc8148edbe48eb4`.
Build identity: release 0.2.0, build id `b6579b7c46b39684b`, core `0.2.0-ph02.dev`, contract 1.5.0, `signed:false`, `release:false`.
Sizes: ZIP 3,089,676 B (goal ≤5 MiB), installed payload 9,927,692 B (goal ≤20 MiB) — goal acceptance is an owner gate.

## Per-scope status

| # | Scope item | Status | Evidence |
|---|---|---|---|
| 1 | Reproducible Windows x64 build | PASS | build A vs B from different paths: tree + deliverable ZIP byte-identical (`reproducibility*.json`) |
| 2 | Core-only distribution gate | PASS | `core-only-gate.json` PASS (17 payload files); negative self-test exits 1 on injected optional files; `imports.txt` system DLLs only |
| 3 | Build identity (release version, build id) | PASS | `--version`/`--build-info`/`blueberry-setup --version` (`version-n.txt`, `build-info-n*.json`); S1.launch.* |
| 4 | Per-user installer over Core activation + launcher | PASS | S1 (8 checks), S2 GUI first run, HKCU entry |
| 5 | Manifest/inventory integrity verification | PASS | S3: 15 tamper variants refused with installation unchanged; verify-only detects tamper |
| 6 | N→N+1 upgrade with user data, health-probed trial | PASS | S7 (5 checks) + S5a/S5b automatic rollback of a failed/unconfirmed trial |
| 7 | Interruption safety at every stage | PASS | S4: 7 fresh + 8 upgrade interruption points, each interrupted (exit 77) and completed on rerun/recover |
| 8 | Rollback and recovery | PASS | S6 (damage detection, repair, recover current/launcher), S8 explicit rollback (one level) |
| 9 | Uninstall (in-use fence, data kept, explicit removal) | PASS | S9 refused while running (exit 5, `stage=in_use`, nothing removed); S10–S12 |
| 10 | Module and licence/dependency inventory | PASS (engineering inventory; legal review open) | `DISTRIBUTION_INVENTORY.md`, `license-inventory.json`, `LICENSE_INVENTORY.md` |
| 11 | Controlled GitHub-shaped release fixture + in-app update of the real build | PASS (fixture, test-trust key, loopback; no live GitHub) | release-fixture artifact; S13 (3 checks) |
| — | Separate deliverable/evidence artifacts; docs/procedures | PASS | three artifacts above; RELEASE_ENGINEERING.md, RELEASE_GATES.md |

Scope items 1–11 are the PLAN.md deliverables mapped one-to-one; CI separation and docs are cross-cutting.

## Scenario results (install_scenarios.py --gui, Windows runner clean profile): 84 PASS / 0 FAIL / 0 NOT RUN

| Scenario | Result |
|---|---|
| S1 fresh install, activation, per-user prefix, status, registry, launch/version/build-info/status probe | PASS (8) |
| S2 GUI first run creates user data; fixture seeded | PASS (2) |
| S3 tamper (15 variants) + verify-only | PASS (16) |
| S4 interruption fresh (7 points) / upgrade (8 points) + recover discards staging | PASS (31) |
| S5a health-probe failure rolls back; failed version not retried | PASS (2) |
| S5b unconfirmed trial rolls back automatically (in-app path) | PASS (1) — previous FAIL was a harness truncation bug, fixed in `780ff3a7` |
| S6 damage detection, same-version repair, recover current → previous, recover launcher | PASS (4) |
| S7 upgrade N→N+1 health-probed/confirmed, GUI, user data, registry | PASS (5) |
| S8 explicit rollback, data preserved, registry, one level only | PASS (4) |
| S9 uninstall refused while the app runs | PASS (1) — previous FAIL (exit 6, versions/ removed) was a real defect, fixed in `780ff3a7` |
| S10 uninstall from the installed copy: program files + registry removed, user data kept | PASS (3) |
| S11 reinstall after uninstall finds kept data | PASS (1) |
| S12 `--remove-user-data`, registry removed, idempotent | PASS (3) |
| S13 in-app update via `bbf_update` stages the real N+1, trial confirmed by app health, data preserved | PASS (3) |

### S9 defect and fix (780ff3a7)
CI run 48814758840 on `7d456e4c`: uninstall while the app ran returned exit 6 and removed `versions/`. Cause: Windows
10+ keeps no open file handle on a running image, so the exclusive `CreateFileW` probe succeeded, and renaming the
parent directory of a mapped image succeeds on NTFS. Fix (`src/setup/setup_fs.c` `st_tree_in_use`): (1) process scan —
`CreateToolhelp32Snapshot` + `QueryFullProcessImageNameW`, case-insensitive prefix match on long paths, own PID excluded;
(2) image-section probe — open each `.exe`/`.dll` below the prefix for `FILE_WRITE_DATA` with full sharing;
`ERROR_SHARING_VIOLATION`/`ERROR_USER_MAPPED_FILE`/`ERROR_LOCK_VIOLATION` → in use. Either refuses before anything is
touched. Verified in run 48816871378: `setup-result action=uninstall status=refused exit=5 stage=in_use`, `versions/`
present; after the app closed, S10 uninstall succeeded.

## Remaining release gates (owner / pilot) — see RELEASE_GATES.md
Production signing authority (PH02-DEC-009); Authenticode signing; signed update manifest/catalogue with production
trust roots; live GitHub Releases channel (D03, `releases_url` still NULL); real published-release upgrade on clean
supported Windows (D05); pilot install acceptance on physical Windows 10/11 (non-admin, AV/SmartScreen, Apps & features);
installer UX (Start-menu shortcut, first-run, SET-05 About, in-app "Update available" wiring); distribution licence and
rights review (PH02-DEC-007, G11); size/RAM budget acceptance (D01); hosting/commerce (G13); data-migration rollback with
real workspaces.

## Limitations
- Unsigned engineering build; authenticity is not established (production trust roots empty). SmartScreen/AV will flag it.
- All lifecycle evidence is from the GitHub-hosted Windows runner (clean runner profile, one Windows image), not physical
  owner/pilot machines. In-app update uses the fixed-seed **test** key and a loopback fixture host; no live GitHub request.
- The in-use fence detects Blueberry processes visible to the current user; a process of another user running from the
  per-user prefix is not expected but would only be caught by the image-section probe.
- Evidence/fixture artifact names carry the run attempt (`-1`), not the SHA; the SHA is in `provenance.json`.
- Artifacts expire 2027-01-10 (GitHub retention); hashes above identify the bytes.

## Reproduce
`.github/workflows/phase09-release.yml` (push to `phase09/release-foundation`); locally on Windows: build per the
workflow, then `python tools/release/install_scenarios.py --gui ...` as in step 15 of the workflow.

## Next action
Owner: focused acceptance of the release foundation on PR #124 (no merge without explicit approval); then the gates above.
