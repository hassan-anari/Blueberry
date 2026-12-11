# Native contract 1.6.0 — implemented draft contract delta (ADMISSION CANDIDATE, NOT ADMITTED)

Task: BB-PRODUCT-ADMISSION02 (A, C). Branch `admission/native-1.6.0-candidate`, Draft PR #115. Tracking: Issue #79.
Baseline: `phase03/integration` @ `07efc78e0d7be1c0dbd6c9ae888a927cd960dd91` (native 1.5.0, `BBF_STORAGE_SYNC_ABI` 1,
workspace schema 9 = m0009, server alembic head 0007).

**Status.** Candidate only. `BBF_CONTRACT_VERSION` reads `"1.6.0"` on this branch so that the gates can run on the exact
candidate; it is the owner's number to confirm or change. Nothing here is admitted until the native-contract owner
records the admission on Issue #79. No package is issued, nothing is promoted, signed or activated.

## 1. Admission set (one coordinated minor step)

| Id | Public form | Header | Implementation (reused, unchanged) | Stub |
|---|---|---|---|---|
| N-1..N-6 | `bbf_entity_revision_get_json`, `_revision_state`, `_history_ex_json`, `_head_check`, `bbf_entity_restore`, `bbf_entity_undo` | `include/bbf/bbf_storage_revision.h` (PH03-W02-I01, unchanged API) | `src/storage/bbf_storage_revision.c` | `bbf_storage_revision_stub.c` |
| N-7..N-11 | `bbf_content_stage_check_json`, `_stage_set`, `_approve`, `_create_staged`, `_approval_state_json` | `include/bbf/bbf_content_policy.h` | `src/storage/bbf_content_policy.c` = PR #108 @ `2a41a133` wrappers | `bbf_content_policy_stub.c` |
| N-12 | `bbf_store_get_authority`, `bbf_store_authority_reclaim_local` | idem | idem | idem |
| N-12 writer | **not public**: `bb_store_set_authority` stays storage-private (`src/storage/bb_stg_policy.h`); the composition root (`src/app/bbf_app_online.c` `refresh_authority` from a verified `/me`) is the only caller | — | unchanged | `bbf_storage_sync_stub.c` (private) |
| N-13 | `bbf_brief_duplicates_json` | `bbf_content_policy.h` | idem | idem |
| DV | `director_view@1` struct table + interop minor A1 (`frame_info`) | `include/bbf/bbf_interop.h` section "native 1.6.0" | engine on PR #86 (0.8.2 inputs: `DIRECTOR_0_8_2_PRODUCER_INPUTS.md`) | — (engine capability) |

One wrapper set only: the PR #108 wrappers are moved here verbatim minus `bbf_store_set_authority`; no second wrapper
exists. PR #108 keeps no copy after it rebases (consumer handoff, `HANDOFF.md` §3).

## 2. Changed semantics of existing admitted functions (normative; NATIVE_ADMISSION.md §2 verbatim)

- `bbf_entity_create("content_item")` accepts only `draft`; `bbf_entity_update`, `bbf_content_update`, autosave commit,
  restore and undo refuse a `/stage` change (`direct_stage_write`, `not_an_edge`, ...).
- A write to an approved item (or its brief/document/asset) demotes it to `review` in the same transaction; writes to
  scheduled/published items are refused (`publication_active`, `published_content_protected`) except archive;
  `bbf_approval_revoke` of the last effective approval demotes.
- Every write API refuses `BBF_E_FORBIDDEN` (`forbidden:<action>` / `permission_unknown: … (<reason>)`) when the store
  authority lacks the action; never-linked stores are the local owner (unchanged).
- A second live brief for one content item: `BBF_E_CONFLICT brief_exists`.
- `bbf_conflict_resolve`: §5 (O-6).
- `bbf_ws_setting_set`: keys beginning `authority/` → `BBF_E_FORBIDDEN reserved_setting`; `bbf_ws_setting_get` unchanged.
- `bbf_sync_link`: authority `unknown`/`awaiting_membership` until verified `/me` (D-2, §7).
- `bbf_store_restore`: the restored copy carries no `authority/*` rows.
- `bbf_approval_grant`, `_grant_ref`, `bbf_approval_check`, `_check_ref` and `bbf_entity_create("approval")` on a
  sync-active (linked/paused) store: `BBF_E_UNSUPPORTED linked_approval_unavailable` (`check_ref` still fills
  `out_bound`); existing approval records kept; `bbf_approval_revoke` unchanged. Linked approval stays unavailable until W-5.

Canonical mutation boundary: `bbf_content_stage_set` (N-8) is the only path that changes `/stage` for user transitions;
N-9 and N-10 are the only combined (one-transaction) forms. No wrapper adds or changes policy.

