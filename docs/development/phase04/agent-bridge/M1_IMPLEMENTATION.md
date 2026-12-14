# PH04-AB-M1 — Implementation record

Branch `phase04/agent-bridge-m1`, Draft PR #67. Architecture: PR #63 @ `0f62d45` (design branch head `af81579`, tree
identical). Binding decisions: DECISIONS_M1.md (OD-AB-01..16 as amended by A/B/C). Nothing here reopens the design.

## Commits of this continuation (on top of the verified checkpoint `0954cfe`)

| Remote SHA | Scope |
|---|---|
| `a1516c3` | R1 ledger hardening, workspace adapter, execute/confirm/cancel with B0..B5 crash points; R2/R3 `test_bridge`; server golden test; F-M1-01 |
| `2594400` | R4 Agent transport through the online composition (IR-L-01/02, no public ABI change); phase03-e2e step 18 |
| `1609940`, `ec5147a` | R5 part (block kind), records; shutdown wake fix |
| `bb72e3a` | R5 bridge controller, owner hooks in `bb_agent`, shell card, embedded help index, `test_bridge_ctl` |
| `2250c15` | R6/R7 phase03-e2e steps (real backend, MockProvider) |
| `37e5239`, `616ae17` | G-WIN-E2E: `phase04-win-agent-e2e` (INT02 R5 arrangement reused, test-only) |
| `4c78929` | F-M1-05 fix (event struct headers before poll) |
| (final records) | docs: implementation, evidence, handoff, acceptance status (SHA in the PR description) |

## R1 — checkpoint recovery and review

### What the checkpoint contained
Server (`394a523`, `7f6b880`, `6ad8747`): `ui.navigate` local-proxy ToolSpec, capability-gated offer, `agent_local_actions`
(ag06, forced RLS, immutable request, terminal-final trigger), ack/outcome/get, `delivery_uncertain` / `effect_unknown`
lazily by time, complete-identity digest, device binding at send, CP-K6 revert route, `test_m1_local_actions` (11).
Desktop (`0954cfe`): catalogue + CapabilitySnapshot, request parse + digest recomputation, gate, ledger on
`workspace_setting` through a vtable, reconciliation, ack/outcome bodies, EN/FA guidance engine, help index
`assets/help/core.v1.json`, `tools/agent/help_catalogue_check.py`. **No desktop tests, no workspace adapter, no
executor, no transport binding, no UI card** — the handoff (HANDOFF.md) still described the design-only state.

### Server vs DECISIONS_M1.md
Matches Amendment B: explicit `requested / acknowledged / delivery_uncertain / effect_unknown / terminal:*`; silence never
terminal; no server retry; contradicting terminal reports kept as evidence and refused 409; other accounts get 404;
bound device only. Amendment C: TTL / grace / per-run limit are env-configurable defaults (`BLUEBERRY_AGENT_LOCAL_*`).
Amendment A: `run_id` carried, no session object (M1b reserved). No server change was needed in this continuation;
a golden-vector test was added (`server/tests/test_m1_bridge_golden.py`).

### Desktop ledger on `workspace_setting` — review result: **sufficient, no migration**
`workspace_setting(k TEXT PRIMARY KEY, v TEXT ≤ 64 KiB, updated_ms) STRICT` in the workspace's own SQLite WAL database
(m0002). Assessed against Amendment B:

