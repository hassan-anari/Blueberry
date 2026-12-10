# PH04-AB-QA04 — Final combined Agent delta acceptance (C-01, C-02)

**FINAL-COMBINED-AGENT-DELTA-VERDICT: NOT ACCEPTED.**
- **C-01:** PARTIAL. The core correction is verified. Two residual defects remain (QA04-F02, QA04-F03).
- **C-02:** the line layout correction is verified. The shared CUI patch BB-CUI-008 introduces a new product
  regression, QA04-F01 (High for a Persian-first product): RTL neutral runs are byte-reversed, so ranges and symbols
  between numbers render as U+FFFD glyphs and digits disappear.
- **Corrections:** three finite corrections (C-03, C-04, C-05) are required on PR #67. None of them touches the
  accepted bridge, ledger, controller or server. A targeted QA recheck follows; no broad re-audit is needed.
- **Scope of acceptance:** this is engineering acceptance only. It uses MockProvider / labelled fixture data, unsigned
  builds and no live provider, and it is not production readiness.

Owner: E-QA (independent). Record: Draft PR #92, branch `phase04/qa-agent-combined`. QA-only: no implementation
edit, contract admission, merge, live provider or deployment.

## 1. Inputs and provenance

| Input | Verified |
|---|---|
| Executable `9997bde0e25673197db1563f4072fd29aa33fb3c` (PR #67) | 6 forward commits on `4710517`. Non-doc changes are limited to `bb_agent.c`, `bb_shell_agent*.c/h`, CUI patch 0008 + `src/ui/CMakeLists.txt` hash, Agent tests/fixture, E2E C0 and 2 workflows. There is **no change** under `bb_bridge*`, the ledger, the controller or `server/`, so the accepted bridge/ledger evidence (QA03 §3 items 2-4, 8-10) is reused unchanged. |
| Records `1e85a1021583d0027f5f164a7fcee7eb4c2e656d` | Docs only over `9997bde` (`git diff --name-only` outside `docs/` is empty). |
| Run 48619620266 phase04-m1-r01 | push, head `9997bde`, attempt 1, 12/12 jobs success |
| Run 48619627395 phase04-agent-ui | workflow_dispatch, head `9997bde`, success |
| Artifact 16444350005 runnable ZIP | downloaded; sha256 `5cc6434e…c617249` = GitHub digest; not expired |
| Artifact 16442725691 review build | GitHub digest `sha256:51339c97…7554`, run 48619627395, head `9997bde` (not downloaded: no claim rests on it) |
| Previous QA `bbc02ccf…` | parent of this record |
| Latest promoted baseline | `phase03/integration` = **`ac7f57bfc85978a27d2343b7bb54ac5f97ef0c0c`** (PH06-GH-INT01 on `8fbe9f6`, Media/ASR + Subtitle adoptions) |

## 2. Independent evidence (this QA)

- **Local, Linux aarch64:** gcc 14, Debug + asserts, exact `9997bde` with the QA hook mounted.
  - Author suites: `test_agent_core` 237/0, `test_ui_agent` 83/0, `test_ui_agent_bidi` 40/0.
  - QA03 `qa_sending_probe`, now inverted (§3).
  - New QA probes: `qa_c01_delta` (27 ok / 1 FAIL), `qa_bidi_oracle` + `delta/oracle.py` (independent UAX #9 reference,
    python-bidi), and `qa_bidi_render` with QA content (3 answers × 8 looks).
- **Windows:** QA workflow `qa-phase04-agent-delta`, run **48640396912** (success) on exact `9997bde`, windows-2025,
  QA branch `5a6efa8`. Artifact **16453831948**, `sha256:8845852a17da4bdee80c3bcb1bc2965920f3ed81a312356ba304f139145928ed`
  (downloaded, digest matches). Results are identical to Linux: `qa_c01_delta` 27 ok / 1 FAIL (D6), QA03 probe inverted,
  author `test_ui_agent_bidi` 40/0, the oracle report identical, and QA04-F01 reproduced in all looks. Curated copies
  are in `evidence/qa04/`.

## 3. C-01 — refused / uncertain new-chat create

| Requirement | Result | Evidence |
|---|---|---|
| Definitive refusal removes only its pending echo | PASS | D1 (create held, 404): echo gone, no "Sending..." in EN/FA, `sel=''`, list unchanged. QA03 P1 inverted: `pending_echoes=0 draft_restored=1`, the refused text is never re-sent, and after the next send `transcript_first=1` (a real server message, no stale echo). |
| Draft and newer edits preserved | PASS | D1: the user typed `newer edit` while the create was held, then got 404, giving draft `"QA04-D1 sent text\nnewer edit"` (sent text first, edit kept). P2 control is unchanged: draft 21 bytes. |
| Overflow retains all text through "Not sent" | **FAIL (QA04-F02)** | D2 (2,998-byte send + 29,998-byte newer draft): the echo is kept as **Not sent** / «ارسال نشد» with the byte-exact text, the newer draft is byte-exact and Copy is offered. **But** after the newer draft is sent, the Not-sent echo (still tagged to the new chat, `conversation_id=''`) is shown inside the newly created conversation. After leaving and returning, it is gone and its text exists nowhere (`not_sent=0 draft_has_sent=0`). R01's "nothing is lost" does not hold beyond the current view. |
| Unknown outcome reuses the admitted identity | PASS | D3 (not applied) and D4 (applied, answer lost): the replay carries the **same `client_request_id` and the same `Idempotency-Key`** (equal to each other). One conversation, message sent and shown once. Server code (`store.create_conversation`: `UNIQUE(account_id, client_request_id)`; same brand returns the existing row with 201; another brand gives `idempotency_key_reused`) matches the client, which replays only in the same workspace + brand. |
| Retry / reconnect | PASS | D5: offline (HTTP 0, not unknown), 503 and 408 keep the identity; 409 forgets it. |
| Restart | Outside the declared scope (QA04-O1) | The key is in memory only (`conv_key` is not persisted). After a process restart following an uncertain create, the next create uses a new key, and the first may exist as an empty conversation (truthful, listed). R01 declares "one pending key is kept" but not restart; the declaration needs to say so. (The QA shell-recreate step D7 keeps the composition model and is not a process restart; it is not used as evidence.) |
| Scope isolation | PASS (no leak); **FAIL liveness (QA04-F03)** | D6: brand 1's uncertain text never appears in brand 2's draft, and brand 2's create never replays brand 1's key. **But** a workspace/brand switch while a create is in flight leaves the model **busy for good**: `busy=1` in brand 2 and again in brand 1, with no further send possible (`posts_delta=0`). The in-flight text is lost. Cause: `bb_agent_set_scope()` drops the requests but never clears `inflight_mut`; this was pre-existing at `e28d330` (function unchanged). |
| Correct re-tagging | PASS | D1: after a refusal, the next successful create re-tags only its own echo; every shown message belongs to the selected conversation. Exception: the Not-sent echo of F02, which is never re-tagged but is still displayed. |
| No duplicate conversation | PASS | D3/D4 `convs_created +1` per send; QA03 P3 `conv_posts=4` is now one replay of the same key. |

## 4. C-02 — bidirectional layout

| Requirement | Result | Evidence |
|---|---|---|
| Wrapped mixed-direction Markdown | PASS | Independent oracle: 19 QA paragraphs × UI EN/FA, widths 200-900 px. Per wrapped line, the CUI visual order equals the python-bidi UAX #9 reference (mirroring compared separately), alignment is at the start edge (including the last partial line), there are no overlaps and every visible byte is placed once. The only differences are 2 oracle-model artefacts: a URL wrapped across lines (CUI correctly keeps the continuation LTR) and code with Persian inside. |
| Brackets | PASS | Nested `(v2 [draft])`, `(report (final).docx)` and `(PLAN-01)`: order matches the reference, both brackets are kept and N0/L4 glyphs are correct. |
| URLs, filenames, ids, links, emphasis | PASS | Autolinks are LTR units (wrapped only when longer than the line). `report_2026-12.pdf`, `گزارش_نهایی-v2.pdf`, `content_id=7f3a-9c2e`, `v1.5.0`, and Markdown links in both directions are all correct. |
| Code | PASS (conforming) | A code span is an LTR unit. Persian inside it follows UAX #9 within the isolate (`print("3 ,"سلام)` visually), as browsers render `<code dir=ltr>`. Fenced blocks are LTR. |
| **Neutrals between numbers / at paragraph start in RTL** | **FAIL (QA04-F01, regression of BB-CUI-008)** | `جلسه ساعت 10 – 12 و سپس 14 — 16`, `2 × 3`, `5 … 7` and a paragraph starting with `—` render **U+FFFD glyphs, and the digits 10, 14, 2 and 5 are not visible**. `85 °` and `1200 €` are unaffected. Cause: `md_draw_piece()` draws an odd-level piece "the shaper would not touch" by reversing it **byte by byte** (`r[i] = mirror(p[len-1-i])`). The comment says "ASCII neutrals", but `cui__text_needs_shaping()` is also false for non-ASCII neutrals (– — × … and similar), so multi-byte UTF-8 is broken. Before 0008, pieces were drawn unreversed through the shaper. |
| First-strong user bubbles | PASS | Persian-first is right-aligned, English-first is left-aligned, and a digit-first bubble whose first strong letter is Persian is RTL, in both UI languages. |
| Logical text, copy, selection | PASS | All 3 user bubbles are byte-exact in the model (`logical_text_byte_exact=3`). Copy (`cui_set_clipboard_text` with the message source / `msg_text_all`) copies logical text. Rendered Markdown offers no selection (unchanged, declared); composer selection was verified in QA03 (Q8). |
| Four EN/FA × Light/Dark | PASS except F01 | QA content captured at 1600×1000 and 1280×720 in all four looks, on Linux and on the Windows QA run. F01 reproduces in every look (it is direction-, not theme-dependent). |
| BB-CUI-008 blast radius | Limited to the Agent transcript | `cui_markdown` has no caller outside `bb_shell_agent.c` in `9997bde`, baseline `ac7f57b` or Content Domain I02 `823c1d8`. `cui_text`, text fields and tooltips are unchanged (author: 43/43 product selftest captures pixel-identical outside the Agent). LTR paragraphs are unaffected (no odd-level pieces). |

## 5. Corrections (finite; owner L-AGENT-UI / PH04-AB-INT01; B-UI for CUI)

**C-03 (blocking, B-UI, patch 0008 `md_draw_piece`):**
- Fix the drawing of odd-level pieces.
  - Either route every odd-level piece through the shaper with RTL direction,
  - or reverse by code point (UTF-8 aware) with `cui__bidi_mirror` per code point, applying the manual path only to
    pure-ASCII pieces as its comment states.
- Regression: in `test_ui_agent_bidi`, add the `delta/answer3.md` strings: `10 – 12`, `14 — 16`, `2 × 3`, `5 … 7`, a
  leading `—`, and `«…»` next to numbers. Assert:
  - no U+FFFD / .notdef glyph is drawn;
  - each piece's drawn advance equals its measured width;
  - each line's digits are visible in order.
- Re-capture the goldens and update the patch hash in `src/ui/CMakeLists.txt`.

**C-04 (L-AGENT-UI, `bb_agent.c`):**
- A Not-sent echo is kept with its origin (scope + conversation, or the new chat). It is shown only there and survives
  transcript reloads (select, new chat, sync) until the user copies or dismisses it.
- Alternatively, when it cannot be kept, it is placed back into the origin draft with explicit truncation never
  allowed.
- Regression: D2 of `qa_c01_delta.c`. The text must still be available after the next send and after leave/return,
  and must never be shown in another conversation.

**C-05 (L-AGENT-UI, `bb_agent.c`, pre-existing):**
- `bb_agent_set_scope()` (and sign-out) must settle an in-flight create or send:
  - clear `inflight_mut`;
  - restore the echo's text to the draft of its **origin** scope;
  - keep `conv_key` bound to the origin scope, so a later create there still replays it.
- Regression: D6 of `qa_c01_delta.c`. After a scope switch mid-create, `busy == 0` in both scopes, a new send works,
  the text is in the origin scope's draft only, and the replay keeps the identity.

**Documentation (non-blocking):** R01 must state that the uncertain-create identity is per process (a restart may leave
one empty conversation).

## 6. Combined integration plan (finite; against baseline `ac7f57b` and Content Domain I02 `823c1d8`)

The trial merges were made locally with `--no-commit` and aborted; nothing was pushed.
- `1e85a10` ← `ac7f57b`: the same **5 conflicted files** (`src/ui/CMakeLists.txt`, `src/ui/bb_router.c`,
  `src/ui/bb_shell.c` ×4, `src/ui/bb_shell_priv.h`, `tests/ui/test_ui_router.c`).
- `823c1d8` ← `1e85a10`: those 5 plus `server/tests/test_f1_bootstrap.py` and `src/app/bbf_app_online.c`.
- The CUI patch lists merge cleanly: the baseline has 0001-0006, the Agent 0007-0008.

| # | Item | Resolution |
|---|---|---|
| IP-1 | Selftest API collision (`bb_selftest_shot`: Agent `{…, collapsed, uia; tag}` + `bb_shell_selftest_override(shots, n, prepare, user)` in `bb_shell.h`; W01 `{…, collapsed, jobs, uia; label}` + `bb_shell_selftest_shots(shots, n)` in `bb_shell_priv.h`, which includes `bb_shell.h`, a compile error) | One public type in `bb_shell.h`: `{route, light, fa, w, h, collapsed, jobs, uia; label}`. One entry point `bb_shell_selftest_shots(shots, n)` plus an optional `bb_shell_selftest_set_prepare(fn, user)` for the Agent preview. Port `ST_TAG`/`tag` to `label`; keep the W01 default shot list and append the Agent shots; one file-naming rule; product selftest count = W01 + Agent shots, all EN/FA × Light/Dark. |
| IP-2 | Router counts | `k_available` = baseline 12 ids (`… AUTH-03, PLAN-01, PLAN-04`) + `AGENT-01`; `test_ui_router` available count **13 → 14** (Agent branch 12 → 14), with the comment updated. |
| IP-3 | Unavailable-route fixtures (PLAN-04 is AVAILABLE in the baseline) | Do **not** use PLAN-02. It is still NOT_IMPLEMENTED in `ac7f57b`, but Calendar is a planned Content-domain screen and HOME-01 already links to it. Use **`ANL-03`** (`analytics/review`, no params, no active workstream) in `tests/ui/agent/test_bridge.c` (262, 615-618, 699-700), `test_bridge_ctl.c` (8, 293-294), `test_ui_local_action.c` (10, 123, 252-253), `agent_preview_main.c` (136, 186), `tests/e2e/test_e2e_agent_ui.c` C8, `tests/e2e/test_e2e_backend.c` (765-766, 894-896) and QA Q7. Each test first asserts `state(route) == BBF_ROUTE_NOT_IMPLEMENTED` and fails with "pick another unavailable route" if a later integration implements it (no silent drift). Contract examples and `local_action_golden.json` (wire shape only) stay unchanged, so there is no contract admission. |
| IP-4 | Positive coverage of newly available routes | Add `ui.navigate PLAN-01` (no params) to confirm, navigate, `succeeded` in `test_bridge`, `test_ui_local_action` and E2E. For PLAN-04 (`work/content/:id`), the guide/catalogue needs a screen record with an `id` parameter (owner decision, docs/guide only). Until then, assert that PLAN-04 without an id is refused as a parameter error (no longer as `route_not_available`). Once admitted, assert that PLAN-04 with a real content id opens Content Detail; invert `test_bridge.c:700` (`bb_guide_screen(g, "PLAN-04")`). |
| IP-5 | Alembic fork with Content Domain | `0007_revision_provenance` (I02) and `ag01_agent_conversations` both have `down_revision = "0006"`, giving two heads. Whichever lands second adds a no-op merge revision (`down_revision = ("0007", "ag06")`) and updates the expected head in `server/tests/test_f1_bootstrap.py`. CI: `alembic heads` = 1; upgrade from empty; upgrade from a DB at `0007` only and at `ag06` only; downgrade to each parent. |
| IP-6 | `src/app/bbf_app_online.c` | Keep both includes (`bb_stg_policy.h`, `bb_agent_host.h`). |
| IP-7 | CUI | No patch-number collision. After C-03, update the patch 0008 hash; `cui_markdown` stays Agent-only. |
| IP-8 | Combined regression | After merge: author Agent suites, `test_ui_agent_bidi`, product selftest + UIA, router/W01 content tests, I02 server + desktop tests, one Windows TLS connected E2E, Linux E2E, then a QA delta. |

Order: (1) C-03..C-05 on PR #67, exact-head CI, QA recheck. (2) Integration PR onto `phase03/integration` with
IP-1..IP-4, IP-6..IP-8. (3) IP-5 when I02 or the Agent lands second. Each merge needs explicit owner approval.

## 7. Tracked separately (unchanged, not part of this verdict)

- F09 §12.1 owner annotation (QA03 §6 clarification stands; no contract change).
- Physical Narrator, keyboard, IME (including QA03-O1 per-frame input coalescing) and per-monitor DPI.
- PLAN-04 guide parameter decision (IP-4), Agent Undo, provider enablement / live providers, M1b, engine adapters,
  signing, release and deployment.
