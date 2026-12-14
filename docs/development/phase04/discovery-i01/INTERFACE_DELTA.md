# PH04-DISC-I01 — Interface delta and migration inventory (PROPOSED, NOT ADOPTED)

Status: **CANDIDATE** (PH04-DISC-I02: bounded list / history, §1a). This document describes what the Discovery foundation adds. It does **not** admit
`bbf_storage_research.h`, the `blueberry.research.*.v1` shapes or workspace schema step 10 into a contract.
Admission and the final migration number belong to the next coordinated native contract change (owner decision).
Nothing here changes the native contract (1.6.0 on the integrated baseline `3c5b00ea`; the slice was written against 1.5.0), `BBF_STORAGE_SYNC_ABI` (1), `bbf_rev_ref`, `contracts/v1`, the wire,
the sync outbox, the server or the Agent tool catalogue.

## 1. Proposed native functions (`include/bbf/bbf_storage_research.h`)

Opt-in header: no other public header includes it. Proposal marker `BBF_STORAGE_RESEARCH_PROPOSAL 1` (not a
contract version). `BBF_STORAGE_SCHEMA_RESEARCH 10` names the provisional schema step.

| Function | Purpose | Notes |
|---|---|---|
| `bbf_research_create(s, sc, kind, data, out_id, out, err)` | create a record of the scope's brand | duplicate source key: `BBF_E_CONFLICT`, `out_id` = existing live source |
| `bbf_research_update(s, sc, kind, id, base_rev, base_sha256, data, out, err)` | exact-base update | stale rev **or** digest: `BBF_E_CONFLICT`, never retried, nothing written |
| `bbf_research_delete(s, sc, kind, id, base_rev, base_sha256, err)` | exact-base tombstone | session with live findings: `BBF_E_STATE`; tombstone final |
| `bbf_research_get_json(s, sc, kind, id, err)` | envelope of one record | `{kind,id,workspace_id,brand_id,rev,parent_rev,sha256,created_at,updated_at,deleted_at,identity_key,data}` |
| `bbf_research_list_json(s, sc, kind, include_deleted, cursor, max_items, err)` | ONE bounded page of envelopes of the scope's brand (PH04-DISC-I02, §1a) | last change first; snapshot traversal |
| `bbf_research_history_json(s, sc, kind, id, cursor, max_items, err)` | ONE bounded page of revisions, oldest first (§1a) | items `{rev,sha256,parent_sha256,op,deleted,changed_fields,created_at,data}` |
| `bbf_research_source_key(url, out, err)` | canonical source key (pure, no network, no store) | §3; identical in the real and the stub configuration (PH04-DISC-I02) |

Kinds: `research_session`, `research_source`, `research_finding`. These are **not** admitted `common.v1`
EntityKinds (`entity_head` CHECKs the admitted kinds) and never enter `sync_outbox`.

Conventions follow `bbf_storage_sync.h` 1.5.0: UTF-8, owned `char*` (`bbf_free`), `err` may be NULL, out-parameters
cleared on every path, `bbf_rev_ref` outputs need `abi == BBF_STORAGE_SYNC_ABI` and `size >= sizeof(bbf_rev_ref)`.
Revision identity is `(kind, id, rev, sha256)`, `sha256` = SHA-256 of the RFC 8785 (JCS) form of `data`; the
tombstone digest is that of JSON `null`.

Statuses: scope of another workspace `BBF_E_FORBIDDEN`; record absent from the workspace `BBF_E_NOT_FOUND`; record of
another brand `BBF_E_FORBIDDEN`; stale base `BBF_E_CONFLICT`; tombstone `BBF_E_STATE`; invalid data `BBF_E_ARG` /
`BBF_E_FORMAT`; store authority refuses `BBF_E_FORBIDDEN` (`bb_stg_authz`, before any outcome); workspace below
schema 10 `BBF_E_STATE`; page out of bounds or invalid cursor `BBF_E_ARG` (§1a); stub configuration (no SQLite) `BBF_E_NOT_IMPLEMENTED` for every function that needs a store (a failing `bbf_rev_ref` gate is `BBF_E_ARG` first, as in the real build), while `bbf_research_source_key` answers exactly as in the real build.

