# UX improvement proposals — owner approval required

Every item here is a **PROPOSAL**. None may be implemented until the owner approves it explicitly. Corrections that
restore the approved design are *not* proposals; they are in the findings and the remediation plan.
Proposed designs are described as layout specifications and wireframes; no rendered mock-ups were produced in this
checkpoint (limitation — rendered proposals can follow for any item the owner shortlists).

---

## UX-P01 Local-first welcome instead of an account-first sign-in page
- **Current approved design:** AUTH-01 split layout: identity panel + sign-in/register form + local-work explanation + language/theme.
- **Actual implementation:** three stacked utility cards (Account, Blueberry server, Work locally) in the left third.
- **Proposed design:** keep the approved split layout, but order the right panel by what V1 can actually do:
  primary **Continue on this device** (local workspaces), secondary **Sign in to sync**, tertiary disclosure
  **Use a self-hosted server…**. Language and theme selectors stay in the footer of the identity panel.
  ```
  ┌──────────── identity panel ───────────┬────────────── action panel ──────────────┐
  │ logo · Blueberry                       │ Welcome                                  │
  │ "Plan, film and subtitle on your PC"   │ [ Continue on this device ]  (primary)   │
  │ 3 benefit lines with icons             │ Sign in to sync across devices  (link)   │
  │                                        │ ▸ Use a self-hosted server              │
  │ EN | فا      System | Dark | Light     │ Nothing leaves this PC until you sync.   │
  └────────────────────────────────────────┴──────────────────────────────────────────┘
  ```
- **Reason:** the product is local-first and no live auth provider ships in this phase; an account-first page with a
  disabled Sign in is the first impression today.
- **Expected improvement:** first-run in one click; no dead primary button; server configuration out of the way.
- **Affected:** AUTH-01, AUTH-02 entry, AUTH-03 empty state; shared: shell pre-shell frame.
- **Impact:** small (layout + copy, no service change).

## UX-P02 Line-first transcript editing with word timing on demand (Subtitle Studio)
- **Current approved design:** SUB-02 editable transcript list + bottom timeline + style inspector.
- **Actual:** transcript as a grid of word chips; per-word Start/End fields with Apply/Revert; no timeline.
- **Proposed:** each cue is an editable text line (native text editing, IME, mixed script). Clicking a word opens a small
  timing popover (start/end nudge ±10 ms, emphasis, line break). The approved bottom timeline shows cue blocks over the
  waveform with drag-to-retime and a word-level zoom level. Word chips remain available as a "Word timing" view toggle.
- **Reason:** creators fix text far more often than timing; chip grids make sentence edits slow and break reading flow,
  especially in RTL with mixed Latin terms.
- **Expected improvement:** fewer clicks per correction (≈ 1 action per typo instead of select → edit → Apply), readable
  transcript, timing fixes where they belong (timeline).
- **Affected:** SUB-02; shared: timeline track component (also DIR-04 storyboard later).
- **Impact:** medium–large (UI only; the engine already exposes words and cues).

## UX-P03 Live-apply editing with one undo stack per editor
- **Current approved design:** inspectors with fields; undo/redo in editor headers (Director, Subtitle).
- **Actual:** explicit Apply/Revert per field group (Director position, Subtitle timing); no undo in Director.
- **Proposed:** field edits apply immediately to the working copy and to the viewport/preview; Ctrl Z / Ctrl Shift Z
  undo per editor; Save commits a revision (unchanged); invalid values show inline and are not applied.
- **Reason / improvement:** removes two clicks per adjustment and the "did my change apply?" ambiguity; makes
  experimentation safe.
- **Affected:** DIR-03, SUB-02; shared inspector field component. **Impact:** medium (state handling in UI layer).

## UX-P04 Asset detail as a preview drawer that keeps the library in view
- **Current approved design:** MEDIA-02 separate asset page (preview, waveform, probe, identity, used-in, proxy).
- **Actual:** compact inspector inside MEDIA-01 with probe + provenance + job history.
- **Proposed:** keep every MEDIA-02 region, but present it as a resizable right drawer over MEDIA-01 (Enter / double-click
  opens; arrow keys move between assets while the drawer stays open; "Open full page" for the approved full layout).
- **Reason:** browsing and comparing takes are the main task; a full page loses grid context on every asset.
- **Improvement:** faster triage of takes; no lost scroll/selection. **Affected:** MEDIA-01/02. **Impact:** medium.

## UX-P05 Board density modes
- **Approved:** visual cards. **Actual:** text cards.
- **Proposed:** restore visual cards (correction) **and** add a Compact mode (single-line cards with a 32 px thumbnail)
  for large boards; mode persists per user.
- **Reason:** visual cards suit planning; compact suits 100+ items (W01B "large board" fixture).
- **Affected:** PLAN-01. **Impact:** small once the shared card exists.

## UX-P06 Calendar-system choice as a setting with a compact header toggle
- **Approved:** Jalali ⇄ Gregorian toggle in the calendar toolbar. **Actual:** two segmented groups of equal weight.
- **Proposed:** default calendar system in SET-01 (derived from locale on first run); in PLAN-02 a compact
  "Jalali · Gregorian" switch beside the date title; secondary dates remain visible.
- **Improvement:** quieter toolbar, consistent choice across Home week strip, Calendar and date pickers.
- **Affected:** PLAN-02, HOME-01, SET-01, date pickers. **Impact:** small (coordinate with PR #87 CAL-06 persistence work).

## UX-P07 Navigation for modules not in this build
- **Approved:** all V1 modules in navigation; V2 explicitly disabled.
- **Actual:** unimplemented V1 modules look identical to implemented ones and lead to a developer placeholder.
- **Options for the owner:** (a) keep entries, add a quiet "Not in this version yet" tooltip and an OV-07 page with what
  the module will do; (b) group them under a collapsible "Coming next" section in engineering/preview builds.
  Recommendation: (a) for product builds (keeps the IA stable), (b) only for internal previews.
- **Affected:** shell sidebar, OV-07. **Impact:** small.

## UX-P08 Diagnostics overlay for engineering builds
- **Approved:** no explicit rule. **Actual:** diagnostics inline on product pages (S-01).
- **Proposed:** a developer overlay (Ctrl Shift D, engineering builds only) that shows build/trust badges, engine ids,
  render stats and status codes for the current surface; QA screenshot suites capture with the overlay off and,
  separately, on.
- **Reason:** preserves the QA value of the diagnostics while keeping product pages clean.
- **Affected:** all module pages, QA capture suites. **Impact:** small–medium; coordination with every feature agent.

## UX-P09 "Continue where you left off" as the first Overview region
- **Approved:** HOME-01 header + attention + week + pipeline + plan + recently published.
- **Proposed:** add a first row of 3–4 recent items (content, scene, subtitle project) with thumbnail and one action each;
  everything else in the approved order beneath.
- **Reason:** content-first direction; most sessions resume a task. **Affected:** HOME-01. **Impact:** small.
