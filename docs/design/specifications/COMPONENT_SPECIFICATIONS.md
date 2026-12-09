# Component specifications

Status: **owner-approved design reference (component libraries approved 2026-12-07; design frozen 2026-12-08).** Not implementation acceptance: native CUI components are Phase 02 work. Source of truth for the prototype: `prototype/src/components.mjs` (structure) and `prototype/src/base.css` (styling). Visual state sheets: [LIB-01 Dark](../layouts/components/LIB-01-Component-Library-Dark.png) and [Light](../layouts/components/LIB-01-Component-Library-Light.png). Editor canvas colours are the `canvas` roles in `DESIGN_TOKENS.json` (`--cv-*`). Values are logical px at 100 % scaling. Every colour is a semantic token from `DESIGN_TOKENS.json`; no component owns a hard-coded colour except the theme-independent media canvas (`--canvas`, neutral dark working surface allowed by VISUAL_DIRECTION) and rendered content (subtitles, video, brand content colours).

## Foundations

| Token group | Values used by the drafts |
|---|---|
| Typography | Inter (EN/Latin), Vazirmatn (FA/Arabic script, unicode-range fallback); body 14, secondary 12–13, panel title 16.5/600, page title 26/600, editor breadcrumb 19/600, Persian script/teleprompter 16–46. Tabular numerals for times, sizes, counts. |
| Icons | Hugeicons Stroke Rounded 4.4.0 (PH02-DEC-021; supersedes Lucide), one icon font, stroke as drawn; 14 (xs), 16 (s), 18 (default), 20 (l), 28 (xl). Directional icons (chevrons, arrows, send, undo/redo) mirror in RTL; media/time icons (play, skip) do not. |
| Spacing | 4 / 8 / 12 / 16 / 20 / 24; content gutter 14; page padding 22–26. |
| Radius | controls 6–8, chips/badges 6–8, panels 12, dialogs 14, thumbnails 8. |
| Elevation | Flat surfaces with 1 px `border`; shadow only for floating layers (menu, toast, dialog, drawer, dragged card). No blur, no glass, gradients only for teleprompter fade masks and the subtitle legibility overlay. |
| Accent budget | Accent fill only for the single primary action, toggles "on", progress fill (accentSoft) and a 3 px active-nav indicator. Selection = accentSoft outline or 12 % accent tint. Navigation selection = neutral `elevated` fill (DIR-03 pattern). |

## Components and states

State vocabulary: **N** normal, **H** hover, **P** pressed, **S** selected, **F** focused (keyboard), **D** disabled, **L** loading/busy, **E** error. "—" = not applicable.

