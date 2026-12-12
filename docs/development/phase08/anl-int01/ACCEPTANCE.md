# PH08-ANL-INT01 — acceptance matrix (engineering self-verification; not an admission)

Prepared executable **`74a1347093772930f89d45f2423cfddb43c114e8`** (merge of `d57530f8` = `69ca53ed`). F02–F07 and the
Analytics calculations (R1–R7) are accepted by PH08-ANL-QA02 and were not touched: `src/ui/bb_analytics.{h,c}`,
`tests/ui/test_anl_metrics.c` and its golden are byte-identical to `cb8bfb7c`; `test_anl_metrics` 162/0 and
`test_ui_analytics` 278/0 unchanged.

## A — canonical adoption

| Requirement | Evidence |
|---|---|
| Merge `d57530f8` without force-push | `69ca53ed` parents `cecdba66` + `d57530f8`; fast-forward push `cecdba6..74a1347` |
| Register the two classes in `BB_STG_EMIT_CLASSES` | `bb_stg_emit_classes.c` (ADOPTION_DELTA.md §1); AS-06 asserts both via `bb_stg_emit_local_only` (class name, owner PH08-ANL) |
| Remove exactly the four `bb_stg_anl_emission_check` calls | `ADOPTION_DELTA.storage.diff` (link, resume, push_begin, outbox_claim) |
| Remove superseded module emission predicates | `bb_stg_anl_emission_check`, `BB_STG_ANL_LOCAL_ONLY_SQL`, `bb_stg_anl_local_only`, `bb_stg_anl_local_only_json` deleted |
| Preserve `bb_stg_anl_policy_write` (+ immutability, provenance, identity, metrics, observation) | function unchanged; AS-02, AS-05..AS-09 green with unchanged outcomes |
| No competing filter / no canonical interface change | `bb_stg_emit.h`, `bb_stg_emit.c`, `bb_stg_emit_stub.c` byte-identical to `d57530f8`; only the class rows added |

## B — C-1 behaviour (test_storage_anl, real SQLite)

| C-1 item | Test |
|---|---|
| A workspace with local records links | AS-01: `bbf_sync_link` = OK with a live record (rev 2) and a findings document |
| No record queued or transmitted | AS-01: 0 outbox rows / payloads of either schema after link; every pushed body checked for both schema ids; public `bbf_outbox_enqueue` of the record refused `local_only` |
| Previously queued classified ops durable and held | AS-04: an op of the record as an older build left it (row reproduced, nothing rewritten) → pending, `bb_stg_emit_held_json` reason `local_only`, never in a push body, never returned by `bbf_outbox_claim` |
| Other eligible ops continue | AS-01/AS-03/AS-04: ordinary notes/content pushed and acknowledged in the same rounds |
| Restart and resume preserve it | AS-03 (re-open: still linked, records local, dependant held, new op flows); AS-04 (pause → resume OK, re-open, still held, new op flows, 0 failed ops) |
| Structural dependants cannot bypass | AS-01: never-acknowledged note with `body.source.document_id` = record → link refused `local_dependency (class performance_record)`, nothing queued; after link, a referencing op is held `dependency`; free text naming the record is not a reference and syncs |
| Negative control (registration removed) | `INT01_NEGCTL.patch`: `FAIL test_storage_anl: 151 passed, 31 failed` (local and CI); failures only in AS-01, AS-04 and the AS-06 class assertions; AS-02/05/07/08/09 still pass |
| ANL-CR-01/02 unadmitted | no DocumentKind, no `contracts/v1`, no `include/bbf` change by Analytics |

## C — QA01 F08 (the original linked read-only presentation finding)

Distinct from the I02 content-identity immutability rule (AS-06), which keeps that name only in the I02 records.

| Item | Change | Evidence |
|---|---|---|
| No "Local only / not synced" beside "linked" | the workspace sync line reads the open store: a linked store without an online registry row shows "Linked to a server; sync status not available" (FA: "متصل به سرور؛ وضعیت همگام‌سازی در دسترس نیست"), never "Local only" | Win32 capture `ANL-02_linked-readonly_en-dark_1600x1000.png` (sha256 `56d02122…77dd`), FA light capture; UIA `local_only_text=0` on the linked walk |
| Clear explanation | `anl.ro.linked` EN/FA: observations cannot be added or edited in a linked workspace until the format is approved; observations recorded before linking stay on the device and are never sent | same captures; UIA status "Read only" present |
| No empty-state invitations to unavailable actions | `anl.compare_empty_ro`, `anl.editor_none_ro` replace the add-values copy whenever writes are blocked (linked/unknown) | `bb_shell_analytics.c` `empty_key`, editor panel |
| Truthful EN/FA | 3 new keys + 1 reworded in both catalogues | `test_ui_i18n` 4975/0 |
| Real UIA IsEnabled / ReadOnly | `bb_uia_selftest_win32.c` adds `enabled` (CurrentIsEnabled) and `read_only` (ValuePattern.CurrentIsReadOnly) columns; `test_ui_analytics_window` asserts them | `anl_f08_uia.txt`: linked: New observation enabled 0, Save revision 0, "I read these values myself" 0, 13 edits; local contrast: New observation enabled 1 |

Workspace B in the window test is now linked **with** its observation (C-1), so ANL-02 shows the stored record read-only
instead of an empty linked page.

## D — verification

See HANDOFF.md §3 (head-exact CI, artifacts, local sanitizer runs).
