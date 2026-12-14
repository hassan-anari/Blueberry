# PH04-AB01 — Execution protocol (D1 detail, D4 local boundary)

Status: **DESIGN PROPOSAL.** Field names, states, block kinds and endpoints below are conceptual. They become
contract only through the normal additive `x-since` process of `contracts/v1` (SPEC) and native contract review, after
owner approval (OWNER_DECISIONS OD-AB-01..04). No signature in this document is frozen.

## 1. Transport and identity

- **Only** the authorised `bbf_api` client of the signed-in account carries Agent traffic (IR-L-01): REST via
  `bbf_api_submit`, run events via the existing SSE stream with Last-Event-ID replay and the `bbf_api_recovery`
  state machine, idempotent writes via `Idempotency-Key` (SPEC §4.3 opaque keys, 1.4.0), uncertain writes via the
  reconcile decision helper (`bbf_api_reconcile_decide`).
- UI wakeups use `bbf_api_set_wakeup` → shell window message (IR-L-02). No timer polling while a transport is bound.
- **Identity triple** for every local action, all host-supplied:
  - `scope`: `{tenant_id, workspace_id, brand_id}` of the run (server) and of the open workspace (desktop) — must match;
  - `account_id`: `bbf_api_account()` must equal the run's account;
  - `device_binding`: `{device_id, session_id}` of the device that submitted the input message. `device_id` is the
    existing sync device id (`bbf_sync_link(…, device_id)`); `session_id` is the current authenticated session.
    Proposed additive `SendMessage.context.device` (OD-AB-03).

## 2. Capability snapshot (desktop → server)

Sent with each `SendMessage` (proposed `context.capabilities`), bounded to ≤ 64 entries, derived from the Local
Capability Catalogue (§7):

```json
{ "catalogue_version": "2026.12.1+help.3",
  "ops": [ { "op": "asr.transcribe", "op_version": 1, "state": "ready",
             "requires": [ { "cap": "asr@1", "package": "module.asr", "version": "1.0.1" } ] },
           { "op": "director.render_preview", "op_version": 1, "state": "not_installed",
             "requires": [ { "cap": "director@1", "package": "bb.director", "version": null } ] } ],
  "digest": "<sha256 of JCS(ops)>" }
```

States: `ready | not_installed | incompatible | disabled | blocked | busy | unavailable | not_implemented` (mapped from
`bbf_cap_state` + policy + route state; PERMISSIONS §6). Paths, file names, hardware ids and user media metadata are
never included. The server offers a local op to the model only when its state is `ready` or `busy`; for other states
it may offer only `help.explain_unavailable` so the model can explain, never dispatch.

## 3. Local action request (server → desktop)

Produced by a local-proxy `ToolSpec` handler inside the existing fenced transaction, recorded with the tool execution
(`agent_tool_executions`, idempotency key `run_id:call_id`) and a conceptual `agent_local_actions` row; emitted as a
block (proposed `BlockKind` `local_action`, `required: true`, `fallback_text` explains it needs the desktop app).

```json
{ "action_id": "uuid", "run_id": "uuid", "conversation_id": "uuid",
  "scope": { "tenant_id": "…", "workspace_id": "…", "brand_id": "…" },
  "account_id": "uuid",
  "device_binding": { "device_id": "uuid", "session_id": "opaque" },
  "op": "subtitle.draft_from_media", "op_version": 1, "catalogue_digest": "…",
  "effect": "local_compute",
  "args": { "asset": { "kind": "media_asset", "id": "uuid", "rev": 3, "sha256": "…" },
            "range": { "start_ms": 0, "end_ms": 45000 }, "language": "fa", "style": "brand_default" },
  "inputs": [ { "kind": "media_asset", "id": "uuid", "rev": 3, "sha256": "…" } ],
  "requires_confirmation": "none | confirm | consent:<kind> | approval",
  "expires_at": "2026-12-10T10:15:00Z",
  "digest": "<sha256 of JCS({scope, account_id, device_binding, op, op_version, args, inputs, expires_at})>" }
```

Rules:
- `args` validated server-side against the op's declared schema before the record is written (no record for invalid
  input; tool result `invalid_input`).
- Asset arguments are **opaque scoped references** (§8); a string path anywhere in `args` is a schema violation.
- `expires_at` default: now + 15 min for compute ops, now + 5 min for navigation (OD-AB-04).
- The run completes normally after emitting the block (CP-K8 semantics). The model's tool result says
  `{"status":"requested_on_device","action_id":…,"note":"runs on the user's desktop; result not yet known"}` — the
  model is instructed never to state a local outcome it has not received.

