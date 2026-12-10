# PH06-SS-I01 — Subtitle Studio product implementation (HANDOFF)

Branch `phase06/subtitle-studio`, created from the promoted baseline `phase03/integration` @
`8fbe9f6da1a6635c669bf7589eaf3d89b60f6f83`. Draft PR (do not merge). Product implementation of SS-01..SS-09
(`docs/development/phase06/agents/I-SUBTITLE/SUBTITLE_STUDIO_TRACKING.md`, Issue #91) on the integrated Subtitle + private
Rules engine. Not engine development: `engines/subtitle/**`, `engines/semantic/**`, `contracts/**` are not changed.

## Frozen inputs
| Input | Identity |
|---|---|
| Baseline | `8fbe9f6da1a6635c669bf7589eaf3d89b60f6f83` (PRs #51 + #88 integrated, QA PR #57 accepted) |
| Canonical packages | run 48585974197, artifact 16424446582 (zip `d92e3513…22f2`): `bb.subtitle-1.1.0.zip` `ac5dd636…10c9`, manifest `d30b4706…317b`, DLL `05a79857…c3afc3`; `bb.tpl.core` 1.0.0 zip `e34e7d08…3fc4`; `font.base` 1.0.0 zip `6a8db242…fa61`; TEST key `test-bb-subtitle-ci` |
| Design | `docs/design/layouts/SUB-02-Subtitle-Studio.png` (owner approved), SUB-03 / SUB-04 for template and export surfaces, CUI design system |
| Semantic policy | Rules default; optional FP32 model policy Issue #69 comment 7593865922 — model NOT available: not enabled, not advertised, no weights |

## Plan (product slice)
1. `src/ui/bb_subtitle.{c,h}` — Studio model + host binding (main thread state, host jobs for engine calls):
   - real `bbf_host` + package-manager trust gate (verified asset services); `subtitle@1` only (compose with
     `semantic {provider: rules, overrides}`, render_preview, export_srt/ass/vtt, import_srt);
   - template catalog from the installed `bb.tpl.core` through a verified asset lease (exact version + content SHA-256);
   - persistence on the admitted storage contract only: domain.v1 `document` entities attached to a content item —
     `doc_kind "transcript"` (schema `blueberry.transcript.v1`, body = the transcript) and `doc_kind "subtitle_doc"`
     (schema `blueberry.subtitle.v1`, body = the last composed SubtitleDocument), Studio settings (style, pin,
     overrides) in the subtitle document's `style_ref` / `style` and a Studio section kept beside it; exact
     `(rev, sha256)` bases (stale -> CONFLICT, nothing written); no new migration (Content Domain I02 coordination);
   - statuses NOT_FOUND / VERIFY / BUSY / UNAVAILABLE kept distinct; never a substitute template or model.
2. `src/ui/bb_shell_subtitle.c` — SUB-02 page: transcript editor (stable word ids, text + timing, monotonic
   validation, undo/redo), Rules analysis + visible overrides + orphan report, Active Word and Emphasis controls
   (independent; FA accent terminology), template/style panel with pins, preview at the playhead, export panel
   (SRT/ASS/VTT) + SRT import, L1 disclosure in Editor and Export (EN + FA).
3. Engineering configuration `-DBB_ENG_SUBTITLE_STUDIO=ON` (default OFF: shared baseline unchanged), route SUB-02.
4. Tests: `ss_studio_ui` (shipped shell headless + real Win32 captures EN/FA x Light/Dark x 1280x720/1600x1000,
   renderer scale 1.0/1.25/1.5), functional SS-01..SS-09 checks, persistence and refusal scenarios.
5. Workflow `phase06-subtitle-studio.yml`: canonical accepted packages (digest-verified), engineering build, functional
   suite, captures, separate deliverable and evidence artifacts.

## Checkpoints
| # | Remote SHA | Content |
|---|---|---|
| 1 | (see PR) | branch, plan, handoff [skip ci] |

## Next action
Implement `bb_subtitle.{c,h}` (model + host binding + persistence).