| Component | Anatomy & metrics | N | H | P | S | F | D | L | E | CUI notes |
|---|---|---|---|---|---|---|---|---|---|---|
| Sidebar nav | 252 px (68 px collapsed rail); item 40 h, icon 20, gap 13; groups separated by a hairline | text + secondary icon | `--hover` overlay | `--press` | `elevated` fill, accent icon, 3 px leading indicator | 2 px focus ring | muted text/icon + "V2" tag (Video Editor) | — | — | Standard list; indicator mirrors to the trailing edge in RTL. |
| Top bar | 74 h (60 h in editors); title+subtitle or breadcrumb with context menus; search 260–360; jobs, notifications, help, account | | | | | | | job count badge | | Breadcrumb segments are menus (project switch). |
| Button | 38 h (32 sm, 26 xs), pad 14, radius 8, icon 16 + label | surface + border | +6 % text tint | +12 % tint | — | focus ring 2 px offset 2 | dashed border, muted text | spinner/loader icon, label "Saving…" | danger variant: error text + tinted border | Primary = accent fill + onAccent text; one per task context. |
| Icon button | 38 × 38, radius 9, optional pip or count | | tint | tint | toggled = elevated | ring | muted | — | — | Always has tooltip + accessible label. |
| Text input | 36 h (30 sm), radius 8, optional leading icon, trailing affordance | | border → textSecondary | — | — | focus border + 2 px halo | dashed border, muted | — | error border + help text below (never colour only) | `dir=auto` for mixed FA/EN; LTR forced for URLs, paths, hashes, phone numbers. |
| Select / dropdown | as input + chevron | | | open = menu | value | ring | dashed | — | error border | Native combo/list popup. |
| Textarea | radius 8, pad 10–12, line-height 1.6–1.9 (FA) | | | | | halo | | | error | Requires CUI mixed-script multiline editing (BB-CORE-004). |
| Toggle / checkbox / radio | 34 × 20 toggle; 17 px box/radio; mixed state for checkbox | | | | on = accent | ring | 45 % opacity | — | — | |
| Slider | 4 px track, 16 px thumb, fill accentSoft | | thumb grows | | | ring on thumb | muted | — | — | Fill direction follows locale, except time/scrub sliders (always LTR). |
| Segmented tabs | container 3 px pad, tab 32 h, radius 7 | secondary text | tint | | elevated fill + accent icon | ring | muted + tag ("V2", "?") | | | Module sub-navigation (Board/Calendar/Plan/Batches, Director, Subtitle, Publishing, Automation, Analytics). |
| Underline tabs | 2 px accent underline, optional count | | | | underline | ring | | | | Section tabs inside a page. |
| Filter chip | 30 h (24 sm), radius 8; dropdown or removable | | | | accentSoft border + tint | ring | dashed muted ("Unavailable") | | | Unavailable filters stay visible but disabled with reason (DISC). |
| Badge (status) | 22 h, radius 6, tinted semantic bg + label (+icon/dot) | ok / warn / err / info / acc / out / dis | — | — | — | — | dashed ("Not in V1") | | | Status must always carry text or icon. |
| Panel / card | surface, 1 px border, radius 12, header 14/16 pad | | | | accentSoft outline | | | skeleton blocks | error banner inside | Avoid nesting panels; use list rows and hairlines inside. |
| Table | 13.5 text, header 12.5 secondary, 10 px cell padding, hairline rows | | row tint | | 12 % accent tint | row ring | muted row | skeleton rows | inline error cell | Used only where comparison needs columns (audit, leads, member list). |
| List row | 10 px vertical, hairline separators, leading icon/thumb, trailing badge/action | | tint | | tint + rounded | ring | | | | Default for most collections. |
| Search (global) | 40 h field, Ctrl K hint; OV-02 palette 720 px | | | | result highlight | ring | offline = local only label | indexing | | |
| Menu | radius 10, pad 5, item 32 h, shortcut column | | `--hover` | | check | ring | muted | | danger item = error colour | Native popup menu. |
| Dialog | radius 14, header 56, footer actions right (left in RTL), scrim 55 % | | | | | first field focused | | | | Modal; Esc closes when safe. |
| Drawer / sheet | 440–520 px trailing edge, full height | | | | | | | | | Mirrors to leading edge in RTL. |
| Tooltip | inverted text/background, radius 6, 12 px | | | | | | | | | Required for every icon-only action. |
| Toast / notification | elevated, radius 10, shadow, icon + text + one action | | | | | | | | error variant | Non-blocking; also listed in OV-03. |
| Banner | radius 10, soft bg, semantic icon (info/warn/err/ok), optional trailing action | | | | | | | | | Calm inline notice (updates, unavailable provider, package needed). |
| Progress | 4 px (6 px large) track; semantic fills; spinner 16 px; skeleton | | | | | | | indeterminate | failed = error fill + message | Job progress mirrors OV-03. |
| Kanban card | radius 10, background fill on surface column, thumbnail 70–84 h, title 13.5/600, pillar dot, assignee, checklist progress, production + publish dates | | lift border | | accentSoft outline | ring | — | — | blocked: warning border + reason line | Drag uses ghost card (rotate −1.5°, shadow) and an explicit drop target that explains refusal. Requires CUI drag & drop. |
| Kanban drop target | dashed accentSoft, 10 px pad, message | valid | | | | | invalid = circle-x + reason | | | |
| Calendar cell | month grid 7 cols; primary date + secondary calendar date; event chips with type stripe (publish accent, film info, edit success, approval warning, occasion dashed) | | tint | | selected day outline | ring | out-of-month muted | | blocked = hatched | Jalali or Gregorian primary; Saturday start in FA. Events can carry thumbnails. |
| Timeline track | 34 h tracks, clips radius 6, ruler 11.5 Inter, waveform bars, 2 px accent playhead | | clip tint | drag handles | accent outline | ring | locked clip hatched | waveform generating | invalid overlap = error outline | **Always LTR** in both locales (semantic time axis). |
| Property inspector | 330–400 px column; collapsible sections (15/600 header + chevron); label column 96–150 px; controls right | | | | | | read-only values muted | | field error | Collapsible sections + resizable splitter. |
| Media preview / thumbnail | radius 8, duration chip bottom-trailing, overlay label top-leading, centre play | | | | outline | ring | missing = greyscale + "Missing file" | proxy generating badge | unsupported badge | Uses decoded proxy frames from the media engine; never hides missing state. |
| Template preview | 200–250 px real Persian caption preview over neutral media; name, version, state badges, pin | | | | accent outline | ring | not installed (download size) | installing | glyph fallback warning | Previews are rendered by the same compositor as export. |
| Flow node | 220–236 w, radius 10, header (icon, title, kind label), body lines; ports | | | drag | accent outline | ring | blocked = dashed warning border | simulation running | invalid = error outline + message | Canvas stays LTR; pan/zoom; requires CUI custom canvas + bezier wires. |
| Setup diagram | top-down room rectangle, camera glyph with FOV cone, talent dot, light ring, dashed planned path | | | | | | | | | Illustrative representation of editable scene data — not a render. |
| AI message / tool run | user bubble (surface + border), agent bubble (elevated), tool rows with status icon + duration + cancel/retry, citation chips | | | | | | | spinner + Cancel | failed tool row + Retry (states nothing changed) | Proposals render as diff panels with Approve/Reject (OV-04). |
| Agent dock | 320–480 px, scope chip, composer with memory chip | | | | | | offline | thinking | | Trailing edge; leading edge in RTL; Ctrl J. |
| Empty state | dashed border, 28 px icon, title, one sentence, one action | | | | | | | | | |
| Avatar | 36 / 26 / 22, initials or image | | | | | | | | | |

