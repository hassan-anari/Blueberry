# PH03-W02-D — Content domain: stage transitions (REQ-W01-01) and workflow model (REQ-W01-02/03)

Status: **proposal; no delta adopted.** All deltas below are candidates for owner decision (OWNER_DECISIONS.md).

## 1. What exists (verified at `3a6f727`)

| Mechanism | Where | What it does | What it does **not** do |
|---|---|---|---|
| `content_stage` machine | `contracts/v1/policy/state-machines.v1.json#machines.content_stage` (digest `a1fa5d3e…`, P03-D-27) | 12 stages, 36 edges, each with an `on` event: `user`, `user_restore`, `approval_granted`, `approval_revoked_or_edited`, `publication_scheduled`, `publication_cancelled`, `server_publication` | no prerequisites; no executable evaluator anywhere |
| Stage value check | `src/storage/bb_stg_entity.c` `bb_stg_stage_valid` (l.81), `bb_stg_validate_data` (l.120–145) | rejects a stage outside the enum; keeps an unknown (future) stage read-only | **does not check the edge**: `bbf_entity_update(content_item, …{"stage":"published"})` from `draft` is accepted today |
| Phase 02 path | `bbf_content_update` (`include/bbf/bbf_storage.h` l.54) → `bb_stg_content.c` l.110 | writes `status`, mirrors to `stage` when valid | no edge check either |
| Server write path | `server/blueberry_server/domain.py` `apply_op` (sync push **and** proposal apply) | scope, base rev/sha, immutable fields, merge proposal | no edge check: a pushed op or an applied Agent proposal can set any valid stage |
| Never-merged `/stage` | `merge.v1.json#never_merged.content_item` | concurrent stage changes become a user conflict | — |
| Exact approvals | `bbf_approval_grant_ref` / `bbf_approval_check_ref` (OD-4, `bbf_storage_sync.h`) | approval bound to `{rev, sha256}` of the current head; stale when the head moves | approvals are a local table (no outbox op); grant does not change `stage` |
| UI | `src/ui/bb_content.c` `bb_stage_of/bb_stage_column`; W01 B14 UNAVAILABLE | displays stages; no transition offered | — |

Consequence: today the only thing preventing an invalid transition is that the UI does not offer one. Any caller of the
public storage API, any sync push and any applied Agent proposal can write an arbitrary valid stage. That is the
"direct state change masquerading as a transition" the task asks to close.

## 2. Design principle — one table, one evaluator, three enforcement points

No second workflow engine. The **only** source of edges stays `state-machines.v1.json#content_stage`. A small pure
evaluator (C, in storage; Python twin in the server, both generated from / tested against the same policy file and the
same fixture vectors) answers:

```
evaluate(from_stage, to_stage, event, facts) -> {allowed, reasons[]}
```

and is called at exactly three points:

1. **Native write path** (storage): every content_item write that changes `/stage` goes through it. Plain
   `bbf_entity_update` / `bbf_content_update` are refused when they change `/stage` (they keep working for every other
   field) — see delta D-01.
2. **Server `apply_op`** (sync push and proposal apply): rejects a stage change that is not an edge for an event the
   *client* may cause (`user`, `user_restore`, `approval_granted` with a matching approval op, `approval_revoked_or_edited`).
   `publication_*` / `server_publication` are server-internal and never accepted from a client or a proposal. Delta S-01.
3. **Read-only check** for UI and Agent: `bbf_content_stage_check_json` returns the same verdict with reasons, so PLAN-01
   can show "invalid drop target with reason" without writing.

### 2.1 Facts (prerequisites) — V1 set

Facts are computed by storage **inside the same transaction** as the write, from local entities of the same scope only:

