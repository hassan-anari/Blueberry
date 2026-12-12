# PH06-SS-I01 — Subtitle Studio SS-01..SS-09 author acceptance matrix

Candidate: `0f41f4624f73d989e7d9f0ceae2faa8b2a1ba87f` on `phase06/subtitle-studio` (PR #93). Author evidence, **not** independent acceptance.
Windows run: [48636033732](https://github.com/hassan-anari/Blueberry/actions/runs/48636033732) — ss_studio_ui **106 passed, 0 failed**, 12/12 Win32 captures, 4/4 UIA walks (`phase06-subtitle-studio.yml`, windows-2025, MSYS2 UCRT64 locked toolchain, Release, `-DBB_WERROR=ON`,
engineering configuration `BB_ENG_SUBTITLE_STUDIO=ON`). Shared regression gates on the same head: phase03-build [48636046949](https://github.com/hassan-anari/Blueberry/actions/runs/48636046949), phase03-win-e2e [48636046934](https://github.com/hassan-anari/Blueberry/actions/runs/48636046934), phase03-e2e [48636046876](https://github.com/hassan-anari/Blueberry/actions/runs/48636046876), server-ci [48636046878](https://github.com/hassan-anari/Blueberry/actions/runs/48636046878), contracts-v1 [48636046961](https://github.com/hassan-anari/Blueberry/actions/runs/48636046961) + push [48636033908](https://github.com/hassan-anari/Blueberry/actions/runs/48636033908), qa-phase03-backend-validation [48636046836](https://github.com/hassan-anari/Blueberry/actions/runs/48636046836) — all success.

Engine/packages under test: the **canonical accepted bytes** of run 48585974197 / artifact 16424446582 (artifact digest
`d92e3513…22f2`), verified before any test: `bb.subtitle-1.1.0.zip` `ac5dd636…10c9`, manifest `d30b4706…317b`,
`bb_subtitle.dll` inside the zip `05a79857…c3afc3`, `bb.tpl.core-1.0.0.zip` `e34e7d08…3fc4`, `font.base-1.0.0.zip`
`6a8db242…fa61`, TEST key `test-bb-subtitle-ci`. Nothing rebuilt; the packages are installed through the Studio page's own
"Install engineering packages" action into the real package manager, resolved by the real 1.5.0 trust gate and loaded by
the real native host (U000–U014). The catalog lease consumer correction (`bbf_pkg_lease_asset` consumer = the installed
engine `bb.subtitle`) is host-side only: **no engine byte change, no new immutable identity needed.**

Suite: `tests/subtitle_studio/ss_studio_ui.c` on the shipped shell (headless software renderer for interaction, then the
same populated project in a **real Win32 window** with UIA walks). Configurations: EN/LTR Light, EN/LTR Dark,
FA/RTL Light, FA/RTL Dark × 1600×1000 and 1280×720.

| ID | Behaviour | Functional evidence (cases) | Visual evidence | Author status |
|---|---|---|---|---|
| SS-01 | Transcript editing | U030a pointer selection, U030 text edit keeps word id + Rules re-analysis (compose count up, stored body updated), U031/U032 undo/redo, U033 invalid text refused, U034 Ctrl+Z through the shell; host schema gate validates every edited transcript (transcript.v1) on compose | SS05, SS-WIN_studio ×4×2 | PASS (author) |
| SS-02 | Word timing | U040 valid edit applied and composed, U041 seek follows the edit and the preview is at the edited time for the current document, U042/U043/U044 overlap-previous / overlap-next / end-before-start refused, U045 refusal shown with its reason, U046 next-word navigation seeks and previews; numeric fields LTR in FA | SS06, SS-WIN_studio | PASS (author) |
| SS-03 | Override preservation | U050/U051 manual emphasis / no-emphasis win over Rules, U052 provider off keeps manual decisions, U053 overrides survive re-analysis, U054 overrides are `semantic.overrides` in the stored body, U055 deleted word → orphan reported, non-blocking, U056 undo restores word + override, U057 orphans removed on request, U084 reopen restores them | SS07, SS08 | PASS (author); persistence representation pending D-SS-01 |
| SS-04 | Active Word (independent) | U060 control bound to the template param that binds `states.active`, U061 colour set, U062 cues + style unchanged and frame changed, U067 a template whose accent is shared offers no independent control (truthful UNSUPPORTED) | SS09, SS11 | PASS (author) |
| SS-05 | Semantic Emphasis (independent) | U063 off = `Style.highlight: null`, U064 style_ref and cues unchanged, U065 colour value (frame changes off → value), U066 template = absent; FA «تأکید معنایی» | SS10 | PASS (author); FA terminology in L1_FA_REVIEW.md |
| SS-06 | Template / style selection | U021 13 templates from the verified lease (exact version + content SHA-256), U026 exact pin, U070 selection by exact version + hash, U071 installed versions listed, U113 pack removed → NOT_FOUND, no substitute, U116 hash mismatch → VERIFY, U117 version missing → NOT_FOUND, U118 distinct messages | SS12, SS31, SS32 | PASS (author) |
| SS-07 | Preview + truthful states | U027 real `render_preview` through the host, U110 removal during preview → BUSY and the preview completes, U111 font removed → UNAVAILABLE shown, U112/U115 identical frame after re-import, U131 preview drawn in the real window; "no video attached" stated (no Media) | SS30, SS31, SS32, SS-WIN_studio | PASS (author) for preview + states. **"preview equals export render" NOT RUN: render@1 not admitted (RS-6)** — burn-in stays gated |
| SS-08 | Export / import | U091 SRT/ASS/VTT through the host (cue counts, format markers), U093 re-import of the exported SRT as a new project (compose accepted), U094 SRT import drops markup, U022 non-transcript refused with nothing stored | SS16, SS17, SS-WIN_export | PASS (author) |
| SS-09 | L1 disclosure | U090/U092 Export EN + FA, U094 Editor after SRT import | SS16_export_fa-light, SS-WIN_studio, SS-WIN_export | PASS (author) for placement; **FA text pending owner language review** (L1_FA_REVIEW.md) |

Cross-cutting: U025/U080–U086/U114 persistence (exact-base save, write failure → nothing written and pins released,
pinned pack cannot be removed, stale base → CONFLICT and nothing overwritten, reopen = stored head), U028/U095
mixed direction (FA transcript in EN UI, EN transcript in FA UI), U100/U10x/U10y every configuration rendered with no
text outside the window, U105 **renderer scale 1.25 / 1.5 (headless renderer scaling only — physical DPI NOT
validated)**, U106 keyboard focus, U119/U120 optional model shown unavailable and requests name Rules only,
U130–U132/U140 real window, teardown releases every lease, host unloads the engine.

## Findings (finite, non-blocking unless stated)
| # | Finding | Scope | Disposition |
|---|---|---|---|
| F-1 | D-SS-01: `subtitle_doc` body schema `blueberry.subtitle_compose_request.v1` not stated by the admitted contract | persistence | **owner decision** (PERSISTENCE_DECISION.md); engineering flag only |
| F-2 | File paths that contain a Persian folder name are visually reordered inside text fields in FA/RTL (CUI input has no paragraph-direction option) | shared CUI text input / bidi | coordinate with Agent PR #67 (shared bidi owner); no Studio-side workaround adopted |
| F-3 | The 🙂 word of the sample transcript draws as an empty chip in the UI (no emoji glyph in the UI font); the engine frame is unaffected | UI font fallback | backlog (UI fonts) |
| F-4 | `bb.outline` active state uses the same colour for fill and stroke, so the active word renders as a solid block | `bb.tpl.core` 1.0.0 template design | backlog; changing it needs a new immutable `bb.tpl.core` version |
| F-5 | `bb.tpl.core` accent parameter label «رنگ تأکید» uses the Emphasis word for the Active Word colour | package text | owner language review (L1_FA_REVIEW.md) |
