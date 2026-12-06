# Offline and Synchronisation Contract — Phase 01R-E

Scope: the local side of a future sync service. No production server, no Instagram publishing, no live AI calls. The remote side is a deterministic fixture server (its own SQLite file) behind a transport with injectable faults (`bbf_sync.h`).

## 1. Local-first rules
- Startup performs no network access; the catalogue view comes from `catalog-cache` (T20). Cloud-only kinds report `offline`/`blocked` explicitly and stay `pending`; nothing is marked done offline (T18 case 9).
- Real local work needs no network once packages are installed: e2e phase 2 runs with the fixture server stopped (offline reopen, ASR, Director render, export).

## 2. Entities on the wire
Stable UUIDs; every operation carries `workspace_id`, `brand_id`, `entity`, `entity_id`, `entity_rev`. The server enforces tenant ownership (cross-brand mutation → 403 → `failed`, never retried).

## 3. Outbox (`pending_operation`)
| Field | Rule |
|---|---|
| `idempotency_key` | `kind:entity:entity_id:entity_rev` — the identity of the intended effect; UNIQUE (the same effect cannot be queued twice) |
| `state` | `pending` → `in_flight` → `succeeded`; `retry_wait` (transient failure **before** any effect: connection refused, 503); `failed` (400/403/422, needs the user); `unknown` (effect may have happened: response lost, crash while in flight); `conflict` (remote revision diverged); `blocked` (approval stale/missing, offline-only) |
| `approval_id` | approval-bound kinds (`publish.*`) re-check `binding_hash` before sending |

### Atomicity (fixed in this continuation)
`bbf_content_update_synced` / `bbf_content_delete_synced` write the local change and its outbox row inside one `BEGIN IMMEDIATE … COMMIT` (delete via savepoints so it nests). T22: success → both; stale revision → neither; outbox insert failure → local change rolled back; process terminated after the change or after the enqueue but before COMMIT → neither after reopen; completed child process → both. Plain `bbf_outbox_enqueue` joins an open transaction when called inside one.

## 4. Delivery and reconciliation
- Interrupted request (never reached server) → `retry_wait` → resent → exactly one effect.
- Duplicate delivery → server applies once (idempotency table).
- Lost response → `unknown`; **never blindly retried**; `bbf_sync_reconcile` asks the server by idempotency key: applied → `succeeded`, absent → `pending`.
- Crash while `in_flight` → reopened as `unknown` → reconciled the same way.
- Stale revision / remote edit by another device → `conflict` row recorded, nothing overwritten (no last-write-wins).
- Asset uploads (contract): an upload is its own operation keyed by the asset fingerprint; entity operations reference the uploaded asset by `remote_ref` and are blocked until it succeeds. Not implemented beyond the field (`remote_ref`).
- Deletion: `tombstone(entity, id, rev)` + `content.delete` operation in the same transaction.

All cases are T18 (9 scenarios) and T22, deterministic fixture server; class **synthetic/fixture**, Linux and Windows CI.

Final evidence: T18 and T22 PASS on Windows CI run 47669960365 (source 4901a42), build and integration jobs; E10 offline reopen PASS (MODULE_INTEGRATION_REPORT).
