# E0 preparatory independent review — 2026-12-08 (Asia/Tehran 02:1x, UTC 22:4x 2026-12-07)

Status: **G0 decision PENDING — A's G0-BOOTSTRAP not published.** No GO/NO-GO issued.

## Remote state observed (git ls-remote + GitHub API, read 2026-12-08)
- `main` = `dc5f72968cca36cfa4dddab76f097c0c2eb1bc1e` (matches frozen baseline; PR #5 and #10 merged).
- `phase02/integration`: **absent**. No umbrella PR. No `phase02/*` workstream branches. No A-CORE handoff or COORDINATION/TASK_BOARD/OWNERSHIP files.
- Feasibility PR heads #2/#3/#4/#6/#7/#8/#9 open Drafts, unmerged, heads equal frozen pins.

## Executed checks (Linux sandbox, Debian gcc 14.2.0 — NOT Windows/MinGW)
`python3 tools/g0_baseline_check.py --repo <clone>` → 36/36 PASS (log: e0-baseline-check-2026-12-08.log):
main pin; 7 feasibility pins present and unchanged remotely; PR #9 tested `4901a42` is ancestor of head `e078bf7` and the diff touches only `docs/phase01r/agent-e/**` (no source/workflow change); frozen JSON hashes; 267 inventory (251/9/7, unique IDs, all NOT_IMPLEMENTED); routes 46/11/4; 63 design refs; 110 canonical PNGs; CUI patch SHA-256; all 9 PR #9 public headers compile standalone as strict C99 (`-std=c99 -Wall -Wextra -pedantic -Werror`).

## Not run
Windows build, CI dispatch, any runtime/GUI/IME/DPI test, artifact measurement — no G0 candidate exists.

## Pre-G0 findings for A (to verify in bootstrap; not yet defects against a candidate)
| ID | Sev (at G0) | Observation (source) | Expected in G0 bootstrap |
|---|---|---|---|
| PF-01 | P0 if unscoped | Inventory phase=2 contains BB-ACC-001…012 (register/auth, billing, subscriptions, public website, admin console) and BB-CORE-009 (sync/conflicts). Phase 02 prompt forbids website/billing/backend production and network sync is TB-009/Phase 03. | Explicit scope disposition per ID in a separate progress register (local/contract-only, UI unavailable state, or deferred by owner); inventory untouched |
| PF-02 | P0 | PR #9 `inputs.lock` pins Director `1bb1044` and `pr5_owner_scope f8d144a`; adapters target old Director/ASS fixture. | Not transferred as final; fixture-only labelling; final engines Phase 05/06 |
| PF-03 | P1 | PR #9 CI installs MSYS2 UCRT packages unversioned (`update: false`, image-dependent). | Toolchain pin (package versions or recorded image + `gcc/cmake --version` evidence) |
| PF-04 | P1 | CUI fetched from `github.com/yappologistic/CUI` @ `0b8113f`; BB-CUI-001/002 applied from PR #4 extraction with `git apply --ignore-whitespace`. | Patches vendored in production path with SHA-256 (0001 `7a15afbe…`, 0002 `53a8d589…`); provenance + licence recorded; strict apply |
| PF-05 | P1 | No root `.gitignore` at main; a `__pycache__/*.pyc` is tracked (owner declined cleanup). | A adds ignore rules for build/_deps_dl/_inputs/__pycache__/*.pyc without touching the existing file |
| PF-06 | P1 | PR #9 module ABI v1: `{abi,size}` prefix, opaque inst, module-owned free, main-thread create/destroy, `active_work`/`cancel_all`. No typed thread-affinity assert, unload timeout semantics live in registry not header. | Contract v1 states thread-affinity enforcement, cancel-and-unload timeout behaviour and handle invalidation rule explicitly (TB-004) |
| PF-07 | info | EVIDENCE_AND_GATES records main `0496472…` (pre-#5/#10 historical); current is `dc5f729`. Not a defect. | Use dc5f729 as base |

## Exact next trigger
Owner resumes E-QA with A's `[PH02][A-CORE][READY] G0-BOOTSTRAP` comment and the integration full SHA. E then: fetch exact SHA → run g0_baseline_check.py against it → G0_REVIEW_CHECKLIST.md items → dispatch/inspect A's Windows CI on that SHA → verdict comment on umbrella PR → open QA Draft PR `phase02/qa` → `phase02/integration`.
