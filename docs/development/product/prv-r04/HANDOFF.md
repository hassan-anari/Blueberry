# PRV-R04 — Restore existing Media and Subtitle workflows (HANDOFF)

Issue #136 (PRV-006, PRV-022), owner scope comment 7674142840, PM allocation 7674195261.
Branch `remediation/prv-r04-media-subtitle`, frozen base `phase03/integration` `90a37f5862730ea2a3fff028adbe0015b795c1c4`.
Draft PR to `phase03/integration`. **Not promoted; no independent merge.** Integration is assigned separately.

## Dispositions

| Finding | Disposition | Where |
|---|---|---|
| PRV-006 A: SUB-01 Import video unconditionally disabled | **Fixed (confirmed defect)** — the button is the EXISTING Media import (MEDIA-01 / OV-06: native Browse, consent, fingerprint progress, cancel, refusal cards) attached to the Studio route's `?cnt` content item; enabled only when the exact runtime + Media engine pins are installed, active and verified; disabled with the real reason otherwise (not in this build / not installed or verified / package manager unavailable / unusable content item). No second media pipeline. | `bb_shell_subtitle.c video_entry`, `bb_shell_media.c bb_media_open_import` |
| PRV-006 A (found during analysis): Media import refused when **ASR** was missing | **Fixed (confirmed defect)** — `bb_ma_import` / relink checked all three pins (runtime, media, **asr**) and the MEDIA-01 Import button was disabled by `deps_bad` (all three). Import/probe/preview now need runtime + media only (`BB_MA_NEED_IMPORT`); transcription keeps runtime + media + asr + the exact model (`BB_MA_NEED_TRANSCRIBE`, unchanged deep verify). Media page states "Import and preview ready · transcription needs optional speech recognition". | `bb_media.h`, `bb_media_core.c bb_ma_deps_bad_for`, `bb_media_run.c deps_ok`, `bb_shell_media.c` |
| PRV-006 B: hard-coded Media / speech "Not available" and Fonts "Installed" rows | **Fixed** — rows are the registry's verified state: Fonts = `font.base` active; Media engine = installed / not installed / needs repair (present but not the exact active verified pin) / unknown; Speech recognition = installed (N models) / no model installed / optional, not installed / needs repair / unknown. "Installed" never means loaded: sub-lines say the engine and model load only when used. "Open Packages & resources" (SET-02, R02's central screen) when anything is missing. Registry list only — nothing loaded, leased or probed (lazy initialization and shared Resource Admission untouched). | `bb_shell_subtitle.c packages_panel`, `bb_media_caps_get` |
| PRV-022: transcript/SRT import "Not found: a pinned package or file is not installed" | **Root cause confirmed by source, fixed; physical repro owner-run.** Every unreadable source path was reported as `BBF_E_NOT_FOUND` with no reason key, so the UI fell back to the generic status text that names pinned packages. A pasted Explorer "Copy as path" value carries surrounding quotes: the quoted path failed the `.srt` test, was read as JSON, failed to open and produced exactly that message. The built-in sample lives only in the engineering kit folder (`<exe>/engineering/subtitle/samples` or `BB_ENG_SUBTITLE_KIT`) and gave the same message when absent. Now: path normalised (surrounding whitespace + one pair of matching quotes, nothing else); refusals before any engine/storage work with distinct reasons — `file_missing`, `file_unreadable`, `file_not_local`, `file_too_large`, `file_unsupported`, `file_is_media` (points to Import video), `path_empty`, `not_transcript_json`, `sample_missing` (sample button disabled with that reason), `renderer_unavailable`, `no_workspace`; engine refusals named as the engine's. Native Browse (srt;json) on Windows. Text-only import never needs Media or ASR. | `bb_ss_path.c`, `bb_subtitle.c bb_ss_import_file / bb_ss_import_sample / queue`, `bb_shell_subtitle.c import_panel` |

Out of scope and untouched: price-semantic renderer (PRV-007A), subject mask (PRV-007B), burn-in, template expansion,
contracts, model pins, immutable identities, transcript_ref, Semantic FP32 path (existing optional card unchanged).

## Shared interfaces (to agree in PR comments before integration)
- **R02**: Subtitle's dependency rows re-read the registry at most every 5 s (`bb_media_caps_get(sh, force, ...)`). When
  R02's registry-change notification lands (`bb_pkg_notify_changed` / revision counter, R02 HANDOFF plan C), the integrator
  should call `bb_media_caps_get(sh, 1, ...)` (force) on a revision change; no other coupling. Install/repair actions route
  to SET-02 (R02 owns the screen and the install flow).
- **R03/R09**: no acquisition code here; Media/ASR/model availability is read only from the registry, so packages
  installed by R03's acquisition or R09's model preparation appear without changes. Exact pins unchanged
  (`runtime.ffmpeg-min 8.1.4-bb.4`, `module.media 1.1.1`, `module.asr 1.1.0`, the three issued model pins).
- **R01**: none (no startup work; Media caps are read only when SUB-01 is drawn).

## Evidence (this commit)
Sandbox (Linux, clang 22 via zig cc, `-DBB_ENG_SUBTITLE_STUDIO=ON -DBB_ENG_MEDIA_WORKFLOW=ON`, Werror off locally,
`-Wall -Wextra -Wshadow` clean on the changed sources apart from pre-existing warnings):
- `ss_import_path_test` (new, ctest): 15/15 PASS (quoted/whitespace paths, UTF-8 names byte-preserved, no truncation,
  kinds by extension).
- `ma_core_test` (ctest, real storage): PASS, incl. new M01 checks — ASR missing ⇒ import allowed, transcription refused;
  media pending verification ⇒ both refused; no package manager ⇒ nothing claimed.
- `ss_tref_conformance`: PASS. `bb_ui`, `ss_studio_ui`, `ma_ss_handoff` build and link.
- Targeted CI: this branch is added to the push triggers of `phase06-subtitle-studio.yml` (kit job + Linux sanitizer
  run of `ss_studio_ui` + Windows suite) and `phase06-ma-i01.yml` (Linux ON/OFF/combined configurations, ma_core_test,
  conformance; Windows ma_func + ma_ss_handoff with the issued packages). New `ss_studio_ui` steps U022f–U022m (missing
  path, reason shown instead of the pinned-package text, media file routed to Import video, empty path, refusals write
  nothing, sample shipped with the kit, Import video's a11y value is the real reason) and the existing U094 SRT import now
  uses an Explorer-style quoted path.

## Not demonstrated here (owner-run / physical)
- Actual installed Windows UI flows (Import video → MEDIA-01 → preview; transcription with an installed model; handoff
  back to SUB-01; SRT/JSON import through Browse; Rules/optional Semantic; save/reopen; exports) need the integrated
  engineering installer and the owner's machine. No physical or inference acceptance is claimed from fixture tests.
- Real FP32 quality remains owner-run (R09 provisioning).
- PRV-022's exact original path was not available; the root cause above is source-confirmed and covered by tests, not
  reproduced on the owner's machine.
