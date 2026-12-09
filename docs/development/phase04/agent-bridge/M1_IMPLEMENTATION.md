# PH04-AB-M1 — Implementation record

Branch `phase04/agent-bridge-m1`, Draft PR #67. Architecture: PR #63 @ `0f62d45` (design branch head `af81579`, tree
identical). Binding decisions: DECISIONS_M1.md (OD-AB-01..16 as amended by A/B/C). Nothing here reopens the design.

## Commits of this continuation (on top of the verified checkpoint `0954cfe`)

| Remote SHA | Scope |
|---|---|
| `a1516c3` | R1 ledger hardening, workspace adapter, execute/confirm/cancel with B0..B5 crash points; R2/R3 `test_bridge`; server golden test; F-M1-01 |
| `2594400` | R4 Agent transport through the online composition (IR-L-01/02, no public ABI change); phase03-e2e step 18 |
| (this record) | docs: implementation, evidence, handoff, acceptance status |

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

## Not done in this continuation (see HANDOFF.md for exact obligations)
R5 local_action block parsing/card/confirmation/execution in the shell; R6 product round trip; R7 deterministic-provider
run E2E producing a `local_action`; Windows real-backend acceptance (G-WIN-E2E).