## 4. Local action lifecycle (desktop ledger)

```
            deliver                gate ok + (confirm/consent/approval if required)
 received ───────────► pending ─────────────────────────────────────────────► queued ─► running ─┬─► succeeded
    │                    │  user declines / refuse                                   │           ├─► failed
    │                    ├────────────────────────► declined | refused(code)         │ cancel    ├─► cancelled
    │ digest/binding bad │  expires_at passed                                        ├──────────►│
    └──► refused(code)   └────────────────────────► expired                          │ bound     └─► timed_out
                                                                                     │
                                       app crash / power loss while running ───────► interrupted ─► reconciled:
                                                                                                    committed | not_committed
```

Ledger record (existing workspace store, additive migration owned by C-STORAGE; conceptual columns):
`action_id (PK), run_id, scope, account_id, device_id, op, op_version, args_sha256, digest, state, job_id (local,
nullable), outputs (RevisionRef[]), error_code, attempts, created_ms, updated_ms, reported (0/1), report_key`.

- **At-most-once dispatch per action (not exactly-once effect).** The ledger insert (`received`) is unique on
  `action_id`; a re-delivered block (SSE replay, second window, restart) finds the row and renders its current state;
  it is never re-gated or re-dispatched. Per Amendment B an action id and a ledger row alone do **not** guarantee an
  exactly-once *effect*: effects are made safe by the recovery boundary and reconciliation rules of §12.
