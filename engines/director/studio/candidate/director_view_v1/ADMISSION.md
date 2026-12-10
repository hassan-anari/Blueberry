# director_view@1 — admission proposal (DS-01) — PH05-DS-I01

**Status: PROPOSAL for the native-contract owner. Not admitted.** Nothing in `include/bbf` or `contracts/v1` changes until
the owner records the decision below. The shared baseline (every build with `BB_ENG_DIRECTOR_STUDIO` OFF, the default)
keeps exactly the admitted native contract 1.5.0 capability table and refuses `director_view@1` (evidence: `ds/baseline`,
case A000).

Location: this proposal and its header live under `engines/director/studio/candidate/` (the Studio task's own path),
not under `contracts/`: the server contract gate (`server-ci`, `server/scripts/contract_delta.py`) correctly treats every
file under `contracts/` as a contract change needing owner approval. The handover had placed the header under
`contracts/proposals/` (commit afb4b00, `[skip ci]`), which that gate flagged on the first CI run of this branch; it was
moved here unchanged. It enters `contracts/` only through the admission steps below.

## 1. What is proposed
| Item | Value |
|---|---|
| Capability id | `director_view@1` (struct table, `table_abi` 1, `table_min_size` = 8 + 7 function pointers; x64: 64 B) |
| Declarations | `bbf_director_view_v1.h` in this directory — verbatim CONTRACT_DELTA §9 (Director IR-07), unchanged |
| Provider | `bb.director` **0.7.0** and later only (descriptor `provides` = `director@1,director_view@1`; signed `engine.manifest.json` lists both). 0.6.0 is never re-emitted: CMake refuses `DIR_ADVERTISE_VIEW` for a version ≤ 0.6.0 |
| Consumers | Director Studio (DIR-03) in the product UI, through `bbf_host_require("director_view@1")`; every session call on a host job of `bb.director` |
| Semantics | the normative list in the header comment (open/render/pick/edit/commit/close; BGRA8 premultiplied producer-owned frames released exactly once; open session + undelivered frame = active work; NOT_FOUND vs VERIFY on open; exact-base commit, host persists; set_light session-only, DS-08) |
| Not proposed | GPU in Studio (F4 NO-GO stays), Agent-proposed edits (DS-07 gate), lights in the scene contract (DS-08 decision), production signing |

## 2. Mechanical admission steps (when approved)
1. Move the `#ifndef BBF_CAP_DIRECTOR_VIEW_V1` block verbatim into `include/bbf/bbf_interop.h` and
   `contracts/v1/native/bbf_interop_v1.h` (contract version bump by its owner).
2. Add `director_view@1` (`table_abi` 1, `table_min_size` 64) to the approved capability table in
   `src/packages/pkg_engine.c`; delete the `ENG_CANDIDATES` row and the `BBF_ENG_DIRECTOR_VIEW` switch.
3. Keep `BB_ENG_DIRECTOR_STUDIO` (TEST trust, engineering kit install) until production signing (TB-008) exists; the
   Studio sources then compile into the normal `bb_ui`.
4. Re-run `ds_lifecycle` (engineering and baseline), `ds_studio_ui` and the contract validation on the admitted tree.

## 3. Evidence offered (author tests, not independent acceptance)
Windows x64 workflow `.github/workflows/phase05-director-studio.yml` (run and SHA in `docs/development/phase05/agents/M-DIRECTOR-STUDIO/HANDOFF.md`):
- `windows-engine`: 0.6.0-configuration regression of the shared engine sources (accepted `dir_tests`), 0.7.0 manifest
  check (director@1 entry identical to the 0.6.0 configuration; director_view@1 added), export surface + system-only DLL
  closure, packaging with the accepted packs 1.0.1 verified byte-for-byte against `PACK_CANONICAL_SUMS`, packaging rules.
- `windows-studio`: real package manager + trust gate + native host (`ds_lifecycle`, ASCII and Persian/mixed-Unicode
  roots, byte-identical frames), Director Studio functional suite on the shipped shell headless and in a real Win32 window.
- `windows-baseline`: option OFF → A000 `director_view@1 is not an approved capability`.

## 4. Package identity
- **0.6.0 unchanged**: archive `1dde7de8…0d9a`, manifest `060b8ea6…8d27`, DLL `0ba9d9e3…233f` — never rebuilt as a
  package, never re-signed. The workflow compiles the 0.6.0 configuration only to re-run the accepted engine suite.
- **Packs 1.0.1 reused**: one identity; the producing run re-creates them from `0f17e0b3` and fails unless every file
  equals the canonical accepted bytes (no new pack identity is issued).
- **0.7.0 candidate**: produced ONCE by run 48607030589 (source `5b5bdbcf…`, archive sha256 `7db530c5aab480…`; full digests in the handoff). That run is designated in
  the workflow (`CANON_070_RUN_ID`, `CANON_070_SUMS`) and every later run downloads and verifies exactly those bytes; a
  different 0.7.0 is never emitted. Any engine change after designation requires a new version (0.7.1, …).

## 5. Owner decision requested (finite)
| Option | Effect |
|---|---|
| **A — admit** `director_view@1` as specified (recommended) | steps of §2; DS-01 closes after one focused independent QA of the host resolution on the admitted tree |
| B — admit with changes | name the changes; the candidate is revised and re-proposed (new engine version) |
| C — defer | Studio stays engineering-only behind `BB_ENG_DIRECTOR_STUDIO`; DS-01 stays OPEN with this proposal as its input |
