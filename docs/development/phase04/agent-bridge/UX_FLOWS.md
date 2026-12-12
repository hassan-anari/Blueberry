# PH04-AB01 — UX states and interaction flows (D6)

Status: **DESIGN PROPOSAL.** Preserves the accepted design system (VISUAL_DIRECTION, THEME_AND_BRANDING), the
owner-approved layouts AGENT-01 and OV-01..OV-11, and the existing native Agent UI (`bb_agent`, PR #48: typed blocks,
tool_status, proposal cards, OV-07 "not connected", attachment and quota states). New visuals are limited to new
block renderings composed from existing components; any genuinely new layout is flagged for design review (OD-AB-10).

## 1. New/extended conversation elements

| Element | Built from (existing) | States | Actions |
|---|---|---|---|
| **Help card** (local) | markdown block styling + link chips | ready · partially unavailable (per-anchor reason) | Show me how (walkthrough) · Open (navigate) · Do it for me (only if op ready and mode allows) |
| **Plan card** | tool_status list | step: planned · requested_on_device · running · done · failed · refused · cancelled | Run this step (plan mode) · Cancel remaining |
| **Local action card** (`local_action` block + local ledger state) | tool_status + progress bar component + Job Center row style | received · needs confirmation · needs consent · queued · running (stage, %) · succeeded · failed(code) · cancelled · timed out · interrupted · expired · refused(code) · prepared for another device | Confirm · Cancel · Retry (new attempt, eligible states only) · Open in Studio · Show in Job Center · Explain |
| **Result card** | artifact_ref / file_ref | ready · missing locally · stale (newer rev exists) | Open exact revision · Open latest · Export (if requested) |
| **Approval card** | proposal_ref → OV-04 | pending · approved · rejected · stale · expired · applied · failed | Review diff (OV-04) · Approve · Reject |
| **Unavailable notice** | OV-07 | per reason code | Install (→ OV-05, user confirms) · Sign in · Reconnect · Manual path |
| **Mode indicator** | existing composer mode selector | Answer only · Plan · Permitted execution | change mode for next message |
| **Local help mode banner** | OV-07 inline | offline · server unreachable · not signed in · quota | Learn why · Manual path |

Every card: EN/FA strings from shared catalogs, RTL mirrored, keyboard reachable (Tab/Shift+Tab, Enter, Esc), UIA
name + state, live-region announcement for state changes, focus never stolen by progress updates.

## 2. Navigation rules

- "Open in Studio" opens the **exact** revision: `SUB-02 subtitles/:id?rev=N`, `DIR-03 director/:id/scene/:scene?rev=N`,
  `PLAN-04 work/content/:id?rev=N`, `SUB-04 subtitles/:id/export?rev=&media=`. If a newer head exists the view opens
  read-only at N with a banner "A newer revision exists — Open latest" (no silent jump).
- Agent-originated navigation only on user click, except when the user's own message asked ("open my calendar").
- Unsaved edits on the current route trigger the existing leave guard; navigation never discards work.
- The OV-01 dock stays open across navigation within the same workspace; the conversation scrolls to keep the active
  card in view; back returns to the previous route and the card retains focus.
- Job Center (OV-03) rows for Agent-initiated jobs are labelled "Agent · <op title>" and link back to the conversation
  card; cancelling from either place is the same request.

## 3. Interaction flows

### F1 — First-time user onboarding and guidance (AG-BRIDGE-01)

1. Fresh install, no workspace, signed out, offline possible. User opens AI Agent (sidebar) or presses the HOME-01
   "Ask Agent".
2. Not connected → **Local help mode banner** ("Generation needs a Blueberry server; help works offline").
3. User types "What is Blueberry? / بلوبری چیست؟" → local search → **Help card** `overview.product` with module list;
   modules not in this build marked "not in this version".
4. User asks "How do I start?" → `help.next_step` → onboarding checklist from real facts: Create workspace (AUTH-04) ·
   Review brand profile (BRAND-01) · Create first content (PLAN-04) · Optional: install Subtitle module (OV-05).
5. User clicks **Show me how** on "Create workspace" → walkthrough highlights `AUTH-03.create` → user clicks → AUTH-04
   steps → finish → card updates step to done (fact-driven).
6. User asks "Why can't I make subtitles?" → `help.explain_unavailable` → "Subtitle module not installed (≈ N MB)" or
   "Engines are not enabled in this version yet" (engine activation gate) — never offers a download for a gated module.
7. Same flow in FA with RTL, keyboard only, screen reader announcing each step.

### F2 — Brand-aware script and Director scene creation (AG-BRIDGE-02)

1. Online, signed in, workspace + brand open; user on PLAN-04 for a content item; mode Permitted execution.
2. "Make a 45-second product video script using our brand facts and the equipment we have." Context: content
   `RevisionRef`, surface PLAN-04, capability snapshot.
3. Server: `brand.get_profile`, `memory.search`, `content.get` → **Plan card** (script → shot list → scene draft →
   validation → preview).
4. `artifact.create(script)` → Result card; `director.propose_scene` → scene draft artifact + shot list (assumptions/
   uncertainty listed, provenance: script rev, approved facts used).