| Property | Finding at `0954cfe` | Resolution (`a1516c3`) |
|---|---|---|
| Durability | Committed rows are durable (WAL, store commit) | unchanged |
| Uniqueness | Key `agent.la/<action_id>` is the PRIMARY KEY, but receive did *get* outside the transaction then upsert → a racing second receiver could overwrite | check-and-insert inside one `BEGIN IMMEDIATE` transaction |
| Atomicity | Each `set` was its own transaction; the effect's revision and the ledger's terminal state could diverge | every ledger mutation runs in a store transaction (savepoint when nested); **B3 (revision commit) and B4 (ledger terminal) are one transaction** in `bb_br_execute` |
| Scope isolation | Per-workspace database ⇒ workspace-scoped; but a re-delivery with another account's identity for a known id was accepted as "existing" | refused as `BBF_E_NOT_FOUND` (no disclosure); records now carry workspace/brand/device |
| Bounded index | Oldest ids were evicted regardless of state → a DISPATCHING or unreported action could drop out of reconciliation | only terminal **and** reported rows are evicted; a full ledger refuses new actions (`BBF_E_BUSY`) |
| Transitions | Any non-terminal → any state | explicit table (RECEIVED→PENDING→DISPATCHING→SUCCEEDED/FAILED/EFFECT_UNKNOWN; cancel/refuse/time-out only before dispatch; EFFECT_UNKNOWN only resolved by later evidence; terminal final) |
| Recovery | Reconcile existed; nothing drove it | startup recovery procedure exercised in `test_bridge` (reconcile → discard uncommitted outputs → report unreported) |

A separate table would add nothing the primary key + shared transaction do not already give, so no migration was
written (smallest change; no new database).

### Incomplete paths identified at the checkpoint
Desktop tests (R2/R3), executor with boundaries, Job Center fixture, product transport binding (IR-L-01/02), local_action
block parsing and card (R5), proposal round trip in the product (R6), M1 E2E cases (R7). IR-L-03 was already resolved
at `0954cfe` (`bbf_json_internal` target).

## R2 — bridge unit and storage tests (`tests/ui/agent/test_bridge.c`, CTest label `ui`)

Covered: catalogue states and digest vs server; engine policy gate (installed+READY engine op stays `blocked`
`engine_activation_gate`; only `ui.navigate` ready); unknown capability never ready; snapshot/context JSON; request
digest agreement on 8 server-generated golden vectors (incl. Persian members, fractional expiry, inputs); tamper
detection (route, account) and closed-enum refusal; gate refusals for account / device / workspace / brand / expiry /
policy / catalogue / engine op / bad route / unavailable route (PLAN-04); confirmation required before execution;
duplicate delivery; another account's re-delivery; digest reuse; transition table; effect_unknown never replayed;
bounded ledger; failed writes leave nothing; persistence across close/reopen in the real store; revision binding
(stale base revision ⇒ `revision_conflict`, nothing committed, outputs discarded); ledger joins a caller transaction;
EN/FA deterministic guidance, Persian normalisation, reason coverage, route consistency with the router.
Storage parts print `SKIP` in the stubs configuration (stub store).

**Golden value `212dccf2…`.** It could not be reproduced from any committed vector (contract example, examples tree,
server tests, earlier work directories) — the value appears to come from an uncommitted vector of the previous session.
In its place the golden vectors are now committed and generated by the server's own canonicalisation
(`tools/agent/bridge_golden.py` → `tests/fixtures/agent_bridge/local_action_golden.json`); the server test proves the
file is current and every digest is the server's; the desktop test proves byte agreement. Open finding F-M1-02.

## R3 — Job Center fixture and recovery

Test-only op `test.fixture_write` (never in the product catalogue; the gate refuses non-`ui.navigate` ops): temp file
(B1) → verified final (B2) → content revision (B3, revision-bound) and ledger terminal (B4) in one transaction → report
accepted (B5). Run through the existing Job Center (`bbf_jobs`, own store handle per job). Interruption by a **real
child process exit** (`BBF_CRASH_AT`, exit 77) at `bridge.B0..B5` and at the store's `storage.tx.before_commit`; after
each, a fresh open + recovery: committed iff ledger SUCCEEDED with `committed_rev`; uncommitted ⇒ FAILED `not_committed`
with outputs removed, reported once; never re-executed (revision count checked); recovery idempotent; undecidable
probe ⇒ `effect_unknown`, reported as such, not retried. Cancellation through the Job Center before B3 ⇒ CANCELLED, no
revision, outputs discarded; a second submission of the same action is refused (`BBF_E_STATE`).
Late outcomes and server-side uncertain delivery remain covered by `server/tests/test_m1_local_actions.py`
(`delivery_uncertain` with attributable late outcome; `effect_unknown` then reconciled).

