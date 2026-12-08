# E-QA — Independent G0 review checklist (Phase 02)

Role: E-QA (independent; signed-in-role label in comments). Prepared 2026-12-08 against frozen main `dc5f72968cca36cfa4dddab76f097c0c2eb1bc1e`.
Applied 2026-12-08 to `0b499421cc89db648535dce2583aa41826ffb998` → G0-GO (see ../../qa/G0_VERDICT.md). Applies to A's G0-BOOTSTRAP candidate on `phase02/integration` at an **exact full SHA**. A verdict on any other SHA is invalid.
Each item is recorded as PASS / FAIL / PARTIAL / BLOCKED / NOT RUN with evidence (path@SHA, command, log). "Static" = source review only; "Executed" = a command actually run (state platform). Linux host compile ≠ Windows/MinGW PASS.

Severity: **P0 blocker** = foundational contract missing/contradictory → G0-NO-GO. **P1** = must be fixed before the affected workstream's candidate merge (may GO with tracked request). **P2** = minor/doc.

## G0-A Refs, provenance and scope (static + executed)
| ID | Check | Sev if failed |
|---|---|---|
| A01 | `phase02/integration` exists, created from verified main `dc5f729…` (merge-base == main); main unchanged | P0 |
| A02 | Umbrella Draft PR integration→main exists, open, unmerged; early checkpoint comment with full SHA | P0 |
| A03 | Feasibility PR heads #2/#3/#4/#6/#7/#8/#9 unchanged; none merged; no branch rewrites/force-push in history | P0 |
| A04 | Frozen docs unchanged (`docs/freeze/**`, `docs/design/**`): hashes in tools/g0_baseline_check.py; 267 inventory (251/9/7), 46/11/4 routes, 63 design refs, 110 canonical PNGs | P0 |
| A05 | No hidden scope expansion: Phase-02 inventory rows BB-ACC-001…012 (auth, billing, website, admin), BB-CORE-009 (network sync, TB-009 Phase 03), BB-ACC-008 (payment) are explicitly scoped as local/contract-only or deferred in a **separate progress register**, not marked implemented, no backend/website/billing work | P0 if work started, P1 if unmapped |
| A06 | Source provenance map for every transferred file: source PR, commit, path, adaptation, license. No blanket copy of `spikes/**`, no QA EXEs, model weights, competing engines, Mesa DLLs, duplicate FFmpeg | P0 |
| A07 | PR #9 old Director `1bb1044` and static ASS fixture NOT promoted as final engines (TB-003) | P0 |
| A08 | No secrets, keys, tokens, owner media, generated binaries; root `.gitignore` (none exists at main) prevents build dirs, `__pycache__`, `*.pyc`, `_inputs/`, `_deps_dl/`; existing tracked .pyc left untouched (owner decision) | P1 |

## G0-B Ownership and coordination
| ID | Check | Sev |
|---|---|---|
| B01 | `docs/development/phase02/{COORDINATION,TASK_BOARD,OWNERSHIP,INTEGRATION_PLAN,DECISION_LOG}.md` + `contracts/` published by A | P0 |
| B02 | OWNERSHIP assigns every production path, shared helper, test dir, CMake registration and CI file to exactly one role; machine-checkable non-overlap (glob list); E-QA path for tests/fixtures/evidence defined | P0 |
| B03 | Change-request protocol (PH02-CR-NNN), contract revision rule (additive minor, breaking = new major + E review) | P1 |
| B04 | Acceptance matrix maps TB-001…008, D01–D05, G07/G11/G12 to owner + E evidence type | P0 |

## G0-C Contracts (static review, compile where possible)
| ID | Contract | Must contain | Sev |
|---|---|---|---|
| C01 | Versioning/ABI | Core API version + module ABI version macros; `{abi,size}` struct prefix, append-only minors, major = new cap id@N; negotiation via entry(host_abi); explicit incompatible rejection code | P0 |
| C02 | Errors | Single typed error enum (OK, CANCELLED, INCOMPATIBLE, NOT_FOUND, IO, NO_SPACE, TRUST/SIGNATURE, HASH, PATH, REPLAY, CONFLICT, BUSY, TIMEOUT, UNAVAILABLE…), message buffer rules; no silent success | P0 |
| C03 | Memory/lifetime | Opaque handles; owner-provided free; no CRT objects across boundary; handle validity until unload; invalidation only on successful unload | P0 |
| C04 | Threads | UI/main-thread-affine calls declared and asserted; job-thread callbacks rules; NULL-safe | P0 |
| C05 | Capability/Job API | Capability discovery with states (available / not installed / incompatible / disabled / provider-blocked); job submit, progress, cooperative cancel, unload_check / unload_if_idle, cancel-and-unload with timeout (stays loaded), bounded wait, no idle spin (TB-004) | P0 |
| C06 | One host / DB / registry | Single native host, single SQLite WAL DB, single package registry & dependency closure; no private duplicate DB/FFmpeg | P0 |
| C07 | Storage (C) | Workspace + brand + content UUID; revision model; atomic mutation+outbox; conflict and relink fingerprints; migration/version; durable settings schema | P0 |
| C08 | Packages/trust (D) | Manifest fields (id/version/kind/platform/arch/min-max ABI/caps/deps/sizes/hashes/provenance/license/signing class); separate native vs data trust classes; verify-before-activate; traversal/tamper/replay rejection; staged atomic install/rollback; production trust store fail-closed (no fixture key) | P0 |
| C09 | UI routes/theme/locale (B) | Route IDs == 46 screens + 11 overlays from NAVIGATION_ROUTING.json, truthful unavailable state; semantic token registry from DESIGN_TOKENS.json; System→Dark default; FA/EN, RTL/LTR; identity resolved centrally | P0 |
| C10 | Update (D/A) | GitHub Releases metadata fixture, signed manifest, staged update, active-job deferral, health-check rollback; no startup network requirement; no optional prefetch | P1 |
| C11 | Real compile seam | B/C/D can each compile and link against the published headers + stub/skeleton without editing A-owned files | P0 |

## G0-D Build/CI
| ID | Check | Sev |
|---|---|---|
| D01 | Minimal CMake skeleton builds (Windows x64 MinGW-w64 UCRT) on exact SHA; CI run URL, job, toolchain versions recorded | P0 |
| D02 | Pinned toolchain (MSYS2 package versions or image digest), deps lock with SHA-256 (SQLite 3.54.1, cJSON 1.7.18, miniz 3.0.2, Monocypher 4.0.2, CUI 0b8113f + BB-CUI-001/002 with patch hashes) | P1 |
| D03 | CUI patches vendored in production path with recorded SHA-256 (PR #4 originals: 0001 `7a15afbe…`, 0002 `53a8d589…`); avoid `--ignore-whitespace` hiding patch drift | P1 |
| D04 | One CI workflow owned by A; per-target CTest; changed-path dispatch; no feasibility workflows reused for production | P1 |
| D05 | Core artifact contains no future engine/model/fixture key/design PNG/prototype HTML | P0 |

## Verdict rule
GO = no unresolved P0; every P1 has a filed request. GO means contracts sufficient for parallel development — not release, not production acceptance, not Windows GUI acceptance.
Report: `[PH02][E-QA][READY] G0-GO` or `[PH02][E-QA][BLOCKED] G0-NO-GO`, with reviewed integration SHA, contract SHA, findings, executed vs not run.