| Fact id | Computed from | Used by edge (V1) | Hard / soft |
|---|---|---|---|
| `head_ref` | entity_head rev+sha256 of C | all (must equal caller's base) | hard |
| `tombstoned` | entity_head.deleted_ms | all | hard (refuse) |
| `unknown_stage` | current stage not in enum (reader-profile value) | all | hard (no transitions, compat fallback) |
| `open_conflict` | unresolved `conflict` row for C | all | hard (`conflict_unresolved`) |
| `script_present` | live `document{doc_kind:"script", content_id:C}` with non-empty body | scripting → pre_production | hard in V1? → **OD-CD-03** (default: soft warning until Director Phase 05 lands; "approved script" needs document approvals, later) |
| `checklist_complete(gate)` | live checklist document(s) of C for that gate, all `required` items `done` (D-04) | any edge whose gate has a checklist; none exist ⇒ satisfied | hard (BB-WORK-006) |
| `approval_current` | unrevoked approval whose binding = the revision being produced (see §3.2) | review → approved | hard; only via `bbf_content_approve` |
| `publication_active` | PublicationRef state ∉ {draft, cancelled, failed, published} (when Phase 07 exists) | edits/demotion from scheduled | hard |

Prerequisites never read another brand, another workspace, remote-only data or a provider. A missing module (Director
not installed) is not a prerequisite failure: an unmet `script_present` is reported as such, the module absence is
reported separately by the router (OV-07).

### 2.2 Refusal reasons (closed list, stable codes, i18n keys `cnt.reason.<code>`)

`stale_revision` · `not_an_edge` · `event_not_client` (server-only event) · `unknown_stage` · `tombstoned` ·
`conflict_unresolved` · `prerequisite_missing:<fact>` · `approval_required` · `approval_stale` ·
`approved_content_protected` · `publication_active` · `forbidden` (effective permission) · `permission_unknown` ·
`read_only_workspace`. Each reason may carry `{"ref": RevisionRef}` of the blocking entity (e.g. the checklist).

## 3. Proposed native interface (delta D-01..D-03, `include/bbf/bbf_storage_sync.h`, additive, next coordinated native minor after 1.5.0)

```c
/* REQ-W01-01. Read-only verdict for moving content C from its CURRENT head to to_stage.
 * base: the head the caller displayed (rev AND sha256 required). Never writes.
 * Returns owned JSON:
 * {"allowed":bool,"from":"<stage>","to":"<stage>","event":"user"|"user_restore"|"approval_granted"|...,
 *  "via":"stage_set"|"approve"|"server_only"|null,
 *  "head":{"rev":N,"sha256":"…"},"reasons":[{"code":"…","detail":"…","ref":{RevisionRef}|null}]}
 * BBF_E_NOT_FOUND / BBF_E_FORBIDDEN as bbf_entity_get_json (scope). A stale base is a verdict
 * (allowed:false, stale_revision), not an error, so the UI can show it. */
BBF_API char *bbf_content_stage_check_json(bbf_store *s, const bbf_scope *sc, const char *content_id,
                                           const bbf_rev_ref *base, const char *to_stage, bbf_error *err);

/* The only native path that changes content_item /stage for event user | user_restore.
 * One transaction: re-evaluate (same evaluator, same facts) -> new content_item revision (data = stored document
 * verbatim with /stage replaced; unknown members kept) -> outbox op (linked) -> history row (op "update",
 * changed_fields ["/stage"]). Refusal: BBF_E_CONFLICT (stale_revision), BBF_E_STATE (any other reason), with
 * err->message = the first reason code; nothing written. */
BBF_API int bbf_content_stage_set(bbf_store *s, const bbf_scope *sc, const char *content_id, const bbf_rev_ref *base,
                                  const char *to_stage, bbf_rev_ref *out, char out_op_id[37], bbf_error *err);

/* review -> approved (event approval_granted). One transaction: check head == displayed (rev+sha256) and
 * stage == review and facts; write revision R' = displayed data with /stage "approved"; grant an approval bound to
 * R' exactly (same binding rules as bbf_approval_grant_ref); record displayed ref as provenance.
 * out_ref = R', out_approval_id. A later edit of C makes the approval stale exactly as today. */
BBF_API int bbf_content_approve(bbf_store *s, const bbf_scope *sc, const char *content_id, const bbf_rev_ref *displayed,
                                const char *approver, bbf_rev_ref *out_ref, char out_approval_id[37],
                                char out_op_id[37], bbf_error *err);
```

### 3.1 Why `bbf_content_approve` is needed (finding F-CD-01)

`bbf_approval_grant_ref` binds to the head R. If the UI then writes `stage=approved`, that write produces R+1 and the
approval is immediately stale (`check_ref` → `BBF_E_CONFLICT`). Today there is therefore no consistent way to reach
`approved`. The composite operation binds the approval to the revision that carries `stage=approved`; the user still
approves exactly the content they saw (R' differs from R only in `/stage`, recorded as provenance).

### 3.2 Behaviour change of existing writers (D-02 — needs owner approval, compatibility below)

- `bbf_entity_update("content_item", …)` and `bbf_content_update` refuse a `/stage` change with `BBF_E_STATE`
  ("use bbf_content_stage_set"). Writes that keep `/stage` unchanged are unaffected.
- `bbf_entity_create("content_item")` accepts only initial stages (`draft`; plus `planned` for plan instantiation —
  OD-CD-02, since `content_stage.initial` is only `["draft"]` today).
- `bbf_conflict_resolve` keep-local / keep-remote on `/stage` is allowed (it chooses between two already-valid
  revisions; it is not a transition). A *merged* resolution that invents a third stage is evaluated like stage_set.
- Remote revisions applied by pull are not re-evaluated (the server is authoritative for what it accepted).

### 3.3 Edits of approved / scheduled items (edge `approved → review on approval_revoked_or_edited`)

- Any write to C (other than through `bbf_content_approve`) while C is `approved` writes `/stage = "review"` **in the same
  revision** and reports it (`out` + reason `demoted_by_edit` in history). Without this, `stage=approved` would sit on a
  head that no approval covers. OD-CD-04 decides whether writes to C's **children** (brief/document/asset) also demote
  (recommended: yes for documents and assets bound to the export; brief: warning only).
- `bbf_approval_revoke` on the approval of an `approved` head demotes in the same transaction.
- While C is `scheduled`, writes are refused with `publication_active` (cancel first; Phase 07).

### 3.4 Agent proposals

A proposal op that changes `/stage` is evaluated at **apply** time by the server evaluator; at **display** time PLAN-03
/ OV-04 call `bbf_content_stage_check_json` per op to mark refusals before the user decides. Proposals can never use
`approval_granted`: approving is a human decision (OV-04) and the Agent cannot hold `approve` (BB-AGT-008). Ops that
modify an `approved`/`scheduled` item are flagged `approved_content_protected` (BB-PLAN-002 "approved content remains
unchanged unless selected"); the user may still select them, which demotes per §3.3.

### 3.5 Offline and sync semantics

- `user` / `user_restore` / `approval_granted` (local approval, OD-4) / demotion are evaluated and committed offline;
  the op is queued in the outbox with base rev/sha as today.
- Server-only events are never produced locally (`event_not_client`).
- The server re-evaluates the edge on push (S-01). A refusal returns `rejected` → outbox `failed` → visible on the card
  ("sync rejected: not_an_edge"); never retried automatically.
- Concurrent stage change on two devices: `/stage` is never-merged → conflict → OV-04 (unchanged).
- Facts are local; a fact that differs on the server (e.g. checklist completed on another device) produces at worst a
  server refusal, never a silent acceptance.

### 3.6 Reused, not added

Existing pieces reused: the policy file; `bb_stg_validate_data` (call site); `bb_stg_wbegin/wend` transactions;
outbox op creation of `bb_entity_update`; OD-4 binding triggers (`approval_binding`); W01 reason display; server
`apply_op`/`OpOutcome`. New: one evaluator function (~150 lines C, ~80 Python), three entry points, shared fixture
`contracts/v1/fixtures/state/content_stage_vectors.json` (proposed) so C and Python are proven identical.

## 4. REQ-W01-02/03 — workflow model

### 4.1 V1 essential vs later

| Need | Requirement | V1 essential? | Model (reuse first) | Delta |
|---|---|---|---|---|
| Stage labels per brand | BB-WORK-003 (P1) | **V1** (presentation only) | `brand_profile.extensions.workflow` (`extensions` exists: "Phase 03+ additive sections; readers ignore unknown keys", ≤32 props) | D-05 schema of the section (no domain.v1 change) |
| Optional stages | BB-WORK-003 | **V1, restricted** | same section: `hidden_stages` ⊆ {`planned`, `post_production`} — the only stages the canonical machine can already bypass (`draft→scripting`, `editing→review`) | none; hiding `pre_production` needs a machine edge `scripting→filming` → **OD-CD-05** (recommend: not in V1) |
| Board column / rank | PLAN-01 B3 | V1 | existing `content_item.board{column,rank}` (independent field, merge-safe) | none |
| Checklists | BB-WORK-006 (P1) | **V1** (gate input) | `document{doc_kind:"checklist", schema:"blueberry.checklist.v1"}` per C; items `{id, label, required, done, gate:"<from>→<to>"|null, done_at, done_by}` | D-04: add `checklist` to `DocumentKind` (extensible enum ⇒ old readers: opaque read-only) + native schema file |
| Task dependencies (dates) | BB-PLAN-009 | V1 | existing `calendar_entry.depends_on[]` | none |
| Content dependencies / series | BB-PLAN-010 (P1) | **V1 read + flag**, editing later | existing `content_item.series_id` (uuid, independent field). Series **entity** not needed for V1: a series is the set of items sharing `series_id`; its name lives in `brand_profile.extensions.series[{id,name}]` | D-05 (same extensions section) |
| "Upstream changed → dependent needs review" | BB-PLAN-010 | V1 (derived, not stored) | computed: dependent's last-seen upstream ref vs upstream head; stored as `content_item` tag? **no** — derived at read from `calendar_entry.depends_on` + history | none (read model in UI) |
| Pillar reference | BB-PLAN-004 | V1 | existing `content_item.pillar_id` → `brand_profile.pillars[].id` | none |
| Assignment | BB-ACC-006 (P1) | **later** (needs members, BB-ACC-004) | reserved: `content_item.assignee_account_id` | not proposed now |
| Production dates | BB-PLAN-009 | V1 | `calendar_entry{kind: filming|editing|approval, all_day, start_date}` | none |
| Publication date | BB-PLAN-009 / BB-PUB-013 | V1 intent; status Phase 07 | `calendar_entry{kind:"publication", start:ScheduledTime}`; the actual schedule is `PublicationRef.scheduled` (server) | none |
| Due-date filter | PLAN-01 B13 | V1 | derived: earliest open calendar_entry of C | none |

### 4.2 `brand_profile.extensions.workflow` (D-05, proposed shape; presentation only)

```json
{"workflow": {"v": 1,
  "labels": {"draft": {"fa": "…", "en": "Idea"}, "review": {"en": "Client review"}},
  "hidden_stages": ["post_production"],
  "columns": [{"id":"ideas","stages":["draft","planned"]}, …]},
 "series": [{"id":"<uuid>","name":"…"}]}
```

Rules: labels never rename the canonical token; hidden stages remain valid data (an item already in a hidden stage is
shown in its own column, like W01's unknown-stage column); `columns` may only group canonical stages; the evaluator
ignores this section entirely (presentation cannot weaken a gate). Edits are brand_profile revisions
(`/extensions` is **not** in `independent_fields` → concurrent edits conflict; acceptable for a settings section, or
add `/extensions` to independent fields — OD-CD-06).

### 4.3 No custom states

The design adds **no stage**. Custom labels map onto canonical tokens; optional = hidden presentation; prerequisites =
facts, not states. `ContentStage` stays as frozen.
