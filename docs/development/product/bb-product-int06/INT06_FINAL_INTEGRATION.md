# BB-PRODUCT-INT06 — Final engineering integration and installable product

Verdict: **BLUEBERRY-ENGINEERING-WAVE-CLOSED** (engineering scope, TEST trust). No main merge, production activation,
production signing, trust-root change or public release.

| | |
|---|---|
| Promoted baseline (before) | `c0de64948a03d074f7ad5817adcf0e39ba2f88e2` (BB-PRODUCT-INT05) |
| Integration branch | `integration/product-int06-final` |
| Gated executable | `b01b984e215a0c86b82fa2c51c7c98aad4f5038d` |
| Records | this commit (docs only, `[skip ci]`) |
| Binding owner decision | PR #31 comment 7662244779 (production trust/signing deferred to final/main release) |

## A/B. Coordinated integration (genuine ancestry, no conflicts)

| Merge | Input | Notes |
|---|---|---|
| `1007f7d0` | Semantic ACT03 records `dbee952f` (executable `8c480f4a`, PR #134) | carries RA02 checkpoint `d7dcf7d8` through `15b77f3e` |
| `c97f064a` | RA02 records `2da5fa44` (executable `f553ed9d`, PR #133) | adds only the final RA02 delta (`f553ed9d` OV-03 stable traversal fixture + records); no implementation duplicated |
| `46a9ad47` | Unified Installer records `bd73990a` (executable `8046ab8e`, PR #124) | `CMakeLists.txt` touched by both sides: merged cleanly (admission source + release identity) |

All three merges were conflict-free; no file was resolved by hand. Preserved: Native 1.7.0 and QA03 contract pins
(contracts-v1, qa-phase03-backend-validation green), accepted modules and routes, canonical Sync and the five emission
registry classes, Agent persistence (phase04-agent-ui), package identity/custody invariants, `bbf_asset_register`
unchanged (not in the delta), conservative admission accounting, RA02 adapter interface, Semantic opt-in and truthful
refusal, OV-03 fixture, EN/FA parity (no new i18n keys in INT06).

## C. Installable Semantic engineering path

**Issued (one-shot, retired):** workflow `int06-subtitle-eng-issue` run **49053551674** on `2630f5da` (attempts on
`9e7cd6fb` failed at `fetch_fonts` before any build; `c71d7d2b` cancelled before build; nothing uploaded by either).
Version unused check passed (19 releases, no `pkg/bb.subtitle/v1.2.0-eng.1`).

| Item | Value |
|---|---|
| Identity | `bb.subtitle` **1.2.0-eng.1**, kind `native_module`, class `native`; `subtitle@1` (existing) + feature `semantic_model` (existing); optional `runtime.semantic-ort` (runtime); consumes `semantic-model` |
| Draft | `pkg/bb.subtitle/v1.2.0-eng.1`, release **480009153** (draft, not pre-release, never published) |
| Archive | `bb.subtitle-1.2.0-eng.1.zip` `56192dd8ce7ff5680603c475682d8ab5394fca01e9916c57513868b829357c72` (1 256 901 B), asset 872618610 |
| Manifest | `3d1353e9ab9e4aba197cad4106c10b0a6d8ff0c4865767f377ba896e8cc5f9c5` (2 501 B), asset 872618506 |
| Signature | `f08a525a356d46b6f91e542bf88c088bac1b86d9a997d6dbd1d0a72a90432186` (190 B), asset 872618555, key `test-bb-subtitle-ci` |
| Binary | `bb_subtitle.dll` `5f52fb93d3001217c5b8a262b446923eaf0c3772887fa226720d71c0ba5a0d62` (3 015 627 B); one export, Windows system imports only |
| Engine manifest | `16f5bb22a6d553bc9a7cc8b6e80da2193950cc583b4d2718515b71b384e087a9` |
| Pins | runtime `runtime.semantic-ort` 1.32.0-bb.2 manifest `83129ba3…`; model `bb.semantic.shenavasanj-fp32` 1.0.0-bb.1 ONNX `189cd1a5…` / vocab `8d960672…` (built locally) |
| Evidence | artifact 16650128884 (text only), expires 2027-03-13 05:24 +0330 |

Unchanged: `bb.subtitle` 1.1.0, `font.base` 1.0.0, `bb.tpl.core` 1.0.0, `runtime.semantic-ort` 1.32.0-bb.2. Canonical pins
added to `packaging/distribution/releases.v1.json` and `package-inventory.v1.json`. Non-reproducible by design (source SHA
embedded, as 1.1.0); a rebuild takes a new version.

**Real product gap found and closed (b01b984e).** Before INT06 the installed Studio's Optional card installed only the
runtime and model, never trusted their engineering TEST keys (`test-j-semantic-runtime`, `test-j-semantic-model`) and no
engine declaring `semantic_model` existed, so an installed product could only ever refuse FP32. Now:
`bbsem_install` takes an optional engine pin (exact manifest digest; installed last, removed first, package manager
re-activates the retained 1.1.0) and compiled engineering keys (production builds refuse runtime trust insertion);
the Studio kit no longer re-imports 1.1.0 over an active 1.2.0-eng.1; an idle `bb.subtitle` is unloaded on the main
thread before install/removal. No capability, ABI, contract or i18n change.

## D. Final engineering functionality (cloud evidence; no FP32 inference claim)

act01 run 49054587312 (Windows, recovered drafts only): `sem_act_probe issued` **12/0** —
I00 1.1.0 active (Rules default) · I01 wrong engine pin refused, nothing installed · I02 exact identities + sizes ·
I03 user-initiated install, 1.2.0-eng.1 active, 1.1.0 retained · I04 launch/restore: Installed-Inactive, not loaded,
0 leases, 0 jobs, 0 RA probes · I05 RA02 reservation then ONE admitted Job Center job owned by `bb.subtitle` ·
I06 host loads the issued engine, signed-feature gate admits `model`, engine asks host services for the pinned real
model → `semantic model not loaded: … bb.semantic.shenavasanj-fp32@1.0.0-bb.1 is not installed (never substituted)
(E_MISSING); nothing substituted`, no Rules result, engine not quarantined · I07 reservation released once ·
I08 Rules composes · I09 removal re-activates 1.1.0 · I10 FP32 request after removal refused (not installed), no
reservation · I11 at rest. Same run: unit 23/0, host 12/0, real 10/0, real-restart 4/0, optiona fake 15/0,
**optiona ort 12/0** (the real ONNX Runtime 1.32.0-bb.2 reached through the services route rejects the fake model
truthfully), Linux unit/host/optiona fake.
Existing Media, ASR, Director and Subtitle functionality: phase06-ma-i01, phase05-director-studio, phase06-subtitle,
phase06-subtitle-studio, product-i01-integrated green (section E).

## E. Final delta validation (head-exact `b01b984e`)

| Gate | Run | Jobs |
|---|---|---|
| phase06-semantic-act01 (push) | 49054587312 | 3/3 — boundary job attempt 1 failed with `RemoteDisconnected` while downloading an artifact for the custody audit (infrastructure); only that job re-run: attempt 2 PASS (artifact scan 0 hits, workflow check PASS, custody audit PASS) |
| contracts-v1 (push) | 49054587337 | 1/1 |
| server-ci (push) | 49054587309 | 2/2 |
| phase03-build | 49054609463 | 3/3 |
| phase03-cr002-linux | 49054612415 | 2/2 |
| phase03-e2e | 49054615237 | 1/1 |
| phase03-win-e2e | 49054617834 | 1/1 |
| phase04-agent-ui | 49054620445 | 1/1 |
| phase05-director-studio | 49054622975 | 6/6 |
| phase06-ma-i01 | 49054625516 | 5/5 |
| phase06-subtitle | 49054628443 | 3/3 |
| phase06-subtitle-studio | 49054631120 | 4/4 |
| product-i01-integrated | 49054633872 | 4/4 |
| phase09-release (unified_matrix=true) | 49054636995 | 4/4 — unified scenarios 54 PASS / 0 FAIL incl. **U10** Semantic install/removal on the installed core (6 cases) |
| qa-phase03-backend-validation | 49054640511 | 1/1 |
| ph09-pkg-release-access (post-matrix custody) | 49057973387 | 4/4 at attempt 3 — attempt 1: custody-audit and push-access `RemoteDisconnected` (infrastructure), anonymous probe HTTP 429 (rate limit, **not** counted as hidden); attempt 2: anonymous again 429; attempt 3: anonymous/read-only 404/403 hidden (incl. `bb.subtitle@1.2.0-eng.1`), push-access visible, recovery drill, custody audit PASS (954 artifacts since cutoff scanned, 0 findings) |

Reused (unaffected by the delta, INT05 evidence stands): phase03-w01-content, phase03-w03a-calendar, phase03-w05-brand,
phase03-w06-plan, phase04-win-agent-e2e, phase04-m1-r01, phase04-discovery-i01, phase07-pub-i01, phase08-anl-i01,
qa-phase04-agent-backend-validation, ph09-pkg-preserve. The historical 26-workflow matrix was not repeated.

### Installable Windows x64 engineering bundle

| | |
|---|---|
| Artifact | **16651401583** `blueberry-ph09-unified-ENGINEERING-TEST-TRUST-win64-b01b984e215a0c86b82fa2c51c7c98aad4f5038d` (run 49054636995) |
| Artifact zip SHA-256 | `e272bdc63d02a8f1b63b274e4a0adc1c6976304c783a24418cc7948b53d6ff28` (3 667 500 B) |
| Installer | `Blueberry-0.2.0-windows-x64-eng-testtrust-setup.zip` SHA-256 `dfb87f56a54eb2129b4d48d691e4375f997eb528bff422b3864804a3ec21ada2` (3 684 569 B) |
| Build identity | release 0.2.0, build_id `bd49b7f222c2c3fdd`, source `b01b984e`, contract 1.7.0, channel engineering, trust engineering-test-trust, signed false, release false |
| Expiry | 2026-12-27 05:44 +0330 (Actions retention 14 days) |
| Download | `gh run download 49054636995 -R hassan-anari/Blueberry -n blueberry-ph09-unified-ENGINEERING-TEST-TRUST-win64-b01b984e215a0c86b82fa2c51c7c98aad4f5038d` |

Core-only: no optional module, model or package bytes in the bundle (U3, U10 `installer_bundle_still_core_only`,
restricted-boundary jobs). Acquisition: `OWNER_ACCEPTANCE_PROCEDURE.md`.

## F. Promotion
phase03/integration verified equal to `c0de6494` immediately before a single fast-forward (no force) to this records
commit. PRs #133, #134, #124 resolved as incorporated (#134 not merged into main). PR #31, issues #105 and #79 updated.
`OWNER_DECISIONS.md` (D-TRUST-FINAL) and `SEMANTIC_ACTIVATION_CHECKLIST.md` corrected.

## G. Wave closure
`DISPOSITION_REGISTER.md` (historical PRs, debug branches, custody). Separation of completed engineering, owner-run
acceptance, deferred final-release obligations and future backlog: `OWNER_ACCEPTANCE_PROCEDURE.md` §5.
