# PH03-W02-D — Effective permissions and offline authorization (REQ-W01-05)

Status: **proposal; deltas P-01/P-02 not adopted.** No team-management product is proposed.

## 1. Reconciling "Contributor" with the role policy

| Source | Wording |
|---|---|
| Screen specs (PLAN-04, BRAND-01, SOC-03), prototype `02-access-brand.mjs` l.306 | "Read-only for Contributor", "Contributor: schedule disabled until approved", role select showing "Contributor / مشارکت‌کننده" |
| BB-ACC-005 (V1/P0) | "Contributor cannot publish when approval is required; reviewer action is audited." |
| `contracts/v1/policy/roles.v1.json` 1.0.0 | roles `owner, admin, editor, reviewer, viewer`; no `contributor` |
| `domain.v1.json#Role` | "V1 personal tenants have exactly one owner; team roles are contract-ready, enabled with BB-ACC-004" |
| BB-ACC-004 (V1/P1) | team invitations and roles — not enabled in Phase 03 |

The two "Contributor" statements disagree with each other (PLAN-04 says read-only; SOC-03 says can work but not
schedule before approval). Mapping that fits the contract without a new role (**OD-PO-01**, recommended):

- **Contributor = UI label of `editor`** (read, write, delete, agent_use, export; no approve, no publish). This matches
  BB-ACC-005 and SOC-03. PLAN-04's "read-only for Contributor" then applies only to approval-gated controls
  (Approve, Share for review decision, Schedule), not to the whole page.
- **Read-only** state is shown for `viewer` and for `reviewer` on content data (reviewer: read + approve only).
- No `contributor` token is added to `roles.v1.json`.

## 2. Workspace kinds and their authority

| Kind | Detection (existing) | Basis | Effective actions | Offline |
|---|---|---|---|---|
| **Unlinked local workspace** | `bbf_sync_state_json` → not linked; `workspace_ops.list_json` `kind:"local"` | device owner | all *local* actions of `owner` (read, write, delete, approve (local provenance, OD-4), export, manage_brand); never `publish`/`link_workspace` without sign-in | unchanged (no server) |
| **Linked personal owner** | linked, `Tenant.kind = personal`, `role = owner` from `GET /me` at link time | cached membership | all `owner` actions; server-only effects still need the server | cached role valid offline; server re-checks on push (authoritative) |
| **Linked shared (team) workspace** | linked, `Tenant.kind = team` | cached membership role | per `roles.v1.json` | cached role, **conservative**: writes queue, approvals/publish need online confirmation (P-02) |
| **Unknown / stale** | linked but no cached membership, or `status_json.workspace.other_account = true`, or cache older than `permission_cache_max_age` (proposed limit) without successful refresh, or account state `EXPIRED`/`ERROR` | none | `read` only (`permission_unknown`); local data stays visible and exportable (export never blocked: SPEC §7) | read-only until refresh |

Team workspaces are **contract-admitted but not enabled** (BB-ACC-004). The mechanism below only *consumes* a role the
server already returns; it adds no invitation, member list or role editing (BRAND-04 stays NOT_IMPLEMENTED).

## 3. Proposed mechanism — one authority object, enforced in storage

UI greying is presentation; enforcement must be at the operation. The smallest safe mechanism:

### 3.1 Composition root computes, storage enforces (delta P-01, `bbf_storage_sync.h`, additive)

```c
/* REQ-W01-05. Actions bitmask in roles.v1.json "actions" order (bit i = actions[i]). */
typedef struct bbf_authority {
    uint32_t abi, size;            /* abi = 1 */
    uint64_t actions;              /* effective actions for this store's open scope */
    int32_t  basis;                /* 0 local_owner, 1 linked_cached, 2 linked_live, 3 unknown */
    char     account_id[37];       /* "" for local_owner */
    int64_t  as_of_ms;             /* when the role was last confirmed by the server (0: never) */
} bbf_authority;

/* Set by the composition root right after open and after every account/link/role change. Every brand-data write
 * API (entity create/update/delete, autosave commit, stage_set, approve, approval grant/revoke, conflict_resolve,
 * asset ops) checks the needed action and fails BBF_E_FORBIDDEN (err message "forbidden:<action>") before any write.
 * Reads need "read". Until set: unlinked store = local_owner (today's behaviour); linked store = unknown (read-only)
 * -> fail closed (OD-PO-02). */
BBF_API int bbf_store_set_authority(bbf_store *s, const bbf_authority *a, bbf_error *err);
BBF_API int bbf_store_get_authority(bbf_store *s, bbf_authority *out, bbf_error *err);
```

Action needed per operation: write → `write`; delete/archive → `write` (archive is a stage) / `delete` (tombstone);
approve/revoke and `bbf_content_approve` → `approve`; export → `export`; stage_set → `write`, except
`approved→*` demotion by revoke → `approve`.

### 3.2 UI view (delta P-02, `bbf_ui_account_ops`, size-gated member after `status_json`)

```c
/* {"basis":"local_owner"|"linked_cached"|"linked_live"|"unknown","role":"owner"|"admin"|"editor"|"reviewer"|"viewer"|null,
 *  "actions":["read",...],"as_of":null|"<RFC3339>","workspace_id","brand_id","account_id"|null,"reason":null|"<code>"}
 * Same values the root passed to bbf_store_set_authority for the OPEN store; never synthesised by the UI. */
char *(*permissions_json)(void *user, bbf_error *err);
```

PLAN-01/04 read it once per context `generation` (W01 already re-reads on generation change) to disable controls and to
show `cnt.reason.forbidden` / `permission_unknown`. The storage check remains authoritative even if the UI is wrong.

### 3.3 Where the role comes from

`GET /me` already returns tenants with `role` (`domain.v1.json#Tenant`) and memberships (`Membership.brand_ids`). The root
caches `{account_id, tenant_id, role, brand_ids, as_of}` in `workspace_setting` (key `authority/v1`, same table the M1
ledger uses; no migration) on link, sign-in and each successful sync round. Brand restriction: a brand not in
`brand_ids` is not opened (server answers 404 for it anyway).

## 4. Offline authorization

- Local owner: unaffected by network.
- Linked owner: cached role used offline; queued ops carry the account id already bound by `bbf_sync_link`; the server
  re-authorizes every op (`authz.check`, 403 → outbox `failed`, shown). Nothing is retried automatically.
- Team roles offline (when enabled): `write` allowed from cache (rejection is visible and recoverable); `approve` and
  `publish` require `basis = linked_live` (confirmed in the current session) because their effect is a decision others
  rely on (OD-PO-03).
- Agent: `agent_use` needs online anyway; local actions are additionally bound to account + device (M1).

## 5. Account and workspace switching

| Event | Effect |
|---|---|
| Workspace or brand switch (`workspace_ops.open`) | root sets a new authority for the new store before publishing the context; `generation++`; W01 drops scoped router history (`bb_router_drop_scoped`) |
| Sign-out (`keep_local_data = 1`) | linked store authority → `unknown` (read-only) until sign-in of the **same** account (`bbf_sync_account_check`) |
| Sign-in as another account | OD-8 already closes the previous account's online workspace; for the other account's local copy `other_account = true` → `unknown`; never writes on behalf of the wrong account |
| Role change on server | discovered on next `/me` or 403; authority updated; pending ops that fail are shown |
| Unlink | store returns to `local_owner` only if the server link state is `unlinked` and the user confirms (OD-PO-04) |

## 6. What this does not do

No member management, no invitations, no assignment UI, no per-object ACLs, no new role, no server change.
