# Theme, localization and layout validation (draft)

Status: design-stage validation of prototype screenshots only. This is **not** native CUI validation, accessibility certification or owner approval.

## Variant coverage

Primary review set: every new screen in **English Dark** at 1600 × 1000.
Representative validation set rendered in **English Light, Persian Dark and Persian Light** (all from the same editable source and tokens):

| Category required | Screen | Result |
|---|---|---|
| Form-heavy | AUTH-04 Brand Onboarding | PASS (visual inspection): RTL step rail mirrors, form labels right-aligned, Persian input text shaped, URLs kept LTR, progress fills from the leading edge. |
| Navigation-heavy | PLAN-01 Content Board | PASS: sidebar + secondary tabs mirror; columns flow right→left in FA; card meta mirrors; dates use Persian digits. |
| Calendar | PLAN-02 Calendar | PASS: FA renders the **Jalali month Azar 1405** grid with Saturday week start and secondary Gregorian day; EN renders Gregorian December 2026 with secondary Jalali date (conversion verified: 7 Dec 2026 = 16 Azar 1405, 21 Mar 2026 = 1 Farvardin 1405). |
| Timeline | MEDIA-02 Asset Detail / Preview | PASS: waveform, ruler and playhead stay **left→right** in RTL (semantic time axis); surrounding panels mirror. |
| Editor | DIR-04 Shot List / Storyboard | PASS: storyboard and inspector mirror; top-down setup diagrams keep scene coordinates (not mirrored). |
| Automation | AUTO-02 Rule / Flow Builder | PASS: flow canvas stays LTR (documented convention), node text localized, palette/inspector mirror; Persian keyword normalization text shaped correctly. |
| Settings / theme | SET-01 General & Appearance | PASS: independent Dark and Light palette editors, contrast warning state, live scoped preview of both palettes. |
| Overlays | OV-04 Approval / Diff / Conflict, OV-05 Resource Install | PASS: dialogs centred, footers mirror, Persian diff text RTL. |

Light mode: all validation screens read with neutral surfaces dominant; accent (#292824) used for primary actions and indicators only. The theme-independent dark media canvas remains dark in Light mode by design (VISUAL_DIRECTION).

## Persian and mixed-language checks

- Persian shaping, ZWNJ/half-space (e.g. «پیش‌نویس», «می‌شود») and Persian digits verified in rendered text (Vazirmatn 400–700).
- Mixed content (IDs, file names, hashes, URLs, @handles, versions, phone numbers) is isolated as LTR runs; fixture Latin values embedded in RTL sentences may still show minor bidi punctuation placement in a few generated strings — tracked below.
- Persian subtitles, scripts, captions and inbox messages are always RTL regardless of UI locale.

## Responsiveness and DPI (specified, not prototyped interactively)

- Minimum window 1280 × 720 logical px; per-screen collapse rules documented in SCREEN_SPECIFICATIONS.md (inspectors → drawers, rails → icons, grids reflow).
- Collapsed sidebar rail (68 px) is implemented in the shell component (`collapsed` option) but not rendered as a separate PNG.
- Resizable panes and persisted widths are specified in COMPONENT_SPECIFICATIONS.md; screenshots show default widths.
- High-DPI: all sizes are logical px; assets are SVG (logo, icons) or ≥ 2× raster fixtures; render at device scale 2 by changing `device_scale_factor` in `scripts/render.py`.

## Known limitations / not validated

1. Only the 9 validation screens above are rendered in FA/Light. All other screens build in FA/Light from the same source (`node build.mjs --variants fa-dark`), but several screens have **partial Persian strings** (some fixture labels fall back to English) and were not visually reviewed in FA.
2. Interaction behaviour (drag, hover, keyboard, scaling) is described, not executable; screenshots show one state per screen plus the state sheet.
3. Contrast was checked for the default palettes only (token values); the prototype does not compute ratios live.
4. Native CUI rendering, font hinting at 100 % DPI on Windows, IME and screen-reader behaviour require Phase 02 native validation.

## Reconciliation pass — corrected screens (after owner review, baseline 5b59797)

| Screen | EN Dark | EN Light | FA Dark | FA Light | 1280 × 800 EN | 1280 × 800 FA | Automated geometry |
|---|---|---|---|---|---|---|---|
| HOME-01 Overview | PASS | PASS | PASS | PASS | PASS (scrolling columns) | PASS | 0 issues |
| DIR-03 Scene Editor | PASS | PASS (canvas stays dark) | PASS (3D axes and gizmo not mirrored) | PASS | PASS (library folds away, inspector scrolls) | PASS | 0 issues |
| SUB-02 Subtitle Studio | PASS | PASS | PASS (transcript RTL, timeline LTR) | PASS | PASS | PASS | 0 issues |
| SOC-03 Post Composer | PASS | PASS | PASS | PASS | PASS (centre column scrolls) | PASS | 0 issues |

Full regression across all 252 pages, including every approved screen in all four variants: [VISUAL_QA_REPORT.md](VISUAL_QA_REPORT.md).
