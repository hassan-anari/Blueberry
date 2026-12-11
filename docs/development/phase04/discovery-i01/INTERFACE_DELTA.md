# PH04-DISC-I01 — Interface delta and migration inventory (PROPOSED, NOT ADOPTED)

Status: **CANDIDATE**. This document describes what the Discovery foundation adds. It does **not** admit
`bbf_storage_research.h`, the `blueberry.research.*.v1` shapes or workspace schema step 10 into a contract.
Admission and the final migration number belong to the next coordinated native contract change (owner decision).
Nothing here changes native contract 1.5.0, `BBF_STORAGE_SYNC_ABI` (1), `bbf_rev_ref`, `contracts/v1`, the wire,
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
| `bbf_research_list_json(s, sc, kind, include_deleted, err)` | envelopes of the scope's brand | newest update first |
| `bbf_research_history_json(s, sc, kind, id, err)` | revisions oldest first | `[{rev,sha256,parent_sha256,op,deleted,changed_fields,created_at,data}]` |
| `bbf_research_source_key(url, out, err)` | canonical source key (pure, no network) | §3 |

Kinds: `research_session`, `research_source`, `research_finding`. These are **not** admitted `common.v1`
EntityKinds (`entity_head` CHECKs the admitted kinds) and never enter `sync_outbox`.

Conventions follow `bbf_storage_sync.h` 1.5.0: UTF-8, owned `char*` (`bbf_free`), `err` may be NULL, out-parameters
cleared on every path, `bbf_rev_ref` outputs need `abi == BBF_STORAGE_SYNC_ABI` and `size >= sizeof(bbf_rev_ref)`.
Revision identity is `(kind, id, rev, sha256)`, `sha256` = SHA-256 of the RFC 8785 (JCS) form of `data`; the
tombstone digest is that of JSON `null`.

Statuses: scope of another workspace `BBF_E_FORBIDDEN`; record absent from the workspace `BBF_E_NOT_FOUND`; record of
another brand `BBF_E_FORBIDDEN`; stale base `BBF_E_CONFLICT`; tombstone `BBF_E_STATE`; invalid data `BBF_E_ARG` /
`BBF_E_FORMAT`; store authority refuses `BBF_E_FORBIDDEN` (`bb_stg_authz`, before any outcome); workspace below
schema 10 `BBF_E_STATE`; stub configuration (no SQLite) `BBF_E_NOT_IMPLEMENTED`.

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
computed by storage from `data.url` without any network access: scheme dropped (http and https are one page); host
lower-cased, leading `www.` / `m.` removed, default port removed; userinfo refused; fragment removed; tracking
parameters (`utm_*`, `igsh`, `igshid`, `fbclid`, `gclid`, `si`) removed, other parameters kept in order;
percent-escapes upper-cased; trailing `/` of a non-root path removed. No guessing of media identity (`/reel/` and
`/reels/` keep their own keys). Another brand may hold the same key; a tombstone frees it; ids are never reused.

## 4. Isolation, authority, provenance

- Every row binds `workspace_id` **and** `brand_id` (foreign keys); `bb_stg_check_scope` gates every call.
- Another workspace → `NOT_FOUND`/`FORBIDDEN`; another brand → `FORBIDDEN` for read, update, delete, citation and
  session link (test_storage_research RS-W / RS-B; test_ui_discovery DT-06).
- Authority: `bb_stg_authz` on every write (linked workspace without a confirmed role, or a viewer role, refuses —
  RS-A). The UI writes only on an unlinked local workspace (the Calendar rule) until the coordinated authority lands.
- Provenance: append-only `research_revision` (immutability triggers, parent-digest chain, `changed_fields`),
  `research_head` names exactly one stored revision, no resurrection, rows never deleted.

## 5. Planning handoff (no new planning store)

`bb_rs_handoff_build` prepares a BriefData delta from a session's READY findings (topic from the session; hook /
audience / cta from the first ready finding of that intent, **only where the brief has no text**) and appends
`{label,url}` references of cited and session sources that are https, live and not yet referenced (≤ 20). It is
written only through the Content Workspace brief write `bb_brief_save` with the exact base rev + sha256 the preview
was built against; a stale brief is `BBF_E_CONFLICT` and nothing is overwritten (DT-09; real-window DW-U).

**Compatibility with the promoted Planning and Brand implementation (checked 2026-12-11).** `phase03/integration`
is identical to this slice's base `d64b27b4` (compare: 0 ahead / 0 behind), so the promoted implementation is the
base itself: Content Workspace briefs (`bb_brief_find` / `bb_brief_save`, W01/W02), Calendar W03-A, the `brand` entity
and `bbf_scope` workspace + brand UUIDs. Discovery uses exactly those, unchanged. Brand Profile W05 (#110 / #114),
Board/Detail W04 (#108) and Plan Builder W06 (#119) are open Draft PRs, **not promoted**; Discovery does not read the
BRAND-01 profile and does not depend on them. Expected integration touch points with those drafts (text only, no
behavioural conflict found): `assets/i18n/*.json`, `src/ui/bb_router.c`, `src/ui/bb_shell.c`,
`src/ui/bb_shell_priv.h`, `tests/ui/CMakeLists.txt`, and for W04/W06 `src/ui/bb_content.{c,h}` (Discovery calls
only `bb_brief_find`, `bb_brief_save`, `bb_content_list_json`, `bb_cnt_rows_all`). W06 introduces the opt-in UIA
invoke (`bb_uia_walk_start_invoke`, `bb_shell_selftest_invokes`); this slice **adopts W06's implementation
unchanged** (byte-identical `src/ui/bb_uia_selftest_win32.c`, the same shell wiring) instead of a second
implementation, so the two merge without an API conflict. Re-check the brief API at final integration if W04/W06 are
promoted first.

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

Step 10 (`src/storage/migrations/m0010_research.h`): additive only — `research_revision`, `research_head`, two
indexes, the partial unique identity index and the immutability / chain / no-resurrection triggers. Steps 1..9 are
unchanged (bytes and checksums verified on open). One `BEGIN IMMEDIATE` transaction; the engine writes and verifies a
`pre-migration-v9-to-v10-<ms>.db` backup first. Down (`M0010_DOWN`) drops both tables and is allowed only when
`research_revision` holds no row; with data the rollback is the verified pre-migration backup (`bbf_store_restore`),
which by definition drops the research records written after the upgrade and keeps everything of steps 1..9.

**Numbering.** Of the 34 open PRs on 2026-12-11 only #121 touches `src/storage/migrations/` or `bb_stg_migrate.c`;
no other branch claims step 10. The number stays **provisional**: the coordinated contract change decides it. If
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

## 8. Not in this delta

No `contracts/v1` schema, no wire message, no server table, no outbox kind, no Agent tool (`discovery.search` stays
unavailable under G01; `discovery.add_reference` stays a server-tool proposal of the agent bridge). No admission.
