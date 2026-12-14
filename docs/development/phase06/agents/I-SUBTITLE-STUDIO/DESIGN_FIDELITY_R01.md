# PH06-SS-I01-R01 — Subtitle Studio design fidelity: deviation matrix and disposition

Rejected baseline: executable `0f41f4624f73` (owner review of the SS-WIN captures, 2026-12-11).
References (canonical, not the 2026-12-07 pilot): `docs/design/layouts/SUB-01..04` (EN/Dark 1600×1000),
`variants/{en-light,fa-dark,fa-light}/SUB-02`, `min-size/{en-dark,fa-dark}/SUB-02` (1280×800, rail collapsed),
`specifications/SCREEN_SPECIFICATIONS.md` (minimum-size behaviour), `VISUAL_DIRECTION.md` / theme tokens through the
shared shell palette (no per-screen colours were introduced). Comparison images: visual-evidence artifact
`compare/compare_<screen>_<config>_<size>.png` (approved reference left, actual Win32 capture right, same viewport).

Status legend: **FIXED** corrected in this revision · **GATED** layout kept, capability truthfully disabled ·
**OWNER** explicit deviation submitted for owner approval · **RASTER** font rasterisation only (not structural).

## A. Deviation matrix (before → after)
| # | Screen | Area | Rejected implementation (0f41f462) | Reference | Now | Status |
|---|---|---|---|---|---|---|
| D01 | SUB-01..04 | Top bar | "← Subtitle Studio" only; actions in a page row | "Subtitle Studio / Project: name" breadcrumb; revision chip, undo/redo, Templates, Export (primary) in the top bar | same, via a gated Studio hook in the shell top bar; narrow widths drop the "Subtitle Studio /" prefix | FIXED |
| D02 | SUB-01..04 | Module row | shell segmented Projects/Studio/Export, no icons, no Templates; badges on a separate row | Projects · Studio · Templates · Export with icons in a bordered group; engine/analysis chips at the end of the same row | same (Studio-drawn row; shell rail suppressed for SUB-0x only) | FIXED |
| D03 | SUB-02 | Workspace | two columns + inspector scrolled; timeline under the fold | transcript │ 9:16 preview │ inspector, full-width timeline below | same; heights derived from the window (timeline ≥ 150 px) | FIXED |
| D04 | SUB-02 | Transcript | word chips with borders + pencil icons; badges for direction; file-name line | Transcript/Cues segmented, count, time start (bold) / end (muted), RTL text, cue number at the end, selected cue framed, legend at the foot | same; words are borderless text buttons (emphasis in accent, low confidence in warning colour, selected word outlined) | FIXED |
| D05 | SUB-02 | Preview | preview with slider + badge row + note | 9:16 frame in a dark well, transport row (prev · play · next · timecode · 9:16) | same; Play is disabled (needs Media), the playhead moves via the timeline / word navigation | FIXED / GATED (play) |
| D06 | SUB-02 | Timeline | 46 px strip of grey cue blocks | ruler, Video, Cues, Audio tracks, playhead, LTR in FA | same; Video and Audio rows state "needs the Media engine" | FIXED / GATED |
| D07 | SUB-02 | Inspector | forms: Style buttons, number field, selects, Apply style, separate Analysis card | Style (template tiles + pinned line), Text, Outline shadow & box, Highlight & emphasis (Active word, Emphasis, model row), Position; label-left rows | same order and label-left rows; style changes apply immediately (slider on release); "Apply style" removed | FIXED |
| D08 | SUB-02 | FA terminology | Active Word «واژه‌ی در حال ادا» | Active Word «واژهٔ فعال» (section «برجسته‌سازی و تأکید» already matched) | catalog updated; Semantic Emphasis keeps «تأکید معنایی» (distinct from Active Word) | FIXED |
| D09 | SUB-02 | FA digits | Latin digits in counts | Persian digits in counts / cue numbers; times stay Latin | counts follow the shared digit preference (`bb_digits`); times, versions, hashes stay Latin | FIXED |
| D10 | SUB-01 | Layout | list + import card + semantic card | title + line, Import video (primary), card grid 4→2, right "Packages for subtitles" + Optional + Jobs | title + line, Import video (disabled: Media), project card grid (auto columns), Packages panel (renderer, templates, fonts installed; Media and Persian speech model not available; runs offline), Optional (semantic model), transcript/SRT import card | FIXED / GATED |
| D11 | SUB-03 | Layout | flat list rows inside the Studio | filter row, template card grid with previews, detail pane (version, actions) | card grid (4 columns) + detail pane (installed version, SHA-256, Active-word capability, Use in project) | FIXED |
| D12 | SUB-04 | Layout | format rows + review card | Spot check (Beginning/Middle/End frames) + previous exports │ Outputs, Video, Destination, Render manifest | same; spot-check frames are real `render_preview` frames of the engine; burned-in MP4 and Video options shown disabled (render@1) | FIXED / GATED |
| D13 | SUB-02 | Responsive | fixed split | spec: < 1440 px transcript and inspector become tabs beside the preview; min-size render (rail collapsed) keeps three columns | three columns when the content width ≥ 1100 px (min-size reference), tabs (Transcript / Style) beside the preview below that (1280×720 with rail expanded) | FIXED |
| D14 | SUB-01/03/04 | Responsive | none | packages stack above the grid < 1300 px; detail pane becomes a sheet < 1360 px; preview strip wraps < 1300 px | implemented by content width (stack / below / wrap) | FIXED |

