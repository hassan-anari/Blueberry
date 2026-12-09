# PH03-F01 — contract proposals P-1 and P-2 (owner-approved 2026-12-09)

Both proposals were approved by the owner on 2026-12-09 for inclusion in Phase 03 / Draft PR #32, as narrowly scoped,
backward-compatible changes to the accepted v1 contracts. Nothing else in `contracts/v1` changed.

## Contract delta (pinned)

The delta against the accepted baseline `001b5419ecad1b202c7d56b09a9263e18f31ed44` is exactly the 10 files pinned by
SHA-256 in [`CONTRACT_DELTA_P1_P2.sha256`](CONTRACT_DELTA_P1_P2.sha256). server-ci enforces it
(`server/scripts/contract_delta.py`): any other contract change, or a later edit of a pinned file, fails CI.

| File | Change |
|---|---|
| `schemas/domain.v1.json` (1.0.0 → 1.1.0) | `Job.scope_level`, `Job.workspace_id` (both optional, `x-since 1.1.0`) with level-consistency rules; new `AccountExportDownloadIntent` |
| `openapi/blueberry-api.v1.yaml` (info.version stays 1.0.0: it must equal the native C API contract version, which is not reopened) | new `POST /account/export/{job_id}/download-intents` (`createAccountExportDownloadIntent`); `getJob` description |
| `policy/limits.v1.json` (1.0.0 → 1.1.0) | new `retention.account_export_days` (default 7, ceiling 30, development value); `retention_policy.export` sentence |
| `policy/compat.v1.json` | `Job.scope_level` registered as an extensible enum (fallback: derive from `scope`) |
| `SPEC.md` | header (51 paths, 60 operations; 1.1.0 additions), §5.2 scope levels, §7 export file retention |
| `examples/` (+index) | valid: `job-workspace-scope`, `account-export-download-intent`; invalid: `job-workspace-scope-with-brand`, `account-export-download-http` |

`tools/contracts/validate.py`: the new non-effectful intent is added to the Idempotency-Key exemption list (same rule
as `createDownloadIntent`). contracts-v1 passes (local: 3892 assertions, 0 failed).

## P-1 — account export download

`POST /account/export/{job_id}/download-intents` → `201 AccountExportDownloadIntent`
`{job_id, sha256, size, mime: "application/json", display_name, download: TransferTarget}`.

| Case | Answer |
|---|---|
| own `account.export`, `succeeded`, file retained | 201; presigned GET on the private bucket, `objects.download_url_ttl_s` (300 s), `Content-Disposition: attachment`; `sha256` = the job's `result_ref.sha256` |
| own export `queued`/`running`/`cancel_requested` | 409 `object_not_ready` (retryable, `Retry-After`) |
| own export `failed`/`cancelled` | 404 `not_found` |
| older than `retention.account_export_days` after `finished_at`, or file purged | 410 `entity_deleted` (request a new export); the sweep deletes the file, the job record stays |
| another account's export, another job kind, unknown id | 404 `not_found`, byte-identical apart from `trace_id` (no existence oracle; RLS also hides the row) |
| no/revoked session | 401 |
| account purge | the `accounts/<id>/` prefix is deleted, so already issued URLs stop working |

Not effectful (no Idempotency-Key); each call issues a fresh URL and writes an audit row. Export remains available
during the deletion grace period. Tests: `server/tests/test_p1_p2.py` (4 P-1 tests), plus export storage/privacy in
`test_f4_jobs_lifecycle.py`.

## P-2 — explicit job scope

| Level | `scope` (1.0, unchanged meaning) | `scope_level` / `workspace_id` (1.1) | Stream identities of `job.updated` | Read / poll | Cancel |
|---|---|---|---|---|---|
| account | `null` | `account` / `null` | none (polled) | owning account only | owning account |
| workspace | `null` | `workspace` / ws id | `scope:<ws>` and every `scope:<ws>:<brand>` (workspace-level events) while the workspace exists | every tenant member (incl. brand-restricted); still pollable after workspace deletion | members without brand restriction, with the job request's permissions (`workspace.delete` needs `delete` **and** `link_workspace`, PH03-F02 R4) |
| brand | brand `Scope` | `brand` / ws id | `scope:<ws>` and `scope:<ws>:<brand>` | members whose scope includes the brand | `write` in that brand |

