> **Superseded by PH08-ANL-INT01** (`74a13470`): adopted from the canonical boundary of PR #119 checkpoint `d57530f8`; the actual delta is `docs/development/phase08/anl-int01/ADOPTION_DELTA.md`. This file describes the anticipated adoption only.

# PH08-ANL-I02 — Analytics classification and adoption of the shared emission filter

## Position

ADMISSION04 records one storage emission filter, owned by storage, with two reasons: `version_gated` and `local_only`. The `local_only` reason is reserved for #120 (Publishing) and #123 (Analytics). That filter is **not** on the promoted baseline `3c5b00ea`, and this slice does not build a second one.

This slice does two things:

1. It prepares the **module-specific classification** in `src/storage/bb_stg_anl.{h,c}` (storage-private; no `include/bbf` change and no new DocumentKind):
   - `BB_STG_ANL_LOCAL_ONLY_SQL(K, I)` is the classification predicate. It is true when any stored revision of a `document` carries `data.schema` equal to `blueberry.performance_record.v1` or `blueberry.analytics_findings.v1`.
   - `bb_stg_anl_local_only()` is the same test in C. It also covers data that is about to be written.
   - The classification is stable because schema immutability is enforced at write.
2. It enforces the classification **fail-closed** at the canonical storage emission points through one checkpoint, `bb_stg_anl_emission_check()`. None of these points filters the outbox or rewrites a claim, push or link query:

| Point | Where | Behaviour while the shared filter is absent |
|---|---|---|
| write | `bb_stg_policy_write` → `bb_stg_anl_policy_write` | A classified write is refused (`local_only`, `BBF_E_UNSUPPORTED`) unless `link_state == 'local'`. Nothing is written and no op is queued. |
| link | `bb_sync_link` (inside its transaction, before queueing) | Refused (`local_only`, `BBF_E_STATE`) while a live classified document exists. The workspace stays local and nothing is queued. |
| reconnect | `bb_sync_resume` | Refused while a non-succeeded op of a classified document exists. |
| push generation | `bb_sync_push_begin`, `bbf_outbox_claim` | Refused (nothing claimed) while such an op exists. The op is kept, visible and never discarded. |

All checks run in SQL over stored state, so they hold across restart, logout/login and every store handle (AS-01..AS-04).

## Consumption: the exact delta once the storage filter lands

The storage filter is expected to read like `BB_STG_EMIT_LOCAL_ONLY_SQL(K, I, W)` (PUB-INT01's `BB_STG_LOCAL_ONLY_SQL`, generalised). Analytics registers its predicate as one more disjunct and drops its own link/resume/push refusals:

```c
/* bb_stg_policy.h (storage-owned emission filter) */
#define BB_STG_LOCAL_ONLY_SQL(K, I, W) \
    "(" BB_STG_PUB_LOCAL_ONLY_SQL(K, I, W) " OR " BB_STG_ANL_LOCAL_ONLY_SQL(K, I) ")"

/* bb_stg_sync.c bb_sync_link: delete   if (!rc) rc = bb_stg_anl_emission_check(s, "link", err);
 *                 bb_sync_resume: delete the bb_stg_anl_emission_check(s, "resume", err) line
 *                 bb_sync_push_begin: delete the bb_stg_anl_emission_check(s, "push", err) line
 * bb_stg_outbox.c bbf_outbox_claim: delete the bb_stg_anl_emission_check(s, "push", err) line
 * (the filter then never queues, claims or pushes a classified op, and holds pre-existing ones) */
```

The write policy (`bb_stg_anl_policy_write`) stays as it is: the filter decides emission, and the policy decides what a record may contain. `test_storage_anl` AS-01/AS-04 change from "link/push refused" to "link succeeds, record never queued, held op never claimed". AS-02 and AS-05..AS-09 are unchanged.

## What this does not do

- It does not admit ANL-CR-01/02.
- It adds no DocumentKind and changes nothing in `contracts/v1/**`, `include/bbf/**` or `BBF_CONTRACT_VERSION`.
- It adds no migration and no upload path.
- It never drops, rewrites or "fixes" a held op.
