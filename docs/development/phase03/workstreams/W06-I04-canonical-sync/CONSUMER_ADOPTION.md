# BB-SYNC-I01 — Consumer adoption of the canonical emission boundary

Status: **private storage interface, frozen for adoption at the integration checkpoint named in
[SYNC_I01_RECORD.md](SYNC_I01_RECORD.md) §1.** Not a public header, not a contract change, not admitted. Publishing (#120)
and Analytics (#123) adopt it on their own branches; #119 merges neither product branch.

## 1. The interface (storage-private, `src/storage/bb_stg_emit.h`)

| Element | Meaning |
|---|---|
| `bb_emit_class {name, owner, kind, schema_id, marker_prefix, dependency_refusal}` | A local-only class (`dependency_refusal`: the reason token leading a link refusal for a reference to it; NULL = `local_dependency`). Schema classification: any stored revision of `(kind, id)` has `data.schema == schema_id` (or the data about to be written does). Ownership classification: the storage-managed setting `marker_prefix || id` exists. Exactly one of the two is set. |
| `BB_STG_EMIT_CLASSES[]` (`src/storage/bb_stg_emit_classes.c`) | The **only** place a consumer registers anything. Empty on #119. |
| `bb_emit_gate {name, kind, since, members[], refusal}` / `BB_STG_EMIT_GATES[]` | Version-gated members. #119 registers `plan.s_w06_1` (`horizon_kind`, `publishing_days`, `item_format`, `blocked_dates`, since 1.2.0, refusal `plan_schema_unsupported`). |
| `bb_stg_emit_local_only(s, kind, id, data_json, &cls)` | Classification test (stored history, marker, or the candidate data). Use it in a consumer's own write policy. |
| `BB_STG_EMIT_REF_TREE(D,T)` / `BB_STG_EMIT_REF_COND(D,T)` | The structural reference definition (byte-identical to PUB-INT01 `BB_STG_REF_TREE` / `BB_STG_REF_COND`). |
| `bb_stg_emit_held_json(s, sc)` / `bb_stg_emit_summary_json(s)` | Diagnostics: held ops with `reason` (`local_only`, `version_gated`, `dependency`) and `blocker`; counts + capability. Replaces `bb_stg_local_only_json`'s `held_ops`. |
| `bb_sync_capability_record / _invalidate / _check / _json` | Capability evidence bound to origin, account, tenant and the recording handle's session. Only the composition root records it. |

Enforcement already in place for every class row (no consumer code needed):

| Point | Behaviour for a local-only entity |
|---|---|
| link (`bb_sync_link`) | Never queued. Link refused `<dependency_refusal>: ... (local_dependency, class <name>)` (`BBF_E_STATE`, nothing updated or queued) while a never-acknowledged synchronisable entity structurally references one. |
| enqueue (`bb_stg_enqueue_rev`, `bbf_outbox_enqueue`) | Refused `local_only: ...` (`BBF_E_UNSUPPORTED`); the whole write rolls back. |
| claim / push (`bbf_outbox_claim`, `bb_sync_push_begin`) | An op queued by an older build is **held** (`local_only`): pending, durable, counted, never sent. Any later op that structurally references it, and any later op of the same entity, is held (`dependency`), transitively. |

## 2. Publishing #120 (head `bb431339`) — exact delta on adoption

Register (`src/storage/bb_stg_emit_classes.c`, replace the empty sentinel):

```c
const bb_emit_class BB_STG_EMIT_CLASSES[] = {
    { "publication_draft", "PH07-PUB", "document", "blueberry.publication_draft.v1", NULL, "publication_local_dependency" },
    { "publication_asset", "PH07-PUB", "asset", NULL, "pubown/asset/", "publication_local_dependency" },
};
const size_t BB_STG_EMIT_NCLASSES = sizeof BB_STG_EMIT_CLASSES / sizeof BB_STG_EMIT_CLASSES[0];
```

Delete (the boundary does it):

- `bb_stg_sync.c` `bb_sync_link`: the `bb_stg_local_dependency_check` call and the `AND NOT BB_STG_LOCAL_ONLY_SQL(...)` term of the queue query.
- `bb_stg_sync.c` `CLAIM_SYNC_SQL`: the `AND NOT BB_STG_LOCAL_ONLY_SQL("o.entity", ...)` term.
- `bb_stg_outbox.c` `bbf_outbox_claim`: the `%s` local-only term and the `char sql[2400]` growth.
- `bb_stg_setting_reserved` keeps `pubown/` beside BB-SYNC-I01's `syncap/` and the I03 key (union).
- `bb_stg_policy.h`: `BB_STG_LOCAL_ONLY_SQL`, `BB_STG_REF_TREE`, `BB_STG_REF_COND` (use `BB_STG_EMIT_REF_*`), `bb_stg_local_dependency_check`.

Keep (product policy, not emission): `pub_boundary` in `bb_stg_policy_write` — schema immutability (`publication_schema_immutable`, which keeps the classification stable), one draft per content item, the content-item scope checks, the asset binding, and the linked-write refusal `publication_local_only` / `publication_local_dependency` (it refuses earlier and with the product's own reason; the boundary is the fail-closed backstop). Re-implement `bb_stg_local_only` as `bb_stg_emit_local_only(s, kind, id, data_json, NULL)`.

Test changes: PB-B1 01–06 unchanged in outcome; the held pre-I02 op is read from `bb_stg_emit_held_json` (`reason":"local_only"`) instead of `held_ops`.

## 3. Analytics #123 (exec `cb8bfb7c`) — exact delta on adoption (closes AN-D1)

Register:

```c
    { "performance_record", "PH08-ANL", "document", "blueberry.performance_record.v1", NULL, NULL },
    { "analytics_findings", "PH08-ANL", "document", "blueberry.analytics_findings.v1", NULL, NULL },
```

Delete: every `bb_stg_anl_emission_check(s, "link" | "resume" | "push", err)` call (`bb_sync_link`, `bb_sync_resume`, `bb_sync_push_begin`, `bbf_outbox_claim`) and `BB_STG_ANL_LOCAL_ONLY_SQL` from claim/link queries. Keep `bb_stg_anl_policy_write` (record content rules; schema immutability).

Behaviour change of AS-01/AS-04 (as EMISSION_ADOPTION.md anticipated): link **succeeds** and never queues a record (AN-D1 closed: records written while unlinked are not queued by `bb_sync_link`); a pre-existing op is **held**, not refused; resume is no longer refused (nothing classified is ever sent). AS-02, AS-05..AS-09 unchanged.

## 4. Rules for every consumer

1. One row per class; never filter link, enqueue, claim or push yourself.
2. A class's schema must be immutable at write (otherwise an entity could leave the class and its history would be pushed).
3. Never call `bb_sync_capability_record`; only the composition root does, from a real `GET /capabilities` answer.
4. A new member with `x-since` is a `bb_emit_gate` row in the same transition that adds it to `domain.v1`.
5. Held ops are never rewritten, failed or deleted by the boundary; a consumer that wants to discard one does so explicitly and visibly.
