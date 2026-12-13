# PRV-R08 — Existing Director functionality and resource behaviour (PRV-019 / PRV-020 / PRV-021)

Issue #136 (owner scope decision 2026-12-13 18:01 +0330, comment 7674142840; PM allocation PRV-R01–R09). Frozen base
`phase03/integration` `90a37f5862730ea2a3fff028adbe0015b795c1c4`. Branch `remediation/prv-r08-director-performance`.
Draft PR to `phase03/integration`; no independent promotion, no main merge, no new capability.

## A — Existing Director capabilities (PRV-019 object add/remove, PRV-020 materials)

Question: are object add / remove and material changes implemented and admitted but disconnected, or genuinely absent?

| Layer (at 90a37f58) | Object add / remove | Material change |
|---|---|---|
| `director_view@1` table (`contracts/v1/native/bbf_director_view_v1.h`, admitted native 1.6.0 + A1) | No operation. `edit()` takes an op JSON; the engine (`engines/director/src/engine/dir_view.c` `v_edit`) accepts exactly `move_object`, `set_shot_camera`, `set_light`; anything else is `BBF_E_UNSUPPORTED` | No operation |
| Scene contract (`director.v1.json`, engine `dir_scene.c`) | Objects are the scene's `objects[]`; the only writer is a whole new scene (`bb_ds_new_scene*` seeds a template) | Object fields `id, asset, pos, rot, scale, color`; no material slot. Materials are bound per asset by the shared material library of `bb.materials.core` (M5) |
| Engine asset catalogue (`dir_catalog.c`) | Indexes pack assets for pin resolution; no API that inserts an object into a session | — |
| Studio service (`src/ui/bb_director.c`) | No add / remove call; undo / redo cover move / shot camera / light | No call |
| Studio page (`src/ui/bb_shell_director.c`) | Asset library region intentionally `bb_region_unavailable` ("no add-object yet", DM2, accepted PH05-DS-I03) | No control |

