# PH09-REL-I02 — HANDOFF

**Status: READY-FOR-RELEASE-FINAL-ACCEPTANCE** (engineering only — unsigned, not production, not a stable release, not
published, not deployed, not merged, no baseline promotion). Draft PR [#124](https://github.com/hassan-anari/Blueberry/pull/124),
branch `phase09/release-foundation`. The PH09-REL-I01 handoff (foundation, 84/84 checks on `780ff3a7`) is preserved
unchanged in [HANDOFF_I01.md](HANDOFF_I01.md). Design and per-item mapping: [RELEASE_ENGINEERING.md §10](RELEASE_ENGINEERING.md).

## Source identity

| | SHA |
|---|---|
| Frozen inputs | executable `780ff3a7398ffa669c7fe82539ed95957b1bdf72`, records `07f1d2ae7d4ff40c7eababa11a663cbfa1310a58`, baseline `phase03/integration` @ `3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb` (Native 1.6.0 + Director, PH05-DS-INT03) |
| Forward integration (merge, parents `07f1d2ae`, `3c5b00ea`) | `9ae59d65ae291fdfecdbec44a671969f304ce579` (one conflict, CMakeLists.txt, resolved additively) |
| Fix commits | `4c5f67a4` (closure), `39ed325f` (workflow YAML quoting), `fdaa19e8` (GCC -Wformat-truncation, setup diagnostics) |
| **Final executable source SHA (CI-verified, exact integrated candidate)** | **`fdaa19e8c922853e74aa949b8dcf2063907f0c51`** |
| Final head | docs-only `[skip ci]` commit on top of `fdaa19e8` (this HANDOFF, HANDOFF_I01.md, RELEASE_GATES.md); recorded in the PR description |

Superseded runs (own, cancelled or failed before the fixes): `4c5f67a4` phase09-release 48843894331 (workflow YAML error),
`39ed325f` phase09-release 48844096194 (Build A: GCC `-Werror=format-truncation` in setup_main.c; fixed in `fdaa19e8`).

## CI on `fdaa19e8` (all success, attempt 1)

| Workflow | Event | Run | Result |
|---|---|---|---|
| **phase09-release** (Windows x64, windows-2025) | push | [48845409647](https://github.com/hassan-anari/Blueberry/actions/runs/48845409647) (job [150196305668](https://github.com/hassan-anari/Blueberry/actions/runs/48845409647/job/150196305668)) | **success, all 20 steps** |
| phase03-build | pull_request | [48845417323](https://github.com/hassan-anari/Blueberry/actions/runs/48845417323) | success |
| phase03-win-e2e | pull_request | [48845419542](https://github.com/hassan-anari/Blueberry/actions/runs/48845419542) | success |
| phase03-e2e | pull_request | [48845417350](https://github.com/hassan-anari/Blueberry/actions/runs/48845417350) | success |
| server-ci | pull_request | [48845417421](https://github.com/hassan-anari/Blueberry/actions/runs/48845417421) | success |
| contracts-v1 | pull_request / push | [48845417373](https://github.com/hassan-anari/Blueberry/actions/runs/48845417373) / [48845409550](https://github.com/hassan-anari/Blueberry/actions/runs/48845409550) | success / success |
| qa-phase03-backend-validation | pull_request | [48845417452](https://github.com/hassan-anari/Blueberry/actions/runs/48845417452) | success |

## Artifacts (run 48845409647, separate per AGENTS.md; expire 2027-01-10)

| Kind | Artifact | ID / URL | Artifact digest |
|---|---|---|---|
| **Deliverable** | `blueberry-ph09-core-win64-fdaa19e8c922` | 16555398104 — https://github.com/hassan-anari/Blueberry/actions/runs/48845409647/artifacts/16555398104 | `sha256:58ef49e541b16af83bdb9d26eaaf704fc9a065e72c12984029706eb9280b71b2` |
| Evidence | `blueberry-ph09-evidence-1` | 16555967295 — https://github.com/hassan-anari/Blueberry/actions/runs/48845409647/artifacts/16555967295 | `sha256:3f6e4d4c9594df6921f2be71020086e62c26eb3f1732e6c6b3354a27ab3207e3` |
| Evidence (controlled test-trust release fixture, not a deliverable) | `blueberry-ph09-release-fixture-1` | 16555518025 — https://github.com/hassan-anari/Blueberry/actions/runs/48845409647/artifacts/16555518025 | `sha256:085b2757ebfc321c34a1dd646f1a5b6fe441ec1d7fe15fd67a0c6d0ca1ae6ea0` |

Deliverable: exactly one file, `Blueberry-0.2.0-windows-x64-eng-setup.zip` (3,106,005 bytes), SHA-256
`96bf1b9fecc29edfc579e0fbe1bac08cbe13ba9555457c2352de9b2f60d539b4`, byte-identical between build A and build B
(`reproducibility.txt`: tree rc 0, deliverable rc 0). Inner: `blueberry-setup.exe` `1063378a…7810`,
`release-manifest.json` `a3380ef8…ac13`, `payload/blueberry.exe` `d2eb680c…b123`, `payload/blueberry-launcher.exe`
`79296b01…50e6` (full list: evidence `SHA256SUMS-bundle-files.txt`). Update payloads (fixture only):
`Blueberry-core-windows-x64-0.2.0.zip` `0f47bcdd…639e`, `…-0.2.1.zip` `f0be821a…62d`.
Identity: release 0.2.0, build `b662c6f78d1d975a5`, core `0.2.0-ph02.dev`, **contract 1.6.0**, channel `engineering`,
trust `engineering-unsigned`, `signed:false`, `release:false`, `production:false`. Build identity check
(`build-identity.json`): A = B `b662c6f78d1d975a5`; test build T `b89bc893d48a8b2b6` (distinct); N+1 distinct.
Sizes: ZIP 3,106,005 B (goal ≤ 5 MiB), installed payload 9,961,037 B (goal ≤ 20 MiB). Core-only gate PASS, negative
self-test exit 1, imports system DLLs only.

## Scenario results (install_scenarios.py --gui, Windows runner clean profile): **108 PASS / 0 FAIL / 0 NOT RUN**

The 84 PH09-REL-I01 checks are unchanged and all pass (S1 8, S2 2, S3 16, S4 31, S5a 2, S5b 1, S6 4, S7 5, S8 4, S9 1,
S10 3, S11 1, S12 3, S13 3). Added (24):

| Check | Covers |
|---|---|
| S3.tamper.manifest-stable-channel | trust boundary: engineering setup refuses a bundle claiming `stable` (exit 3, installation unchanged) |
| S14 (13) in-app update ↔ setup recovery | staged pending in-app version is `intact/origin=update` in status; `recover` keeps a valid pending update; trial confirmed by the real app's health check (GUI, 12.3 s); unified status (0.2.0 origin setup, 0.2.1 origin update, both verified); `recover` never rolls back the valid in-app update; same-version install reuses it (no "repair"); launch; damage detected as `damaged`; `recover` rolls back the damaged in-app version with data intact; reinstall repairs; uninstall `--remove-user-data` removes the app-owned files incl. `update-state.json`, `packages-db-before-0.2.1.bak` and the workspace backup copies under `backups/`, while an unrelated file in the install folder and one in the data root are kept; the registry entry of another installation is left untouched |
| S15 (10) negatives | uninstall without a receipt refused (`stage=identity`); foreign receipt refused; directory junction inside `versions/` refused (`stage=containment`, target untouched); wrong recorded data root refused (`stage=data_fence`, data intact); with the installation lock held by a concurrent update: recover/install/uninstall refused (`stage=lock`), live staging kept, launcher waits 30.1 s and starts nothing (exit 5); after release, the interrupted `0.2.1.staging` is discarded while a non-version `*.staging` is kept, and the launcher starts; engineering labels (manifest, build-info, setup) and no stable/production claim; final cleanup |

Local supplement (not authoritative): Linux aarch64, zig cc, Release `-mcpu=generic`, no GUI — 98 PASS / 0 FAIL / 5 NOT
RUN (Windows-only GUI/registry); `test_upd_update(+_pkgreg_fx)`, `test_activation`, `test_pkg_cr002_*`,
`test_pkg_production_cr002`, `qa_cr002` 9/9. The local S14 run restores the POSIX exec bit the update ZIP does not
carry (Windows has none); documented in the harness.

## Disposition per brief item

| Item | Status |
|---|---|
| A — B1 unified verification / no false "damaged" | PASS (S14) |
| A — B2 identity, containment, registry InstallLocation | PASS (S15 identity/containment, S14 registry, S10/S12) |
| A — B3 fenced data removal, backup copies in boundary, unrelated files kept | PASS (S14, S15 data, S12) |
| B — N1 shared coordination | PASS (S15 concurrent: setup + launcher vs. held lock) |
| B — N2 fail-closed probes | PASS (S9 in-use; link probe refuses) — code review item: undecidable = in use |
| B — N3 staging | PASS (S15 interrupted staging, non-version staging kept; S4.recover) |
| B — N4 health-probe concurrency | PASS by construction (probe under the exclusive lock; refusal when the new version already runs); S4/S5a/S7 green |
| B — N5 exact manifest bytes | PASS (setup + bbf_update read-back compare); S1/S13/S14 green |
| B — N6 engineering/production trust | PASS (S3 stable-channel, S15 labels, S13 empty-trust refusal) |
| C — forward integration 3c5b00ea, contract 1.6.0, identity recipe, labels, optional inventory, Director 0.8.2 reused | PASS (merge `9ae59d65`; build-identity.json; distribution-inventory.v1.json; no package produced) |
| D — S14, negatives, Windows release CI on exact candidate | PASS (run 48845409647 on `fdaa19e8`) |

## Changed owned paths outside PH09 (explicitly required by the brief, minimal, additive)
- `src/app/launcher_main.c` (A-CORE): shared `install.lock` hold during select + start (N1).
- `src/update/bbf_update.c` (D-PACKAGES): exclusive `install.lock` around staging/apply/LKG/prune/start cleanup; exact
  manifest/signature persistence with read-back; `engineering` channel accepted by the test-trust library only (N1/N5/N6).
- `src/app/main.c`: `--version`/`--build-info` report channel and trust.

## Limitations
- Unsigned engineering build; authenticity is not established (production trust roots empty). Setup never re-decides the
  signature of an in-app-installed version (it checks presence/form and integrity); the update manager remains the trust
  authority.
- The installation lock coordinates processes that use it: a launcher from before this change (kept when it was in use
  during an upgrade) does not take it.
- A pre-existing per-user "Blueberry" uninstall entry for another install folder is no longer overwritten; it stays until
  that installation is uninstalled (S14 shows it left intact).
- All lifecycle evidence is from the GitHub-hosted Windows runner, not physical owner/pilot machines; in-app update uses
  the fixed-seed test key and a loopback fixture host.
- QA B1–B3 / N1–N6 were taken from the brief's wording; no separate QA record for them was found on GitHub.

## Remaining release gates (owner / pilot) — RELEASE_GATES.md
Unchanged from I01: production signing authority and Authenticode; signed update manifests with production roots; live
GitHub Releases channel; real published-release upgrade and pilot acceptance on physical Windows 10/11; installer UX;
licence/rights review; size/RAM acceptance; hosting/commerce.

## Next action
Owner: focused final acceptance of the delta `07f1d2ae..fdaa19e8` on PR #124 (no merge, no promotion without explicit
approval).
