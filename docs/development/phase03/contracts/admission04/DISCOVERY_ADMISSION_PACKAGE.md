# BB-PRODUCT-ADMISSION04 — Discovery research admission package

**Status: READY-FOR-BOUNDED-RESEARCH-ADMISSION** (preparation only; PH04-DISC-I02 update — DA-1 settled as option
**L-B**, bounded keyset paging, on #121; DA-5 settled in code). Previous status: DISCOVERY-ADMISSION-PREPARED. Nothing here admits, merges, promotes or re-pins anything,
and it is not an independent admission or a general Discovery re-audit. It states the exact surface the owner admits or
amends at the coordinated additive transition, read from the completed Discovery executable.

| Item | Value |
|---|---|
| Discovery executable | **`a584f02bf2005527a23cd5f5553f05ea39766c43`** (PH04-DISC-I02, bounded retrieval; parent `bb5eceb7`, 0 behind `3c5b00ea`). Previous: `e6953cc61aaf55761d12f1d6757baeef0200aa4d` (merge of promoted `3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb` into `57f69094`) |
| PH04-DISC-I02 CI | run [48951312905](https://github.com/hassan-anari/Blueberry/actions/runs/48951312905) phase04-discovery-i01 **SUCCESS** (5/5 jobs: linux-native full regression, ASan+UBSan, linux-stub, Windows x64 release + debug-asserts); phase03-build 48951317566, phase03-win-e2e 48951317586, phase03-e2e 48951317601, server-ci 48951317573, qa-phase03-backend-validation 48951317639, contracts-v1 48951317567 / 48951312862, all success |
| Discovery records | `bb5eceb7283851224bb8ed54bc54949380d61ad3` (docs only, `[skip ci]`; HANDOFF, PLAN, INTERFACE_DELTA) |
| Discovery CI | run [48830404732](https://github.com/hassan-anari/Blueberry/actions/runs/48830404732) **SUCCESS** (4/4 jobs); phase03-build 48830416476, phase03-win-e2e 48830416653, phase03-e2e 48830417305, server-ci 48830417007, qa-phase03-backend-validation 48830417285, contracts-v1 48830416784 / 48830404655, all success |
| Blockers | **B-1 (forward integration) closed** — `e6953cc6` is 0 behind `3c5b00ea`. **B-2 (restore consequence) closed** — whole-database consequence documented and regressed (RS-X `test_restore_consequence`) |
| Foundation acceptance | accepted on `d623304d` (PR #121 comment 7623748332); not reopened |
| Change against baseline | 29 files; storage: `bbf_storage_research.h`, `bb_stg_research.c`, `bbf_storage_research_stub.c`, `m0010_research.h`, `bb_stg_migrate.c` (registry row 10), `src/storage/CMakeLists.txt`. **No** file under `contracts/`, `server/`, `tools/contracts/`, no `*.sha256` pin, no sync / outbox source. |

Source of every statement below: `include/bbf/bbf_storage_research.h`, `src/storage/bb_stg_research.c`,
`src/storage/bb_stg_research_key.c`, `src/storage/bbf_storage_research_stub.c`, `src/storage/migrations/m0010_research.h`
at **`a584f02b`**, and `docs/development/phase04/discovery-i01/INTERFACE_DELTA.md` (§1a bounded retrieval) at `a584f02b`.
PH04-DISC-I02 changes 15 files on #121 (storage: header, `bb_stg_research.c`, new `bb_stg_research_key.c`, stub,
`m0010_research.h`, `src/storage/CMakeLists.txt`; UI: `bb_discovery.{c,h}`; tests; workflow; INTERFACE_DELTA). Still **no**
file under `contracts/`, `server/`, `tools/contracts/`, no `*.sha256` pin, no sync / outbox source, no `bb_stg_migrate.c` change.

---

## 1. Seven native functions (opt-in header `include/bbf/bbf_storage_research.h`)

Not included by any other public header. Markers: `BBF_STORAGE_RESEARCH_PROPOSAL 1` (proposal marker, not a version),
`BBF_STORAGE_SCHEMA_RESEARCH 10`, `BBF_RESEARCH_KEY_MAX 2049`, and (PH04-DISC-I02) `BBF_RESEARCH_PAGE_MAX 100`,
`BBF_RESEARCH_PAGE_BYTES_MAX 1048576`, `BBF_RESEARCH_CURSOR_MAX 96`. Depends on `bbf_storage_sync.h` (`bbf_store`,
`bbf_scope`, `bbf_rev_ref`, `bbf_error`); changes none of its types.

| # | Prototype | Returns |
|---|---|---|
| R-1 | `int bbf_research_create(bbf_store *s, const bbf_scope *sc, const char *kind, const char *data_json, char out_id[37], bbf_rev_ref *out, bbf_error *err)` | status; `out_id` = new id, or the existing live source on a duplicate |
| R-2 | `int bbf_research_update(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev, const char *base_sha256, const char *data_json, bbf_rev_ref *out, bbf_error *err)` | status; `out` = new head |
| R-3 | `int bbf_research_delete(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev, const char *base_sha256, bbf_error *err)` | status (no `bbf_rev_ref`, §3) |
| R-4 | `char *bbf_research_get_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err)` | owned envelope or NULL |
| R-5 | `char *bbf_research_list_json(bbf_store *s, const bbf_scope *sc, const char *kind, int include_deleted, const char *cursor, int max_items, bbf_error *err)` | owned page `{"items":[envelope…],"next_cursor":string\|null}` or NULL (§2) |
| R-6 | `char *bbf_research_history_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *cursor, int max_items, bbf_error *err)` | owned page `{"items":[revision…],"next_cursor":string\|null}` or NULL (§2) |
| R-7 | `int bbf_research_source_key(const char *url, char out[BBF_RESEARCH_KEY_MAX], bbf_error *err)` | status; pure, no store, no network; identical in real and stub builds (§5) |

`kind` ∈ `research_session`, `research_source`, `research_finding`; anything else `BBF_E_ARG`. These are not
`common.v1` EntityKinds and are never accepted by `bbf_entity_*`.

### Ownership and parameter conventions (as admitted `bbf_storage_sync.h`)
- All strings UTF-8. Returned `char *` is owned by the caller and released with `bbf_free`; on any failure NULL is
  returned and `err` is filled. `err` may be NULL.
- Fixed buffers are caller-owned: `out_id[37]` (canonical UUID + NUL), `out[BBF_RESEARCH_KEY_MAX]` (≤ 2048 bytes + NUL).
- `out_id` is cleared (`""`) on entry and stays empty on every failure except the duplicate-source conflict.
- `bbf_rev_ref *out` may be NULL. When non-NULL it must have `abi == BBF_STORAGE_SYNC_ABI` (1) and
  `size >= sizeof(bbf_rev_ref)` as compiled by the caller, else `BBF_E_ARG` **before any other check and nothing is
  written to it**. Past that gate it is cleared on entry and cleared again on every failure path; on success it holds
  `(rev, sha256)` of the resulting head.
- Order of checks: rev-ref gate (R-1, R-2) → NULL handle (`BBF_E_ARG`) → scope (`bb_stg_check_scope`) → workspace
  schema ≥ 10 (`BBF_E_STATE`) → argument shape →
  one `BEGIN IMMEDIATE` write transaction → `bb_stg_authz` → head scope → tombstone → exact base → data rules →
  referential rules → identity.
- Statuses: other workspace `BBF_E_FORBIDDEN`; record absent `BBF_E_NOT_FOUND`; other brand `BBF_E_FORBIDDEN`; stale
  base `BBF_E_CONFLICT` (never retried, nothing written); tombstone `BBF_E_STATE`; invalid data `BBF_E_ARG` /
  `BBF_E_FORMAT`; data > 262 144 bytes (`BB_STG_ENTITY_MAX_BYTES`) `BBF_E_ARG`; authority refuses `BBF_E_FORBIDDEN`;
  schema < 10 `BBF_E_STATE`.
- Ids are storage-generated (OS randomness; none → `BBF_E_INTERNAL`) and never reused.

## 2. Bounded listing and history (DA-1 settled: option L-B, PH04-DISC-I02)

**Superseded:** at `e6953cc6` R-5 / R-6 returned every envelope / revision in one unbounded array. L-A (a permanent
per-brand head cap counting tombstones) is **not** adopted: no creation cap exists, no `BBF_RESEARCH_HEADS_MAX`.

**As implemented at `a584f02b`.**

| Item | Rule |
|---|---|
| Result | one page: `{"items":[...],"next_cursor":"<opaque>"\|null}`; empty listing `{"items":[],"next_cursor":null}` |
| Page size | `max_items` 1..`BBF_RESEARCH_PAGE_MAX` (100); 0, negative, > 100 → `BBF_E_ARG` (never clamped) |
| Response size | whole page string ≤ `BBF_RESEARCH_PAGE_BYTES_MAX` (1 048 576 bytes); a page ends early only at an item boundary; an item above the bound (impossible under the 262 144-byte record ceiling) is refused `BBF_E_INTERNAL`, never cut |
| No silent truncation | an item remains ⇒ `next_cursor` non-null; a non-null cursor never comes with an empty page; following cursors to `null` returns every item exactly once |
| List order | last change first: each record's latest revision by `scope_seq` (dense, strictly increasing revision position per (workspace, brand, kind), assigned in the write transaction) descending. Total order, no tie, independent of wall-clock `updated_ms` (equal or stepped-back clocks cannot reorder). Was `updated_ms DESC, id` |
| List snapshot / mutation | the first page fixes S = the scope's highest `scope_seq`; every page answers each record's latest revision with `scope_seq ≤ S`. Revisions are append-only and positions never reused, so a traversal returns exactly the records of S, each once, in their head revision at S; creates / updates / deletes during the traversal (any handle or thread) neither move, duplicate nor hide a record — they are seen by the next traversal. A superseded snapshot `(rev, sha256)` used as a base is `BBF_E_CONFLICT` (exact base unchanged) |
| `include_deleted` | 0 omits records whose snapshot revision is a tombstone; 1 includes the tombstone envelope (`deleted_at`, `data: null`, `(base_rev+1, BB_JCS_NULL_SHA256)`) |
| History | revisions of one record keyed by `rev`, oldest first; append-only, so no revision moves or repeats; a revision appended during the traversal appears on a later page |
| Cursor | list `rl1.<S>.<after>.<tag>`, history `rh1.<after_rev>.<tag>`; ≤ 95 bytes; canonical decimals; `tag` = first 32 hex of SHA-256 over (workspace, brand, kind, include_deleted or record id) and the digests of the revisions it stands on. `NULL` / `""` = first page |
| Cursor validation | malformed, over-long, altered, of another scope / kind / include_deleted / record / listing type, or not backed by this store's revisions (e.g. after `bbf_store_restore`) → `BBF_E_ARG` `invalid_cursor`, nothing returned. Order of checks unchanged before it: NULL handle → scope → schema ≥ 10 → kind / id → page args → record scope (history: `NOT_FOUND` / `FORBIDDEN`) → cursor |
| Scope isolation | every page query is filtered by the caller's scope; sequence positions are per (workspace, brand, kind), so a cursor reveals nothing about another brand; the tag binds, is not a secret, grants nothing |
| Storage | m0010: `research_revision.scope_seq INTEGER NOT NULL CHECK(>=1)`; `research_revision_scope` now UNIQUE `(workspace_id, brand_id, kind, scope_seq)`; trigger `research_revision_seq` (next position of the scope only). Nine triggers |
| Local UI | `bb_rs_list_json` follows `next_cursor` in pages of 100 to the end and hands one snapshot array to the parsers; a page error refuses the whole list (never partial); a non-advancing cursor is refused |

Evidence (`test_storage_research` RS-L / RS-H, `test_storage_research_key` RS-K): empty pages for every kind; page-size
refusals; 23 records at max 1/2/5/22/23/24/100 → ⌈n/max⌉ full pages, no empty trailing page, order equal to the
storage sequence; byte bound (test hook 4096) → pages end at item boundaries, walk complete, item above bound refused;
11 malformed / altered / over-long cursors and cursors of another brand / kind / include_deleted / listing / workspace →
`invalid_cursor`; tombstones with and without include_deleted; 6 records with equal and stepped-back timestamps in
sequence order at every page size; sequence trigger refuses reused / skipped positions; snapshot kept exactly once
across an update before / after the cursor, a delete and 3 creates on a second handle, and across 40 updates from a
concurrent writer thread during a 30-page walk; history of 12 revisions (tombstone last) at max 1/5/11/12/13/100,
cursor bound to its record, appended revisions reached.

## 3. Delete and revision semantics

- **Revision identity** `(kind, id, rev, sha256)`; `sha256` = SHA-256 of the RFC 8785 (JCS) form of `data`.
- **Create** writes rev 1, `op = "create"`, `parent_sha256 = NULL`.
- **Update** needs the exact head: `base_rev == head.rev` **and** `base_sha256 == head.sha256`, else
  `BBF_E_CONFLICT` and nothing written. A document whose JCS digest equals the head's is **not** a new revision:
  `BBF_OK`, `out` = the unchanged head. Otherwise rev n+1, `op = "update"`, `parent_sha256` = rev n's digest,
  `changed_fields` = top-level members changed.
- **Fixed members** (any change `BBF_E_ARG`): source `url`, source `basis`, finding `session_id`.
- **Delete** is an exact-base tombstone: rev n+1, `op = "delete"`, `deleted = 1`, `data = NULL`,
  `sha256 = 74234e98afe7498fb5daf1f36ac2d78acc339464f950703b8c019892f982b90b` (SHA-256 of JCS `null`,
  `BB_JCS_NULL_SHA256`). The resulting ref is therefore fully determined by the call: `(base_rev + 1, BB_JCS_NULL_SHA256)`.
  **R-3 returns no `bbf_rev_ref`** — the same shape as admitted `bbf_entity_delete`. Proposal: admit as is and state
  the deterministic tombstone ref in the header; adding an out-parameter is the alternative (signature change before freeze).
- A **session with live findings** refuses delete with `BBF_E_STATE` (archive it, or tombstone its findings first).
- A **tombstone is final**: any update or delete of it is `BBF_E_STATE` (checked before the base, so a stale base on a
  tombstone is `STATE`, not `CONFLICT`); triggers forbid resurrection and row deletion.
- Reads of a tombstone: R-4 returns the envelope with `deleted_at` set and `data: null`; R-6 includes the delete
  revision (`deleted: true`, `data: null`).
- **Storage form vs digest:** heads and revisions store `json(data)` (SQLite minified, member order as given); the digest
  is over JCS. A verifier re-canonicalises before hashing. Proposal: admit and state it (QA admission point).
- Triggers (`m0010`): revisions append-only (no update/delete); rev n+1 must continue rev n's digest in the same
  scope; head names exactly one stored revision and moves one revision at a time; identity, scope, `identity_key` and
  `created_ms` immutable.
- Crash points: `storage.research.after_revision` (revision written, head not) leaves nothing after rollback (RS-R
  `test_restart`).

## 4. Duplicate-source identity behaviour

- Key: `bbf_research_source_key(data.url)` computed by storage, carried with its scheme (rules: INTERFACE_DELTA §3,
  C-2 — RFC 3986 normalisation everywhere; scheme fold, `www.`/`m.`, fragment and trailing `/` only on the eight named
  platforms; `utm_*`/`fbclid`/`gclid` everywhere; `igsh`/`igshid` on instagram.com; `si` on youtube.com, youtu.be,
  open.spotify.com). Vectors RS-I `test_keys`: 21 keys, 6 keep-apart pairs, 13 refusals.
- Uniqueness: at most **one live source per (workspace, brand, identity_key)** — checked in the write and enforced by
  the partial unique index `research_source_identity … WHERE kind='research_source' AND deleted_ms IS NULL`.
- Duplicate create: `BBF_E_CONFLICT` `duplicate_source`, nothing written, `out_id` = the existing live source's id,
  `out` cleared.
- Since `url` is fixed at create, an update can never change a source's key.
- Another brand or workspace may hold the same key. A tombstone frees the key; the new source gets a new id.
- Concurrency: two handles creating one page in two spellings — `BEGIN IMMEDIATE` serialises, exactly one `BBF_OK`,
  the other `CONFLICT` with the winner's `out_id` (RS-X race, 12/12).
- `identity_key` is exposed in the envelope (source only; `null` for session/finding). Proposal: admit it as a
  read-only, storage-derived member (QA admission point); a future change to the key rules is an owner decision and a
  key-rule version would be needed before it changes stored keys.
- Adding a platform or tracking parameter to the lists is an owner decision.

## 5. Stub behaviour (`BB_FETCH_DEPS=OFF`, no SQLite target) — DA-5 settled in code

- Every function that needs a store returns `BBF_E_NOT_IMPLEMENTED` (never success); owned results NULL; `out_id[0] = 0`;
  `out` cleared.
- A `bbf_rev_ref` failing the abi / size gate is `BBF_E_ARG` and is not written — **the same as the real build** (the
  `e6953cc6` divergence is removed).
- **R-7 answers identically in both configurations:** the pure key function moved to `src/storage/bb_stg_research_key.c`,
  compiled into the real store and into the stub archive. `test_storage_research_key` runs the same RS-I vectors (21 keys,
  6 keep-apart pairs, 13 refusals, NULL) in both configurations (shared `tests/storage/research_key_vectors.h`); new CI
  job `linux-stub` in `phase04-discovery-i01.yml`.

## 6. Normative research record shapes and provenance

Unknown members are refused (`BBF_E_ARG`); counts are Unicode code points; Date = `YYYY-MM-DD`; Uuid = canonical 36.

**`blueberry.research.session.v1`** — `title` 1..200 (req) · `status` `open`|`archived` (req) · `topic` 0..500 ·
`notes` 0..2000 multi-line · `content_id` Uuid|null (a live content item of the same brand when set or changed) ·
`source_ids` ≤ 200 unique Uuid (ids **added** by a write must be live sources of the same brand; an earlier, since
deleted citation is kept).

**`blueberry.research.source.v1`** — `url` (req; http/https, ≤ 2048 bytes, no userinfo/space; fixed) · `label`
1..500 (req) · `basis` `user_provided` only (req; fixed; G01) · `media_type`
`reel`|`image`|`carousel`|`article`|`video`|`other`|`unknown` (req) · `availability`
`not_checked`|`user_reported_reachable`|`user_reported_unreachable` (req) · `verification`
`unverified`|`user_verified` (req) · `author_label` 0..200 · `note` 0..2000 multi-line · `metrics` object|null of
`views`,`likes`,`comments`,`saves`,`shares`, each null or whole ≥ 0, ≤ 15 digits (missing ≠ 0) · `metrics_basis`
`user_entered` (required when any metric is non-null) · `observed_on`, `checked_on` Date|null · `tags` ≤ 20 distinct
tokens 1..40, no whitespace/comma.

**`blueberry.research.finding.v1`** — `session_id` Uuid (req; live session of the same brand; fixed) · `topic` 1..200
(req) · `intent` `hook`|`format`|`story`|`fact`|`audience`|`cta`|`observation`|`other` (req) · `text` 1..2000
multi-line (req) · `status` `draft`|`ready` (req) · `source_ids` ≤ 20 unique Uuid (added ids live, same brand).

**Envelope (R-4, R-5 items):** `{kind, id, workspace_id, brand_id, rev, parent_rev (rev-1 or null), sha256, created_at,
updated_at, deleted_at (or null), identity_key (source only, else null), data (or null when deleted)}`.

**History (R-6 items):** `{rev, sha256, parent_sha256, op, deleted, changed_fields, created_at, data}` oldest first.
**Page (R-5, R-6):** `{items, next_cursor}` exactly (§2).

**Provenance.** Every value is user-entered: no fetch, scrape, provider or computed metric (G01); `basis` and
`metrics_basis` can name nothing else. Revisions are append-only with a parent-digest chain and `changed_fields`; every
row binds `workspace_id` and `brand_id` (foreign keys); `bb_stg_check_scope` gates every call and `bb_stg_authz` every
write.

**Classification.** These are local schema identifiers only. They are **not** `contracts/v1` documents, not domain.v1
members, not a wire message; admitting them does not change domain.v1 / compat.v1 and does not reserve domain 1.3.0.

## 7. Provisional migration 0010 and full-workspace restore consequences

- Step 10 `0010_research` (`m0010_research.h`, registry row `{ 10, "0010_research", M0010_UP, M0010_DOWN,
  M0010_DOWN_EMPTY, NULL, 0 }`, unchanged): additive — `research_revision` (with `scope_seq`, PH04-DISC-I02),
  `research_head` (both STRICT), indexes `research_revision_scope` (UNIQUE `(workspace_id, brand_id, kind, scope_seq)`),
  `research_head_scope`, partial unique `research_source_identity`, nine triggers (adds `research_revision_seq`). The
  step-10 bytes changed before admission; a workspace already at a provisional 10 is an engineering workspace and not a
  supported upgrade path (unchanged statement). Down, crash and restore behaviour unchanged and re-run (RS-D, RS-R, RS-X). Steps 1–9
  unchanged (bytes and checksums verified on open). One `BEGIN IMMEDIATE`; verified `pre-migration-v9-to-v10-<ms>.db`
  first.
- Down: drops both tables, allowed only while `research_revision` is empty. With data: `bbf_store_downgrade`
  `BBF_E_UNSUPPORTED`, nothing changed; rollback is `bbf_store_restore(pre-migration backup)`.
- **Restore consequence (B-2):** that restore replaces the **whole workspace database**: every write after the 9 → 10
  upgrade is reverted — content, briefs (including Discovery handoff briefs), Brand Profile, calendar, settings,
  sync-outbox state and research. Recorded authority is not revived. The way back is the verified
  `pre-restore-<ms>.db` snapshot `bbf_store_restore` writes first; restoring it returns schema 10 with identical
  rev + sha256. Evidence: RS-X `test_restore_consequence`, RS-D `test_migration_crash`, `test_migration_rollback`.
- **Numbering:** still provisional. Only #121 claims step 10; `3c5b00ea` ends at 9; #119, #120, #123 add none. Proposal
  OD-4: fix 10 = `0010_research` at admission. A workspace at a provisional 10 is an engineering workspace and not a
  supported upgrade path.

## 8. Accepted local-only research boundary (preserved, not reopened)

Research records live only in `research_revision` / `research_head`, never `entity_head`, never `sync_outbox`, never a
server table, wire message, Agent tool or asset. Enforcement is structural (separate tables, `kind` CHECK excludes
admitted EntityKinds), not a policy filter, so the coordinated emission filter (`version_gated` / `local_only`) does not
need a research reason. The UI writes only on an unlinked local workspace until linked-workspace authority lands (C-6:
the handoff preview wording changes then). This package changes none of it.

## 9. Admission points for the owner (amend or accept)

| ID | Point | Prepared proposal |
|---|---|---|
| DA-1 | `list_json` / `history_json` unbounded | **Settled as L-B on #121 `a584f02b`**: bounded keyset pages with snapshot cursors (§2); no creation cap. Owner admits the R-5 / R-6 signatures and the three page constants |
| DA-2 | delete returns no `bbf_rev_ref` | accept (parity with `bbf_entity_delete`); `(base_rev+1, BB_JCS_NULL_SHA256)` now stated in the R-3 header comment at `a584f02b` |
| DA-3 | duplicate id via `out_id` | accept as documented in §4 |
| DA-4 | `identity_key` in envelope | accept as read-only derived member |
| DA-5 | stub R-7 `NOT_IMPLEMENTED` | **Settled in code**: real key function compiled in the stub; stub rev-ref gate aligned (§5) |
| DA-6 | minified storage vs JCS digest | accept and document |
| DA-7 | step number | fix 10 = `0010_research` (OD-4) |
| DA-8 | contract mirror | at admission, copy `bbf_storage_research.h` into the `contracts/v1/native` mirror with the admitted header text; no new struct, so `tools/contracts/native_abi_test.c` needs no new layout assert (only admitted `bbf_rev_ref`, already asserted) |

**READY-FOR-BOUNDED-RESEARCH-ADMISSION**
