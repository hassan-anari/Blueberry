# PH03-W02-INT01 — Content Domain coordinated native admission record (PREPARED, NOT ADMITTED)

**Status: one finite admission record for the native-contract owner. Nothing here admits anything.** No file under
`include/bbf/` (beyond the already-isolated proposal header), `contracts/` or `BBF_CONTRACT_VERSION` ("1.5.0") changes in
PH03-W02-INT01. The shared contract version is bumped once, by its owner, in a coordinated transition together with
Director Studio (`director_view@1`, PH05-DS-I01 `engines/director/studio/candidate/director_view_v1/ADMISSION.md`) and the
other pending native capabilities. Wire proposals W-1..W-5 and Agent S-02 are tracked separately (§9) and are not part
of this native admission.

Baseline: native contract 1.5.0, `BBF_STORAGE_SYNC_ABI` 1, schema 9 (m0009). Implementation: accepted executable
`823c1d8` (QA #83 `1c58887`, ACCEPTED), integrated at `phase03/content-domain-int01`, plus owner D-1 (`63a8185`).

## 1. Admission set (N-1..N-13)

| Id | Public form to admit | Implementation today | Header today | Stub (no-SQLite) today | Admission action |
|---|---|---|---|---|---|
| N-1 | `bbf_entity_revision_get_json` | `bbf_storage_revision.c` → `bb_entity_revision_get_json` | `include/bbf/bbf_storage_revision.h` (isolated proposal, opt-in include) | `bbf_storage_revision_stub.c`: `BBF_E_NOT_IMPLEMENTED`, NULL, outs cleared | adopt header as-is |
| N-2 | `bbf_entity_revision_state` | idem | idem | idem | idem |
| N-3 | `bbf_entity_history_ex_json` | idem | idem | idem | idem |
| N-4 | `bbf_entity_head_check` | idem | idem | idem | idem |
| N-5 | `bbf_entity_restore` | idem | idem | idem | idem |
| N-6 | `bbf_entity_undo` | idem | idem | idem | idem |
| N-7 | `bbf_content_stage_check_json` | `bb_content_stage_check_json` (storage-private) | none | none (private) | add declaration + public wrapper + stub |
| N-8 | `bbf_content_stage_set` | `bb_content_stage_set` | none | none | idem |
| N-9 | `bbf_content_approve` | `bb_content_approve` (`linked_approval_unavailable` on sync-active stores) | none | none | idem |
| N-10 | `bbf_content_create_staged` | `bb_content_create_staged` | none | none | idem |
| N-11 | `bbf_content_approval_state_json` | `bb_content_approval_state_json` | none | none | idem |
| N-12 | `bbf_store_set_authority` / `bbf_store_get_authority` (+ P-02 `permissions_json`) and the reclaim form | `bb_store_set_authority`, `bb_store_authority_json`, `bb_store_authority_reclaim_local` | none | none | idem; §5–§8 semantics are normative text |
| N-13 | `bbf_brief_duplicates_json` | `bb_brief_duplicates_json` | none | none | idem |

Signatures, status codes and JSON shapes: `W02-I01-revision-restore/INTERFACE_DELTA.md` §2 (N-1..N-6) and §5 (N-7..N-13).
N-12's composition-root caller (`refresh_authority` from `/me`) is the only intended writer; UI and Agent read only.

## 2. Changed semantics of existing admitted (1.5.0 / 1.1.0-ext) functions

Normative sentences for the contract text (INTERFACE_DELTA §5 last paragraphs and §6, unchanged here):

- `bbf_entity_create("content_item")` accepts only `draft`; `bbf_entity_update`, `bbf_content_update`, autosave commit,
  restore and undo refuse a `/stage` change (`direct_stage_write`, `not_an_edge`, ...).
- A write to an approved item (or its brief/document/asset) demotes it to `review` in the same transaction; writes to
  scheduled/published items are refused (`publication_active`, `published_content_protected`) except archive;
  `bbf_approval_revoke` of the last effective approval demotes.
- Every write API refuses `BBF_E_FORBIDDEN` (`forbidden:<action>` / `permission_unknown: … (<reason>)`) when the store
  authority lacks the action; never-linked stores are the local owner (unchanged, §8).
- A second live brief for one content item: `BBF_E_CONFLICT brief_exists`.
- `bbf_conflict_resolve`: §4 (O-6).
- `bbf_ws_setting_set`: keys beginning `authority/` → `BBF_E_FORBIDDEN reserved_setting`; `bbf_ws_setting_get` unchanged.
- `bbf_sync_link`: authority `unknown`/`awaiting_membership` until verified `/me` (D-2, §7).
- `bbf_store_restore`: the restored copy carries no `authority/*` rows.
- `bbf_approval_grant`, `_grant_ref`, `bbf_approval_check`, `_check_ref` and `bbf_entity_create("approval")` on a
  sync-active (linked/paused) store: `BBF_E_UNSUPPORTED linked_approval_unavailable` (`check_ref` still fills
  `out_bound`); existing approval records kept; `bbf_approval_revoke` unchanged.

Test migrations already reviewed and accepted with the implementation (W02-I02 HANDOFF, R01_REMEDIATION).

## 3. ABI compatibility and versioning

- No struct, enum, existing signature or struct size changes; `bbf_rev_ref` and `BBF_STORAGE_SYNC_ABI` stay at 1; every
  new `bbf_rev_ref` argument is size/abi-gated (`abi == 1 && size >= sizeof`), else `BBF_E_ARG` with nothing read or
  written. `bbf_entity_history_json` keeps its 1.5.0 shape (RS-03).
- Additive functions + behaviour tightening of admitted functions ⇒ a **minor** bump of the native contract in one
  coordinated transition (proposed: the next minor after 1.5.0, shared with `director_view@1` and any other admitted
  capability; the number is the owner's). No per-capability bumps.
- Header self-containment (C99 `-Wpedantic -Werror`, C++11) via the existing `tests/contract` glob once declarations move
  into `include/bbf/`; `contracts/v1/native` mirrors only what is admitted; `server-ci` contract pin updated in the same
  change.
- A 1.5.0 consumer that never calls the new functions keeps working; the behaviour tightening in §2 is visible to it
  (refusals instead of silent writes) — listed in release notes (G-06).

## 4. Stub parity

Required at admission: every admitted `bbf_` function exists in the stub configuration (no SQLite) with exactly
`BBF_E_NOT_IMPLEMENTED`, NULL results and cleared outs. N-1..N-6 already comply (`test_storage_revision_stub`, Windows
`stubs` CI leg). N-7..N-13 are storage-private today and need stub bodies plus a stub test row each at admission.
CI enforcement: Windows `stubs` matrix leg of `phase03-build` (already a shared regression gate).

## 5. O-6 — effective conflict-resolution protection (contract text)

Layering to state: (1) the resolution stage vectors (`tests/storage/fixtures/content_resolution_vectors.json`, run by C
`bb_stage_resolution_gate` and Python `stage_policy.resolution_gate`) are the **gate**: the resolved stage must be the
remote stage, or a local revision's stage reachable from the remote stage by a client edge; otherwise `BBF_E_STATE`
(`approval_required`, `event_not_client`, `unknown_stage`, `not_an_edge`) with nothing changed. (2) For remote
`scheduled`/`published` content the publication **protection rule** decides (only archive passes), on top of the gate.
(3) The server re-runs the same rules on push. The admitted text must present both layers; neither alone is the
contract.

## 6. O-7 — authority clock persistence failure handling (contract text)

Current accepted behaviour (not reopened): `bb_stg_authz` advances `authority/clock` (at most once a minute, joining the
caller's transaction) on every successful `linked_cached` verdict, including read-only verdict paths such as
`stage_check`, and ignores that write's error. Normative text proposed for admission:
- A failure to persist the clock high-water mark never changes the verdict of the current call (neither grants nor
  refuses) and never fails a read.
- Its only effect is that rollback detection is anchored to the last persisted high-water mark (weaker by at most the
  unpersisted interval); expiry (§7) is unaffected because it is judged against `as_of_ms`, not the high-water mark.
- Moving the advance to write paths only is an allowed later tightening, not required for admission.
Owner choice at admission: (a) admit as documented [recommended]; (b) require write-path-only advance first (new
implementation slice).

## 7. O-8 / O-9 — authority ceiling and verified membership (owner-approved D-1, D-2)

- **O-8 / D-1**: `permission_cache_max_age` = **604800 s (7 days)**, fixed. `BB_AUTHORITY_MAX_AGE_MS` is pinned: an
  override fails to compile (`#error`), `bb_stg_policy.c` asserts 604800000 ms at compile time, and
  `test_storage_d1` D1-01 checks value and guard (runs in every Windows release/debug-asserts leg and on Linux CI). The
  admitted text states the ceiling as a fixed contract value, not configurable.
- Expiry semantics: cached authority valid while `now − as_of_ms ≤ 604800000`; past it `unknown`/`stale`, read-only;
  `future_dated` (record after device clock + 5 min) and `clock_rollback` fail closed; a live `/me` re-anchors.
- **O-9 / D-2**: a newly linked workspace is `unknown` (`awaiting_membership`, actions `["read"]`) until membership and
  role are verified by the authenticated server `/me` response. "Verified" = a `/me` received over the authenticated
  session of the linked account (account, tenant, device of `sync_state`), applied with `live = 1`; a same-session `/me`
  already held by the composition root counts. Never authority: a link-derived role, a client assertion, a record of
  another account/tenant/device (`other_account`), a role outside `roles.v1` (`no_authority`). `contributor` ⇒ `editor`.
  The server re-authorizes every queued write on push. `/me` membership read limit (8, O-4) carried.
- **Local-first boundary (owner, binding)**: these rules apply only to linked workspace operations needing verified
  membership. Never an application-wide login, usage expiration, periodic connection requirement, or restriction on
  independent local workspaces, local media processing, transcription, Subtitle Studio, Director Studio, installed models
  or authorized local exports. On expiry, saved local work and pending operations are preserved, readable, not discarded,
  not submitted without authorization (D1-03/D1-05).

## 8. F-07 / F-08 — migration and release requirements, operational runbook

- **F-07 (schema 9, m0009 one-way)**: release notes must state that opening a workspace with a build carrying m0009
  upgrades it irreversibly; a pre-upgrade backup is taken by the existing migrate path; downgrade = restore that backup.
  Content Domain adds no further schema step (authority lives in `workspace_setting`, no migration). Release decision on
  shipping schema 9 is the owner's (gate before any product exposure).
- **F-08 (server)**: no runtime schema guard and no new alembic step. Runbook items: deploy server rules
  (`stage_policy`) before or with desktop builds that rely on them; pre-I02 desktop clients pushing edits that keep
  `approved` receive visible `approved_content_protected` failures (G-06) — support note; expired cached authority is
  a desktop-local read-only state cleared by sign-in/`/me`, not an outage; no server migration, so rollback = previous
  server image. Production activation is out of scope.

## 9. Separately tracked (not in this admission)

| Id | Item | Owner / gate |
|---|---|---|
| W-1 | exact revision read on the wire (`?sha256=`, purged ≠ tombstone; F-06, F-I01-01) | wire contract minor |
| W-2 | `POST …/restore` | wire contract minor |
| W-3 | `POST …/undo` (`target_changed_since_apply`) | wire contract minor |
| W-4 | `PushOp.provenance` (F-03) | wire contract minor |
| W-5 | server-authoritative linked approval (G-01, O-2) | wire + server; required before linked approval exists |
| S-02 | Agent `revert_ops` compare-and-apply (F-05) | Agent integration workstream |

## 10. Mechanical admission steps (when the owner approves the coordinated version)

1. Move N-7..N-13 declarations into `include/bbf/` (beside `bbf_storage_revision.h`), add public wrappers and stubs.
2. Mirror admitted headers in `contracts/v1/native`, bump `BBF_CONTRACT_VERSION` once (with `director_view@1` and the
   other admitted capabilities), update the `server-ci` pin.
3. Adopt §2 and §5–§8 sentences verbatim into the contract text.
4. Run the shared gates on the exact admission head: Windows release / debug-asserts / stubs, contracts-v1, server-ci
   (real PostgreSQL), phase03-e2e, phase03-win-e2e; no cancelled job counts.
5. Only then may PLAN-01/04/03 consumers call the admitted functions (PRODUCT_HANDOFF.md).
