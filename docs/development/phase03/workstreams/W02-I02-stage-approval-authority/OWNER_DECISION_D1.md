# PH03-W02 — Owner decisions D-1 and D-2 (cached workspace authority) — APPROVED

Both decisions were explicitly approved by the product owner on 2026-12-10 (PH03-W02-INT01). The R01 record this file
replaces kept D-1 open; the accepted R01 implementation (`823c1d8`, records `1da6003`, QA #83 `1c58887`) is not reopened.

## D-1 — APPROVED: seven-day cached-authority ceiling

| Item | Value |
|---|---|
| Decision | maximum cached workspace authority lifetime = **7 days (604800 s)**, replacing the I02/R01 30-day value (G-03 proposal) |
| Constant | `BB_AUTHORITY_MAX_AGE_S 604800LL`, `BB_AUTHORITY_MAX_AGE_MS (BB_AUTHORITY_MAX_AGE_S * 1000LL)` in `src/storage/bb_stg_policy.h` |
| Pinning (O-8) | the `#ifndef` override is removed; a build that defines `BB_AUTHORITY_MAX_AGE_MS` or `BB_AUTHORITY_MAX_AGE_S` fails with `#error`; `bb_stg_policy.c` carries a compile-time size assertion that the value is exactly 604800000 ms; `test_storage_d1` D1-01 checks the value and the guard text in the header, so CI fails if the pin is weakened |
| Applied in | its own commit on the integration branch (PH03-W02-INT01 D-1), separate from the accepted implementation |
| Semantics | a linked workspace's cached role (`linked_cached`) is valid while `now - as_of_ms <= 604800000`; past it the authority is `unknown` with reason `stale` (read-only, `permission_unknown`) until a live server confirmation (`/me`) re-anchors it. Unchanged: `future_dated`, `clock_rollback` (5-minute skew), account/tenant/device binding, `signed_out`, `unlink_unconfirmed` |
| Effect | no schema, migration, wire, ABI or contract-version change; AU-06 uses the constant (no literal) |
| Regression | `tests/storage/test_storage_d1.c` D1-01..D1-06 (below); AU-06 in `test_storage_stage`; R2-* in `test_storage_i02r01` |

## D-2 — APPROVED: unknown/read-only until verified membership

A newly linked workspace stays `unknown` (reason `awaiting_membership`, actions `["read"]`) until membership and role are
verified through the authenticated server `/me` response. The accepted R01 implementation (record basis
`pending_membership` written at link) is preserved unchanged. Trust semantics for admission (O-9):

- "verified" means a `/me` response received over the authenticated session of the account the workspace is linked to
  (account, tenant and device of `sync_state`), applied through `bb_store_set_authority(..., live=1)`; a same-session `/me`
  already held by the composition root counts as verified;
- a link-derived or client-asserted role is never authority; another account's, tenant's or device's record is
  `other_account`; a role string outside `roles.v1` is `no_authority`; `contributor` maps to `editor`;
- the server re-authorizes every queued write when it is pushed; local cached authority only decides what the device
  lets the user start offline.

## Mandatory local-first boundary (owner, binding)

These restrictions apply **only** to linked workspace operations that need verified membership authority. They are never:
an application-wide login requirement; a software usage expiration; a mandatory periodic internet connection; a
restriction on independent local workspaces; a restriction on local media processing, transcription, Subtitle Studio,
Director Studio, installed models or authorized local exports.

- A never-linked workspace (`sync_state` absent or `local`) is the device owner (`local_owner`) with no authority record,
  no network check and no expiry (`bb_store_authority`, first branch); a stale or forged `authority/v1` row in it is never
  read. Users keep independent local functionality indefinitely without an internet connection.
- When a cached linked authority expires, previously saved local work (heads, revision history, drafts) and pending
  operations are preserved: nothing is discarded, rewritten, marked sent or submitted on the user's behalf; they stay
  readable and resume after a live `/me`. The server re-authorizes them on push.
- Workspace isolation and existing data-access restrictions (export, account binding, unlink consent) are unchanged.

## Focused regression (`test_storage_d1`)

| Id | Proves |
|---|---|
| D1-01 | constant = 604800000 ms; header has the `#error` override guard and no `#ifndef` (O-8 CI enforcement) |
| D1-02 | linked cached authority works offline at 7 d − 1 min and 6 d; refused (`stale`) at 7 d + 1 ms, 8 d and 29 d (the last two were accepted under the former 30-day ceiling) |
| D1-03 | after expiry the head, revision count and pending operations (ids and states) are byte-identical, also after reopen; reads still work |
| D1-04 | a cached re-set dated past the ceiling does not restore; a live `/me` does, the earlier pending operations stay pending, and the renewed cached record works offline after reopen |
| D1-05 | never-linked workspace: owner with no record; with the device clock moved +400 days (fault-injection builds) creates, edits and app settings work; a forged expired record is ignored; a neighbouring linked workspace's expiry has no effect |
| D1-06 | D-2: linked alone is `awaiting_membership`, read-only, write refused |

Negative control (local, not committed): with the constant set back to 30 days, D1-01 and the 8 d / 29 d rows of D1-02
fail; with `-DBB_AUTHORITY_MAX_AGE_MS=1` the header fails to compile.