## 1a. Bounded retrieval (PH04-DISC-I02, admission point DA-1, option L-B)

Replaces the unbounded list / history of PH04-DISC-I01. No creation cap: a brand may hold any number of records and
tombstones; every record and every revision stays reachable, one bounded page at a time.

| Item | Rule |
|---|---|
| Result | `{"items":[...],"next_cursor":"<opaque>"\|null}` (owned, `bbf_free`); empty listing `{"items":[],"next_cursor":null}` |
| Page size | `max_items` 1..`BBF_RESEARCH_PAGE_MAX` (100); 0, negative or > 100 is `BBF_E_ARG` (never clamped) |
| Response size | the whole page string is at most `BBF_RESEARCH_PAGE_BYTES_MAX` (1 048 576) bytes; a page ends early only at an item boundary; an item can never exceed it (record ceiling 262 144 bytes) and would be refused `BBF_E_INTERNAL`, never cut |
| No truncation | whenever an item remains after a page, `next_cursor` is non-null; a non-null cursor never comes with an empty page; following cursors until `null` reaches every item exactly once |
| List order | each record's latest revision by its position `scope_seq` in the dense, strictly increasing revision sequence of its (workspace, brand, kind), descending: **last change first**, total, independent of wall-clock timestamps (equal instants or a clock stepped back cannot tie or reorder) |
| List snapshot | the first page fixes S = the scope's highest `scope_seq`; every page answers each record's latest revision with `scope_seq <= S`. Revision rows are append-only and positions never reused, so a traversal returns exactly the records that existed at S, each once, in the revision that was its head at S; creates, updates and deletes made during the traversal (any handle, any thread) are seen by the next traversal. A snapshot revision is a real stored `(rev, sha256)`; once superseded, using it as a base is `BBF_E_CONFLICT` as always |
| `include_deleted` | 0 omits records whose snapshot revision is a tombstone; 1 includes them (`deleted_at` set, `data: null`, rev = base + 1, digest of JCS `null`) |
| History | revisions of one record keyed by `rev`, oldest first; append-only, so a traversal never moves or repeats a revision and a revision appended meanwhile (update or tombstone) appears on a later page |
| Cursor | list `rl1.<S>.<after>.<tag>`, history `rh1.<after_rev>.<tag>`, ≤ 95 bytes (`BBF_RESEARCH_CURSOR_MAX` 96 with NUL), canonical decimals; `tag` = first 32 hex of SHA-256 over the listing shape (workspace, brand, kind, include_deleted or record id) and the digests of the revisions it stands on. `NULL` or `""` = first page |
| Cursor validation | malformed, over-long, altered, of another scope / kind / include_deleted / record / listing type, or not backed by this store's revisions (e.g. after `bbf_store_restore`): `BBF_E_ARG` `invalid_cursor`, nothing returned — start from the first page. Scope check, schema and record scope (`NOT_FOUND` / `FORBIDDEN`) come first, as before |
| Scope isolation | every page query is filtered by the caller's own scope; positions are per (workspace, brand, kind), so a cursor carries nothing about another brand's activity; the tag binds, it is not a secret and grants nothing |
| Storage | m0010 `research_revision.scope_seq` (NOT NULL, ≥ 1), unique index `research_revision_scope(workspace_id, brand_id, kind, scope_seq)`, trigger `research_revision_seq` (a revision takes exactly the next position of its scope). Still step 10, still provisional |
| Local UI | `bb_rs_list_json` follows `next_cursor` (pages of 100) to the end and parses one array of the traversal's snapshot; a page error refuses the whole list (never a partial list); a cursor that does not advance is refused |