## R4 — real Agent UI transport binding

No public native ABI change (no `include/bbf` edit; `bbf_ui_context` untouched). IR-L-01/02 are resolved
**composition-internally**:
- `src/ui/agent/bb_agent_host.h` (internal): the composition publishes `{transport, identity, account_state, pump,
  set_wakeup}`; the shell reads it on the main thread.
- `bb_online` Agent channel over the **existing** main `bbf_api` client (no second HTTP client): `bb_online_pump` routes
  events of Agent-submitted request ids to an Agent queue (deep copies, owned by the queue, lent to the Agent poll until
  its next poll — bbf_api's own borrowing rule); composition events never reach the Agent and vice versa; the Agent
  can cancel only its own ids; bounded queue (overflow cancels that request explicitly); sign-out / client release
  yields a synthetic `DONE` (`BBF_E_OFFLINE`, `signed_out`) for every outstanding Agent request; the transport copy the
  model keeps stays safe after `bb_online` is freed (indirection link cleared at free).
- Wake (IR-L-02): `bbf_api_set_wakeup` on every client the composition creates → `PostMessageW(WM_NULL)` to the shell
  window; the shell pumps on the main thread; the 50 ms fixture poll is replaced by a 0.5 s safety tick for the product.
- Identity: account and the **originating device id** (`api.device_id`, the id bound at sign-in) from the composition;
  workspace/brand are the open workspace's ids, which are the server ids after the explicit link (`/workspaces/{id}/link`).
- Offline-first: publishing opens nothing; the transport refuses with `BBF_E_OFFLINE` `not_signed_in` until the user signs
  in (their sign-in is the network grant); the shell binds only while signed in and unbinds on sign-out.
- Evidence: phase03-e2e step 18 (real backend, Linux): capabilities through the composition client concurrently with a
  sync round, wake observed, foreign-id cancel refused, 404 non-disclosure, refusal after sign-out.

## F-M1-01 — shared JSON reader depth leak (fixed)
`src/net/bbf_json.c`: an empty `[]`/`{}` left its nesting level counted, so documents with many empty members (the help
index) were refused as "nesting too deep". One-line fix (decrement on the empty early return); regression check in
`test_bridge`. Owner A-CORE informed through this record.

## R5 — operational Agent controller

### Placement and ownership
`src/ui/agent/bb_bridge_ctl.{h,c}` (portable C99, no toolkit) is the controller; the shell owns one instance for its
whole life inside the Agent view state (`bb_shell_agent.c`, created with the model, freed after it). It uses only what
exists: the model's transport (new owner hook `bb_agent_raw`: a request of another main-thread client over the SAME
transport, completed from `bb_agent_tick`, surviving scope changes, ended with a NULL response when the transport goes
away), the open workspace's store through `bb_br_store_workspace` (the R1 ledger), and the application router
(`bb_router_navigate_id`). No second transport, ledger, job system or event loop.

### R5.1 context
`bb_agent_set_context_fn` lets the owner add `SendMessage.context`; the controller provides it
(`bb_brc_context_json`): surface = the router's current route id, CapabilitySnapshot from `bb_br_catalogue_build`
with `navigation_ready` from the bound router and the engine gate CLOSED (engine ops never `ready`), and
`device.device_id` = the originating device bound at sign-in (host identity). Signed out: no context (`BBF_E_STATE`),
nothing advertised. The advertised catalogue digest is remembered for the gate (`catalogue_changed`).

