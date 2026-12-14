# D-PACKAGES — Phase 03 handoff (PH03-D01: N-13 recovery, N-12 native package enablement)

| Field | Value |
|---|---|
| Branch / PR | `phase03/packages` → Draft PR to `phase03/integration` (never `main`) |
| Baseline | `001b5419ecad1b202c7d56b09a9263e18f31ed44` via `phase03/integration@178aa2e8308133d7a8e6744cf7b5ea80e3d61366` (bootstrap) |
| Native contract | 1.3.0 unchanged by D (shared headers / root build untouched; proposals in `CR_PROPOSALS.md`) |
| Owned paths | `src/packages/**`, `src/update/**`, `packaging/manifests/**`, `tests/packages/**`, `tests/fixtures/packages/**`, this directory |
| Last verified remote SHA | recorded in PR comments (a commit cannot embed its own SHA) |
| Status | **IN PROGRESS** — N-13 and N-12 implemented; final Windows CI on the head pending (see Verification) |

## Plan
1. N-13: classify the existing-profile `BBF_E_FORMAT` from the actual code paths; reproduce each class with exact prior
   schema artifacts from Git history; non-destructive diagnostics/recovery; owner-side read-only procedure.
2. N-12: single package-manager owner (trust gate serialised with every other pm call); native activation validation
   (module ABI/API, signed engine manifest, table minimum sizes, approved capability/operation declarations,
   dependency resolution, trusted entry, immutable version bindings, no fixture trust in production); synthetic signed
   packages + existing test module only.
3. Keep the Core-only distribution; no downloads, signing keys, update service, engine implementation.

## Checkpoints (remote, `phase03/packages`)
| SHA | Content | CI |
|---|---|---|
| `a09fbeb` [skip ci] | CP-01 handoff/plan | — |
| `be85816` [skip ci] | CP-02 N-13 code + `test_pkg_n13` + exact historical fixtures | — |
| `2e6e345` [skip ci] | CP-03 owner script + `N13_RECOVERY.md` | dispatch **48229748379** (phase02-build, `ref`=2e6e345): release / debug-asserts / stubs **PASS**; `test_pkg_n13` 83/0 (real storage: foreign prototype → `BBF_E_FORMAT` reproduced on Windows), `_pkgreg_fx` 68/0 |
| `8cdfcb5` [skip ci] | CP-04 N-12 code + `test_pkg_native` | covered by the run on the head below |
| head | CP-05 docs: CR proposals, manifest spec, handoff | final dispatch (heavy) — see PR comment for run id |

## N-13 — status: classified, candidate reproduced, owner profile NOT reproduced
See `N13_RECOVERY.md`. Primary candidate: Phase 01 unified-foundation prototype `packages.db` in the same data root
(reproduced from its exact schema text → the owner's `BBF_E_FORMAT`). Owner confirmation needs the read-only report
(`n13_profile_diagnose.ps1`). Implemented: read-only diagnosis, annotated failed-open message + diagnosis log line,
explicit non-destructive set-aside (D-internal until CR-D1), clearer pre-v1.3.0 restore-plan messages. No automatic reset.

## N-12 — status: package side implemented, host-side adoption proposed (CR-D2)
- Single pm owner (`pkg_owner.c`): every public `bbf_pkg_*` taking a manager and the updater's pm-using entry points run
  under the manager's owner; re-entrant; other threads wait; the main thread never waits (`BBF_E_BUSY` / not active);
  close waits for the owner and wakes waiters with a retired handle. Gate/host/UI code unchanged.
- Native activation (`pkg_engine.c`): signed `engine.manifest.json` required at install and every activation; approved
  capabilities, operations, features, table ABI/min sizes (cross-checked against `contracts/v1` at test time); module
  ABI / core API / version identity; package capabilities == provides; requires resolved through active verified
  declared dependencies; immutable dependency version binding (`"bound"` recorded at install).
- Host-side checks implemented for adoption (`bbf_pkg__check_module_desc`, `bbf_pkg__check_cap_table`,
  `bbf_pkg__native_binding_json`); wiring into the host is CR-D2 (A). Until adopted, the host still accepts any
  descriptor the gate-verified binary returns and checks tables only against size 8 — N-12 **closure needs CR-D2**.
- No engine, no model, no download, no signing, no update source. Production trust stays empty (DEC-009); the test
  capability vocabulary exists only in the test-trust library (`test_pkg_production`, `test_pkg_f04_artifacts`).

## Tests (label `packages`, both backends)
| Test | Evidence |
|---|---|
| `test_pkg_n13` / `_pkgreg_fx` | 83/0 real storage, 68/0 fixture (local + Windows 48229748379) |
| `test_pkg_native` / `_pkgreg_fx` | 165/0 each (local Linux): contract cross-check, 19-case manifest matrix, install refusal, real host load/unload of the test module DLL through the real gate, descriptor/table checks, version binding, tamper → broken + host FAILED, rollback, dependency binding, single-owner contention + close-while-waiting |
| `test_pkg_lifecycle` | native fixture now carries an engine manifest (`echo@1`); all assertions unchanged, 127/0 |
| `test_pkg_production` | + production vocabulary and diagnosis checks |
| all other D suites | unchanged, PASS |

Local full CTest (Linux arm64, zig cc, `-LE heavy`, non-authoritative): every packages/storage/core/acceptance suite
PASS except `test_file` (known Linux sandbox hard-link APPEND artifact, A-owned, unchanged) and four UI tests that timed
out only under `-j8` load (re-run alone: PASS); `qa_packages` one transient bus error under load, PASS on 3 re-runs.

## Commands
```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON
cmake --build build && ctest --test-dir build -L packages --output-on-failure
# Windows CI (exact head): POST actions/workflows/phase02-build.yml/dispatches {"ref":"phase03/packages","inputs":{"ref":"<sha>","heavy":true}}
```

## Open / not done
- N-13 owner confirmation (needs the owner report). CR-D1/CR-D2/CR-D3 adoption (A/B/C). Windows PowerShell 5.1 run of
  the script: NOT RUN. `phase03-build.yml` does not exist yet (A); evidence uses the accepted `phase02-build.yml` by dispatch.
- Unchanged gates: N-5, N-8, TD-F32/F-33, signing, live network. Interop CR stays blocked until N-12 acceptance.

## Next action
- Read the final dispatch result; if green, post READY-FOR-REVIEW on PR #35 with the SHA and run id. Stop (no merge).

## PH03-INT01 integration update (2026-12-09)
No D change. The composition exposes `bbf_pkg_set_aside_registry` / `bbf_pkg_set_aside_resume` to the UI only through
OD-9 (`bbf_ui_recovery_ops`, `bbf_app_packages_resume`), always behind a fresh diagnosis and the user's confirmation of
its token. A04/A03 gates re-run on the final candidate head (see `../integration/TEST_EVIDENCE.md`).