## B. Explicit deviations submitted for owner approval (finite)
| # | Deviation | Why | Proposed |
|---|---|---|---|
| O1 | Selected-word editor (text, start/end, Apply/Revert/Delete, manual emphasis, line break) is the first inspector section | the reference shows no affordance for word text/timing editing (SS-01/02/03 need one); inside the transcript it starved the cue list at 720 px height | approve placement |
| O2 | Explicit **Save** button beside the revision chip | the reference shows "autosaved"; the admitted storage contract saves on an exact base with stale-base refusal (D-SS-01 pending); autosave would be a behaviour change | approve, revisit after D-SS-01 |
| O3 | Template tiles and SUB-03 cards show the template name on a neutral well, not a photo thumbnail | `bb.tpl.core` 1.0.0 ships no preview images; rendering one engine preview per template is new scope | approve, or add per-template preview renders as a follow-up |
| O4 | No Font family / Line height / Shadow / Box controls | `font.base` 1.0.0 provides one family; the Studio style API (subtitle@1) exposes size, fill, outline, anchor only | approve for I01 |
| O5 | SUB-01 has no status filter tabs (Ready / In progress / Exported) or thumbnails; SUB-03 no filters / search / install-update actions | no transcription jobs, no Media thumbnails, a single installed pack in this slice | approve for I01 |
| O6 | Cue blocks on the timeline carry no text labels | the canvas text path does not shape Persian (bidi); drawing it would mis-render FA | approve, or a shared CUI canvas-text helper (bidi owner, PR #67) |
| O7 | Back control is kept at the start of the top bar | shell rule UI-POLISH-06 (shared Back on every page) | shell owner |
| O8 | No header Export action on SUB-04 | the reference's Export renders the selected outputs including burned-in MP4 (render@1, gated); SRT/ASS/VTT export from the Outputs rows | approve |

## C. Not structural (RASTER)
Glyph shapes and hinting of the native rasteriser vs the reference renders; Vazirmatn/Inter metrics; 1 px border antialiasing.

## D. Behaviour preserved
Exact bb.subtitle 1.1.0 bytes (engine untouched); Rules default; optional model shown unavailable; D-SS-01 pending;
burn-in / render@1 gated; RS-1..RS-8 unchanged. The functional suite keeps every assertion (146 cases headless).
