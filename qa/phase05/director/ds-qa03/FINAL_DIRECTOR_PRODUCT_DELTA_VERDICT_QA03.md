# PH05-DS-QA03 — Final Director product delta acceptance of PR #86

**FINAL-DIRECTOR-PRODUCT-DELTA-VERDICT: DESIGN DELTA ACCEPTED WITH CONDITIONS (DM1 CLOSED) — ENGINEERING ACCEPT WITH CONDITIONS (unchanged, 0.8.1 + 0.7.0) — INTEGRATION NOT READY — PRODUCT ACTIVATION NOT AUTHORIZED**

QA-only record continuing #111 (QA02 `dcb32666`). No implementation edit, no package rebuild, no 0.8.2, no contract
admission, no merge, no signing, no activation. F4 not repeated. No broad engine audit.

## 1. Subject

| | |
|---|---|
| PR #86 | `phase05/director-studio`, Draft, head `17bcab7c` (records; changes only HANDOFF.md + 13 JPGs over `fd131600`) |
| Final executable | `fd1316002899f9d5e387cbbfa963e08c02d54d14` (`f89c932` → `c67aaa7` → `fd13160`; merges `c96250b` baseline `d16969a`, `b5a7e67` #109 `b668ae8d`) |
| Inputs | BB-UX01 delta #106 `ecf568ea` (`qa/ux01/DIRECTOR_DESIGN_DELTA.md`), #109 (`b668ae8d` merged; head now `78a8c23f`), latest promoted baseline `07efc78e` |
| CI | 48678341040 phase05-director-studio (push, fd131600, 3/3 jobs success); 48678349622 phase03-build (PR #86, fd131600, 3/3 success, base then `d16969a`) |

## 2. A — Provenance and unchanged engines: PASS

QA downloaded the artifacts; every zip sha256 equals the GitHub digest and the HANDOFF (`evidence/identities_and_artifacts.txt`).
bb.director **0.8.1** (`0554be4d…2d28`, manifest `e96dc1e2…67ba`, sig `7b4a9df5…9a73`, `bb_director.dll` `ede56937…f687`)
and bb.director.gpu.r3d **0.7.0** (`12d4c0a4…e10b`) are byte-identical to QA02 `exact_bytes_sha256.txt` in the packages
artifact and in the runnable build. `engines/director/src`, `engines/director/gpu`, `src/packages` unchanged since
`1a29f4cc`; the only `include/bbf` change is storage (baseline). **F4 GO (QA02 run 48658114679, software GL) preserved**;
nothing in the delta touches runtime, teardown or the GPU path, so F4 is not repeated.

## 3. B — Final design delta (against BB-UX01 DM1–DM6, real Win32 captures + headless states)

| # | Result | Practical assessment |
|---|---|---|
| **DM1** | **CLOSED** | Shot views letterbox to 9:16 with frame, action/title-safe and caption band (U134 real pixels 338×600 in 687×600; DS-WIN shot-9x16 EN 1280×720, FA 1600×1000). Inspector portrait preview at 9:16 with the same guides; strip tiles are 9:16 renders. The creator now sees the vertical frame being directed. |
| DM2 | ACCEPTED | Bottom shot strip of per-shot 9:16 renders (U132 108×192) with name, FOV, 9:16; selection drives the preview (U133). Asset library kept in place as unavailable (U131). `bb_thumb_tile` not used because it crops portrait to 1.2:1 — a justified deviation (recorded for BB-UX02, §6). Residual: QA03-F6. |
| DM3 | ACCEPTED, residual | Build/admission badges, renderer chip, frame counter, units, hashes moved to Details; GPU choice in view options; one "Selected: …" status (U130). Residual: governance id "(DS-07)" still on the primary Revisions section (QA03-F5). |
| DM4 | ACCEPTED | Catalogue display names EN/FA for all 12 assets, shots «نمای باز / بسته / کناری» / Wide shot / Close-up / Side shot (U130, U135); ids only in Details. Truncation at 1280: QA03-F6. |
| DM5 | ACCEPTED | Orbit controls are separate, named, focusable glyphs in the viewport toolbar; scene Undo/Redo of the working copy in the header (Ctrl+Z / Ctrl+Shift+Z), never touching a stored revision, cleared on reopen (U136–U139). One Apply per section, disabled until changed (Apply light disabled in DS60/DS61). UX-P03 not adopted (owner decision, as required). Orbit glyphs remain circular-arrow-like; separation by position and naming makes the practical confusion low. |
| DM6 | ACCEPTED WITH DEVIATION | Rail below 1600 px in the editor without changing the saved preference; inspector is its own scrolling column, title and controls in view at 1280×720 (U140, DS52, DS-WIN 1280). Deviation: below 1366 px the requirement asked for a side sheet; the implementation keeps a narrowed column. Practical impact: inspector fully usable, viewport narrower (~620 px). Acceptable for the product delta; must be reconciled with #109's `bb_inspector_pane` at integration (QA03-F2). |
| EN/FA, light/dark | PASS | Win32 captures for all four looks at 1600×1000 and 1280×720 (evidence artifact), RTL mirrored with LTR axes, FA names and notices localized. |

## 4. C — Functional corrections

**QA02-F3 (Content Domain): PASS, copy finding.** Studio saves go through the unchanged canonical policy: the child-kind
check runs inside the document write transaction, so approved content is saved and demoted to review in one write
(U151–U152, rev 1→2, stage review); scheduled/published refuse with `publication_active` /
`published_content_protected`, document head and live pins unchanged, edits kept unsaved (U153–U154); pins added by the
refused attempt are released (pre-existing observable orphan/retry path if release fails). FA explanations present
(U155). **Not fully truthful:** see QA03-F3.

**QA02-F4 (park/picking): PARTIAL.** Park of a hidden unsaved live-GPU session (U161, workers 0, guard on), pick refused
while parked and before the first resumed frame (U162–U163), correct pick after resume (U164) and on new GPU frames via a
CPU reference of the displayed size (U165) — all on the Mesa ICD (29/0). Viewport resize is safe (reference at displayed
size), drag does not pick, thumbnails per shot fixed, lifecycle 39/0 and leases 0 unchanged (no persistence/lifecycle
regression). **Not closed:** camera and scene changes after the displayed GPU frame are not invalidated — QA03-F4.

## 5. D — Admission and integration

**A1 proposal (QA02-F1/F2): CONFORMANT AS A PROPOSAL.** Row `{ "director_view@1", 1, 7, { "frame_info" }, …, 0, 8, "frame_info" }`
has exactly the media@1 / `reader_cancel` shape; the generic `pkg_engine.c` rules (feature iff `table_min_size` 72; table
≥72 with manifest 64 refused `BBF_E_INCOMPATIBLE`) then apply with no director-specific code; `frame_info` before the first
successful render → `BBF_E_STATE`, `*out_json` NULL; no exemption. Consequence confirmed: under the A1 row 0.8.1 is
**refused**, so admission requires a new immutable identity (proposed 0.8.2) and the row and package must land together.
Not authorized or built here.

**Integration: NOT READY.**
- QA03-F1: #86 is a baseline behind (merged `d16969a`; tip `07efc78e`); GitHub reports `dirty`.
- QA03-F2: #109 advanced to `78a8c23f` with its own editor rail and inspector pane for DIR-03.

## 6. Findings

| # | Severity | Finding | Required action |
|---|---|---|---|
| QA03-F1 | **MEDIUM — integration blocker** | Not on the latest promoted baseline `07efc78e` (Calendar W03-A). Conflicts in `src/ui/CMakeLists.txt` and `src/ui/bb_shell.c` (include, PLAN-02/DIR-03 dispatch, source list) — additive; i18n merges cleanly (valid JSON, no duplicate keys). QA union `a205210c` is not compiled; 48678349622 ran against `d16969a`. HANDOFF again records the prior baseline. | Forward-merge `07efc78e`, CI on the result, Calendar CAL tests + Studio suites green |
| QA03-F2 | **MEDIUM — integration blocker** | #109 head `78a8c23f` adds S-07 shell rail (`sidebar_collapsed_now`, `bb_route_is_focused_editor` incl. DIR-03) and `bb_inspector_pane` (side sheet <1366). #86's per-frame `editor_rail`/`editor_rail_prev` is a second mechanism; merging conflicts in `bb_shell.c` (3 hunks) and en/fa i18n. | Re-merge #109 head, keep one rail (the shared one), adopt `bb_inspector_pane` or record the DM6 column deviation with the owner |
| QA03-F3 | MEDIUM — product truthfulness | Refusal copy instructs "Unschedule it in Publishing first" and "Create a new version of the content" (EN + FA). Neither exists in this build: Publishing is not an AVAILABLE route and `scheduled→approved` is the server event `publication_cancelled` (not a client edge); there is no new-version action. | State only what is true (nothing saved, edits kept, scheduling/publication is managed by publishing) in EN/FA; extend U153–U155 to check the text |
| QA03-F4 | MEDIUM — functional (QA02-F4 residual) | The GPU pick reference renders at the **current** orbit camera (`g.yaw/pitch/dist`) and **current** session scene, not those of the displayed frame. `bb_ds_pick` checks only `vp_seq == orbit_seq` and the guard; `bb_ds_orbit` (orbit glyphs, keyboard, wheel zoom) and a successful `J_EDIT` do not invalidate, and the pump runs edits and the pick before the next viewport render. A click between such a change and the next displayed GPU frame can select against a pose/scene the user does not see. CPU path unaffected. | Stamp each displayed frame with its camera and edit generation; refuse the pick (or render the reference at the displayed camera and refuse after edits) when they differ. Add U166 orbit→pick and U167 edit→pick before the next GPU frame |
| QA03-F5 | LOW — DM3 residual | `ds.agent_gated` shows "(DS-07)" in the Revisions section (EN/FA); `ds.noengine.desc` shows `director_view@1` on the no-engine page. U130's denylist misses gate ids. | Remove ids from both strings; add gate-id pattern to U130 |
| QA03-F6 | LOW — readability | Strip tiles truncate "55° field of vi…" at 1280 and 1600 (EN); object names truncate at 1280 ("Mid-century lou…", FA «صندلی راحتی م…»). | Shorter FOV label or two-line tiles; full name as tooltip |
| QA03-F7 | INFO — BB-UX02 record | (a) `bb_capability_notice` calls `bb_a11y(sh, 0, …)`, which names the previously id'd component (renamed the header Save); the Studio's anchor workaround (`ds_notice`) holds; defect still present at #109 `78a8c23f`. (b) `bb_thumb_tile` crops 9:16 to 1.2:1, unusable for shot frames; still present at `78a8c23f`. | Recorded on #109; fix in the shared kit, then #86 adopts |
| QA03-F8 | INFO | #86 title/body still describe PH05-DS-I02 / READY-FOR-DIRECTOR-COMBINED-TARGETED-ACCEPTANCE. | Reconciled by QA comment on #86 |

## 7. Verdict — FINAL-DIRECTOR-PRODUCT-DELTA-VERDICT

**Accepted engineering behaviour** — bb.director 0.8.1 `0554be4d…` + runtime 0.7.0 `12d4c0a4…` unchanged; F4 GO
(software GL); DM1 closed and DM2–DM6 accepted for the product delta (DM6 with the column deviation); Content Domain
save/demote/refuse atomic with pins preserved; hidden-session parking, pick refusal before the first resumed frame,
correct pick on resumed and new GPU frames, per-shot thumbnails.

**Remaining genuine integration blockers** — QA03-F1 (baseline `07efc78e`), QA03-F2 (#109 head, single rail /
inspector pane). Before integration also: QA03-F3 (truthful refusal copy) and QA03-F4 (stale camera/scene pick on GPU
frames) with targeted cases; QA03-F5/F6 may follow in the same pass.

**Formal contract admission requirements** — owner decision on `director_view@1` with A1 as proposed (row, feature
`frame_info`, signed `table_min_size` 72, `BBF_E_STATE` before first render, no exemption); on admission a new immutable
identity (0.8.2) produced once by one designated run and landed with the row; 0.8.1 is refused under A1. Not authorized
here.

**Physical and production activation gates (unchanged)** — DS-07 (IR-10 consent / approval binding), DS-08 (lighting
session-only), TB-012 physical GPU, physical HiDPI, IME, Narrator, TB-008 production signing, G11 / TB-023 licensing,
OD-7 catalogue / install-on-demand, production activation. **Product activation: NOT AUTHORIZED.**

## 8. Method and limits
Git and artifact verification, code review of the changed Studio/UI paths, CI suite lines and Win32 captures from the
evidence artifact, local trial merges. No local build (no toolchain in the QA sandbox), no new CI run, no interactive or
physical device check.
