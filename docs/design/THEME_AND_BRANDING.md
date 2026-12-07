# Theme and product identity — owner direction

Date 2026-12-07. The owner accepted revised low-accent visual direction and requested configurable color themes for Dark and Light plus configurable application name and related identity. Requirements extend BB-CORE-003/005/013; no new desktop route or implementation in this checkpoint.

## Theme configuration

Use one versioned semantic token registry and native CUI theme resolver. Every page and optional module resolves colors by semantic role; no hardcoded hex colors in screen code, no duplicate theme logic in plugins. Default palette values in DESIGN_TOKENS.json. Keep theme tokens separate from content colors (rendered subtitles, video, scene materials, brand kit). Switch themes without losing selection, editor state, jobs or loading engines.

Settings > General & Appearance (SET-01) provides:
- Dark / Light / System mode; independent saved Dark and Light palettes.
- Default palette preset and Custom option; edit background, surface, elevated, border, accent, primary and secondary text. Offer color picker/hex entry and live preview. Advanced roles may be configurable only within validation constraints; do not make everyday settings a complex theme editor.
- Derived hover, on-accent, focus, muted/disabled and selection states from validated colors. Semantic success/warning/error/info defaults remain distinguishable; labels/icons supplement color.
- Preview changes without committing, Apply, Cancel, Reset current palette, Reset all. Persist local user preferences with versioned schema and safe default fallback on corrupt/unknown values; do not overwrite user settings on update. Import/export of data-only theme presets is a proposed convenience, not required for initial V1.
- Validate color syntax, contrast of essential text (target >=4.5:1 for normal text), control/focus visibility (target >=3:1 where applicable), semantic legibility; offer safe correction or reject invalid combinations. Do not allow appearance changes to hide errors or permissions. Native CUI tests required; palette numbers alone are not accessibility certification.
- Small token tables and existing controls only; no extra framework, renderer, or mandatory theme download. Light/FA variants must be reviewed before final design freeze.

## Product identity

Blueberry is the temporary development/display name. Keep a single owner-controlled, versioned identity definition with localized display name, short name, tagline, light/dark logo, application icon, publisher display name, website/support links and legal/about strings. Resolve these centrally for shell/header, window title, onboarding, About, notifications and packaging metadata. Do not repeat product strings or logo paths across page implementations. Build/release resources consume the same validated identity where supported (Windows icon, installer display name, version metadata). Keep assets lightweight and locally bundled in Core. Validate lengths, supported image formats, dimensions, missing-asset fallback and RTL layouts.

**Boundary:** Product identity is owner/build configuration, not a required unrestricted end-user rename of the installed application. Workspace/brand name/logo/visual kit remain separate user-editable content under existing Brand settings. User appearance preferences do not change app ID, data directory, package IDs, trusted signing keys, update source, publisher certificate or permissions. Product display-name changes must preserve stable internal IDs, project/data access, updates and compatibility. Changing security/release identity requires explicit owner review. Actual final name/logo not selected; placeholders are allowed until owner supplies them. A future white-label distribution or user-selectable display alias is not automatically approved.

## Acceptance

1. Apply independent dark and light custom palettes; switch System modes and restart, verify saved values across all modules; cancel/reset restores correct defaults.
2. Invalid or corrupted settings fall back safely; essential text, focus, error states readable; no loss of current project, undo history, media render colors, running jobs or installed resources.
3. Changing owner identity once updates visible product strings/assets and supported packaging metadata consistently without touching screen code, data path, signing trust or release channel.
4. Existing workspace branding and user appearance stay independent; no cross-brand data exposure. Native UI validation at supported DPI and both locales; measure Core footprint and idle cost.
5. Existing package and GitHub Releases contracts unchanged; no forced update/download from appearance settings.

No new dependency, runtime implementation, or release in this document. Scope decision: use owner-controlled product branding plus user-controlled themes as the initial implementation boundary; broader end-user rebranding is deferred unless explicitly requested.

## Final design closure decisions (2026-12-08)

- **Default mode:** System, fallback Dark. Dark and Light palettes stay independently configurable with preview, apply, cancel, reset and validation; the SET-01 palette editor shows the validation state for a rejected user colour (`#7A776F`, 3.9 : 1).
- **Colour classes are separate:** application theme roles (`themes.dark/light`), the theme-independent editor canvas roles (`canvas`, CSS `--cv-*`, owner-approved), user content colours, brand colours and rendered subtitle colours. Theme switching changes only the application theme roles.
- **Derived `textMuted`** raised to reach ≥ 4.5 : 1 for readable muted text (dark `#8F8B80`, light `#686660`); disabled and decorative elements are not required to.
- **Identity:** “Blueberry” and its logo remain temporary and centrally configured (`prototype/identity.json`); no screen hardcodes them. Stable technical identifiers, data paths, signing and update trust are unchanged.
