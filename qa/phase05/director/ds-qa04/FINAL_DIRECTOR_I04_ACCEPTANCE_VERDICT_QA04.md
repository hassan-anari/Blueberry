# PH05-DS-QA04 — Director final I04 acceptance of PR #86

**FINAL-DIRECTOR-I04-ACCEPTANCE-VERDICT: ACCEPTED — QA03-F1…F6 and F8 CLOSED; READY FOR THE INTEGRATION OWNER'S PROMOTION DECISION (engineering configuration, bb.director 0.8.1 + runtime 0.7.0). 0.8.2: GO for one designated issuance run only after formal 1.6.0 / A1 authorization, under the conditions in §6. PRODUCT ACTIVATION NOT AUTHORIZED.**

QA-only record continuing #111 (QA02 `dcb32666`, QA03 `95dc234a`). Scope: the I04 remediation delta and its integration
readiness only. No implementation edit, no engine rebuild, no package issuance, no admission, no promotion, no merge.
F4 and the accepted engine matrix not repeated.

## 1. Subject

| | |
|---|---|
| PR #86 | Draft, head `3ed1fea5` (records only over `dc6ec514`), base `d41a7017`, GitHub `mergeable_state: clean` |
| Final executable | `dc6ec514c2644dd23ec7da515b21e207e7875a2f` (`30d3d915` 07efc78e merge → `01e67307` #109 merge → `e2abe1b3` F2–F6 → `2a56eb5e` F6 → `51e6409a` texture lifetime → `dc6ec514` d41a7017 merge) |
| Latest promoted baseline | `phase03/integration` = `d41a7017` (BB-UX02-INT01: #109 as `48edf0f5` on Calendar `07efc78e`). It is an ancestor of `dc6ec514` |
| CI on `dc6ec514` | 48695911203 phase05-director-studio (dispatch), 4/4 jobs success; PR runs phase03-build 48695855174, phase03-e2e 48695854999, phase03-win-e2e 48695855769, contracts-v1 48695856473 + 48695847685, server-ci 48695856292, qa-phase03-backend-validation 48695856586: all success |
| #115 | Draft, head `0f2baeff` (executable `ae315eb9`), base `d41a7017`, read only |

## 2. Identities: PASS
QA downloaded packages-0.8.1 `3acf4def…`, engineering-win64 `fd2445b6…`, evidence-win64 `0140a364…` and
linux-sanitizers `c3bfad58…`. Each zip's sha256 equals its GitHub digest. Inside them, 0.8.1 zip `0554be4d…2d28`, manifest
`e96dc1e2…67ba`, sig `7b4a9df5…9a73` and `bb_director.dll` `ede56937…f687` are byte-identical to QA02/QA03, and so is GPU
runtime 0.7.0 `12d4c0a4…e10b` (manifest `f6de234c…`, sig `7902e4b8…`). Engine/GPU/package/include sources: no diff
`1a29f4cc..dc6ec514` apart from baseline-owned storage. Runnable `fault_injection=0`, so test hooks are compiled out.

## 3. A — Required closure

| QA03 | Result | Evidence checked by QA |
|---|---|---|
| F1 baseline | **CLOSED** | `d41a7017` ancestor; PR `clean`; Calendar UI suites 30/30 under ASan+UBSan; phase03 PR runs green |
| F2 rail / inspector | **CLOSED** | Studio `editor_rail`/`editor_rail_prev` removed; one shared rail (`sidebar_collapsed_now`, `rail_auto`, session-only override) and `bb_inspector_pane` (`ds-inspector`). U140 (rail_auto 1, pref unchanged, edge strip 38×38), U141 (side sheet in view); Win32 1280×720 EN/FA: rail + strip, inspector closed by default |
| F3 refusal copy | **CLOSED** | EN/FA now say: nothing saved, edits stay open until the scene is closed, the schedule is managed by publishing / the published scene is kept. No unavailable action is named. U156/U157 check the text |
| F4 picking | **CLOSED** | See below |
| F5 identifiers | **CLOSED** | `ds.agent_gated`, `ds.noengine.desc` carry no gate or contract id (EN/FA); only the Details row `ds.candidate` keeps `director_view@1`; U130 gate-id denylist |
| F6 readability 1280 | **CLOSED** | "FOV 55°" / «دید 55°», all object names whole at 1280×720 (Win32 EN dark, FA light); U142 20 labels, 0 clipped |
| F8 PR status | **CLOSED** | #86 title/body name PH05-DS-I04, `dc6ec514`, READY-FOR-DIRECTOR-FINAL-INTEGRATION |

**F4, code review of `src/ui/bb_director.c` @ `dc6ec514`.** Each displayed viewport frame is stamped with yaw/pitch/dist,
working-copy generation and size (`vp_*`). `scene_gen` increments on every accepted edit, undo/redo, open and session drop.
`displayed_frame_current()` gates the click: same camera, same generation, requested size equal to displayed size, no
edit queued or running, open not running, displayed texture present, orbit frame. When the pick job is dispatched, the
generation is re-checked after any edit queued ahead of it ran, and the pick is refused, never re-targeted. The GPU-frame
CPU reference renders at the **stamped** camera and size. The pick result is checked again: an object id unknown to the
working copy selects nothing (the selection is kept), and a generation change selects nothing. Hidden-session park and
resume keep the QA02 guard. The legacy rule is reachable only via a test hook compiled under `BBF_FAULT_INJECTION`.

| Required | Case (Windows Mesa 45/0, Windows CPU 194/0, Linux ASan 168/0) |
|---|---|
| Pick = displayed frame | U166b, U167b, U166e, U167f select what the fresh frame shows |
| Camera / scene / viewport invalidate | U166a orbit → refused; U167a edit → refused; U166c resize → refused; U166d fresh resized frame accepted |
| Queued edits, hidden, resume refuse | U167c click then edit before the pick job → refused; U166f park → pick before the first frame refused → same object after it (GPU: parks 1→2) |
| Fresh frame restores selection | U166b/d/e, U167b/f |
| Unknown / deleted id selects nothing | U167e (stale objects 0→1, selection kept) |
| Negative controls | **U166n / U167n on Mesa: the previous rule accepts and selects what the displayed frame does not show**, so the new cases discriminate. On CPU frames the previous rule is correct (the engine's id buffer is the displayed frame), as recorded |

**Texture-destruction lifetime fix (`51e6409a`).** The Win32 `bb_shell_run` now quiesces the Studio (session closed,
thumbnails destroyed by `drop_session_state` while the CUI context lives) and forgets its texture handles before every
`cui_app_destroy` path (font failure, probe failure, self-test failure, normal exit). The later `bb_shell_destroy` quiesce
then has nothing to destroy, and a late frame after a quiesce timeout is not displayed. Coverage: the failing run 48691820907
(exit 139 after window 1) is superseded, and in 48695911203 the real Win32 windows U079–U086 complete: U082 teardown leases
0, frames 260/260; U086 second window reopens with real pixels. Headless close/reopen also passes under ASan+UBSan (fatal,
no suppressions, `-fsanitize=address,undefined` confirmed in the workflow): U045 reopen, U070 6 open/close cycles, U071
quiesce, U119, with no sanitizer report. Limit: the fixed path is Win32-only, and there is no Windows sanitizer. The
Windows run is the direct evidence; the Linux sanitizer run covers the shared Studio lifetime code.

## 4. B — Presentation and integration: PASS
- Shared rail and inspector are used once; there is no Studio duplicate (`git grep editor_rail` finds only the kit).
- DM1–DM6 acceptance preserved. 9:16 letterbox (U134, Win32 U083 shot-9x16 EN 1280 / FA 1600 real pixels), strip
  U132/U133, names U130/U135, undo/redo U136–U139. DM6's QA03 column deviation is now resolved: below 1366 px the inspector
  is the shared side sheet.
- Safe workarounds kept: `ds_notice` id'd anchor for L-1, and the Studio's uncropped 9:16 card for L-2. Both are recorded in
  the promotion record as kit follow-ups. L-3 resolved.
- Baseline compatibility: built and tested on the actual tip `d41a7017`.

## 5. C — Admission readiness
- 0.8.1 and 0.7.0 are unchanged (§2).
- A1 / #115: the #115 APPROVED row `{ "director_view@1", 1, 7, { "frame_info" }, …, 0, 8, "frame_info" }` is the QA03-reviewed
  A1 shape. The 0.8.2 patch (`director_0_8_2_engine.patch` sha256 `8f23caf4…5db`) changes only the manifest/descriptor
  (`table_min_size` 72, `features ["frame_info"]`) and adds the `rendered` flag so `frame_info` returns `BBF_E_STATE` /
  NULL before the first successful render. The Studio reads `frame_info` only after a successful viewport render and only
  when the table covers it, so it is compatible.
- `git merge-tree dc6ec514 #115` is textually clean, but **not semantically** (QA04-F2).

## 6. Findings and 0.8.2 recommendation

| # | Class | Finding |
|---|---|---|
| QA04-F1 | Admission | #115 `DIRECTOR_0_8_2_PRODUCER_INPUTS.md` names source `fd131600`, which is superseded. The three patched engine files are byte-identical at `dc6ec514` (`d5cfeb78…`, `a2d1d399…`, `bb8c944a…`), so the same patch applies unchanged, but the issuance base must be the accepted I04 executable |
| QA04-F2 | Admission / integration order | `cap_find` searches APPROVED before ENG_CANDIDATES. Once #115's row is present, 0.8.1 (72-byte table, manifest 64) is refused in the Studio build, and #86's "shared baseline refuses director_view@1" isolation job no longer holds. #115 must never be merged into a #86 that still ships 0.8.1 |
| QA04-F3 | Physical (Narrator) / kit L-1 | `bb_region_unavailable` (asset library) is not anchored. UIA shows the notice title as an extra text node before the "Asset library" heading (duplicate, out of order); no control is renamed. Closes with the L-1 kit fix |
| QA04-F4 | Info | At 1280 px the "View options" and inspector-pane toggle use the same sliders glyph side by side; named distinctly (U140), small visual ambiguity |

**Recommendation — single designated bb.director 0.8.2 issuance: GO after formal authorization, not before.** Exactly one
run, after the owner records native 1.6.0 + A1 admission on #79:
1. Source: `dc6ec514` (or a successor whose diff to it is records-only), rebased on the admitted 1.6.0 head, plus exactly
   patch `8f23caf4…5db`. Verify the three engine file hashes before applying. No other engine change.
2. In the same change: delete #86's `ENG_CANDIDATES` row and `BBF_ENG_DIRECTOR_VIEW` switch, and replace the isolation job
   with the admitted-row checks. `DIR_VERSION 0.8.2`, test identity `0.8.2-test.1` only for hooks, test-trust signing only.
3. Reuse runtime 0.7.0 `12d4c0a4…` and packs 1.0.1 byte-for-byte. Move the 0.8.1 `CANON_*` block to the history unchanged
   (immutable, never re-emitted). Record the 0.8.2 run once as canonical; later runs verify, never re-produce.
4. Acceptance after the run: DV-01…06 (0.8.2 accepted, 0.8.1 refused), `ds_lifecycle`, `ds_studio_ui` incl. U150–U157,
   U160–U167 and U166n/U167n, `frame_info` before render = `BBF_E_STATE`, `dir_host_gpu` with 0.7.0, engine `dir_tests`.
   F4 is not re-run: there is no runtime, teardown or GPU-path change.

## 7. Remaining conditions, classified

| Class | Conditions |
|---|---|
| **Integration** | None blocking for #86 in its engineering configuration with 0.8.1 on `d41a7017`. Promotion is the integration owner's decision. If the baseline moves, a forward-merge is needed plus green CI on the exact head. Sequence with #115 per QA04-F2 |
| **Admission** | Owner decision on native 1.6.0 + `director_view@1` + A1 (#115, #79); QA04-F1 issuance base; one designated 0.8.2 run and its acceptance (§6); atomic switch away from ENG_CANDIDATES/0.8.1 |
| **Physical** | TB-012 physical GPU (vendor drivers); physical HiDPI; IME; Narrator (incl. L-1 / QA04-F3); desktop-composition capture |
| **Activation** | DS-07 (IR-10 consent / approval binding); DS-08 (lighting session-only); TB-008 production signing; G11 / TB-023 licensing; OD-7 catalogue / install-on-demand; kit follow-ups L-1/L-2 adoption; production activation — **NOT AUTHORIZED** |

## 8. Method and limits
Artifact download and hashing, code review of the I04 delta, CI suite lines and Win32/UIA evidence, trial merge with #115
(local, not pushed or compiled). No local build, no new CI run, no physical or interactive check.
