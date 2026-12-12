# DS-08 (IR-02) — lighting: owner decision record (PH05-DS-I01)

**Status: DECISION REQUESTED. Current implementation = option A (session-only, labelled).** No persistence contract
change has been made; none will be made without the owner's recorded choice.

## Facts
- `blueberry.director_scene.v1` has no `lights` member. The engine's `set_light` edits a session-local light rig only;
  `commit()` does not carry lights (header comment of `engines/director/studio/candidate/director_view_v1/bbf_director_view_v1.h`).
- The Studio shows the lighting panel with a permanent "Lighting: session only" badge and explanation, a header badge
  while a light edit is active, and an "unsaved" warning after Apply light. After Save the warning stays (lights were not
  saved); after Reopen the lights are back to the engine default and the warning is gone.
- Tests: `ds_studio_ui` U036 (edit accepted and labelled session-only), U043 (still marked unsaved after Save), U046
  (reopen does not present session lights as saved). DS-06 persistence of the scene is unaffected.

## Options
| Option | Scope of work | Risk |
|---|---|---|
| **A — keep session-only** (recommended for I01) | none beyond what exists; DS-08 closes with "documented as session-only, UI says so" (the tracking record's own second branch) | users lose light tweaks on reopen (stated in the UI) |
| B — lights become part of the scene contract | schema `blueberry.director_scene.v1` → new minor/major with `lights[]` (position, intensity, colour temperature, enabled; units/limits), engine parse/validate/commit, `director_view@1` commit carrying lights (contract owner), storage stays a document body (no migration of the entity), reopen/save tests, contract validation, new engine version | contract + schema change across owners; belongs to the coordinated Content Domain contract change, not CR-002 |

## Decision
| Field | Value |
|---|---|
| Choice (A / B) | _pending owner_ |
| Decided by / date | |
| Follow-up | A: mark DS-08 DONE in DIRECTOR_STUDIO_TRACKING.md with this record. B: open the schema/contract change with its owners; DS-08 stays OPEN until it lands with tests. |
