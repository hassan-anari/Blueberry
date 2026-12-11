# PH04-AB-QA03 — Findings (combined Agent product, candidate `e28d330`)

Severity scale as in QA #70 / #72. "Correction" = a finite remediation request to the implementation owner; acceptance
is conditional on it. Evidence paths are relative to this directory; run artifacts are listed in REVIEW.md §2.

## QA03-F01 — Persistent "Sending..." after a refused new-chat send (INT01-O1) — Medium — CORRECTION C-01

Reproduced independently, three ways, identically:
- deterministic real shell + model, QA transport over the labelled fixture (`qa_sending_probe.c`): Linux aarch64 local,
  Linux x86_64 CI, Windows x64 CI;
- connected, real backend (MockProvider), Windows over TLS and Linux loopback (`qa_combined_connected.c` Q0): a send
  in a new chat after the workspace is linked but before it is synced.

Root cause (source read, confirmed by the probe): `src/ui/agent/bb_agent.c` `on_conv_create()` failure branch
(`rs->status != BBF_OK ...`) clears `inflight_mut` and sets the notice, but neither removes the `local_pending` user echo
nor restores its text to the draft. The message-send refusal branch in `on_send_accepted()` does both (control P2:
echo removed, draft restored, 21 bytes). On a later successful create, `on_conv_create()` re-tags EVERY message to the
new conversation, so the stale echo moves into it.

Classification (asked questions answered):

| Question | Answer | Evidence |
|---|---|---|
| Presentation-only? | **No.** The label is wrong AND the user's text is lost from the composer (draft not restored, Edit unavailable on a pending echo) AND the stale echo is re-attributed to a conversation it never reached | P1 `draft_restored=0`; S2 captures; Q0 `after_next_send pending_echoes=1` |
| Prevents further interaction? | **No.** `busy=0`, composer enabled; the next send succeeds | P1 `composer_enabled=1`; Q0 "next send settles" |
| Misrepresents the operation? | **Yes.** A definitive refusal (HTTP 404 `not_found`) is shown as in progress indefinitely: after 600 idle frames, after Sync, and after the next successful send, until the conversation is reselected | P1 `after_600_frames_idle`, Q0 `after_sync`, Q0/P1 `after_next_send`, P1 `after_reselect` clears it |
| Uncertain operation? | P3 (`outcome_unknown` on POST /conversations): "Sending..." with the uncertain notice; the next send POSTs a NEW conversation with a new `client_request_id` without reconciling the first — a possible orphan empty conversation server-side | P3 `conv_posts=4` |
| Duplicate submission? | **No duplicate message.** The refused text is never re-posted (`server_sends=1`, `msg_fwd=1`); only P3 may create a second (empty) conversation | P1/P3 counters |

Not waived: a definitive refusal presented as "Sending..." is misleading operation state.

**C-01 (owner: L-AGENT-UI / PH04-AB-INT01, file `src/ui/agent/bb_agent.c`, no wire change):**
1. In `on_conv_create()` failure with a definitive answer (`http_status != 0 && !outcome_unknown`): remove the pending
   echo and restore its text into the new-chat draft exactly as the `on_send_accepted()` refusal branch does; keep the
   problem notice.
2. With `outcome_unknown` (or `http_status == 0`): never leave "Sending..."; restore the text to the draft and remove the
   echo, and make the next create idempotent with the first (reuse the same `client_request_id` / `Idempotency-Key`
   for the retried create of the same pending send) or reconcile through `GET /conversations` first.
3. On a successful create, re-tag only the echo whose `client_id == pend_client_id`.
4. Regression in `test_agent_core` and `test_ui_agent` (the three paths of `qa_sending_probe.c`): after refusal
   `pending_echoes == 0`, no "Sending..."/"در حال ارسال" node, draft == sent text, `busy == 0`; after the next send one
   user message per send; P3 at most one server conversation for the retried pending send. Mutation control required.

## QA03-F02 — RTL bidirectional layout of Agent messages — Medium (Persian-first V1) — CORRECTION C-02

Order probe (Q1b): numbered Latin tokens between Persian words (`A01 یک A02 دو ...`, a second paragraph with an inline
code span, an autolink and `(3 posts)`), rendered identically on Windows and Linux in all four looks:
1. In an RTL Markdown paragraph the **last, partial line is laid out left-to-right and left-aligned** (tokens A24..A30
   ascend to the right; expected: start at the right edge, ascending leftwards).
2. In a line containing an **inline span** (code, link), the text after the span is ordered left-to-right (B04..B10
   ascend towards the code chip).
3. An autolink and the following token **overlap** (`https://example.com/B13` + `B19` drawn as `B13B19`).
4. A European number with brackets next to Latin text in an RTL paragraph is **misordered and loses the closing
   bracket**: assistant `(3 posts` ; user bubble `... بنویس (3 posts, 2 reels)` drawn as `(posts, 2 reels 3`.
5. User bubbles take the paragraph direction from the UI language, assistant paragraphs from the content: in the English
   UI a Persian user message is laid out LTR (segment order reversed for a Persian reader).
Plain-text user bubbles wrap with correct line order and right alignment (items 1-3 are Markdown-layout specific).
Byte content is exact (tokens arrive and are copied correctly: Q1 `filename=1 url=1 code=1`); this is visual order.
QA #70 accepted "mixed runs read correctly" on byte-exact checks; the visual order was not covered there.

