# BB-SYNC-I01 — Consumer adoption of the canonical emission boundary

Status: **private storage interface, frozen for adoption at the corrected integration checkpoint `44df926b630b9ad04a6e5afcebf2adc280bc746b`
([SYNC_I01_RECORD.md](SYNC_I01_RECORD.md) §8, BB-SYNC-I02; supersedes `d57530f8` as the consumer checkpoint, additively).** Not a public header, not a contract change, not admitted. Publishing (#120)
and Analytics (#123) adopt it on their own branches; #119 merges neither product branch.

## 1. The interface (storage-private, `src/storage/bb_stg_emit.h`)

| Element | Meaning |
|---|---|
| `bb_emit_class {name, owner, kind, schema_id, marker_prefix, dependency_refusal, hold_cond}` | A class row. Exactly one of `schema_id`, `marker_prefix`, `hold_cond` is set. `dependency_refusal`: the reason token leading a link refusal caused by this class (NULL = `local_dependency`). |
| — schema class (`schema_id`) | **local-only**: any stored revision of `(kind, id)` has `data.schema == schema_id` (or the data about to be written does). |
| — marker class (`marker_prefix`) | **local-only**: the storage-managed setting `marker_prefix || id` exists (explicit local ownership). |
| — held-pending class (`hold_cond`, BB-SYNC-I02, appended) | **not local-only**: an SQL boolean over the `entity_head` row aliased `h` (`h.kind`, `h.id`, `h.workspace_id`). A matching entity that no local-only class claims is **ownership-unresolved**: writes are enqueued normally, its ops are held `ownership_unresolved`, link is refused while a live never-acknowledged one exists. |
| `BB_STG_EMIT_CLASSES[]` (`src/storage/bb_stg_emit_classes.c`) | The **only** place a consumer registers anything. Empty on #119. |
| `bb_emit_gate {name, kind, since, members[], refusal}` / `BB_STG_EMIT_GATES[]` | Version-gated members. #119 registers `plan.s_w06_1` (`horizon_kind`, `publishing_days`, `item_format`, `blocked_dates`, since 1.2.0, refusal `plan_schema_unsupported`). |
| `bb_stg_emit_local_only(s, kind, id, data_json, &cls)` | Classification test (stored history, marker, or the candidate data). Never true for a held-pending class. Use it in a consumer's own write policy. |
| `BB_STG_EMIT_REF_TREE(D,T)` / `BB_STG_EMIT_REF_COND(D,T)` | The structural reference definition (byte-identical to PUB-INT01 `BB_STG_REF_TREE` / `BB_STG_REF_COND`). |
| `bb_stg_emit_held_json(s, sc)` / `bb_stg_emit_summary_json(s)` | Diagnostics: held ops with `reason` (`local_only`, `version_gated`, `dependency`, `ownership_unresolved`) and `blocker`; counts (also `ownership_unresolved`, `local_only_entities`, `ownership_unresolved_entities`) + capability. Replaces `bb_stg_local_only_json`'s `held_ops`. |
| `bb_sync_capability_record / _invalidate / _check / _json` | Capability evidence bound to origin, account, tenant and the recording handle's session. Only the composition root records it. |

**Initialisers (strict compilers).** `hold_cond` is the last member. A row written with the six earlier fields (the
`d57530f8` shape, e.g. Analytics #123's adopted rows) leaves it NULL by C zero-initialisation and keeps its exact
meaning; `src/storage/CMakeLists.txt` compiles `bb_stg_emit_classes.c` alone with `-Wno-missing-field-initializers`, so
those rows build under `-Wall -Wextra -Werror` (gcc, clang) and MSVC `/W4 /WX` (no such warning). New rows spell all
seven fields. Verified: #123's `bb_stg_emit_classes.c` @ `74a13470` built unchanged against this checkpoint with
`-Werror`; `test_storage_emit` 65/0, `test_storage_emit_hold` 108/0, `test_storage_emit_conc` 51/0.

### 1.1 Three ownership states (one entity, one state at a time)

| State | How storage knows | Local write | Link | Queued ops |
|---|---|---|---|---|
| **Unresolved** | a `hold_cond` class matches, no local-only class does | accepted and **enqueued** (never refused by the boundary) | refused `<dependency_refusal>: <kind> <id> (ownership_unresolved, class <name>)`, `BBF_E_STATE`, nothing updated or queued, while the entity is live and never acknowledged (a deleted one never blocks and is not queued) | **held** `ownership_unresolved`, durable, byte-identical, counted |
| **Explicit local** (Keep on this device) | a local-only class matches (marker / schema) — **wins over unresolved** | refused `local_only` (`BBF_E_UNSUPPORTED`), nothing written | succeeds; the entity is never queued | **held** `local_only` |
| **Allowed** (Allow it to sync) | `hold_cond` no longer matches (e.g. a resolution record) and no local-only class matches | ordinary | ordinary (queued) | released **unchanged, in original `seq` order** |

In every held state, a later op of the same entity and any op that structurally references the entity are held
`dependency` (transitively), including references to a never-acknowledged unresolved entity that has no open op of its
own. Precedence is the mechanism's: `temp.bb_emit_pend` is filled after `temp.bb_emit_lo` and excludes it.

Enforcement already in place for every class row (no consumer code needed):

| Point | Local-only entity | Unresolved entity |
|---|---|---|
| link (`bb_sync_link`) | Never queued. Link refused `<dependency_refusal>: ... (local_dependency, class <name>)` while a never-acknowledged synchronisable entity structurally references one. | Link refused `<dependency_refusal>: ... (ownership_unresolved, class <name>)` (before any update or queue). |
| enqueue (`bb_stg_enqueue_rev`, `bbf_outbox_enqueue`) | Refused `local_only: ...`; the whole write rolls back. | Accepted (held at claim). |
| claim / push (`bbf_outbox_claim`, `bb_sync_push_begin`) | Held `local_only`. | Held `ownership_unresolved`. |
| either | dependants and later same-entity ops held `dependency`; if the computation cannot run nothing is claimed (`BBF_E_DB`) | same |

## 2. Publishing #120 (INT02 executable `688ee431`, records `720f08e9`) — exact delta on adoption

Supersedes the earlier `bb431339` instructions. Publishing's own `EMISSION_ADOPTION.md` §3 requirements C1–C9 are met by
this checkpoint (C2: the unresolved hold is its own reason `ownership_unresolved`, the option EMISSION_ADOPTION.md
anticipated). The #120 branch is not modified by #119.

1. Forward-integrate this checkpoint (expected conflicts: `bb_stg_sync.c`, `bb_stg_outbox.c`, `bb_stg_policy.h`,
   `bb_stg_emit_classes.c`).
2. Register the three rows (`src/storage/bb_stg_emit_classes.c`, replace the empty sentinel; include `bb_stg_policy.h`
   for the Publishing macros):

```c
const bb_emit_class BB_STG_EMIT_CLASSES[] = {
    { "publication_draft", "PH07-PUB", "document", BB_STG_PUB_DRAFT_SCHEMA, NULL, "publication_local_dependency", NULL },
    { "publication_asset", "PH07-PUB", "asset", NULL, "pubown/asset/", "publication_local_dependency", NULL },
    { "publication_asset_unresolved", "PH07-PUB", "asset", NULL, NULL, "publication_asset_unresolved",
      BB_STG_PUB_UNRESOLVED_SQL("h.kind", "h.id", "h.workspace_id") },
};
const size_t BB_STG_EMIT_NCLASSES = sizeof BB_STG_EMIT_CLASSES / sizeof BB_STG_EMIT_CLASSES[0];
```

   Row 1 = the document half of `BB_STG_LOCAL_ONLY_SQL`, row 2 = its asset half (marker only; a registry row alone never
   makes an asset local-only, INT01), row 3 = `BB_STG_PUB_UNRESOLVED_SQL` unchanged (it already excludes marked and
   resolved assets and acknowledged ones; precedence of row 2 is also enforced by the boundary).
3. Replace `BB_STG_PUB_EMIT_HOLD_SQL` at the three existing emission sites (and delete the macro):

| # | Site @ `688ee431` | Replace | By (already on this checkpoint) |
|---|---|---|---|
| E1 | `bb_stg_sync.c` `bb_sync_link` queue query, `AND NOT BB_STG_PUB_EMIT_HOLD_SQL("entity_head.kind", ...)` | the term | `AND NOT EXISTS (SELECT 1 FROM temp.bb_emit_lo l ...)` (local-only excluded) after `bb_stg_emit_link_check` (unresolved refused before anything is queued) |
| E2 | `bb_stg_sync.c` `CLAIM_SYNC_SQL`, `AND NOT BB_STG_PUB_EMIT_HOLD_SQL("o.entity", ...)` | the term | `BB_STG_EMIT_NOT_HELD("o")` after `bb_stg_emit_prepare` in the same transaction |
| E3 | `bb_stg_outbox.c` `bbf_outbox_claim`, the `%s` term with `BB_STG_PUB_EMIT_HOLD_SQL` | the term and its argument | `BB_STG_EMIT_NOT_HELD("o")` after `bb_stg_emit_prepare` |

   Also delete from `bb_sync_link` the `bb_stg_local_dependency_check` call (the boundary refuses the same references,
   token `publication_local_dependency` from `dependency_refusal`). Check:
   `git grep -n "BB_STG_PUB_EMIT_HOLD_SQL\|LOCAL_ONLY_SQL(\"o\.\|LOCAL_ONLY_SQL(\"entity_head" src/` returns nothing,
   and `BB_STG_PUB_UNRESOLVED_SQL` appears only in the registration, `bb_stg_pub_unresolved_check` and `bb_stg_assets.c`.
4. Keep unchanged (product policy, not emission): the ownership marker and reserved `pubown/` namespace
   (`bb_stg_setting_reserved` keeps `pubown/` beside `syncap/` and the I03 key), the resolution
   `bb_stg_pub_resolve_asset` (Keep on this device → marker `by: user_resolution`; Allow it to sync → `pubown/resolution/<id>`),
   `bb_stg_pub_unresolved_check` (on this checkpoint `bb_stg_emit_link_check` runs first in `bb_sync_link` and refuses
   with the same leading token `publication_asset_unresolved`, so the composer's EN/FA reason mapping is unchanged; the
   Publishing check stays as a second guard after it, or is called before it if the product's own message text is wanted), atomic idempotent `bb_stg_pub_attach`, admitted
   `bbf_asset_register`, `pub_boundary` in `bb_stg_policy_write` (schema immutability, one draft per content item, scope
   and binding checks, linked-write refusals), structural references (`BB_STG_REF_TREE/COND` may become aliases of
   `BB_STG_EMIT_REF_*`; byte-identical), recovery dispositions, duplicate resolution, hashtag units. Re-implement
   `bb_stg_local_only` as `bb_stg_emit_local_only(s, kind, id, data_json, NULL)`.
5. Tests: PB-B1 01–06 and INT02-L unchanged in outcome; held ops are read from `bb_stg_emit_held_json`
   (`"reason":"local_only"` / `"reason":"ownership_unresolved"`). Re-target NC-B1a (E1), NC-B1b (E2) and NC-L2
   (unresolved contribution) to the registration rows. The three-state behaviour of exactly these rows on a real asset is
   already maintained here: `test_storage_emit_hold` HO-1..HO-5 (§1.1; the row-3 predicate is `688ee431`'s
   `BB_STG_PUB_UNRESOLVED_SQL` byte for byte).

## 3. Analytics #123 (exec `cb8bfb7c`; adoption `74a13470` on `d57530f8`) — exact delta on adoption (closes AN-D1)

Unchanged by BB-SYNC-I02. #123's adoption of `d57530f8` stays valid: its two six-field rows build and behave identically
on the corrected checkpoint (§1, Initialisers). Moving to the corrected checkpoint is a fast-forward of the storage
files with no Analytics edit (adding the trailing `NULL` to its rows is optional).

Register:

```c
    { "performance_record", "PH08-ANL", "document", "blueberry.performance_record.v1", NULL, NULL },
    { "analytics_findings", "PH08-ANL", "document", "blueberry.analytics_findings.v1", NULL, NULL },
```

Delete: every `bb_stg_anl_emission_check(s, "link" | "resume" | "push", err)` call (`bb_sync_link`, `bb_sync_resume`, `bb_sync_push_begin`, `bbf_outbox_claim`) and `BB_STG_ANL_LOCAL_ONLY_SQL` from claim/link queries. Keep `bb_stg_anl_policy_write` (record content rules; schema immutability).

Behaviour change of AS-01/AS-04 (as EMISSION_ADOPTION.md anticipated): link **succeeds** and never queues a record (AN-D1 closed: records written while unlinked are not queued by `bb_sync_link`); a pre-existing op is **held**, not refused; resume is no longer refused (nothing classified is ever sent). AS-02, AS-05..AS-09 unchanged.

## 4. Rules for every consumer

1. One row per class; never filter link, enqueue, claim or push yourself. A state the user must decide is a `hold_cond` row, never a local-only row and never a second filter.
2. A class's schema must be immutable at write (otherwise an entity could leave the class and its history would be pushed).
3. Never call `bb_sync_capability_record`; only the composition root does, from a real `GET /capabilities` answer.
4. A new member with `x-since` is a `bb_emit_gate` row in the same transition that adds it to `domain.v1`.
5. Held ops are never rewritten, failed or deleted by the boundary; a consumer that wants to discard one does so explicitly and visibly.