Database (migration `0005`): `jobs_scope_level` CHECK (account = all null; otherwise tenant + workspace, brand
optional), composite FK `(tenant_id, workspace_id)` → `workspace_links`, brand FK unchanged, scope immutable
(trigger), existing account-level `workspace.delete` rows re-homed to their workspace. `workspace.delete` keeps its
own row when it purges the workspace's jobs and appends no events once the workspace is deleted.
`GET /jobs?workspace_id=` lists workspace + brand jobs (with `brand_id`: that brand's + workspace jobs);
`GET /jobs` without a workspace lists account jobs. Tests: `server/tests/test_p1_p2.py` (5 P-2 tests).

## Compatibility

* 1.0 readers ignore the new members (reader profile drops `additionalProperties:false`). For a workspace job they see
  `scope: null` and keep polling `GET /jobs/{job_id}` as SPEC 1.0 prescribes — correct, just slower; they never see a
  fabricated brand. A 1.0 reader that also receives the workspace job's `job.updated` on a scope stream applies it by
  `version` as usual.
* 1.0 writers are unaffected (clients never write Job).
* The new endpoint is additive; a 1.0 client simply does not call it.

## Desktop adoption requirements (for owner review)

1. Job model: read `scope_level` and `workspace_id` when present; otherwise derive (`scope == null` → account,
   else brand). Do not invent a brand for workspace jobs.
2. Show workspace-level jobs (e.g. server copy deletion) in workspace context; take updates from either the workspace
   stream or any brand stream of that workspace, applied by `version`; poll `GET /jobs/{id}` once the workspace is
   gone (its streams are deleted with it).
3. Hide/disable cancel of workspace jobs for brand-restricted members (server answers 403).
4. Export download: after `account.export` succeeds, call the new intent, download to staging with the one-shot
   URL (send the intent's `headers`, no bearer token to the storage origin), verify `size` and `sha256`, publish
   atomically; on 409 retry after `Retry-After`; on 410 offer a new export; never cache the URL.
5. Advertised versions: `GET /capabilities` reports schema `blueberry.domain` 1.1.0 (`api_version` and `min_client_contract` stay 1.0.0, matching the unchanged native C API version); per compat `emission` rules the
   desktop may rely on the new members only when advertised.

## PH03-F02 clarifications (no contract change)

* **Capability versions (QA-O4, corrected).** `GET /capabilities.schemas` lists the JSON schemas under
  `contracts/v1/schemas/` only (`blueberry.domain` 1.1.0, …). Policy documents such as `policy/limits.v1.json` are
  **not** advertised there, so `blueberry.limits` 1.1.0 is not discoverable by version. What a client can rely on is
  the presence of the key `retention.account_export_days` in `capabilities.limits`; gate P-1 retention UI on that key.
  (Earlier wording that implied `limits` 1.1.0 is advertised was inaccurate.)
* **Polling after workspace deletion (QA-O1).** After the purge the workspace's brand registry is gone, so a brand-
  filtered listing `GET /jobs?workspace_id=&brand_id=` answers 404. Clients poll the deletion job by id
  (`GET /jobs/{job_id}`), or use the unfiltered `GET /jobs?workspace_id=`. Both keep working for every tenant member.
* **Workspace deletion records (QA-O2).** A workspace purge now keeps every `workspace.delete` row of that workspace
  (content-free: kind, state, ids, timestamps), so a client polling another deletion request still gets its state;
  brand-level and other jobs of the workspace are removed with the workspace's content.
* **Terminal stream.reset (QA-O3).** A terminal, non-persisted `stream.reset` carries `seq = cursor+1` local to the
  closing connection; a real event may later commit with the same `(stream, seq)`. Clients apply the reset, advance
  `last`, and recover **without** `Last-Event-ID` (new snapshot, then a fresh subscription from its watermark). They
  must never resume with a reset's `seq` as `Last-Event-ID`.