**C-02 (owner: B-UI / CUI pin for the Markdown inline layout, with L-AGENT-UI for bubble direction):** apply UAX #9 per
line after wrapping (rules L1-L2: reorder each line's runs, align each line by the paragraph direction), treat inline
spans (code, link, emphasis) as runs of the same paragraph, apply the paired-bracket rule N0, keep autolink advance
widths, and give user bubbles the first-strong (dir=auto) paragraph direction as the assistant paragraphs already have.
Regression: golden renders of the Q1b strings (both paragraphs) in FA-Light and FA-Dark plus EN-Dark, asserting the
token x-order per line; re-capture QA03 Q1/Q1b.

## QA03-O1 — Input coalescing order inside one frame (CUI) — Low, observation, dependency

`qa_composer_probe.c` H/I: text and a key queued in the same frame are applied keys-first (`abc` + Shift+Enter in one
frame gives `\nabc`; `abcdef` + Left gives `abcdefX`). CUI keeps a per-frame text buffer and key counters with no
relative order (`cui_core.c` `cui_input_text` / `cui_input_key`). With a frame between events the composer is correct
in EN and FA (multiline, visual caret movement in RTL, Shift+Home selection replace; probe A-G and connected Q8).
Real-world impact needs the physical keyboard/IME check (fast typing, IME commit + Enter, paste + Enter, RDP or
automation). Not Agent-specific; tracked with the physical obligations.

## QA03-O2 — LTR list items inside an RTL list — Low, cosmetic

In RTL, list bullets sit at the right edge while LTR item text (e.g. `model: mock-primary`) is aligned to the left
edge, leaving a wide gap. Fold into C-02 regression captures.

## QA03-O3 — 1280×720 awaiting card partly scrolled — Info

With a long reply below a local-action card, keeping the latest output in view scrolls the card header out at 1280×720;
Open / Don't open remain visible and operable. No action.

## QA03-O4 — Coverage limits of this run — Info

Conversation menu, dialogs and tooltips were not opened by the connected probe (its locator matched a truncated title;
Q11 captures show the page without a menu). Dialog/menu evidence remains QA #70 (preview OV-04/06/09) and the author's
UIA walks; connected menus/dialogs/tooltips: NOT VERIFIED here.


## QA04 delta (candidate `9997bde`) — see DELTA_REVIEW.md

- **QA03-F01 / C-01:** core FIXED (refusal removes only its echo; draft + newer edits kept; uncertain create replays
  the same `client_request_id` + `Idempotency-Key`; no duplicate; Windows + Linux identical).
- **QA03-F02 / C-02:** line layout FIXED (independent UAX #9 oracle: order, start-edge alignment, brackets, URLs, files,
  links; first-strong bubbles).
- **QA04-F01 — High (Persian-first) — CORRECTION C-03 (blocking).** BB-CUI-008 `md_draw_piece` byte-reverses odd-level
  pieces that need no shaping; non-ASCII neutrals (– — × …) become U+FFFD and adjacent digits disappear
  (`10 – 12`, `2 × 3`, `5 … 7`, leading `—`). Windows + Linux, every look. `evidence/qa04/QA04-F01_neutral-runs-broken_fa_windows.png`.
- **QA04-F02 — Medium — CORRECTION C-04.** Overflow "Not sent" echo shows in the next new conversation and is lost
  (nowhere) after leaving and returning. `qa_c01_delta` D2.
- **QA04-F03 — Medium (pre-existing at `e28d330`) — CORRECTION C-05.** Workspace/brand switch while a create is in
  flight: model stays busy permanently (`inflight_mut` not cleared by `bb_agent_set_scope`), text lost. No cross-scope
  leak. `qa_c01_delta` D6 (the 1 FAIL).
- **QA04-O1 — Info.** Uncertain-create identity is per process; R01 should declare restart outside the replay scope.
- **QA04-O2 — Info.** Persian inside a code span follows UAX #9 within the LTR unit (browser-conforming).


## QA05 final delta (candidate `5218271`) — see FINAL_AGENT_DELTA_QA05.md

**FINAL-AGENT-DELTA-VERDICT: ACCEPTED (engineering); integration RECOMMENDED** (IP plan as amended in §5 there).
- **QA04-F01 / C-03:** CLOSED (QA `answer3.md` clean in every look; oracle byte-identical to QA04).
- **QA04-F02 / C-04:** CLOSED (record kept only in its origin new chat across send + leave/return; Dismiss ends it).
- **QA04-F03 / C-05:** CLOSED (QA04 D6 passes unchanged).
- **R03 account isolation:** ACCEPTED. The QA probe `qa05_r03_probe` passes 34/0 and fails 8 against the R02 model;
  the author's control reproduces at 9 failures.
- **QA05-O1 — Low (UX).** An unmodified open edit is copied into the draft on sign-out/account change (pre-filled
  text). Nothing is sent automatically and nothing crosses accounts. BB-UX02 / L-AGENT-UI.
- **QA05-O2 — Info.** The 16-entry draft table is shared by every account; eviction is loss, not a leak. Noted under
  PH04-AG-DRAFT-PERSIST (no new obligation).
- **QA05-O3 — Info.** The QA04 probe's D3 step is a probe artefact after C-04; the re-baselined probe passes 31/0.
- **QA05-O4 — Low (test fixture).** `bb_agent_fixture.c:260` leaks `run_json()`; visible only with `detect_leaks=1`.
  Product code is clean.
