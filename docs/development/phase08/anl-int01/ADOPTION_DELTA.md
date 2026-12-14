# PH08-ANL-INT01 — Analytics adoption delta of the canonical emission boundary

Consumer checkpoint: **`d57530f8a539dfb3b06c33396330055c790cf7e0`** (PR #119, BB-SYNC-I01 cp2), read at that exact commit:
`docs/development/phase03/workstreams/W06-I04-canonical-sync/CONSUMER_ADOPTION.md` §3, `src/storage/bb_stg_emit.h`,
`src/storage/bb_stg_emit_classes.c`.

Branch history (no force-push): `cecdba66` (I02 records) → **`69ca53ed`** merge of `d57530f8` (parents `cecdba66`, `d57530f8`;
conflict resolutions are unions only) → **`74a13470`** adoption + F08 (the prepared executable).

The exact storage delta is `ADOPTION_DELTA.storage.diff` (`git diff 69ca53e 74a1347 -- src/storage`).

## 1. Registered (the only integration point)

`src/storage/bb_stg_emit_classes.c`, rows exactly as CONSUMER_ADOPTION.md §3 gives them (schema classification, no marker,
default dependency refusal `local_dependency`):

```c
{ "performance_record", "PH08-ANL", "document", "blueberry.performance_record.v1", NULL, NULL },
{ "analytics_findings", "PH08-ANL", "document", "blueberry.analytics_findings.v1", NULL, NULL },
```

`BB_STG_EMIT_NCLASSES` becomes `sizeof/sizeof` (2). Nothing else in `bb_stg_emit*.{h,c}` changed: the canonical interface,
the gates (`plan.s_w06_1`), the held-set computation and the claim/push/link predicates are byte-identical to `d57530f8`.

## 2. Removed

| What | Where |
|---|---|
| `bb_stg_anl_emission_check(s, "link", err)` | `bb_sync_link` (`bb_stg_sync.c`) |
| `bb_stg_anl_emission_check(s, "resume", err)` | `bb_sync_resume` (`bb_stg_sync.c`) |
| `bb_stg_anl_emission_check(s, "push", err)` | `bb_sync_push_begin` (`bb_stg_sync.c`) |
| `bb_stg_anl_emission_check(s, "push", err)` | `bbf_outbox_claim` (`bb_stg_outbox.c`) |
| `bb_stg_anl_emission_check` + its `count_q` helper | `bb_stg_anl.{h,c}` |
| `BB_STG_ANL_LOCAL_ONLY_SQL(K, I)` (module emission predicate) | `bb_stg_anl.h` |
| `bb_stg_anl_local_only` (module classification; replaced by `bb_stg_emit_local_only`) | `bb_stg_anl.{h,c}` |
| `bb_stg_anl_local_only_json` (`held_ops` diagnostics; replaced by `bb_stg_emit_held_json` / `_summary_json`) | `bb_stg_anl.{h,c}` |
| `#include "bb_stg_anl.h"` | `bb_stg_sync.c`, `bb_stg_outbox.c` |

The I02 claim/link SELECTs never carried an Analytics term (I02 added no filter), so there was nothing else to delete there.
`grep -rn "bb_stg_anl_emission_check\|BB_STG_ANL_LOCAL_ONLY_SQL\|bb_stg_anl_local_only" src tests` is empty at `74a13470`.

## 3. Kept unchanged (product policy, not emission)

`bb_stg_anl_policy_write` and everything it enforces, byte-identical in behaviour: the linked-write refusal
(`local_only`, `BBF_E_UNSUPPORTED`, before the boundary's enqueue backstop), schema immutability
(`analytics_schema_immutable`, which keeps the class stable: CONSUMER_ADOPTION.md rule 2), provenance
(`analytics_provenance`), exact content identity and its immutability (`analytics_identity_immutable`), metric validation
(`analytics_metrics`), and observation-not-deliverable (`handled` skips the child-deliverable rule). The
`st = NULL` hardening in `bb_sync_link` (I02: no double finalize on a refusal after the brand query) also stays; it is not an
emission predicate.

## 4. Behaviour change (as EMISSION_ADOPTION.md anticipated)

| Point | I02 interim | INT01 (canonical boundary) |
|---|---|---|
| link with live records | refused `local_only`, workspace stays local | **succeeds**; records excluded from the queue (`temp.bb_emit_lo`) |
| link with a never-acknowledged entity referencing a record | (refused as a whole) | refused `local_dependency: ... (local_dependency, class performance_record)`, nothing updated or queued |
| enqueue of a record (any writer, incl. public `bbf_outbox_enqueue`) | policy refusal only | policy refusal (linked writes) + boundary `local_only` refusal |
| an op of a record queued by an older build | push/claim/resume of the **whole workspace** refused | **that op held** (`local_only`), durable, pending, counted; every other eligible op synchronises |
| a later op structurally referencing a record | n/a | held (`dependency`, blocker = the record) |
| resume (reconnect) | refused while a held op exists | not refused |
| diagnostics | `bb_stg_anl_local_only_json` `held_ops` | `bb_stg_emit_held_json` (`reason`, `blocker`), `bb_stg_emit_summary_json` |

ANL-CR-01/02 stay unadmitted proposals; no DocumentKind, no `contracts/` or `include/bbf` change by Analytics (the only
`contracts/`/`include/` changes on the branch arrive with the `d57530f8` merge itself, PLAN-03's).