## Interaction requirements likely to need CUI extensions

These are the only places where the drafts assume behaviour beyond basic native controls. They should be implemented as small CUI widgets, not by embedding a browser or heavyweight dependency:

1. **Mixed-script rich text editing** (script editor, transcript/caption editors, Persian half-space, IME, bidi caret movement) — BB-CORE-004.
2. **Drag & drop with validation feedback** (Kanban, calendar events, flow nodes, timeline cues) including invalid-target messaging.
3. **Custom canvas widgets**: timeline (ruler, tracks, waveform, playhead), flow builder (nodes, bezier wires, pan/zoom), setup diagram, line/bar charts with explicit data gaps.
4. **Resizable split panes and collapsible inspectors/dock** with persisted widths.
5. **Command palette overlay** (OV-02) with keyboard navigation.
6. **Image thumbnails and proxy frames** decoded by optional media modules and shown in lists/grids with lazy loading.
7. **Per-mode theming at runtime**: semantic token table swap for Dark/Light without reloading screens; scoped token override for the palette preview in SET-01.

## Accessibility

Text targets ≥ 4.5:1, controls and focus ≥ 3:1 (validated in SET-01 palette editor); keyboard focus ring on every interactive element; icon-only actions require tooltip + accessible name; status never by colour alone; reduced motion removes card lift, toast slide and template animation previews (static frame shown); 100–200 % scaling keeps the documented min-size collapses.