### R5.2 lifecycle (Amendment B)
Block (complete only) → `bb_br_request_parse` (digest recomputed from the complete identity; mismatch = refused
`digest_mismatch`, never recorded) → binding (account, device, workspace + brand of the open store; mismatch =
refused locally, never written to another account's/workspace's ledger, never acknowledged) → `bb_br_ledger_receive`
(B0; re-delivery renders the recorded state, never re-gated or re-run) → gate now: refusal / expiry recorded at once
(`REFUSED reason` / `TIMED_OUT`) and reported → otherwise RECEIVED = awaiting the user's confirmation (policy:
`ui.navigate` `requires_confirmation: confirm`). Ack: `POST /agent/local-actions/{id}/ack`, Idempotency-Key
`la.<id>.ack`. Confirm: gate again → PENDING → `bb_br_execute` whose commit is the router navigation (verified: the
router's current route is the requested one) → SUCCEEDED / FAILED. Cancel before dispatch → CANCELLED. Expiry while
waiting → TIMED_OUT. Outcome: `POST …/outcome` with Idempotency-Key `la.<id>.<attempt>.<state>`; the row is marked
`reported` ONLY when the server answered 2xx with the same state. No HTTP answer → the record is read back
(`GET /agent/local-actions/{id}`) before any resend; arrived → reported; not arrived → resent with the same key;
409 contradicting record → kept, the card says so, reporting stops (the server keeps the report as evidence); 404 →
stops (no disclosure). Start-up / workspace open / account change: `bb_br_ledger_reconcile` with a probe that answers
"unknown" for navigation (DISPATCHING → EFFECT_UNKNOWN: a router transition leaves no durable trace, §12.2), PENDING
(confirmed, never dispatched) → CANCELLED `interrupted_before_dispatch`, then every row this account+device still owes
an ack/outcome is picked up. Rows of another account are never reported under the signed-in one (§12.5). Nothing is
ever re-executed automatically.

### R5.3 cards and guidance
`local_action_card` renders the controller's card, which is derived from the ledger row (or from the local refusal that
kept it out of the ledger): awaiting confirmation (Open / Don't open), refused with reason, unavailable
(`route_not_available` / `op_not_ready` / `op_unknown`), expired, executing, succeeded, failed, cancelled, effect
unknown ("may have run, not repeated"), and "waiting" (signed out / no workspace: nothing done). Each recorded card also
states the server side truthfully: reporting / recorded by the server / not yet recorded / the server holds a
different result. Reasons carry the help index's EN/FA guidance (`bb_guide_reason`). The help index is embedded at
build time (`src/ui/tools/bb_help_embed.py` → `bb_help_core.c`, validated JSON) so offline and signed-out guidance needs
no file beside the executable; AGENT-01 signed out now says "Sign in to use the Agent…" with `ts.not_signed_in`, offline
adds `ts.offline`. Strings EN/FA in `bb_shell_agent_strings.h` (FA pending owner review like the rest of the catalog).

### R5.4 lifetime and F-M1-03
Resolution: the composition pump (`h->pump` → `bb_online_pump`), the model tick and the controller tick all run in
`bb_shell_agent_tick`, which `frame()` calls on EVERY frame before content, whatever route is shown (it is not part of
`bb_view_agent`). Frames are produced by user input and by the composition's wake (`bbf_api_set_wakeup` →
`PostMessageW(WM_NULL)` → CUI's `MsgWaitForMultipleObjectsEx` returns → one frame); the controller asks for a slow
0.5 s safety wake while it owes the server something and for its retry pacing. So acknowledgement, reporting and
recovery continue after a successful navigation away from AGENT-01, with the dock closed, on any route (proved in
phase03-e2e step 15: the navigation moves the router to HOME-01 and the outcome is still reported and accepted).
Workspace closure: the store binding changes → controller rebinds (unbound: nothing sent); account switch / sign-out:
identity changes → rebind; the transport is unbound by `host_bind` → in-flight requests end with a NULL response
(uncertain → read back later). Shutdown: `bb_shell_agent_free` frees the model first (ending the controller's requests
while it is alive), then the controller; the R4 shutdown regression (wake cleared before teardown, ec5147a) is kept
and phase04-agent-ui's idle probe at exit still guards it. Main-thread ownership is unchanged.

### F-M1-05 (found and fixed in this continuation)
`bb_agent_tick` polled the transport with uninitialised `bbf_api_event` headers. The fixture ignored them, but the
product transport (`ag_poll` in `bbf_app_online.c`) copies only `out[i].size` bytes (bbf_api versioning), so the model
lost every event on the real composition — AGENT-01 would have stayed "loading" against a real backend. R4's E2E only
used a hand-written poll with headers set. Fixed `4c78929`; the scripted transport in `test_bridge_ctl` now refuses an
unset header (regression), and phase03-e2e steps 15-16 run the real model over the real transport.

## R6 — proposal round trip (phase03-e2e step 16, real backend)
Proposal (MockProvider `content.propose_changes` on the synced item) → review (model `bb_agent_proposal_open`, the
OV-04 dialog's path; local JCS digest must equal the server's) → a wrong digest is refused (409) → approval quoting the
exact digest (`bb_agent_proposal_decide`) → server revision → `bb_online_sync_now` pulls it into the local store →
navigation to the item: its screen is PLAN-04 (`work/content/:id`), NOT_IMPLEMENTED, so the Agent's `ui.navigate`
is truthfully refused (`route_not_available`) and reported → undo: the approved CP-K6 revert route creates the inverse
pending proposal, approved with its own exact digest, synced back; the item equals its pre-proposal state.
Remaining gates (recorded, not invented): (1) no AVAILABLE content screen exists to open the changed item (PLAN-04
and the other content routes are NOT_IMPLEMENTED); (2) the frozen OV-04 design has no Undo control ("p.no_undo"), so
undo is exercised through the model + approved route, not through a UI button — adding one needs owner/UI approval.

## R7 — operational E2E (phase03-e2e step 15, real backend, MockProvider, no paid provider)
User request → MockProvider tool decision `ui.navigate` → server `local_action` (capability-gated by the desktop's
context) → model block → controller: digest + binding + ledger → ack (server `acknowledged`) → nothing before Confirm
→ Confirm → real `bb_router` navigation → SUCCEEDED → outcome → server `succeeded` `{route_id, navigated:true}` →
card succeeded + "recorded by the server". Refused: PLAN-04 → `refused(route_not_available)` both sides, no navigation.
Duplicate delivery: a second controller over the same ledger renders, sends nothing, runs nothing. Cancellation:
`cancelled` both sides. Restart reconciliation: DISPATCHING left by an interrupted dispatch → new controller →
`effect_unknown` both sides, never re-run. Uncertain acknowledgement + expiry: the block is not taken before the TTL
(test server TTL 45 s via `BLUEBERRY_AGENT_LOCAL_TTL_NAVIGATE_S`, Amendment C) → server `delivery_uncertain` (never
"not delivered") → the desktop records it, refuses it as expired → `timed_out` accepted late and attributed.
Scripted-transport cases (`test_bridge_ctl`): outcome without HTTP answer → read-back → arrived / not arrived → resend;
409 conflict; transport dropped while reporting; account switch; workspace closed; tampered digest; foreign account.

## PH04-AB-M1-R01 targeted remediation (2026-12-10)
QA PR #72 findings F01–F11 remediated or recorded in M1_R01_REMEDIATION.md (R1 controller/model ownership +
`bb_br_ledger_get` lifetime fix; R2 BUSY sequencing confirmed; R3 number domain; R4 durable catalogue binding; R5 atomic
outcome accounting; R6 records). Final executable `c1f6877`; evidence M1_EVIDENCE.md (R01 section). Foundation defect
handed over: FOUNDATION_REPORT_ONLINE_LINK_LIFETIME.md.

## Not done / open (see HANDOFF.md)
Independent Agent UI acceptance; INT02 combined-head alignment; the R6 UI gates above; local-action card visual evidence
in the headless/Windows UI suites (the card's states are proved through the controller, not yet through screenshots);
E2 classes. M1b orchestration and engine adapters are out of scope.