Evidence: RS-L / RS-H (`test_storage_research`), RS-K (`test_storage_research_key`, both configurations).

## 2. Data shapes (`blueberry.research.*.v1`, exact member rules)

Unknown members are refused (`BBF_E_ARG`): a record can never claim a provider basis, a provider metric or an
availability check the product did not perform.

**session** — `title` (1..200 cp, required), `status` (`open`|`archived`, required), `topic` (0..500), `notes`
(0..2000, multi-line), `content_id` (Uuid|null; must be a live content item of the same brand), `source_ids`
([Uuid], ≤ 200, each a live source of the same brand when added).

**source** — `url` (required; http/https, ≤ 2048 bytes, no userinfo, no spaces; **fixed at create**), `label`
(1..500, required), `basis` (`user_provided` only — G01 BLOCKED, no provider basis exists; **fixed at create**),
`media_type` (`reel`|`image`|`carousel`|`article`|`video`|`other`|`unknown`), `availability` (`not_checked`|
`user_reported_reachable`|`user_reported_unreachable`), `verification` (`unverified`|`user_verified`),
`author_label` (0..200), `note` (0..2000), `metrics` (object|null of `views`,`likes`,`comments`,`saves`,`shares`, each
null or a whole number ≥ 0, ≤ 15 digits; a missing metric is null and is never shown as 0), `metrics_basis`
(`user_entered`, required when any metric is present), `observed_on` / `checked_on` (Date|null), `tags` (≤ 20
distinct tokens, 1..40 cp, no whitespace / comma).

**finding** — `session_id` (Uuid, required, live session of the same brand, **fixed at create**), `topic` (1..200,
required), `intent` (`hook`|`format`|`story`|`fact`|`audience`|`cta`|`observation`|`other`), `text` (1..2000,
required), `status` (`draft`|`ready`), `source_ids` ([Uuid], ≤ 20, live sources of the same brand when added).

## 3. Source identity

One **live** source per (workspace, brand, canonical key) — a partial unique index on `research_head`. The key is
computed by storage from `data.url` without any network access. **PH04-DISC-INT01 (C-2): only established
equivalences merge two spellings**; anything else keeps them apart, because keeping one page as two sources is the
safe direction and merging two pages refuses the second one as a duplicate.

| Rule | Applies to | Basis |
|---|---|---|
| scheme and host lower-cased; empty path = `/`; percent-escapes upper-cased | every host | RFC 3986 §6.2.2 |
| the scheme's **own** default port removed (`https` :443, `http` :80); the other scheme's port is kept (`http://h:443/` ≠ `https://h/`) | every host | RFC 3986 §6.2.3 |
| empty fragment `#` and a text-fragment directive `#:~:text=…` removed; **any other fragment kept** (`#/post/1` ≠ `#/post/2`) | every host | the directive is browser highlighting only |
| `utm_*`, `fbclid`, `gclid` removed; every other parameter kept, in order | every host | campaign / click tags, never page identity |
| scheme kept in the key (`http://x/` ≠ `https://x/`) | every host other than the named platforms | — |
| scheme folded to https; a leading `www.` / `m.` removed; fragment removed; one trailing `/` removed | named platforms only: instagram.com, facebook.com, youtube.com, tiktok.com, x.com, twitter.com, threads.net, linkedin.com | HTTPS-only services that redirect http, `www.` and `m.` to one page; fragments there are in-page UI state (`#comments`) |
| `igsh`, `igshid` removed | instagram.com | share tags |
| `si` removed | youtube.com, youtu.be, open.spotify.com | share tags (kept on every other host) |
| subdomains kept (`m.me` ≠ `me`, `www.example.com` ≠ `example.com`) | every host other than the named platforms | — |
| bracketed IPv6 literal accepted and lower-cased; userinfo, spaces/controls/quotes/angle brackets/backslash, non-numeric port, no host refused | every host | — |