- **Atomic commit**: an op's committed outputs (new entity revision, new asset) and the ledger transition to
  `succeeded` are written in the same storage transaction where the store allows it; where an engine writes a file,
  it writes to a temp name, verifies size + SHA-256, renames, then commits the revision + ledger row (CR-002 "output
  temp+verify+rename").
- **No duplicate after retry**: a user "Retry" creates a **new attempt** (new local `attempt_no`, same `action_id`)
  only from `failed | timed_out | cancelled | interrupted→not_committed`. `interrupted` without reconciliation and
  `unknown` cannot be retried.

## 5. Outcome report (desktop → server)

Conceptual `POST /agent/local-actions/{action_id}/outcome` (Idempotency-Key = `action_id:attempt_no:state`):

```json
{ "digest": "<request digest>", "state": "succeeded", "attempt_no": 1,
  "outputs": [ { "kind": "subtitle_project", "id": "uuid", "rev": 1, "sha256": "…" } ],
  "summary": { "duration_ms": 45000, "words": 112, "cues": 31, "emphasised_words": 9, "engine": "asr 1.0.1 / semantic rules" },
  "error": null }
```

- Allowed `summary` keys are declared per op (TOOL_MATRIX "Result"). **Never** media bytes, transcript text, frame
  images, file paths or file names, unless a separate explicit consent (`consent:transcript_to_agent`) was given for
  that action (PERMISSIONS §4).
- Server validates digest/scope/account/device; stores the outcome; emits a run-independent conversation event so all
  of the user's devices render the result; the next user turn receives the outcome as untrusted context.
- **Offline**: reports are queued in the ledger (`reported = 0`) and sent on reconnect in order; a `409` (digest
  mismatch / expired) is recorded and shown, never retried blindly; a network failure with unknown server receipt is
  resolved by `GET /agent/local-actions/{id}` (reconcile read) before resending.
- **Server-side expiry**: an action with no outcome by `expires_at + grace` becomes `expired` (never delivered) or
  `unknown` (delivered/acknowledged but no terminal outcome). `unknown` is shown honestly; the desktop's later report
  still closes it.

### 5.1 Delivery acknowledgement

Delivery is the run block itself; an explicit acknowledgement is recorded when the desktop transitions
`received → pending` (`POST …/ack`, idempotent). Amended by §12: a **missing** acknowledgement is never treated as
proof that the action was not delivered or not executed — an unacknowledged action past its TTL becomes
`delivery_uncertain`, not "never delivered", and is closed only by a desktop report or by reconciliation.

## 6. Continuation of multi-step workflows

| Pattern | When | Mechanism |
|---|---|---|
| Declared local workflow op | Steps are all local and deterministic in order (Media → ASR → Semantic → Subtitle compose → preview) | One op (`subtitle.draft_from_media`) runs a bounded chain of Job Center jobs; each step reported as progress stage; one ledger row; one outcome |
| Continuation turn | A local result must inform further cloud planning (e.g. "now write a caption from the result") | User sends (or one-tap "Continue") a new message whose context includes the outcome reference; transcript text only with consent |
| Proposal round trip | A local draft must modify approved content | Local op creates a draft revision; OV-04 shows diff; user decision commits through the existing revision/digest approval |

Automatic continuation without a user turn is **not** proposed for V1 (OD-AB-02); it would make a cloud run depend on a
desktop outcome.

## 7. Local Capability Catalogue

`catalogue = declarations ⨝ runtime state ⨝ policy`.

- **Declarations** (data, versioned): core declarations for help/navigation/context/jobs ship with the app; each
  module package contributes `agent/capabilities.v1.json` + help records (PRODUCT_GUIDANCE §6). A declaration names
  `op`, `op_version`, input/result JSON Schemas, effect class, required `cap@major` + minimum package version,
  execution bounds (timeout, max input duration/size), cancel semantics, summary keys allowed in outcomes, manual
  twin (route id + anchor), help record ids.
- **Runtime state**: `bbf_caps_find(cap)` (`NOT_INSTALLED/INCOMPATIBLE/INSTALLED/LOADING/READY/BUSY/FAILED/BLOCKED`),
  package version from the package registry, route state from the router, network/auth state from composition.
- **Policy**: admitted-in-this-build list (release config), GPU disabled, Phase gates (e.g. Phase 07 external ops
  absent), user consent settings.
- A declaration whose package is not trusted/verified through the shared trust path (CR-002 dependency, §9) is
  **ignored** — the module cannot advertise operations by shipping a JSON file alone.
- Change notification: `bbf_caps_subscribe` → catalogue recompute → new digest → included in the next send.

## 8. Opaque scoped asset identifiers

- Local media are referenced by storage asset entities (`bb_stg_assets`) as `RevisionRef {kind:"media_asset", id,
  rev, sha256}`; the path lives only in the local store and is resolved by the Local Dispatcher, then checked with the
  existing local-path guard (`bbf_path_check_local`, CR-002 host checks) and passed to the engine separately from JSON.
- The model sees asset ids, titles the user gave, duration and kind — not paths, folders, device names or raw EXIF.
- A missing or moved file yields `asset_missing` → the manual relink flow (OV-06), never a search of the filesystem.
- Export destinations are chosen by the user in a native save dialog at confirmation time (L-EXPORT); the request may
  carry only a format and a suggested display name. No silent overwrite: an existing name requires the dialog's own
  confirmation; outputs are new revisions/assets.

## 9. Trust dependency: abstract interface to CR-002 (not frozen)

The Bridge never decides trust. It depends on an abstract resolver provided by the shared CR-002/N-12 boundary:

| Abstract dependency | Meaning | Provided by (when accepted) |
|---|---|---|
| `resolve_capability(cap_id, min_version) → {state, provider_package, version, table}` | The verified, active provider of a capability, or why not | Host + package manager trust gate (N-12 pm-owner entry, CR-002 host checks) |
| `resolve_asset_pack(pack_id, version_range) → {state, verified_root_ref}` | Active verified asset/template/model pack (Director packs, subtitle templates, ASR/semantic models) | Shared runtime/asset resolver (Media, Director F8/IR-05, Subtitle, Semantic proposals — one coordinated review) |
| `identity_lease(provider) → lease` | Identity lease that keeps the verified module/package from being swapped while a job runs | N-12 verification/identity leases |
| `operation_allowed(cap_id, op) → bool` | Op ∈ `BBF_*_OPS` and table `{abi,size}` ≥ min size | CR-002 host checks |

Until CR-002 is accepted, the Local Dispatcher is limited to **core-owned local ops** (help, navigation, context,
jobs, catalogue) and fixture modules in tests; every engine op reports `blocked` with reason `engine_activation_gate`.
No Agent-owned verifier, signature check, path allowlist or package resolver is introduced.

## 10. Cancellation, timeout, interruption — normative table

| Event | Desktop action | Ledger | Server |
|---|---|---|---|
| User cancels on card or OV-03 while `queued` | `bbf_jobs_cancel_id` (queued job never runs) | `cancelled` | outcome `cancelled` |
| User cancels while `running` | cooperative cancel via `bbf_progress.cancel`; engine returns `BBF_CANCELLED`; temp outputs removed; no revision committed | `cancelled` | outcome `cancelled` |
| Cancel races completion | whichever the job reports as DONE result wins; committed revision kept and shown | `succeeded` (cancel too late) | outcome `succeeded` |
| User stops the run (existing run cancel) before delivery | action record `cancelled` server-side; a late-delivered block renders as cancelled | `refused(run_cancelled)` | — |
| Op bound exceeded | cancel; cleanup | `timed_out` | outcome `timed_out` |
| Delivery TTL exceeded before gate | not executed | `expired` | `expired` |
| App crash/power loss while `running` | on next start: no auto-resume; check expected outputs (target entity rev/sha, temp files) | `interrupted` → `reconciled:committed` or `not_committed` | outcome after reconcile |
| Signed out / grant revoked mid-job | local job allowed to finish or be cancelled by user (local effect only); outcome queued until same account signs in; dropped (reported never) if another account signs in | unchanged | reported later or never |
| Workspace/brand switch | pending actions of old scope `refused(scope_changed)`; running Agent jobs of old scope: prompt "Cancel or keep running" (keep = finish, commit into old scope) | per choice | per choice |
| Module unloaded/updated during job | prevented by identity lease; update waits for `active_work()==0` | — | — |

## 11. Limits

Per op (declared): max input media duration, max file size, max cues/words, timeout, max concurrent Agent jobs per
device (default 1 compute job + 1 preview job, OD-AB-06), max actions per run (default 5), max outcome summary 2 KiB.
Exceeding a limit is `refused(limit)` with the manual alternative.

## 12. Delivery and effect correctness (Owner Amendment B, normative for M1)

### 12.1 Server-side action states

| State | Meaning | Entered when | Leaves to |
|---|---|---|---|
| `requested` | Record written in the run's fenced transaction; block emitted | tool dispatch | `acknowledged`, `delivery_uncertain`, `cancelled` (run cancelled before any ack) |
| `acknowledged` | The bound desktop durably recorded the action (ledger row) and said so | valid `ack` from bound account/device | `terminal:*`, `effect_unknown` |
| `delivery_uncertain` | TTL passed **without** an ack. The block may still have been received and even executed (ack lost) | lazy expiry check on read/write after `expires_at` | `acknowledged`-then-terminal (late ack/outcome), `terminal:expired_unexecuted` (only from a desktop report proving the gate refused it) |
| `effect_unknown` | Acknowledged, no terminal outcome by `expires_at + grace`, or the desktop reported `interrupted` without proof either way | grace passed / report | `terminal:*` via reconciliation report |
| `terminal:succeeded` / `failed` / `cancelled` / `timed_out` / `refused` / `expired_unexecuted` | Final, attributable outcome | desktop report (digest-checked) | — (immutable; a later contradicting report is recorded as `conflict` evidence, never applied) |

Rules: no state is inferred from silence; `delivery_uncertain` and `effect_unknown` are shown as such ("may have run")
and **block retry** of that action. A retry is a *new* action with a new id, offered only after a terminal state or
after a reconciliation report shows `not_committed`.

### 12.2 Desktop ledger states and recovery boundary

The ledger row is the desktop's single durable record; its transitions are committed in the workspace store
(SQLite WAL) **before** the side effects they authorise:

```
B0 received          (row inserted, digest/binding recorded)          → ack may be sent
B1 dispatching       (row updated BEFORE the job starts; records the expected effect key)
B2 temp written      (engine/op output in temp location; not visible)
B3 verified final    (temp verified size+SHA-256, renamed to final name; still not referenced by any revision)
B4 revision commit   (entity revision + ledger 'succeeded' in ONE store transaction where the effect is a revision)
B5 reported          (server accepted the outcome; row.reported = 1)
```

| Crash after | Found on restart | Reconciliation | Result |
|---|---|---|---|
| B0 | `received` | Not dispatched (B1 never committed) | Safe to gate again **only** while unexpired; otherwise `refused(expired)` |
| B1 (before B2) | `dispatching`, no temp | Effect key absent | `not_committed` → terminal `failed(interrupted)`; user may retry as new action |
| B2 | `dispatching`, temp file present | Temp is never trusted; deleted | `not_committed` |
| B3 | final file present, no revision | Verify file hash against expected; orphan final files are removed unless referenced | `not_committed` (file removed) |
| B4 | revision present with `effect_key` = action id + attempt | Revision is the proof | `committed` → terminal `succeeded` |
| B5 not reached | terminal state, `reported = 0` | Report again with the same idempotency key; on network uncertainty `GET` the server record first | Server converges to the same terminal state |

For **ui.navigate** (M1) the effect is a router transition, which is not durable: B1 records `dispatching`, the
navigation runs on the UI thread, then `succeeded` is committed. A crash between them yields `effect_unknown`
locally; because navigation is idempotent and harmless the user is shown "may have opened — Open again" (a *new*
user click, not an automatic replay). Engine ops that create revisions follow B2–B4 exactly.

### 12.3 Reconciliation before retry

- Retry is never automatic for an action in `dispatching`, `delivery_uncertain` or `effect_unknown`.
- Reconciliation reads only the local store (effect key on revisions; temp/final file names derived from action id +
  attempt) and the server record; it never re-executes to "find out".
- Outcome reports are idempotent (`Idempotency-Key` = action id + attempt + state). A send whose receipt is uncertain
  is followed by `GET /agent/local-actions/{id}` before any resend.

### 12.4 Complete binding

`digest = SHA-256(JCS({action_id, run_id, scope, account_id, device_binding, op, op_version, args, inputs,
catalogue_digest, policy_version, expires_at}))`. The desktop recomputes it from the block and from its own context
(open scope, signed-in account, own device/session, catalogue digest it advertised, policy version in force);
any mismatch refuses the action. Approval cards (when an op needs confirmation) display and bind the same digest.

### 12.5 Attribution and isolation of late outcomes

A report is accepted only from the account and device bound in the record, and is stored against that action even
when it arrives after expiry or after a later sign-in of the same account. Reports from another account are rejected
with 404 (no disclosure that the action exists); a desktop never sends reports for a different signed-in account
(queued reports are retained per account and dropped from sending if another account signs in).

### 12.6 Defaults (configurable, Amendment C)

`expires_at`: navigation 5 min, compute 15 min; grace for late outcomes 24 h; per device 1 compute + 1 preview Agent
job; 5 local actions per run. Values live in server agent settings and desktop policy; changing them requires no
contract change.

### 12.7 M1 implementation alignment (informative; PH04-AB-M1-R01, 2026-12-10)

This subsection maps the normative text above to the M1 implementation. It changes no rule, state or wire member;
any alignment of the schema with §12.1 needs owner approval.

- **Expiry (QA-M1-F09).** The desktop reports an action refused because it expired before execution as
  `timed_out` with error `expired` (admitted by `LocalActionOutcome`). `expired_unexecuted` (§12.1 table) is a server
  state the current outcome schema does not admit (HTTP 422); M1 never sends it. No new wire state was added.
- **Boundary numbering (QA-M1-F10).** §12.2 and `src/ui/agent/bb_bridge.h` number the same boundaries differently:

  | §12.2 | `bb_bridge.h` / crash point | Meaning |
  |---|---|---|
  | B0 received | B0 `bridge.B0` | row inserted, digest + binding recorded |
  | B1 dispatching | (ledger `dispatching`, before B1) | row updated before the job starts |
  | B2 temp written | B1 `bridge.B1` | temporary output, never trusted |
  | B3 verified final | B2 `bridge.B2` | verified final output, not referenced |
  | B4 revision commit | B3 + B4 `bridge.B3`/`B4` | revision and terminal ledger state in one transaction |
  | B5 reported | B5 `bridge.B5` | server accepted the outcome (`reported = 1`) |

  "Device binding" in §12.4 is the wire member `device_id`.
- **Interruption evidence (QA-M1-F11).** Real process interruption at every boundary is proved by `test_bridge`
  (child process exits at `bridge.B0..B5`) and QA BX-01..03. The E2E restart case writes `dispatching` rows directly
  and recreates the controller (simulated restart); it proves reconciliation, not interruption.
- **Ledger capacity (QA-M1-F08).** 64 indexed rows. Only a terminal **and** reported row may leave the index (its row
  stays); unresolved rows are never evicted and a full ledger refuses new actions (`ledger_full`). No outcome is
  fabricated. Future recovery (not implemented): reconcile unresolved rows against the server record first.
- **Number domain (QA-M1-F04).** On Agent action / proposal paths, integers are admitted only within |v| ≤ 2^53−1;
  anything else is refused (`unsafe_number`) before a digest is computed, on both server and desktop.
- **Catalogue binding (QA-M1-F05).** The advertised catalogue digest is durable per account + device; when unknown
  the gate refuses `catalogue_unverified`, never skips the comparison.
- **Conflicting outcomes (QA-M1-F06).** The decision, the evidence of a contradicting report and its 409 answer are
  one server transaction; the first terminal report wins.