## 3. ABI and versioning

- Additive only. `BBF_STORAGE_SYNC_ABI` 1, `bbf_rev_ref`, module ABI 1, core API 1, `BBF_INTEROP_ABI` 1, every 1.5.0
  layout (G-2 guard `tools/contracts/native_abi_1_5.c`, now pinning 1.5.0 or 1.6.0 with identical values), prototype and
  status value unchanged. Every new `bbf_rev_ref` argument is abi/size-gated (else `BBF_E_ARG`, nothing read or written).
- `operations.v1.json` 1.1.0 → 1.2.0 (`x-operations` gains `director_view@1`, `x-since` 1.2.0). No other schema version
  changes; `domain.v1.json` gains description text only (CD-1 documentation, transcript immutability / range parts).
- `contracts/v1/native` mirrors: `bbf_storage_revision.h`, `bbf_content_policy.h` (byte-identical, `test_native_mirror_*`),
  `bbf_director_view_v1.h` (block-identical, `test_interop_abi` DV-ABI).
- No new local schema step (schema 9 = m0009 already on the baseline; F-07 is a release decision). No server change; the
  Agent integration's Alembic reconciliation (0007 head) is untouched by this branch.

## 4. director_view@1 and amendment A1 (normative)

- Struct table, `table_abi` 1, no operations, no `EngineRequest`; provided only together with `director@1` by one module
  (engine-manifest semantic rule in `tools/contracts/contractlib.py`, fixture `manifest-director-view-without-director-invalid.json`).
- Base: `table_min_size` = `BBF_DIRECTOR_VIEW_V1_MIN_SIZE` (8 + 7 pointers; x64 64), no feature.
- Interop minor A1 (ABI-06, the established `media@1` 64/72 + `reader_cancel` shape): `table_min_size` =
  `BBF_DIRECTOR_VIEW_V1_INFO_SIZE` (8 + 8 pointers; x64 72) **iff** `features` contains `frame_info`. Install/import refuses
  either half alone (`BBF_E_INCOMPATIBLE`). Table check (`bbf_pkg__check_cap_table`, §12.14): a table whose `size` reaches
  `frame_info` while the signed manifest declares the base size is refused `BBF_E_INCOMPATIBLE` — no exemption for an
  issued package. bb.director **0.8.1** (72-byte table, manifest 64, no feature) is therefore non-conformant under the
  admitted text and stays an engineering identity; it is neither re-emitted nor altered.
- `frame_info` (A1 only; readers check `BBF_TABLE_HAS` / the signed feature first): JSON (`free_mem`) about the last
  successful `render()` of the session `{"backend","requested","status","reason","budget_ms"}`; before the first
  successful `render()` of the session `BBF_E_STATE` with `*out_json` NULL (QA02-F2).
- Remaining semantics (open/render/pick/edit/commit/close, threading, lifecycle, BGRA8_PREMUL, exact-base commit, host
  persists through the canonical document path, set_light session-only until DS-08): the header block in
  `bbf_interop.h`, identical to CONTRACT_DELTA §9 IR-07 of PR #86.
- Package-manager row: `{"director_view@1", abi 1, 7 pointers, features {"frame_info"}, ops none, minor 8 pointers,
  "frame_info"}` in `APPROVED` (`src/packages/pkg_engine.c`). PR #86's `ENG_CANDIDATES` row and `BBF_ENG_DIRECTOR_VIEW`
  switch are deleted by PR #86 when it rebases onto the admission head.

## 5. O-6 — effective conflict-resolution protection (NATIVE_ADMISSION.md §5 verbatim)

Layering to state: (1) the resolution stage vectors (`tests/storage/fixtures/content_resolution_vectors.json`, run by C
`bb_stage_resolution_gate` and Python `stage_policy.resolution_gate`) are the **gate**: the resolved stage must be the
remote stage, or a local revision's stage reachable from the remote stage by a client edge; otherwise `BBF_E_STATE`
(`approval_required`, `event_not_client`, `unknown_stage`, `not_an_edge`) with nothing changed. (2) For remote
`scheduled`/`published` content the publication **protection rule** decides (only archive passes), on top of the gate.
(3) The server re-runs the same rules on push. Both layers are the contract; neither alone is.

## 6. O-7 — authority clock persistence failure handling (option (a), admitted as documented)