The key carries its scheme (`https://instagram.com/reel/ABC123`). No guessing of media identity (`/reel/` and
`/reels/` keep their own keys). Another brand may hold the same key; a tombstone frees it; ids are never reused.
Vectors: RS-I `test_keys` (21 key vectors, 6 pairs that must stay apart, 13 refusals). Adding a platform or a
parameter to these lists is an owner decision recorded here.

**Concurrent creation (C-1).** Two handles (own SQLite connections) creating the same page at the same instant:
`BEGIN IMMEDIATE` serialises them; exactly one is `BBF_OK`, the other `BBF_E_CONFLICT` with the winner's id in
`out_id`; one live source and one revision per key (RS-X `test_race`, 12 rounds, two spellings of one page).

## 4. Isolation, authority, provenance

- Every row binds `workspace_id` **and** `brand_id` (foreign keys); `bb_stg_check_scope` gates every call.
- Another workspace → `NOT_FOUND`/`FORBIDDEN`; another brand → `FORBIDDEN` for read, update, delete, citation and
  session link (test_storage_research RS-W / RS-B; test_ui_discovery DT-06).
- Authority: `bb_stg_authz` on every write (linked workspace without a confirmed role, or a viewer role, refuses —
  RS-A). The UI writes only on an unlinked local workspace (the Calendar rule) until the coordinated authority lands.
- Provenance: append-only `research_revision` (immutability triggers, parent-digest chain, `changed_fields`),
  `research_head` names exactly one stored revision, no resurrection, rows never deleted.
- Archived brand (C-7, existing rule, no new rule): `BrandData.archived_at` is a brand attribute, not an authority
  boundary. Storage validates its shape and nothing in storage or the native contract (1.5.0, and 1.6.0 on `3c5b00ea`) reads it to refuse a read or write;
  the product has no archive action for brands in this version. Discovery behaves exactly like Content and Brand
  Profile on the same scope: records stay bound to the brand, reads and writes stay available, the scope check and
  `bb_stg_authz` decide. RS-AB asserts that parity, so a future archive rule changes Content, Brand Profile and
  Discovery together (owner decision, outside this slice).
- Handoff wording (C-6, open): the preview says research is local; once linked-workspace authority lands, the brief it
  writes is a synced entity and the preview must say so then.

## 5. Planning handoff (no new planning store)

`bb_rs_handoff_build` prepares a BriefData delta from a session's READY findings (topic from the session; hook /
audience / cta from the first ready finding of that intent, **only where the brief has no text**) and appends
`{label,url}` references of cited and session sources that are https, live and not yet referenced (≤ 20). It is
written only through the Content Workspace brief write `bb_brief_save` with the exact base rev + sha256 the preview
was built against; a stale brief is `BBF_E_CONFLICT` and nothing is overwritten (DT-09; real-window DW-U).

**Compatibility with the promoted baseline (PH04-DISC-INT01, 2026-12-11).** The branch is forward-integrated with
`phase03/integration` @ `33631e176d03702f22b77a5499a60167804af8bd` (BB-PLAN-BRAND-INT01: Board/Content Detail W04 +
Brand Profile W05 promoted) by a merge commit; the five textual conflicts were resolved as the union:
`src/storage/CMakeLists.txt` (real and stub source lists: `bbf_content_policy*.c` and `bb_stg_research.c` /
`bbf_storage_research_stub.c`), `src/ui/CMakeLists.txt` (`bb_content_policy.c bb_brand.c bb_shell_brand.c` and
`bb_shell_discovery.c bb_discovery.c`), `src/ui/bb_router.c` (available set `BRAND-01`, `AUTH-04` and `DISC-01..03`),
`src/ui/bb_shell.c` (topbar header actions of Content, Calendar, Brand and Discovery in one block; dispatch
`BRAND-01`, `AUTH-04`, then Discovery), `tests/ui/test_ui_router.c` (integrated list of **20** available routes).
No other file needed a decision; EN/FA strings merged without duplicate keys.
- Brief handoff: `bb_brief_find`, `bb_brief_save`, `bb_content_list_json` are unchanged on `33631e17`; `bb_cnt_row`
  only gains `tag`/`ntags`, which Discovery does not read; the W04 content policy adds no migration and does not
  gate brief writes. Verified on the integrated tree by DT-09 and the real-window DW-U run.
