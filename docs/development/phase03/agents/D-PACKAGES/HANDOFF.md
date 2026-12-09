# D-PACKAGES — Phase 03 handoff (PH03-D01: N-13 recovery, N-12 native package enablement)

| Field | Value |
|---|---|
| Branch / PR | `phase03/packages` → Draft PR to `phase03/integration` (never `main`) |
| Baseline | `001b5419ecad1b202c7d56b09a9263e18f31ed44` via `phase03/integration@178aa2e8308133d7a8e6744cf7b5ea80e3d61366` (bootstrap) |
| Native contract | 1.3.0 unchanged by D (shared headers / root build untouched; proposals in `CR_PROPOSALS.md`) |
| Owned paths | `src/packages/**`, `src/update/**`, `packaging/manifests/**`, `tests/packages/**`, `tests/fixtures/packages/**`, this directory |
| Last verified remote SHA | recorded in PR comments (a commit cannot embed its own SHA) |
| Status | **IN PROGRESS** — CP-01 plan |

## Plan
1. N-13: classify the existing-profile `BBF_E_FORMAT` from the actual code paths; reproduce each class with exact prior
   schema artifacts from Git history; non-destructive diagnostics/recovery; owner-side read-only procedure.
2. N-12: single package-manager owner (trust gate serialised with every other pm call); native activation validation
   (module ABI/API, signed engine manifest, table minimum sizes, approved capability/operation declarations,
   dependency resolution, trusted entry, immutable version bindings, no fixture trust in production); synthetic signed
   packages + existing test module only.
3. Keep the Core-only distribution; no downloads, signing keys, update service, engine implementation.

## Next action
- N-13 classification and fixtures.