`bb_stg_authz` advances `authority/clock` (at most once a minute, joining the caller's transaction) on every successful
`linked_cached` verdict, including read-only verdict paths such as `stage_check`, and ignores that write's error.
- A failure to persist the clock high-water mark never changes the verdict of the current call (neither grants nor
  refuses) and never fails a read.
- Its only effect is that rollback detection is anchored to the last persisted high-water mark (weaker by at most the
  unpersisted interval); expiry (§7) is unaffected because it is judged against `as_of_ms`, not the high-water mark.
- Moving the advance to write paths only is an allowed later tightening, not required by this version.

## 7. O-8 / O-9 — authority ceiling and verified membership (D-1, D-2; NATIVE_ADMISSION.md §7 verbatim)

- **O-8 / D-1**: `permission_cache_max_age` = **604800 s (7 days)**, fixed, not configurable. `BB_AUTHORITY_MAX_AGE_MS` is
  pinned (override → `#error`; compile-time assert of 604800000 ms; `test_storage_d1` D1-01).
- Cached authority valid while `now − as_of_ms ≤ 604800000`; past it `unknown`/`stale`, read-only; `future_dated` (record
  after device clock + 5 min) and `clock_rollback` fail closed; a live `/me` re-anchors.
- **O-9 / D-2**: a newly linked workspace is `unknown` (`awaiting_membership`, actions `["read"]`) until membership and role
  are verified by the authenticated server `/me` response of the linked account (account, tenant, device of
  `sync_state`), applied with `live = 1`. Never authority: a link-derived role, a client assertion, another
  account/tenant/device (`other_account`), a role outside `roles.v1` (`no_authority`). `contributor` ⇒ `editor`. The server
  re-authorizes every queued write on push.
- **Local-first boundary (binding)**: these rules apply only to linked workspace operations needing verified membership.
  Never an application-wide login, usage expiration, periodic connection requirement, or restriction on independent
  local workspaces, local media processing, transcription, Subtitle Studio, Director Studio, installed models or
  authorized local exports. On expiry, saved local work and pending operations are preserved, readable, not discarded and
  not submitted without authorization (D1-03/D1-05).

## 8. Stub parity

Every admitted `bbf_` function exists in the stub configuration (no SQLite) with `BBF_E_NOT_IMPLEMENTED`, NULL results and
cleared outs: N-1..N-6 `test_storage_revision_stub`, N-7..N-13 `test_storage_policy_stub` (Windows `stubs` leg of
`phase03-build`). The private writer has a private stub (`bbf_storage_sync_stub.c`) and no public stub.

## 9. Not in this step (tracked separately, unchanged)

W-1..W-5 wire proposals and Agent S-02 (NATIVE_ADMISSION.md §9); F-07 schema-9 release and F-08 runbook (release
decisions, `R` rows of BB-PRODUCT-ADMISSION01 C); G-2 roles.v1 vs Brand spec; W-5 linked approval.

## 10. Files of the delta

Headers: `include/bbf/bbf_contract.h`, `bbf_interop.h`, `bbf_content_policy.h` (new), `bbf_storage_revision.h` (status
text, `BBF_STORAGE_REVISION_API`). Storage: `bbf_content_policy.c`, `bbf_content_policy_stub.c` (new), `CMakeLists.txt`.
Packages: `pkg_engine.c` row. Contract: `operations.v1.json`, `domain.v1.json` (text), `subtitle_project.v1.json` (new,
transcript candidate), `native/bbf_director_view_v1.h`, `native/bbf_storage_revision.h`, `native/bbf_content_policy.h`,
engine-manifest fixtures `manifest-director-view-*.json`, `fixtures/transcript/*`. Tooling: `validate.py`,
`contractlib.py`, `native_abi_test.c`, `native_abi_1_5.c`, `transcript_ref.py`, `transcript_ref_independent.py`
(ADMISSION03), `gen_transcript_conformance.py`; regenerated `tests/interop/schema_parity.json`, `jcs_vectors.json`.
Server-ci contract pin: `CONTRACT_DELTA_P1_P2.sha256`. Independent QA pin (owner decision item 4, exact identities and
operations): `server/qa_validation/tests/test_qa_contract_compat.py` `NATIVE_1_6_0` (11), `TRANSCRIPT_1_0` (5),
`NATIVE_OPERATIONS_1_6_0`; digests in `NATIVE_1_6_0_PINS.md`; Agent 1.1.0 union prepared in `AGENT_PIN_TRANSITION.md`.
Tests: listed in `HANDOFF.md` §5.

Status (ADMISSION03): native 1.6.0 (§1-§9, director_view@1 + A1) is owner-approved (Issue #79 comment 7616874958, items
1-2) and unchanged here — no ABI, header, table, limit or storage change. The transcript files are the final normative
candidate (`../transcript-1.0/TRANSCRIPT_REF.md`), approved in direction (item 3), formal admission pending review.