- Brand Profile: Discovery binds to the `brand` entity and `bbf_scope` only and does not read BRAND-01; the W05
  suites (`test_ui_brand`, `test_ui_brand_bounds`, storage brand/policy suites) pass on the integrated tree.
- Archived brand (C-7): see §4.
- UIA: `bb_uia_selftest_win32.c` on `33631e17` is the pre-W06 file; this branch carries the W06 implementation
  (PR #119, adopted byte-identical with its shell wiring), so the integrated tree has exactly one invoke mechanism.
  W06 is still unpromoted; when it lands, the file is identical and needs no resolution.
- Agent (AGENT-01) and Calendar (PLAN-02) are unchanged and stay available.

**Second forward integration: `3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb`.** `phase03/integration` moved again on
2026-12-11 19:21 +0330 (PH05-DS-INT03: NATIVE-1.6.0-AND-DIRECTOR-INTEGRATED, `BBF_CONTRACT_VERSION` 1.6.0 with the
Content Domain N-1..N-13 public forms, Director Studio engineering configuration). Merged as `e6953cc6`; three
textual conflicts resolved as the union: `src/storage/CMakeLists.txt` (N-1..N-13 public forms and stubs +
`bb_stg_research.c` / `bbf_storage_research_stub.c`), `src/ui/bb_shell.c` and `src/ui/bb_shell_priv.h`
(`bb_shell_selftest_invokes` of the W06 UIA invoke **and** `bb_shell_selftest_observe` of the Director self-test
observers; the self-test loop auto-merged with both hooks). `3c5b00ea` changes no migration, no
`bb_uia_selftest_win32.c`, no `bb_content.{c,h}` and adds `DIR-03` only under the `BB_ENG_DIRECTOR_STUDIO`
engineering configuration (default OFF), so the default available set stays the 20 routes above. Discovery does not
use the N-1..N-13 forms; `BBF_STORAGE_SYNC_ABI` stays 1; the research header remains outside the contract.

## 6. G01 — unavailable provider operations

Topic / Hashtag / Watchlist / Web research, public Reels search, "My Instagram posts", provider metrics, outlier
scores, pattern analysis and the Format library stay **disabled** with the G01 reason in EN and FA (UIA state:
disabled; DT-03, window UIA TSVs). Storage refuses any basis other than `user_provided`. Nothing is fetched,
scraped, downloaded or sent; no live research data is produced or shown. "Open source" hands the link to the
user's browser only.

## 7. Migration inventory (workspace database)

| Step | Name | Reversible | Origin |
|---|---|---|---|
| 1 | 0001_identity | no (base) | Phase 02 |
| 2 | 0002_operations | while empty | Phase 02 |
| 3 | 0003_pin_verify | while empty | Phase 02 |
| 4 | 0004_pin_installed | while empty | Phase 02 |
| 5 | 0005_sync | no (backfill hook) | Phase 03 |
| 6 | 0006_corrections | no (table rebuild, fk_off) | Phase 03 |
| 7 | 0007_obsolete_failed | no | PH03-INT02 R3 |
| 8 | 0008_unknown_exit | no | PH03-C03 |
| 9 | 0009_revision_provenance | no | PH03-W02-I01 |
| **10** | **0010_research** | **while `research_revision` is empty** | **PH04-DISC-I01 (candidate, provisional number)** |

Step 10 (`src/storage/migrations/m0010_research.h`): additive only — `research_revision` (with `scope_seq`,
PH04-DISC-I02), `research_head`, two indexes (`research_revision_scope` is UNIQUE on `(workspace_id, brand_id, kind,
scope_seq)`), the partial unique identity index and the immutability / chain / sequence / no-resurrection triggers. Steps 1..9 are
unchanged (bytes and checksums verified on open). One `BEGIN IMMEDIATE` transaction; the engine writes and verifies a
`pre-migration-v9-to-v10-<ms>.db` backup first. Down (`M0010_DOWN`) drops both tables and is allowed only when
`research_revision` holds no row; with data the rollback is the verified pre-migration backup (`bbf_store_restore`).

**Consequence of restoring the pre-migration backup (B-2, corrected).** `bbf_store_restore` replaces the **whole
workspace database** with the backup file. Restoring `pre-migration-v9-to-v10-*.db` therefore returns the entire
workspace to the instant before the 9 → 10 upgrade: **every write made after the upgrade is reverted**, not only
research records — content items created or edited, briefs (including briefs written by the Discovery handoff),
Brand Profile edits, calendar entries, settings and sync-outbox state. Authority recorded in the backup is not
revived (it is reset on restore, PH03-W02-I02-R01 B-2).
**Way back.** Before replacing anything, restore verifies the backup and writes a verified `pre-restore-<ms>.db`
snapshot of the live database in the workspace's backup directory. Restoring that snapshot with
`bbf_store_restore` brings the post-upgrade state back exactly (schema 10, every revision and digest unchanged);
that restore in turn keeps its own `pre-restore` snapshot of the reverted state. Nothing in the recovery subsystem
was changed for this; RS-X `test_restore_consequence` verifies both directions with a handoff-shaped brief, a content
edit, a new content item and research records written after the upgrade.

**Numbering.** Of the 34 open PRs on 2026-12-11 only #121 touches `src/storage/migrations/` or `bb_stg_migrate.c`;
no other branch claims step 10, and the promoted baselines `33631e17` and `3c5b00ea` still end at step 9. The number stays **provisional**: the coordinated contract change decides it. If
another step is admitted first, this step is renumbered (name, registry row, `BBF_STORAGE_SCHEMA_RESEARCH`, backup
file name in tests) without changing its statements; a workspace already at a provisional 10 is an engineering
workspace and is not a supported upgrade path.

### Verified migration behaviour (test_storage_research)

| Case | Evidence |
|---|---|
| 9 → 10 upgrade keeps data, writes verified pre-migration backup, research API refused at 9 (`BBF_E_STATE`) | RS-R `test_migration` |
| process killed inside the step-10 transaction (`storage.migrate.v10.mid`, `storage.migrate.v10.before_commit`): schema 9 intact, no research tables, no registry row; next open applies step 10 once | RS-D `test_migration_crash` |
| empty step 10: `bbf_store_rollback_plan_json` reversible; `bbf_store_downgrade(9)` OK; v9 data kept; research API refused; next open re-applies 10 | RS-D `test_migration_rollback` (1) |
| step 10 with data: plan not reversible (reason names `research_revision`), `bbf_store_downgrade` `BBF_E_UNSUPPORTED` and nothing changed; `bbf_store_restore(pre-migration backup)` returns schema 9 with v9 data; re-upgrade yields empty research tables | RS-D `test_migration_rollback` (2) |
| crash between revision and head of a research write leaves nothing; the write can be made again | RS-R `test_restart` |
| restart: records survive close / reopen; pages show the same records on a new handle | RS-P, DT-10 |
| restore consequence: after the upgrade a brief (handoff shape), a content edit, a new content item and research records are written; restoring the pre-migration backup reverts **all** of them (schema 9); restoring the `pre-restore` snapshot returns them with identical rev + sha256 (schema 10) | RS-X `test_restore_consequence` |

## 8. Not in this delta

No `contracts/v1` schema, no wire message, no server table, no outbox kind, no Agent tool (`discovery.search` stays
unavailable under G01; `discovery.add_reference` stays a server-tool proposal of the agent bridge). No admission.