5. Local steps: `director.validate_scene` (local action; no confirmation, read) → `director.render_preview` (CPU,
   disposable) → preview thumbnail on the card. If director@1 is not ready → Unavailable notice (`blocked:
   engine_activation_gate` until CR-002, or `module_not_installed` → OV-05).
6. User clicks **Open in Studio** → DIR-03 at the draft scene; edits manually or approves saving
   (`director.save_scene_draft` creates a new scene; existing accepted scene untouched).
7. If the content already has an accepted scene: Agent produces `director.propose_scene_changes` → Approval card →
   OV-04 diff → approve/reject; no scene mutation before approval.

### F3 — Local video → intelligent subtitles → editable preview (AG-BRIDGE-03)

1. User on MEDIA-02 for an imported local video (asset ref only), mode Permitted execution: "Make Persian captions with
   emphasis on key words in our brand style."
2. Server proposes `subtitle.draft_from_media{asset, language:fa, style:brand_default}` → **Local action card**
   "Runs on this computer · no video is uploaded".
3. Gate passes (same device/scope, modules ready, asset present). No confirmation needed (new draft project, no
   egress).
4. Job chain: probe → transcribe (stage %, cancel) → semantic suggestions (Rules) → compose with brand template →
   first preview. Card + OV-03 show stages.
5. Success: card shows counts (duration, words, cues, emphasised words, engine versions), preview frame, **Open in
   Studio** → SUB-02 at rev 1 with emphasis visible and editable; manual word locks honoured in later suggestions.
6. Server receives only status, output refs, counts. Follow-up "now suggest a caption from what I said" →
   `transcript_to_agent` consent card first (default denied; user may decline and type the key points instead).

### F4 — Requested export (AG-BRIDGE-03)

1. "Export it as SRT and as a video with burned-in captions."
2. Two local action cards, both **needs confirmation**: format/preset, exact subtitle rev, media rev, template id;
   **Choose location…** opens the native save dialog (no default overwrite).
3. Running with progress; cancel removes temp output.
4. Result cards with file name (local display), size, SHA-256, "Show in Media Library" (MEDIA-01) and "Back to Studio
   (same rev)". Original media unchanged.

### F5 — Missing module, offline operation and manual fallback (AG-BRIDGE-04)

| Situation | What the user sees | Manual fallback offered |
|---|---|---|
| Module not installed | Unavailable notice: package, version, size; **Install…** opens OV-05 (user confirms) | Module route explained; nothing installed silently |
| Module incompatible/failed | Notice with update/diagnostics (SET-02/SET-05) | — |
| Engine gated (pre-CR-002) | "Not enabled in this version" | None pretended |
| Offline before sending | Local help mode; message not sent | Local help + manual module routes |
| Offline during local job | Job continues; card shows "result will sync when online" | — |
| Provider blocked / quota | Existing provider/quota states (no paid fallback) | Manual authoring routes |
| Insufficient permission | "You can propose; an approver must apply" + BRAND-04 | Request approval |
| Unsupported operation (V2 editing) | "Not part of Blueberry V1" with the closest admitted action | Subtitle Studio features |
| Tampered/unverified package | Capability `blocked`/`failed` per trust path; explanation + SET-05 diagnostics | Reinstall via OV-05 (user) |

### F6 — Revision conflicts, workspace switches and cancelled jobs (AG-BRIDGE-04/05)

1. **Stale revision at dispatch**: the subtitle was edited after the request → card `refused(stale_input)` with
   "Re-run on current revision" (creates a new request) and "Open current".
2. **Stale at approval**: OV-04 shows "Changed since proposed" → proposal/draft `stale`, nothing applied; options:
   rebase (new draft), discard.
3. **Workspace switch with pending/running Agent work**: switch dialog lists Agent actions of the current scope:
   pending ones will be cancelled; running ones: "Cancel" (default) or "Let it finish" (commits into the old
   workspace). After switch, cards of the old scope render read-only "belongs to workspace X".
4. **Cancelled job**: user presses Cancel on card or OV-03 → `cancelled`; temp outputs removed; committed
   intermediate (e.g. transcript) listed as kept; Retry available (new attempt).
5. **Crash during job**: on restart the card shows `interrupted` → automatic reconciliation → "completed before the
   app closed" (outputs found) or "did not complete — Retry"; never auto-rerun.
6. **Another device**: the conversation opened on a laptop shows "Prepared for <device name> — open Blueberry there to
   run it"; no execute button.

## 4. Evidence classes for UX acceptance

| Class | Meaning | Acceptable for |
|---|---|---|
| **E0 Design / fixture** | Preview executable or screenshots driven by fixtures (like `blueberry-agent-preview.exe`) | Layout, strings, RTL, keyboard, state coverage — never integration |
| **E1 Engineering acceptance** | Actual product binary on Windows CI against the real server with the deterministic test provider and test-signed/fixture modules | Protocol, gates, ledger, cancellation, reconcile, isolation |
| **E2 Real product acceptance** | Exact release-candidate build, real backend, separately admitted provider, verified engine packages, owner-profile run on physical Windows hardware | AG-BRIDGE scenario sign-off, Phase 09 release gate |

A fixture card is never reported as integration; a test provider is never reported as product acceptance
(owner direction §5).