Disposition: **genuinely unimplemented — DEFERRED new capability** (PRV-019, PRV-020). Nothing admitted is disconnected.
Delivering either needs a `director_view@1` edit-operation extension (scene contract / admission change), engine work and
UI; all are outside the corrective wave (owner scope: "new Director add/delete/material capabilities deferred where not
already implemented"). The `color` field is carried and round-tripped by the contract but no admitted operation edits it;
exposing it would be a contract extension, not a wiring fix. No code change for A.

Existing supported controls re-verified on the candidate (Linux local + Windows CI, `ds_studio_ui` suite, 177 cases incl.
R08): scene list / new / open, orbit, pick on the displayed frame, move object, shot camera, session lights (session-only
by documented scope, DS-08), undo / redo, save (pins, stale-base refusal, failure atomicity), reopen, close, hidden-view
close / park / resume, context replacement, cancellation and quiesce (U071, `ds_lifecycle` 42 cases), unload (U090).

## B — Resource behaviour (PRV-021)

The owner's "50 → 100" has no metric or unit. No CPU saturation or memory leak is claimed. What was inspected and measured:

### Inspection

* Redraw scheduling. The shell wakes for the Studio only while `bb_ds_busy` / `install_running` (page, 50 ms) or while
  `bb_ds_pending()` (frame end). Pending is true only for queued or running work (render / pick / edit / commit / open /
  close / install / park) and unrendered shot thumbnails (one per poll, then valid; a failed thumbnail is not retried).
  The viewport renders only on a request (resize, orbit, view switch, edit, GPU switch, context attach). **No idle render
  loop, no continuous redraw** — confirmed by measurement (R08-02 / R08-04 / R08-W1).
* Active interaction. Orbit drag queues one viewport render at a time (one job in flight, requests coalesce): 40 orbit
  steps produced 40 renders and stopped when input stopped (R08-03). CPU rendering at the canvas device size (up to
  1600 × 1100) is the required function and is not reduced.
* Session retention / release. Hidden clean session → closed, leases released, engine unloaded (existing C3 path); hidden
  unsaved session → kept, GPU renderer parked (existing, by design: no work lost behind the user's back).

### Confirmed defects (fixed)

| ID | Finding | Evidence (base 90a37f58) | Fix |
|---|---|---|---|
| R08-F1 | Viewport + preview textures and the viewport RGBA staging copy (each up to 1600 × 1100 × 4 ≈ 7 MB) survived scene close, leaving the Studio and workspace switch until process exit (thumbnails were already released) | R08-05 FAIL on base: `vp_tex 1 pv_tex 1 staging held` | `drop_session_state` retires both textures (destroyed one shell frame later, after the frame that may still paint them, in the creating context; forgotten on context change; destroyed at shutdown) and frees the staging copy |
| R08-F2 | Leaving the Studio from its scene list (no session — e.g. after Back to scenes) kept the `bb.director` engine generation loaded indefinitely, and with it the GPU runtime lease that generation holds once a GPU frame was rendered (engine-generation residency, `dir_view.c` `g_rt`). Only a hidden *session* triggered the existing unload | R08-06 / R08-07 FAIL on base: `loaded 1` after leaving, still loaded while idle elsewhere | `bb_ds_frame_end`: Studio not shown, no session, no job / queued open / install / close → the same existing `bbf_host_unload_if_idle` path (main thread, refused while in use); resolved again only when the page is shown |

Both are bounded retention (one set per process, not growth per cycle): repeated entry / exit with an open scene already
released per cycle on base (R08-09 PASS on base and candidate). Disposition PRV-021: **confirmed retention defects fixed;
no idle CPU loop found; the owner's metric remains unidentified** — owner retest with Task Manager process columns
(CPU, Memory (private working set), GPU, GPU memory) on the new build is still required.

Shared Resource Admission / adaptive lifecycle reused unchanged: the unload goes through the host's existing
unload-if-idle (which ends retained reservations of the module through `bbf_adm__module_unloaded`); no new lifecycle,
no new admission estimates.

### No new eager initialization

The diff adds code only to the session teardown (`drop_session_state`), the hidden-page branch of `bb_ds_frame_end`,
context attach / forget, and the settle of the engineering-only `BB_UI_IDLE_PROBE` (`src/ui/bb_shell.c`, Studio builds). Nothing runs at startup, workspace restore or before the Studio page is shown; the engine is
still resolved only by the page (`engine_resolve` from `bb_ds_poll` with a UI context). R08-07: idle outside the Studio,
`bb.director` not loaded. Startup idle probe (`BB_UI_IDLE_PROBE`, shipped shell, real window) run on base and candidate.

## C — Acceptance evidence

Targeted cases added to `engines/director/studio/tests/ds_studio_ui.c` (`R08-01`…`R08-09` headless shipped shell,
`R08-W1`/`R08-W2` real Win32 window production loop) with a process probe (`RES` lines: process CPU ms user+kernel;
Windows private bytes, working set, handle / GDI / USER counts; Linux RssAnon / VmRSS / fd count).
Workflow `.github/workflows/prv-r08-director-resources.yml`: Windows runs the same R08 cases against the base product code
(BEFORE: only the candidate's test file dropped into the base tree) and the candidate (AFTER), plus `ds_lifecycle` and the
startup idle probe; Linux runs the candidate under ASan + UBSan. Engine: local engineering identity of the tested tree,
TEST signature, never issued or uploaded; no restricted Draft Release bytes; no GPU runtime.

Local pre-verification (Linux aarch64, Debug, fault injection, sandbox):

| | base 90a37f58 + R08 tests | candidate |
|---|---|---|
| `ds_studio_ui` | 174 passed, **3 failed** (R08-05, R08-06, R08-07) | **177 passed, 0 failed** |
| `ds_lifecycle engineering` | — | 42 pass, 0 fail |
| static scene idle (60 forced headless frames) | 0 renders, 0 timed wakes | 0 renders, 0 timed wakes |
| 40 orbit steps | 40 renders, released 1:1 | 40 renders, released 1:1 |
| after close: textures / staging | held / held | released / released |
| after leaving Studio from scene list | engine loaded | engine unloaded |
| 12 entry / exit cycles | leases 0, unloaded, handles 17 → 17 | leases 0, unloaded, handles 17 → 17 |

(Headless CPU ms are dominated by the forced software rasterisation of every test frame and are not an idle figure; the
idle figure is "renders 0, wakes 0" here and "frames per 3 s" in the real window probe.)

### Windows CI (targeted) — executable candidate `35cf3071541c427fc33a2228a30a8b00b3fe844e`

Run [49129748348](https://github.com/hassan-anari/Blueberry/actions/runs/49129748348) (`prv-r08-director-resources`, both
jobs success). Runner: windows-2025, Intel Xeon Platinum 8370C, 4 logical CPUs, 16 GB, Microsoft Hyper-V Video (no
physical GPU), CUI software renderer. BEFORE = base `90a37f58` product code + the R08 test file; AFTER = candidate.

| Case / phase | BEFORE (base) | AFTER (candidate) |
|---|---|---|
| `ds_studio_ui` (headless + real Win32 window) | 201 passed, **4 failed** (R08-05, R08-06, R08-07, R08-W1*) | **205 passed, 0 failed** |
| `ds_lifecycle engineering` (open / render / pick / edit / commit / cancel / close / unload) | — | 42 pass, 0 fail |
| Startup idle probe, shipped `blueberry.exe`, real window, production loop | idle 1 / hover 3 / overlay 3 frames per 3 s, PASS | identical, PASS |
| Studio entry → scene open (private bytes) | +42 MB (30.6 → 73.0 MB) | +45 MB (24.3 → 69.9 MB) |
| Static scene idle, 60 forced headless frames | 0 renders, 0 timed wakes | 0 renders, 0 timed wakes |
| 40 orbit steps | 21 renders (coalesced), frames released 1:1 | 21 renders, released 1:1 |
| After close: viewport / preview texture, staging | held / held / held | released |
| Leave Studio from scene list → `bb.director` | still loaded (also 60 frames later) | unloaded |
| 12 entry / exit cycles with an open stored scene | leases 0 every cycle; private bytes cycle 2→12 +4 KB; handles 165 → 165 | leases 0; −176 KB; handles 165 → 165 |
| Real Win32 window, Studio with scene open, production loop | idle 8 frames / 3 s* | idle **1** frame / 3 s, hover 3, overlay 3, PASS; CPU 234 ms in 9.3 s for the whole probe |
| Real window teardown | leases 0, frames 353/353 | leases 0, frames 349/349; private bytes 57.8 → 16.1 MB after the window closed |

\* The BEFORE window probe counted the new window context's own first renders (viewport, preview, three thumbnails)
because the base `BB_UI_IDLE_PROBE` settle only waited for "nothing to redraw", not for Studio work in flight; the
candidate's probe settle also waits for `bb_ds_pending()` (probe code only, production loop unchanged). This is a probe
measurement correction, **not** a product idle defect: the headless R08-02 / R08-04 show 0 renders and 0 wakes on both.

Linux x64 ASan + UBSan (same run): `ds_studio_ui` 177 / 0, `ds_lifecycle` 42 / 0, no sanitizer report (memory figures
under ASan include its quarantine and are not comparable).

Repository PR gates on the candidate: phase03-build, phase03-win-e2e, phase03-e2e, contracts-v1, server-ci,
qa-phase03-backend-validation (see PR #144 checks).

### Hosted CI vs physical devices (limitations)

* Hosted runners have no physical GPU: the GPU runtime lease release at unload (R08-F2's second half) is exercised by the
  existing accepted GPU route suites (G0xx, U119 with the restricted runtime), not by this workflow; the R08 path calls the
  same host unload.
* GPU %, GPU memory and driver allocations have no portable per-process counter in the test; Task Manager GPU columns on a
  physical device are needed. Private bytes on Windows include texture memory only where the CUI renderer keeps it in
  system memory (software renderer); with a hardware context the texture lives in the driver.
* Headless frames are forced; only the real-window probe shows production scheduling.
* Display scaling, monitor refresh, laptop power states and long-duration soak are physical-only.

### Coordination

* R02 (PR #138) also edits `src/ui/bb_director.c` (registry revision → re-resolve, `bb_pkg_notify_changed`). Hunks do not
  overlap; semantics compose: a registry change re-resolves only while the page is shown or not hidden-unloaded, and the R08
  unload makes the hidden Studio hold nothing for package mutations to wait on. No package-state interface changed by R08.
* `src/ui/bb_shell.c` (R01 owns startup / workspace): R08's only hunk is inside `idle_probe_after` (engineering
  `BB_UI_IDLE_PROBE`, `#ifdef BB_ENG_DIRECTOR_STUDIO`); no startup, restore or scheduling code is touched.

## Finding dispositions

| Finding | Disposition |
|---|---|
| PRV-019 Director object add / remove | Deferred new capability (no admitted operation; contract extension required) |
| PRV-020 Director materials | Deferred new capability (no material slot / operation in the admitted contract) |
| PRV-021 resource consumption 50 → 100 | Metric unidentified; no idle loop; R08-F1 and R08-F2 retention defects fixed; owner physical retest required |
| Lighting persistence | Confirmed existing behaviour (session-only, labelled, DS-08) |
