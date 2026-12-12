# PH07-PUB-I01 / I02 / INT01 / INT02 / INT03 — acceptance matrix (self-verification; the independent acceptance is separate)

## PH07-PUB-INT03 — canonical emission adoption (status READY-FOR-PUBLISHING-FINAL-ADMISSION)

Final executable: `42023cadc4310af705a77b7b0c446cc28433f40e` = adoption merge `5977244cd68d79e620ed1aca4dcfd49675b14343`
(parents `720f08e9` Publishing INT02 records, `416fc06f` BB-SYNC-I02 records over corrected checkpoint `44df926b`) plus a
workflow-only commit (Publishing workflow suite count 7 → 10). Both commits were created through the git data API with
the local SHAs reproduced exactly (`same_sha=True`, tree equality checked). Change description: EMISSION_ADOPTION.md.

### 1. Product behaviour on the canonical boundary (three ownership states)

`tests/ui/test_pub_boundary.c` INT03-C, on the real registration rows (no test classes), diagnostics read from
`bb_stg_emit_held_json` / `bb_stg_emit_summary_json`:

| Marker | Checks |
|---|---|
| `INT03-C registry rows ... done` | exactly three `PH07-PUB` rows; one classification each; schema / marker / `hold_cond` byte-equal to `BB_STG_PUB_DRAFT_SCHEMA`, `pubown/asset/`, `BB_STG_PUB_UNRESOLVED_SQL("h.kind","h.id","h.workspace_id")`; refusal tokens |
| `INT03-C unresolved held ownership_unresolved, dependants held, link refused done` | unlinked: link refused `publication_asset_unresolved: asset <id> (ownership_unresolved, class publication_asset_unresolved)`, nothing queued, still local, only the referenced export counted unresolved, nothing adopted. Linked before the upgrade: export op held `ownership_unresolved`, draft op `local_only`, an ordinary brief written afterwards accepted, durable and held `dependency`; push and Phase 02 claim send nothing of them; all three ops stay `pending` |
| `INT03-C Allow it to sync released unchanged in original order done` | the resolution rewrites no op (snapshot of op_id, seq, entity, rev, kind, sha256, idempotency key, payload, base, changed_fields identical); the export and the dependent brief are released, sent in `seq` order, byte-identical; the draft stays `local_only` |
| `INT03-C Keep on this device local_only precedence done` | marker `by: user_resolution`; held reason becomes `local_only` (explicit local wins over unresolved); never sent; op not rewritten or discarded |

All earlier markers (PUB-T01..T13, PB-B1/B2/M1/F01/F02, INT01-A/A2/C, INT02-L ×4) pass unchanged in outcome; PB-B1 04
also asserts the canonical reason `local_only`. Reused unchanged INT02 evidence: composer UI and localization captures,
INT01 attach/recovery/duplicate/hashtag behaviour (same code, same markers green on the new executable).

### 2. Local verification (aarch64 Linux, gcc, ASan/UBSan/LSan debug; release `-O3 -Werror`)
- `test_pub_boundary` 736/0 (release 707/0); `test_storage_emit` 65/0, `test_storage_emit_hold` 108/0,
  `test_storage_emit_conc` 51/0 (debug and release).
- Storage label 30/30 suites (incl. `qa_int02_storage_boundary_copy`, `test_storage_batch`, `test_storage_policy_api`).
- UI label 45/45 suites (incl. `test_ui_router` with the 20-route available set, `test_ui_plan_w06`, `test_ui_publish`,
  `test_ui_i18n`); `test_ui_overlay` 113/0 run directly (its ctest timeout is too short under sanitizers on this host).

### 3. Negative controls (each applied alone to `5977244c` sources, `test_pub_boundary` rebuilt under ASan/UBSan; restored source 736/0)

**45/45 detected.** Re-targeted per CONSUMER_ADOPTION §2.5: NC-B1a → row `publication_draft` (R1), NC-B1b → row
`publication_asset` (R2), NC-L2 → row `publication_asset_unresolved` (R3); NC-L3, NC-L1, NC-B1d, NC-L0 → rows R4, R5,
R6, R8; new R7 (marker prefix) and E1–E3 (the canonical sites, to show the maintained regressions discriminate them).
NC-A2/A3/B5–B8 re-anchored where the code moved (`bb_stg_local_only`, reserved namespaces, `BB_STG_EMIT_REF_*`). The
other 27 INT01/INT02 controls are unchanged. The INT02 second guard alone (`bb_stg_pub_unresolved_check` removed) is no
longer a control: the canonical link check refuses first by design.

| # | Control | Result | Failed checks | Sanitizer |
|---|---|---|---|---|
| 0 | NC-B1a/R1 publication_draft row removed (link queues and push sends the local draft) | detected (rc=1) | 26 | 0 |
| 1 | NC-B1b/R2 publication_asset row removed (marked exports synchronise) | detected (rc=1) | 23 | 0 |
| 2 | NC-L2/R3 publication_asset_unresolved row removed (unresolved ops of a linked-before workspace sent) | detected (rc=1) | 12 | 0 |
| 3 | NC-L3/R4 unresolved predicate never matches (silent reclassification to ordinary) | detected (rc=1) | 12 | 0 |
| 4 | NC-L1/R5 unresolved row loses the Publishing refusal token (EN/FA reason mapping) | detected (rc=1) | 2 | 0 |
| 5 | NC-B1d/R6 local-only rows lose the Publishing dependency token | detected (rc=1) | 3 | 0 |
| 6 | NC-R7 marker row keyed on a forgeable prefix (pubown/ namespace mismatch) | detected (rc=1) | 23 | 0 |
| 7 | NC-L0/R8 bb431339 behaviour (unresolved row and Publishing guard both removed) | detected (rc=1) | 34 | 0 |
| 8 | NC-E1 link queue no longer excludes local-only (canonical E1 site) | detected (rc=1) | 46 | 0 |
| 9 | NC-E2 push claim ignores held ops (canonical E2 site) | detected (rc=1) | 12 | 0 |
| 10 | NC-E3 Phase 02 claim ignores held ops (canonical E3 site) | detected (rc=1) | 6 | 0 |
| 11 | NC-A2 every registry-backed asset classified publication-local (I02 classification) | detected (rc=1) | 17 | 0 |
| 12 | NC-A3 ownership namespace not reserved (a caller can forge the marker) | detected (rc=1) | 14 | 0 |
| 13 | NC-B5 substring reference detection restored (link + write) | detected (rc=1) | 12 | 0 |
| 14 | NC-B6 field-agnostic exact match (any string member is a reference) | detected (rc=1) | 12 | 0 |
| 15 | NC-B7 RevisionRef ids not treated as references | detected (rc=1) | 1 | 0 |
| 16 | NC-B8 reference check fails open on a query error | detected (rc=1) | 24 | 0 |
| 17 | NC-B1c local-only writes allowed while linked | detected (rc=1) | 2 | 0 |
| 18 | NC-B2a attach in two commits (registry row committed before the entity) | detected (rc=1) | 15 | 0 |
| 19 | NC-B2b publication attach not idempotent (case a removed) | detected (rc=1) | 12 | 0 |
| 20 | NC-B2c deleted content not refused (UI + storage checks removed) | detected (rc=1) | 7 | 0 |
| 21 | NC-M1a uniqueness check removed | detected (rc=1) | 6 | 0 |
| 22 | NC-M1b resolution ignores what the user saw | detected (rc=1) | 5 | 0 |
| 23 | NC-F01 preview as one paragraph (pre-I02) | detected (rc=1) | 11 | 0 |
| 24 | NC-F02 tile title not bounded | detected (rc=1) | 2 | 0 |
| 25 | NC-A1 bbf_asset_register returns the existing record for a content id (I02 behaviour restored) | detected (rc=1) | 3 | 0 |
| 26 | NC-C1 file hashed inside the workspace write lock | detected (rc=1) | 1 | 0 |
| 27 | NC-C2 identity not re-verified inside the transaction | detected (rc=1) | 7 | 0 |
| 28 | NC-C3 recovery scan never stats (missing files reported recoverable) | detected (rc=1) | 2 | 0 |
| 29 | NC-C4 recovery scan unbounded (max_rows ignored) | detected (rc=1) | 2 | 0 |
| 30 | NC-C5 duplicate list capped at 16 (I02 cap restored) | detected (rc=1) | 6 | 0 |
| 31 | NC-C6 Keep buttons share one control id (no per-row scope) | detected (rc=1) | 1 | 0 |
| 32 | NC-D1 hashtag paragraph laid out as one UAX#9 paragraph (I02) | detected (rc=1) | 14 | 0 |
| 33 | NC-D2 hashtag paragraph forced LTR | detected (rc=1) | 4 | 0 |
| 34 | NC-D3 isolates written into the published/clipboard bytes | detected (rc=1) | 12 | 0 |
| 35 | NC-A4 publication attach adopts an unmarked registry row (pre-correction case b restored) | detected (rc=1) | 24 | 0 |
| 36 | NC-A5 recovery scan marks unowned entities publication-owned (adoption by scan) | detected (rc=1) | 16 | 0 |
| 37 | NC-C7 duplicate rows show the raw ISO timestamp (reorders in an RTL row) | detected (rc=1) | 4 | 0 |
| 38 | NC-L4 Keep-on-device ignores synchronisable references | detected (rc=1) | 11 | 0 |
| 39 | NC-L5 Keep-on-device ignores a possibly sent op | detected (rc=1) | 4 | 0 |
| 40 | NC-L6 substring detection (a free-text mention makes an asset unresolved) | detected (rc=1) | 10 | 0 |
| 41 | NC-L7 resolution record ignored (Allow sync never releases) | detected (rc=1) | 8 | 0 |
| 42 | NC-L8 Keep-on-device writes no ownership marker | detected (rc=1) | 10 | 0 |
| 43 | NC-L9 composer does not list unresolved exports | detected (rc=1) | 6 | 0 |
| 44 | NC-L10 a deleted draft no longer protects the export it used | detected (rc=1) | 7 | 0 |

### 4. CI on the final executable `42023cad` (attempt 1, all success)

| Workflow | Run | Result |
|---|---|---|
| phase07-pub-i01 (push) | 49000326332 | success: Windows x64 release + debug-asserts, 10 suites incl. canonical emission/hold/concurrency, every PUB/PB/INT01/INT02-L/INT03-C marker, 21+ window captures |
| phase03-build (workflow_dispatch, ref = `42023cad`; a workflow-only push does not match its paths filter) | 49000471343 | success: stubs 76/76, release 186/186, debug-asserts 186/186 (MinGW-w64, `-Werror`) |
| phase03-win-e2e (push) | 49000326317 | success (desktop ↔ real backend over TLS) |
| phase03-e2e (push; Linux E2E incl. `test_e2e_sync_emit`) | 49000326289 | success |
| contracts-v1 (push) | 49000326282 | success |

On the adoption merge `5977244c` (same `src/`, `tests/`): phase03-build 48997980031 success (stubs, release,
debug-asserts), phase03-win-e2e 48997980094, phase03-e2e 48997980150, contracts-v1 48997980134 success;
phase07-pub-i01 48997980071 passed every suite and marker and failed only the suite-count assertion (7 expected, 10 run),
corrected in `42023cad`. server-ci is not affected (no server change by Publishing) and is not re-run.

Artifacts (run 49000326332): `blueberry-pub-i01-win64-42023cadc431` `sha256:ef69026ae822192edff96f3bc0352fd273402a025b03d386a6b5709f51aa620c`;
`blueberry-pub-i01-evidence-release-1` `sha256:20fd1a27f2c570fd3802efe7c6e334b60407bac400cbf24a04c593a8a3a807fb`;
`blueberry-pub-i01-evidence-debug-asserts-1` `sha256:50cbb7199d0e151e753c94b563a0489b3dd51fbc4ff9211258aa1a34609a0e66`.

### 5. Boundaries kept
- `git diff 416fc06f 42023cad -- src/storage/bb_stg_emit.h src/storage/bb_stg_emit.c src/storage/bb_stg_emit_stub.c contracts server include` is empty: no canonical-interface, contract, pin, server or provider change.
- No Native 1.7.0, Analytics, Discovery or promoted-baseline change; no forward integration onto `phase03/integration`.
- PUB-CR-01/02 remain NOT ADMITTED.

### Disposition (INT03)
READY-FOR-PUBLISHING-FINAL-ADMISSION. Remaining genuine blockers are owner steps outside this work package (HANDOFF.md).

## PH07-PUB-INT02 — legacy ownership boundary, INT01 records, shared emission adoption (status PUBLISHING-MODULE-CLOSURE-COMPLETE)

Final executable source: `688ee4310c7c9036811e220150333b44661dc18d` (pushed through the GitHub API in 7 parts:
`3e927786` → `79933074` → `de728262` → `4369f3ba` → `c2827867` → `6b2c0789` (each `[skip ci]`) → `688ee431`; every
pushed file's SHA-256 equals the local file and the remote `src/ tests/ assets/ .github/` trees equal the local ones).
Base: INT01 executable `bb431339d3d24245bff4ec8c2848cc9d277ba8d6`. Records are docs-only `[skip ci]` commits after it.

### 1. Legacy ownership boundary (INT02-L)

**Verified gap on `bb431339`.** A local publication draft written by the I02 composer references (`media[].asset_id`) an
export a pre-INT01 attach left as registry row + `asset` entity without the `pubown/asset/<id>` marker. INT01 classified
that entity as an ordinary admitted asset (recovery disposition `unowned`), so a later `bb_sync_link` queued it and push
sent its fingerprint and display name. Reproduced locally as control NC-L0 (the INT02 gate and hold removed): the link
succeeds and queues 8 ops including the ambiguous export.

**Change (storage-private, no public API, no contract change).**

| Item | Where | Behaviour |
|---|---|---|
| Unresolved class | `BB_STG_PUB_UNRESOLVED_SQL`, `bb_stg_policy.h` | an `asset` with no marker, no `pubown/resolution/<id>`, never acknowledged, referenced through a reference field (`BB_STG_REF_COND`) by any revision of a local draft of the same workspace (deleted drafts included) |
| Link refusal | `bb_stg_pub_unresolved_check`, called by `bb_sync_link` after the dependency check | `BBF_E_STATE` `publication_asset_unresolved: asset <id> ...`; nothing linked or queued; EN/FA `sync.link_refused_publication_unresolved` on the workspace page |
| Hold | `BB_STG_PUB_EMIT_HOLD_SQL` = local-only OR unresolved, at the link queue, push claim and Phase 02 claim (the three existing sites; no new filter) | a workspace linked before the upgrade keeps the op a pre-INT01 build queued: not sent, not discarded |
| Explicit resolution | `bb_stg_pub_resolve_asset` (`bb_storage_pub.h`), `bb_pub_asset_resolve`, composer panel `pub.unres.*` | **Keep on this device**: marker `{"owner":"publication",...,"by":"user_resolution"}` (refused `publication_asset_possibly_sent` for an op `in_flight`/`unknown`/`succeeded`, `publication_local_dependency` when synchronisable data references it). **Allow it to sync**: baseline sync. Both write `pubown/resolution/<id>` once, in one transaction; nothing deleted, no row/entity/draft/file written |
| Unchanged | — | admitted `bbf_asset_register` (byte-identical since INT01), every unmarked asset no draft references, free-text mentions, explicit ownership, structural references, atomic attach, recovery dispositions, duplicate resolution, hashtag units |

**Tests** (`tests/ui/test_pub_boundary.c`, markers required by the workflow):
- `INT02-L link refused until resolved, Allow sync done` — listing (only the referenced export; not an unrelated unmarked
  asset, not a free-text mention); link refused + reason + nothing queued; restart; recovery scan adopts nothing; asset
  head, draft head, registry row, `asset_event` count unchanged; reserved namespace; invalid / unneeded resolutions
  refused; draft deleted → still refused; Keep refused while a brief references the export; Allow sync → link, export
  pushed with the brief, admitted and free-text assets pushed, no draft id or `publication_draft.v1` body.
- `INT02-L Keep on this device done` — marker by `user_resolution`, local-only list, link proceeds, export never queued.
- `INT02-L linked before the upgrade held until resolved done` — queued op held on push and Phase 02 claim, not discarded;
  `unknown` op refuses Keep; Allow sync releases it.
- `INT02-L composer resolution done` — panel, file name, both buttons (UIA), out-of-range row refused, Keep resolves, panel gone.

### 2. Local verification of `688ee431` (Linux aarch64, gcc 14.2, Debug + asserts + fault injection, ASan/UBSan/LSan)

| Suites | Result |
|---|---|
| test_pub_boundary | 666/0, clean (release `-O3 -Werror` build: 637/0) |
| 26 storage/QA suites (all `test_storage_*` incl. authority_writer_private and policy_api, qa_int02_storage_boundary_copy, test_qa_w02_r01r02) + test_pub_boundary | 26/26 |
| 38 UI suites (all `test_ui_*` except overlay and the Windows-only window test), incl. agent, agent_l02, local_action, agent_bidi (the INT01 base carries `6432b12a`: no LSan leak any more) | 38/38 |
| test_ui_overlay | 113/0, clean (run directly; it exceeds the ctest timeout under ASan on this 2-core sandbox) |

### 3. Negative controls — remaining INT01 controls and the INT02 controls (41/41 detected)

Each mutation applied alone to `688ee431`, `test_pub_boundary` rebuilt (ASan/UBSan/LSan) and run. Every control exits 1 with
ordinary check failures and no sanitizer report; `git diff src` is empty after the run; the restored source passes 666/0.
Controls 0–10 are the I02 set re-run on this source (0, 1 re-targeted at `BB_STG_PUB_EMIT_HOLD_SQL`); 8 (NC-M1b) and 11–29
are the INT01 controls left unfinished at INT01 (NC-M1b and NC-B6 had mutation-script defects — an unused-variable
`-Werror` and an unterminated string — fixed in the script only); 30–40 are new.

| # | Control | Mutation | Result | First failing check |
|---|---|---|---|---|
| 0 | NC-B1a | link queues local-only (filter removed) | FAIL 660/6 | draft op queued on link |
| 1 | NC-B1b | push claims held ops (claim filter removed) | FAIL 662/4 | push body carries the held draft op |
| 2 | NC-B1c | local-only writes allowed while linked | FAIL 657/9 | draft update while linked not refused |
| 3 | NC-B1d | link dependency check removed | FAIL 660/6 | link with a synced reference to a draft not refused |
| 4 | NC-B2a | attach in two commits (registry row committed before the entity) | FAIL 651/15 | injected failure leaves a registry row |
| 5 | NC-B2b | publication attach not idempotent (case a removed) | FAIL 654/12 | duplicate attach mints a new id |
| 6 | NC-B2c | deleted content not refused (UI + storage checks removed) | FAIL 659/7 | attach to deleted content succeeds |
| 7 | NC-M1a | uniqueness check removed | FAIL 660/6 | second handle's draft not refused |
| 8 | NC-M1b | resolution ignores what the user saw | FAIL 661/5 | stale duplicate resolution not refused |
| 9 | NC-F01 | preview as one paragraph (pre-I02) | FAIL 655/11 | Persian paragraph not RTL |
| 10 | NC-F02 | tile title not bounded | FAIL 664/2 | fitted tile name wider than 88 px |
| 11 | NC-A1 | bbf_asset_register returns the existing record for a content id (I02 behaviour restored) | FAIL 659/3 | admitted bbf_asset_register answers the old record |
| 12 | NC-A2 | every registry-backed asset classified publication-local (I02 classification) | FAIL 647/19 | admitted registry-backed entity refused (classified local-only) |
| 13 | NC-A3 | ownership namespace not reserved (a caller can forge the marker) | FAIL 652/14 | pubown/ marker forgeable through bbf_ws_setting_set |
| 14 | NC-B5 | substring reference detection restored (link + write) | FAIL 654/12 | free-text UUID refuses the link |
| 15 | NC-B6 | field-agnostic exact match (any string member is a reference) | FAIL 654/12 | non-reference member refuses the link |
| 16 | NC-B7 | RevisionRef ids not treated as references | FAIL 665/1 | RevisionRef reference to a draft accepted |
| 17 | NC-B8 | reference check fails open on a query error | FAIL 646/20 | query error does not refuse |
| 18 | NC-C1 | file hashed inside the workspace write lock | FAIL 665/1 | other handle blocked during the hash |
| 19 | NC-C2 | identity not re-verified inside the transaction | FAIL 659/7 | changed file attached without re-verification |
| 20 | NC-C3 | recovery scan never stats (missing files reported recoverable) | FAIL 664/2 | missing file reported recoverable |
| 21 | NC-C4 | recovery scan unbounded (max_rows ignored) | FAIL 660/2 | scan examines more than max_rows |
| 22 | NC-C5 | duplicate list capped at 16 (I02 cap restored) | FAIL 660/6 | 40 duplicates not listed |
| 23 | NC-C6 | Keep buttons share one control id (no per-row scope) | FAIL 665/1 | Keep buttons not distinct (1 of 40) |
| 24 | NC-D1 | hashtag paragraph laid out as one UAX#9 paragraph (I02) | FAIL 652/14 | Persian-first hashtag line not split into units |
| 25 | NC-D2 | hashtag paragraph forced LTR | FAIL 662/4 | units not in RTL visual order |
| 26 | NC-D3 | isolates written into the published/clipboard bytes | FAIL 654/12 | published bytes carry isolates |
| 27 | NC-A4 | publication attach adopts an unmarked registry row (pre-correction case b restored) | FAIL 642/24 | unmarked registry row adopted by the attach |
| 28 | NC-A5 | recovery scan marks unowned entities publication-owned (adoption by scan) | FAIL 650/16 | recovery scan marks an unowned entity |
| 29 | NC-C7 | duplicate rows show the raw ISO timestamp (reorders in an RTL row) | FAIL 662/4 | raw ISO stamp rendered in a duplicate row |
| 30 | NC-L1 | link gate removed (unresolved export not refused) | FAIL 647/19 | link with an unresolved export not refused |
| 31 | NC-L2 | emission hold without the unresolved reason (ops of a linked-before workspace sent) | FAIL 664/2 | linked-before workspace pushes the held export op |
| 32 | NC-L3 | link proceeds and silently keeps the export local (silent reclassification) | FAIL 647/19 | link proceeds without the user's choice |
| 33 | NC-L4 | Keep-on-device ignores synchronisable references | FAIL 655/11 | Keep-on-device accepted while a brief references the export |
| 34 | NC-L5 | Keep-on-device ignores a possibly sent op | FAIL 662/4 | Keep-on-device accepted for a possibly sent op |
| 35 | NC-L6 | substring detection (a free-text mention makes an asset unresolved) | FAIL 658/8 | free-text mention listed as unresolved |
| 36 | NC-L7 | resolution record ignored (Allow sync never releases) | FAIL 661/5 | Allow sync never releases the link |
| 37 | NC-L8 | Keep-on-device writes no ownership marker | FAIL 660/6 | Keep-on-device leaves the export unmarked |
| 38 | NC-L9 | composer does not list unresolved exports | FAIL 660/6 | composer lists no unresolved export |
| 39 | NC-L10 | a deleted draft no longer protects the export it used | FAIL 659/7 | deleted draft no longer protects its export |
| 40 | NC-L0 | bb431339 behaviour (link gate and unresolved hold both removed) | FAIL 646/20 | link proceeds and queues 8 ops including the ambiguous export |

### 4. INT01 records — CI on `bb431339` reused (no rerun)

All ten runs on `bb431339d3d24245bff4ec8c2848cc9d277ba8d6` completed successfully (attempt 1 unless noted):

| Workflow (event) | Run | Jobs | Conclusion |
|---|---|---|---|
| phase07-pub-i01 (push) | [48836315109](https://github.com/hassan-anari/Blueberry/actions/runs/48836315109) | [release](https://github.com/hassan-anari/Blueberry/actions/runs/48836315109/job/150163933316), [debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48836315109/job/150163932895) | success |
| phase03-build (push) | [48836315170](https://github.com/hassan-anari/Blueberry/actions/runs/48836315170) | release 179/179, debug-asserts 179/179, stubs 75/75 | success |
| phase03-build (pull_request, merge `be82efc17bad`) | [48836322293](https://github.com/hassan-anari/Blueberry/actions/runs/48836322293) | release 179/179, debug-asserts 179/179, stubs 75/75 | success |
| phase03-win-e2e (push / PR) | [48836315116](https://github.com/hassan-anari/Blueberry/actions/runs/48836315116) / [48836322090](https://github.com/hassan-anari/Blueberry/actions/runs/48836322090) | Windows desktop ↔ real backend over TLS | success / success |
| phase03-e2e (PR) | [48836322088](https://github.com/hassan-anari/Blueberry/actions/runs/48836322088) | e2e | success |
| server-ci (PR) | [48836322239](https://github.com/hassan-anari/Blueberry/actions/runs/48836322239) | test, compose | success (attempt 2) |
| contracts-v1 (push / PR) | [48836315351](https://github.com/hassan-anari/Blueberry/actions/runs/48836315351) / [48836322092](https://github.com/hassan-anari/Blueberry/actions/runs/48836322092) | contracts | success / success |
| qa-phase03-backend-validation (PR) | [48836322149](https://github.com/hassan-anari/Blueberry/actions/runs/48836322149) | qa | success |

phase07-pub-i01 counts (release / debug-asserts): test_pub_boundary 511/0 / 540/0, test_ui_publish 210/0, test_ui_publish_window
43/0 (21 Win32 captures, 8/8 UIA walks), test_ui_content 154/0, test_ui_content_bounds 1280/0, test_ui_router 388/0,
test_ui_i18n 4697/0. INT01 artifacts (zips downloaded; SHA-256 equals the GitHub digest):

| Artifact | SHA-256 (zip) |
|---|---|
| `blueberry-pub-i01-win64-bb431339d3d2` (3,066,533 B; `blueberry.exe` `15ff58a9d2279af78833fb000660a3388f432ec85ec6eb92045701d7d0a620b9`, `--version` `source=bb431339…`, Release, asserts 0, fault injection 0) | `e36c68b92eff6d5bf65b4d665afbdfc10019d2f38dcc74fce40bf94c70a55616` |
| `blueberry-pub-i01-evidence-release-1` | `2b9f7e7949d8d203a32537a1bd2c89d0095697335fae86e4b767fd680501c2ce` |
| `blueberry-pub-i01-evidence-debug-asserts-1` | `f0bcd3b07ccae21c3b9e5f4fea3722b709a0142a22242a2dfd51ae8972976697` |
| `blueberry-ph03-win64-bb431339d3d2` (phase03-build push) | `2d7a828fe4026e90ea1fdab31d62d12d6ddc914c475fb0cbb9e6cbe0772b11c7` |

### 5. Shared emission adoption — not available

PR #119 head `e690237f` has no canonical emission filter (only `bb_stg_plan_link_gate`; A-D1 open in ADMISSION04). Not
adopted; no second filter created. Exact requirements: `EMISSION_ADOPTION.md`.

### 6. CI on `688ee431` (push, head-exact, attempt 1)

| Workflow | Run | Jobs | Conclusion |
|---|---|---|---|
| phase07-pub-i01 | [48955464188](https://github.com/hassan-anari/Blueberry/actions/runs/48955464188) | [release](https://github.com/hassan-anari/Blueberry/actions/runs/48955464188/job/150572291547), [debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48955464188/job/150572291087) | success |
| phase03-build | [48955464161](https://github.com/hassan-anari/Blueberry/actions/runs/48955464161) | release 179/179, debug-asserts 179/179, stubs 75/75 | success |
| phase03-win-e2e | [48955464224](https://github.com/hassan-anari/Blueberry/actions/runs/48955464224) | Windows desktop ↔ real backend over TLS | success |
| contracts-v1 | [48955464181](https://github.com/hassan-anari/Blueberry/actions/runs/48955464181) | contracts | success |

phase07-pub-i01 counts (release / debug-asserts): test_pub_boundary 637/0 / 666/0 with all four INT02-L markers,
test_ui_publish 210/0, test_ui_publish_window 43/0 (21 captures, 8/8 UIA), test_ui_content 154/0, content_bounds 1280/0,
router 388/0, i18n 4713/0 (16 new EN/FA keys). Artifacts (downloaded; zip SHA-256 = GitHub digest):

| Artifact | SHA-256 (zip) |
|---|---|
| `blueberry-pub-i01-win64-688ee4310c7c` (3,069,960 B; `blueberry.exe` `bbf50e0e8f0d692d01297c0967e3fd1163aa173792c3a242384975a32fe0c04c`, `--version` `source=688ee431…`) | `cc00cf6a0a20abed5b1536889e35a17df2e80bdc73a3a7bc8fb5c4c421941d88` |
| `blueberry-pub-i01-evidence-release-1` | `d61e7fbee11de4b2aae8f35d5ea766e9a994eca022611654479f7eef3de4a40c` |
| `blueberry-pub-i01-evidence-debug-asserts-1` | `6b2f5cab2a26bd5f75eadffb7c103bc7aa9c4007bff12280c5198b698cde1b9e` |
| `blueberry-ph03-win64-688ee4310c7c` (phase03-build) | `439adcbb238cc3a67c7f9558a1070624f25fcbab9168303b5f6fba425b7818ec` |

**No pull_request runs for `688ee431`.** `phase03/integration` moved today (PH06-MS-INT03, head `3e6a2517`) after the
`bb431339` PR runs, so PR #120 is `dirty` again. Forward integration onto the new base is an owner/integration step
and was not done here.

### Disposition (INT02)
**PUBLISHING-MODULE-CLOSURE-COMPLETE.** Not READY-FOR-PUBLISHING-FINAL-ADMISSION: that needs the canonical emission
filter. PUB-CR-01/02 remain NOT ADMITTED; no contract, provider, promotion or merge.

---

## PH07-PUB-I02 — boundary closure (scoped re-acceptance of QA verdict PH07-PUB-QA01 items 1–4)

Final executable source: `0037a859786b7459da601565749a245914a1a417`, branch `phase07/pub-i01-publishing-composer`, Draft PR
[#120](https://github.com/hassan-anari/Blueberry/pull/120) into `phase03/integration`. Previous accepted-for-review source
`e8c2ec0` (records `c8c2f631`); QA01 verdict CHANGES REQUIRED (QA-B1, QA-B2, QA-M1, PUB-F01). Pushed through the
GitHub API as eight commits, all but the last two `[skip ci]` part commits:
`11a8b8eb` → `afaae6b8` → `c19e13af` → `9454df4a` → `26a2d5f9` → `97611e49` → `9986dd97` (complete implementation) →
`0037a859` (release `-O3 -Werror` fix in `tests/ui/test_pub_boundary.c` only; no product change). Every pushed file's
SHA-256 equals the local file, and the remote tree `e60f3b3f8cd0` equals the local tree. Later commits are records only.
New test: `tests/ui/test_pub_boundary.c` (REAL SQLite storage with the storage test hooks, REAL publishing service and
headless shell; 235 checks with fault injection, 220 without). No provider, no network, no server, no Instagram.

| QA obligation | Change | Test (markers required by the workflow) | Result |
|---|---|---|---|
| 1. QA-B1 sync boundary | Local-only classification in storage (`bb_stg_policy.h`): a `document` with any `blueberry.publication_draft.v1` revision, an `asset` with a device-local registry row. `bb_sync_link` never queues them. Push and the Phase 02 claim never send their ops (pre-I02 ops held, not discarded). Local writes of them are refused while linked or paused (`publication_local_only`). A link or synchronisable write that references them is refused (`publication_local_dependency`). The draft schema is immutable. | PB-B1 01-03 (link after local drafts + exports; restart before link; pause/resume, logout/resume, writes while linked), 04 (held pre-I02 op), 05-06 (dependency refusal EN/FA; schema immutability). The push carries no draft/asset id and no `publication_draft.v1` body. Admitted content, documents and assets are still pushed. | PASS |
| 2. QA-B2 atomic attach | `bb_pub_attach_export` writes the registry row and the asset entity in ONE storage transaction. Registration of a content's file is idempotent: the same file returns the same id, and an orphan left by a pre-I02 attach is adopted. Deleted, other-brand, unknown and invalid content is refused at the service and in storage. The storage binding check is `publication_asset_binding`. | PB-B2 refusals + duplicates; orphan adoption; injected failure after register / after entity / before commit (nothing written, no orphan); crash in a child process at 4 boundaries (neither row after recovery); disk full through the fault VFS (`BBF_E_DISK_FULL`, nothing written); a real storage refusal between register and create. | PASS |
| 3. QA-M1 one live draft | Storage refuses a second live draft for a content item inside the write transaction (`BEGIN IMMEDIATE`; `publication_draft_exists`, `BBF_E_CONFLICT`). Existing duplicates are listed in the composer (`pub.dup.*`); the user keeps one; the others are deleted at their exact revision in one transaction; a changed list refuses the whole resolution. | PB-M1 race (two handles; two processes started together: exactly one wins, exits `0 3`), PB-M1 resolution (kept/removed, stale choice refused, history kept). | PASS |
| 4. PUB-F01 per-paragraph bidi | The preview lays out each `\n` paragraph with its own first-strong direction (`bb_pub_paragraphs` + `CUI_DIRECTION_AUTO`); logical and clipboard text unchanged. | PB-F01; Win32 re-captures (below). | PASS (see residual note) |
| PUB-F02 bounded tile name (tracked, fixed here) | `bb_fit_text` ellipsizes the tile file name inside the tile; the full name stays the UIA name. | PB-F02; Win32 FA light 1600x1000 shows `travel-....mp4` inside the tile. | PASS |
| 5. Re-run phase07-pub-i01 and phase03-build on the corrected SHA | — | CI table below | PASS (push, head-exact) |

Mixed Persian/English re-capture (release evidence, `ui-window-pub/`), reviewed by eye: in `PUB-SOC-03_reel_fa-light_1600x1000`
and `PUB-SOC-03_reel_en-dark_1280x720` the preview now shows the Persian line right-to-left and
`Spring forest tours: DM "tour" for dates.` left-to-right with its period and quotes in place. A Latin-only hashtag
paragraph (`#hyrcanian`, carousel FA light 1280x720) is laid out LTR. **Residual:** a single hashtag paragraph that
starts with a Persian tag (`#طبیعتگردی #travel #kooch`) is one RTL paragraph, so under UAX #9 its Latin tags show as
`travel #kooch#`. This is the standard result for that paragraph, not a regression; isolating each tag in the
preview is a follow-up for the UI backlog.

### Linux sanitizer run on the final source (`0037a85`)
aarch64, gcc 14.2, Debug + `BB_ASSERTS` + `BB_FAULT_INJECTION`, `-fsanitize=address,undefined -fno-sanitize-recover=undefined`,
`ASAN_OPTIONS=detect_leaks=1:abort_on_error=1`, `BB_SOURCE_SHA=0037a859786b7459da601565749a245914a1a417`.

| Suites | Result |
|---|---|
| test_pub_boundary | 235/0, clean |
| test_ui_publish | 210/0, clean |
| test_ui_content / test_ui_content_bounds | 155/0, 1282/0, clean |
| test_ui_router / test_ui_i18n | 379/0, 3823/0, clean |
| test_ui_shell / test_ui_workspace / test_ui_a11y | 101/0, 137/0, 70/0, clean |
| other UI suites: services 84, live_services 99, settings 55, settings_store 25, foundation 47, header 373, present 170, calendar 268, calendar_pref 208, calendar_lifetime 60, contract 70, tokens 339, theme 61, icons 430, icondir 62, jobs 31, idle 54, loading 36, motion 94, paths 35, context 9, textedit 22, sysdll 28 | all /0, clean |
| test_ui_overlay | 113/0, clean (333 s under ASan on the slow aarch64 sandbox; the ctest 300 s timeout expired, so it was run directly to completion) |
| storage (23): core 115, migrate 92, outbox 130, assets_pins 62, settings 89, faults 51, ext 68, pkgreg 192, membership 185, winpaths 47, measure 15, m0005 184, contract 591, sync 151, revision 217, stage 178, d1 63, i02r01 107, m0006 253, m0007 124, m0008 295, qa_int02_storage_boundary_copy 20, test_qa_w02_r01r02 56 | 23/23, all /0, clean |
| test_ui_agent, test_ui_agent_l02, test_ui_local_action, test_ui_agent_bidi | LSan leak only (functional checks run, the process aborts at exit). Every leak stack is one of the two sites fixed by the canonical Agent lifetime correction `6432b12a` (`tests/ui/agent/bb_agent_fixture.c:87 dupf <- run_json <- ev_run_status`: 31/33/24/3 direct leaks; `bb_ag_block_copy <- save_dialog_open`: 1). `6432b12a` is on `phase03/integration` but not on this branch's baseline `d64b27b4`. No Publishing frame appears in any report. Not attributable to I02; not fixed here. |

### Negative controls (each mutation applied alone to the final source, `test_pub_boundary` rebuilt and run under ASan/UBSan/LSan)
| # | Mutation | Result | First failing checks |
|---|---|---|---|
| NC-B1a | link queues local-only entities (link filter removed) | FAIL 232/3 | draft and attached-asset ops queued on link (`pending_operation` count 1 ≠ 0) |
| NC-B1b | push/claim selects held ops (claim filter removed) | FAIL 233/2 | push body contains the draft id / `publication_draft.v1`; held op leaves `pending` |
| NC-B1c | local-only writes allowed while linked | FAIL 229/6 | draft update while linked not refused (`publication_local_only`) |
| NC-B1d | link dependency check removed | FAIL 229/6 | link with a synced reference to a draft not refused (`publication_local_dependency`) |
| NC-B2a | attach as two commits (pre-I02) | FAIL 226/9 | injected failure leaves a registry row (5 ≠ 4) and an orphan (1 ≠ 0) |
| NC-B2b | registration not idempotent | FAIL 225/10 | duplicate attach mints a new id; `existing` not reported |
| NC-B2c | deleted-content check removed (service + storage) | FAIL 228/7 | attach to a deleted item succeeds and writes a registry row |
| NC-M1a | storage uniqueness check removed | FAIL 229/6 | second handle's first draft not refused (`publication_draft_exists`) |
| NC-M1b | resolution ignores the list the user saw | FAIL 230/5 | stale resolution not refused; a draft removed (live 1 ≠ 2) |
| NC-F01 | preview as one paragraph (pre-I02) | FAIL 232/3 | Persian / English paragraphs not laid out RTL / LTR respectively |
| NC-F02 | tile title not bounded | FAIL 233/2 | fitted name wider than 88 px; no ellipsis |
| — | restored final source (clean rebuild) | PASS 235/0 | — |

All 11 controls are detected (exit 1, ordinary check failures, no sanitizer report). `git status src` is clean after each one.
Script: `mutate.py` + `run1.sh` (outside the repository).

## CI on the final source (`0037a85`)
| Workflow (event) | Run | Job | Conclusion |
|---|---|---|---|
| phase07-pub-i01 (push, head-exact) | [48798798876](https://github.com/hassan-anari/Blueberry/actions/runs/48798798876) | [PUB-I01 Windows x64 release](https://github.com/hassan-anari/Blueberry/actions/runs/48798798876/job/150030940115) | success |
| | | [PUB-I01 Windows x64 debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48798798876/job/150030940435) | success |
| phase03-build (push, head-exact) | [48798798932](https://github.com/hassan-anari/Blueberry/actions/runs/48798798932) | [Windows x64 release](https://github.com/hassan-anari/Blueberry/actions/runs/48798798932/job/150030940689) — 167/167 ctest | success |
| | | [Windows x64 debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48798798932/job/150030940248) | success |
| | | [Windows x64 stubs](https://github.com/hassan-anari/Blueberry/actions/runs/48798798932/job/150030941193) — 70/70 ctest | success |
| phase03-win-e2e (push) | [48798798852](https://github.com/hassan-anari/Blueberry/actions/runs/48798798852) | [Windows desktop <-> real backend over TLS](https://github.com/hassan-anari/Blueberry/actions/runs/48798798852/job/150030940597) | success |
| contracts-v1 (push) | [48798798835](https://github.com/hassan-anari/Blueberry/actions/runs/48798798835) | [contracts](https://github.com/hassan-anari/Blueberry/actions/runs/48798798835/job/150030944267) | success |

All attempt 1. Counts from the evidence: phase07-pub-i01 release and debug-asserts both report test_pub_boundary 235/0
(debug-asserts) / 220/0 (release, fault-injection cases compiled out), test_ui_publish 210/0, test_ui_publish_window
34/0 (16 captures, 6/6 UIA walks), test_ui_content 155/0, test_ui_content_bounds 1282/0, test_ui_router 379/0,
test_ui_i18n 3823/0; 7/7 suites, every PUB-T and PB marker present.

**Pull-request runs.** No pull_request runs started for `0037a85`. While this branch was being pushed,
`phase03/integration` moved to `33631e17` (BB-PLAN-BRAND-INT01, including the Agent lifetime fix `6432b12a`), and
PR #120 now conflicts with it (`mergeable_state: dirty`). The conflicts are in 10 files: `phase03-build.yml`,
`phase03-win-e2e.yml`, `src/ui/CMakeLists.txt`, `bb_router.c`, `bb_shell.c`, `bb_shell_content.c`, `bb_shell_priv.h`,
`tests/ui/CMakeLists.txt`, `test_ui_content.c` and `test_ui_router.c`. The last PR-event runs were on the merge ref
of `9986dd97`, whose product source is identical to `0037a85` (the two differ only by 3 lines in
`tests/ui/test_pub_boundary.c`). Their results were: phase03-win-e2e
[48795375685](https://github.com/hassan-anari/Blueberry/actions/runs/48795375685) success, phase03-e2e
[48795375696](https://github.com/hassan-anari/Blueberry/actions/runs/48795375696) success, server-ci
[48795375781](https://github.com/hassan-anari/Blueberry/actions/runs/48795375781) success, contracts-v1
[48795375741](https://github.com/hassan-anari/Blueberry/actions/runs/48795375741) success, and
qa-phase03-backend-validation [48795375821](https://github.com/hassan-anari/Blueberry/actions/runs/48795375821)
success. phase03-build [48795375622](https://github.com/hassan-anari/Blueberry/actions/runs/48795375622) failed with
the release `-Werror` failure described below.

**Failure fixed in this task (one distinct failure, one fix).** On `9986dd97`, phase07-pub-i01
[48795365318](https://github.com/hassan-anari/Blueberry/actions/runs/48795365318), phase03-build push
[48795365405](https://github.com/hassan-anari/Blueberry/actions/runs/48795365405) and phase03-build PR failed only in
the **release** build. `-O3 -Werror` rejected `tests/ui/test_pub_boundary.c`: `rc` is unused when fault injection is
compiled out, and the tile `cui_rect` may be used uninitialized. The release evidence zips were 7–8 KB, i.e. no tests
ran. This was reproduced with a local Linux Release build. `0037a85` fixes it (no product change); a local release run
gave 220/0, and all CI above is green. In the same push, phase03-win-e2e
[48795365374](https://github.com/hassan-anari/Blueberry/actions/runs/48795365374) and contracts-v1
[48795365292](https://github.com/hassan-anari/Blueberry/actions/runs/48795365292) succeeded.

## Artifacts (final source `0037a85`)
The SHA-256 is the GitHub artifact digest (SHA-256 of the artifact zip). The PUB-I02 zips and two phase03 zips were
downloaded through the public nightly.link proxy (the GitHub artifact endpoint needs auth), and `sha256sum` matched
the digest exactly (marked ✓). Retention 30 days (expire 2027-01-10).

**Deliverable (runnable Windows x64 portable engineering build — unsigned, NOT a release):**

| Artifact | URL | SHA-256 (zip) |
|---|---|---|
| `blueberry-pub-i01-win64-0037a859786b` (2,965,820 B) ✓ | https://github.com/hassan-anari/Blueberry/actions/runs/48798798876/artifacts/16530625460 | `e5c7d3abda68b5bfe42a50e92da3ba631859505277be59c8426b9089894ff07a` |

Contents: `blueberry.exe` (SHA-256 `8947f0f2d9a194284a6b4891dbb8a6ca51622770b63726dd97fc7290772ded12`, equal to
`runnable_exe.sha256` in the release evidence), `BUILD_CONFIG.txt` (`build_type=Release asserts=0 fault_injection=0
source=0037a859786b7459da601565749a245914a1a417`), `ENGINEERING_BUILD.txt`, `licenses/`, `SHA256SUMS.txt`.
`--version` reports `source=0037a859786b7459da601565749a245914a1a417`.

**Evidence (separate artifacts):**

| Artifact | URL | SHA-256 (zip) |
|---|---|---|
| `blueberry-pub-i01-evidence-release-1` (19,685,642 B) ✓ | https://github.com/hassan-anari/Blueberry/actions/runs/48798798876/artifacts/16530585771 | `9cbbb8a3eb929e6bfac7b86d883e013a0d89fe906d45f039fe3db38ba42b084b` |
| `blueberry-pub-i01-evidence-debug-asserts-1` (19,684,695 B) ✓ | https://github.com/hassan-anari/Blueberry/actions/runs/48798798876/artifacts/16530205075 | `861d399fccfc5894011da74f48859ecbd28a039441c968958fba34aa41a49952` |

Supporting artifacts of the same source:

| Run | Artifact | URL | SHA-256 (zip) |
|---|---|---|---|
| phase03-build push | `blueberry-ph03-win64-0037a859786b` (2,900,163 B) | https://github.com/hassan-anari/Blueberry/actions/runs/48798798932/artifacts/16530801017 | `f6ef2beabd3b747c21afac54cd0c4084e50ccfb2d56725404c2914b59ad6a507` |
| phase03-build push | `blueberry-ph03-evidence-release-1` (83,882,372 B) ✓ | https://github.com/hassan-anari/Blueberry/actions/runs/48798798932/artifacts/16530023005 | `0d80afafef738c93d3c3bd7abebce04083631de60e4e442809330b114d5bf467` |
| phase03-build push | `blueberry-ph03-evidence-debug-asserts-1` (83,881,065 B) | https://github.com/hassan-anari/Blueberry/actions/runs/48798798932/artifacts/16529414955 | `c81bf6c41d3e5cd4c9eb2c3e6c8e6d3cf1b565033f4ac03d005315613e57320d` |
| phase03-build push | `blueberry-ph03-evidence-stubs-1` (36,661 B) ✓ | https://github.com/hassan-anari/Blueberry/actions/runs/48798798932/artifacts/16528468005 | `50506e359108c135a82dc722e069182b0fd53a9a8afd83125930ab9aa5ca25e5` |
| phase03-win-e2e push | `phase03-win-e2e-evidence` (18,405 B) | https://github.com/hassan-anari/Blueberry/actions/runs/48798798852/artifacts/16528579107 | `faf473be6837b31dba287e169503cbde5bdd76d9d3a1a96d12703e7e1bf677c9` |
| contracts-v1 push | `contracts-v1-report` (1.08 KB) | https://github.com/hassan-anari/Blueberry/actions/runs/48798798835 | `0e6d1e94601637358437466f2c750a60e068663f390706c41539c432e30f555d` |

## Limitations (I02)
- Engineering evidence only. The Win32 captures and UIA walks run the shipped shell on a hidden native window in CI and
  are not the owner GUI gate (G-OWNER stays open). The build is unsigned and not a release. Media is synthetic.
- PR #120 conflicts with the current `phase03/integration` (`33631e17`, 10 files, listed in the CI section), so
  pull_request runs were not produced for `0037a85`. A rebase or merge of the branch onto the new base is an
  integration step for the owner; it was not done here.
- Publication drafts and attached exports are local-only until PUB-CR-01/02 are admitted. Linking a workspace does not
  carry them; once linked they stay on this device, read-only. A pre-I02 op queued for them stays held (visible in
  `held_ops`) and is never sent or discarded; no in-product purge exists.
- The link dependency check matches ids by substring in revision data (`instr`). It is conservative: it can only
  over-refuse, never leak.
- A pre-I02 orphan registry row is adopted only when the same file (same path string and SHA-256) is attached again.
  Otherwise it stays invisible, because no admitted API lists registry rows by content. Paths are not canonicalised.
  `bbf_asset_register` with a content id now answers the existing record (a behaviour change of the admitted v1.1.0
  function, recorded in PUB-CR-02).
- The duplicate-draft resolution lists at most 16 drafts (more: refused, all kept). Remote/adopt revisions do not
  pass the local uniqueness check; this is moot while drafts never sync. The duplicate-resolution UI is covered
  headlessly (PB-M1) but has no Win32 capture.
- PUB-F01 residual: a hashtag paragraph that starts with a Persian tag is one RTL paragraph, so its Latin tags show as
  `travel #kooch#` (standard UAX #9). The caption lines, the saved text and the copied text are correct.
- The local sanitizer run is Linux aarch64; the Windows CI runs are the authoritative final-source results. The
  sidebar focus scroll and G-OWNER stay tracked outside this gate (QA01).

## Disposition (I02)
**READY-FOR-PUBLISHING-FINAL-ACCEPTANCE** (self-verified; scoped re-acceptance of QA01 items 1–4 pending). QA-B1, QA-B2,
QA-M1 and PUB-F01 (plus PUB-F02) are implemented and covered by `test_pub_boundary`. All 11 negative controls are
detected. Linux ASan/UBSan/LSan is clean for the Publishing, storage and related UI suites (the Agent leaks are the
known `6432b12a` defect). phase07-pub-i01 and phase03-build are green head-exact on `0037a85`, as are
phase03-win-e2e and contracts-v1. PUB-CR-01/02 stay **NOT ADMITTED**. No contract, public header, schema or native
contract version changed, and no baseline was promoted. No live Instagram work. This is not merge approval; the PR
must first be brought up to date with `phase03/integration`.

---

## PH07-PUB-I01 record (source `e8c2ec0`; superseded by I02 above, kept unchanged for the record)

Final executable source: `e8c2ec0a53ec59f18e3d23ea401dd1ecfe3a5203`, branch `phase07/pub-i01-publishing-composer`, Draft PR
[#120](https://github.com/hassan-anari/Blueberry/pull/120) into `phase03/integration` (baseline
`d64b27b4919062ade047cfb8a4f85ea6c2b34fd3`). Later commits are docs-only and marked [skip ci].
Test files: `tests/ui/test_ui_publish.c` (headless, runs on every platform, REAL C storage, 209 checks) and
`tests/ui/test_ui_publish_window.c` (REAL Win32 window, Windows only, 34 checks, 16 captures, 6 UIA walks).
Synthetic media only. No provider, no network, no server.

Result key: **PASS** means the case executed and passed on Windows x64 CI at the final source, in both `release` and
`debug-asserts` (BB_ASSERTS + fault injection), in phase07-pub-i01 run 48777264129 and again inside the full
phase03-build suite (run 48777264021, 166/166). Each PUB-T marker is required by the workflow, which fails if one is missing.

| Required case | Test | What is proven | Result |
|---|---|---|---|
| Exact content identity | PUB-T02 (+T01) | PLAN-04 "Publish" opens `publish/<exact uuid>`. The accessible identity value is id + rev + digest, read from storage. An opener revision that differs from head is stated (readiness WARN) and never switched silently. Unknown, malformed and other-brand ids are refused (PUB-T01). | PASS |
| Select asset / verified export | PUB-T03, PUB-T07b | Attach registers the local file and an asset entity under the same id. Selecting re-hashes the file (SHA-256) and binds the exact asset revision. A later asset revision is detected and must be re-selected. | PASS |
| Caption and hashtags | PUB-T04 | Typed through the real CUI input path (FA + EN). The 2,200-character and 30-hashtag limits are counted on the published text (caption + tag block, including `#tags` inside the caption). Invalid or over-limit input is refused before storage. Nothing is truncated. | PASS |
| Instagram format preview | PUB-T05, window shots | Reel 9:16, Image 4:5 (real image texture), Carousel 4:5 with position, Story disabled (gated). Media rules apply per format. | PASS |
| Persist / reopen drafts | PUB-T06 | Save creates ONE `document` revision (`doc_kind caption`, schema `blueberry.publication_draft.v1`). Re-entry and a second store handle read it back unchanged. | PASS |
| Stale revisions | PUB-T07, PUB-T07b, PUB-T10 | A concurrent draft update makes save fail with `BBF_E_CONFLICT`: the edit is kept, the newer head is untouched, and discard + reload is explicit. A first-draft race is refused. A changed asset revision is detected. A stale autosave cannot be restored. | PASS |
| Authority refusals | PUB-T08, window `linked-readonly` | In a linked workspace the draft is read-only, save is refused before storage, and nothing is written. Storage refuses a viewer (`forbidden`) and an expired cached authority (`permission_unknown`). | PASS |
| Stage policy | PUB-T08 | For approved content the composer asks first and writes nothing while asking. Saving returns the content to `review` (storage OD-CD-04). | PASS |
| Unavailable assets | PUB-T09, window `carousel-missing-file` | Covers a changed file (mismatch), a deleted file (missing), an asset with no local record (not on this device), and a registry/entity fingerprint that differs (different file). Readiness is FAIL and the manual fallback is disabled. | PASS |
| Restart recovery | PUB-T10 | An unsaved edit is autosaved in storage (not as a revision). After the shell and store handle are destroyed and reopened, recovery is offered (not applied silently), restored and saved. The autosave is then cleared. | PASS |
| Manual fallback | PUB-T11 | The clipboard receives exactly the saved draft's publish text, and a folder-open request is made for the verified media file. Both are refused while the draft is not ready or not saved. The stage is unchanged and nothing is marked published. | PASS |
| Local Publishing workspace | PUB-T12, window `SOC-02` | SOC-02 lists only the open brand's local drafts (brand isolation) and opens the composer on the exact id. | PASS |
| EN/FA, light/dark, responsive | PUB-T13 + `test_ui_publish_window` | 18 headless PNGs (EN/FA x dark/light at 1600x1000 and 1280x720, plus state shots). 16 Win32 captures including 1366x768 and 1280x720. 6 UIA walks, all PASS (named = focusable). Reviewed by eye: EN dark/light, FA light compact, carousel missing-file, SOC-02 FA compact, stale-refused. | PASS (cosmetic findings PUB-F01/F02 below) |
| Owner GUI gate G-OWNER | — | Physical owner test on a real desktop | NOT RUN (outside this task) |
| ASan/UBSan | `test_ui_publish` (Linux) | 209/209 in an earlier sandbox at the cp2/cp3 source. Not repeated on the final SHA in this session. | PASS (earlier sandbox; not CI) |

Test counts on the final source (release and debug-asserts identical): test_ui_publish 209/0, test_ui_publish_window
34/0, test_ui_content 155/0, test_ui_content_bounds 1282/0, test_ui_router 379/0, test_ui_i18n 3797/0. Full native
suite 166/166 (release, debug-asserts), 70/70 (stubs). The shell self-test reports 55/55 screenshots and 17/17 UIA walks, gui_exit=0.

### CI on the final source
| Workflow (event) | Run | Job | Conclusion |
|---|---|---|---|
| phase07-pub-i01 (push, head-exact) | [48777264129](https://github.com/hassan-anari/Blueberry/actions/runs/48777264129) | [PUB-I01 Windows x64 release](https://github.com/hassan-anari/Blueberry/actions/runs/48777264129/job/149956245221) | success |
| | | [PUB-I01 Windows x64 debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48777264129/job/149956244631) | success |
| phase03-build (push, head-exact) | [48777264021](https://github.com/hassan-anari/Blueberry/actions/runs/48777264021) | [Windows x64 release](https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/job/149956244526) — 166/166 ctest | success |
| | | [Windows x64 debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/job/149956244563) — 166/166 ctest | success |
| | | [Windows x64 stubs](https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/job/149956243869) — 70/70 ctest | success |
| phase03-build (pull_request, merge ref 6ffceeff14ca) | [48777270980](https://github.com/hassan-anari/Blueberry/actions/runs/48777270980) | [release](https://github.com/hassan-anari/Blueberry/actions/runs/48777270980/job/149956268042) — 166/166 | success |
| | | [debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48777270980/job/149956267662) | success |
| | | [stubs](https://github.com/hassan-anari/Blueberry/actions/runs/48777270980/job/149956268060) | success |
| phase03-win-e2e (push) | [48777264028](https://github.com/hassan-anari/Blueberry/actions/runs/48777264028) | [Windows desktop <-> real backend over TLS](https://github.com/hassan-anari/Blueberry/actions/runs/48777264028/job/149956244427) | success |
| phase03-win-e2e (pull_request) | [48777271075](https://github.com/hassan-anari/Blueberry/actions/runs/48777271075) | [Windows desktop <-> real backend over TLS](https://github.com/hassan-anari/Blueberry/actions/runs/48777271075/job/149956267514) | success |
| phase03-e2e (pull_request) | [48777271179](https://github.com/hassan-anari/Blueberry/actions/runs/48777271179) | [e2e](https://github.com/hassan-anari/Blueberry/actions/runs/48777271179/job/149956267902) | success |
| server-ci (pull_request) | [48777271261](https://github.com/hassan-anari/Blueberry/actions/runs/48777271261) | [test](https://github.com/hassan-anari/Blueberry/actions/runs/48777271261/job/149956268427), [compose](https://github.com/hassan-anari/Blueberry/actions/runs/48777271261/job/149956268862) | success, success |
| contracts-v1 (push) | [48777264232](https://github.com/hassan-anari/Blueberry/actions/runs/48777264232) | [contracts](https://github.com/hassan-anari/Blueberry/actions/runs/48777264232/job/149956245309) | success |
| contracts-v1 (pull_request) | [48777271147](https://github.com/hassan-anari/Blueberry/actions/runs/48777271147) | [contracts](https://github.com/hassan-anari/Blueberry/actions/runs/48777271147/job/149956267884) | success |
| qa-phase03-backend-validation (pull_request) | [48777271079](https://github.com/hassan-anari/Blueberry/actions/runs/48777271079) | [qa](https://github.com/hassan-anari/Blueberry/actions/runs/48777271079/job/149956267847) | success |

All runs are attempt 1. No reruns, no failures, no source fixes were needed after `e8c2ec0`.

### Artifacts
SHA-256 is the GitHub artifact digest (SHA-256 of the artifact zip). The three PUB-I01 zips were downloaded and
`sha256sum` matched the digest exactly. Retention 30 days (expire 2027-01-10).

**Deliverable (runnable Windows x64 portable engineering build — unsigned, NOT a release):**

| Artifact | URL | SHA-256 (zip) |
|---|---|---|
| `blueberry-pub-i01-win64-e8c2ec0a53ec` (2,956,579 B) | https://github.com/hassan-anari/Blueberry/actions/runs/48777264129/artifacts/16520428180 | `d1a03d874867e1d9a6101cb5932a4041540adfaad929bc26a47d6e29a670f868` |

Contents: `blueberry.exe` (SHA-256 `01f43bb2fb49437ad4435a70c69822727fc799412b6275666ca3dd2616f741e1`, equal to
`runnable_exe.sha256` in the release evidence), `BUILD_CONFIG.txt`, `ENGINEERING_BUILD.txt`, `licenses/` (14 files),
`SHA256SUMS.txt`. No screenshots, logs or evidence. `--version` reports `source=e8c2ec0a53ec59f18e3d23ea401dd1ecfe3a5203`.

**Evidence (separate artifacts):**

| Artifact | URL | SHA-256 (zip) |
|---|---|---|
| `blueberry-pub-i01-evidence-release-1` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264129/artifacts/16521730762 | `1e1609819250191a868a5ce2c7b10d94893f681e6858638142ac47e1bb4123f4` |
| `blueberry-pub-i01-evidence-debug-asserts-1` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264129/artifacts/16518268580 | `bbb29378c4ad5468e0638a111cbd44f9a4b6b9fb1e9ae085c31bab597dc826bb` |

Each holds toolchain/configure/build logs, `ctest-pub.log` + JUnit, `pub_summary.txt`, 18 headless `ui/PUB_*.png`,
16 Win32 captures + 6 UIA walks + `manifest.tsv` in `ui-window-pub/`, the shell self-test (`ui-selftest/`, 55 shots,
17 UIA walks), smoke output and `SHA256SUMS.txt`.

Supporting artifacts of the same source (regression; not PUB-I01 deliverables):

| Run | Artifact | URL | SHA-256 (zip) |
|---|---|---|---|
| phase03-build push | `blueberry-ph03-win64-e8c2ec0a53ec` (phase03 build of the same SHA) | https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/artifacts/16520781583 | `0a57ba650543416a71826472d2ff42b07d5c12307683b8e4fd2ac9ea4d2a630c` |
| phase03-build push | `blueberry-ph03-evidence-release-1` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/artifacts/16521287602 | `063c038a94743f69f14f510e17ee05b38d1766210c73892f0ce705c4c078867d` |
| phase03-build push | `blueberry-ph03-evidence-debug-asserts-1` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/artifacts/16521432943 | `45f574009beffe8c55cc3ad538b20439573ad38a63ce3a215f5f72c54cf299fc` |
| phase03-build push | `blueberry-ph03-evidence-stubs-1` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/artifacts/16519312916 | `f7d4f94e3108d5ea496c648e0a5fd3a2ee59560263209102f8d97029a3aeb341` |
| phase03-win-e2e push | `phase03-win-e2e-evidence` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264028/artifacts/16518694816 | `9791e2c90b4a8bbfb26b3abeb9fa5c3dbde285298c881fe87f1eef06847032a4` |
| phase03-e2e PR | `phase03-e2e-evidence` | https://github.com/hassan-anari/Blueberry/actions/runs/48777271179/artifacts/16519434817 | `9e9eac3e071fa2e342640bda58b8bea9f7ea7443b81191cc12935c9ed6ce5f42` |
| server-ci PR | `server-ci-evidence` | https://github.com/hassan-anari/Blueberry/actions/runs/48777271261/artifacts/16519944197 | `1f8ab4f5b05d30109e575dad827e5ed6e64be710ef0be6eced5ff97dbed7f03c` |
| contracts-v1 push | `contracts-v1-report` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264232/artifacts/16519689053 | `2fc1b02ad71dd5264197d4ef588b7625a14d98800adc8ab4d3f77b19d47e3154` |
| qa-phase03-backend-validation PR | `qa-phase03-backend-validation-evidence` | https://github.com/hassan-anari/Blueberry/actions/runs/48777271079/artifacts/16518748524 | `317de5538ca412d758eec38a7327151d4c38b227f9415468d6ed8487f25b3750` |

### Gated items and contract position
Shown as BLOCKED rows or disabled controls. They are never simulated:
Instagram account connection, upload, scheduling, first comment, Stories publishing (DD-011 / BE-009 / SOC-01),
approval requests to a server (W-5), the server publication record (`PublicationRef`), linked-workspace draft sync,
AI caption suggestions.

Contract proposals, **NOT ADMITTED** (see `CONTRACT_PROPOSALS.md`): **PUB-CR-01** for the `blueberry.publication_draft.v1`
document body, and **PUB-CR-02** for the asset entity ↔ local registry binding by identical id. No `contracts/v1/**`,
public header or native contract version changed. contracts-v1 is green on push and PR.

### Limitations and non-blocking findings
- Engineering evidence only. The Win32 captures and UIA walks run the shipped shell on a hidden native window in CI;
  they are not the owner GUI gate (G-OWNER stays open). The build is unsigned and not a release.
- Media is synthetic: a generated PNG gradient and opaque "mp4" bytes. Video frames are not decoded in the preview,
  which says so. Cover frame extraction is not implemented.
- The ASan/UBSan run (209/209, `test_ui_publish`) was done on Linux in an earlier sandbox at the cp2/cp3 source. It
  was not repeated in this session; the Windows CI runs above are the authoritative final-source results.
- PR-event runs build the merge ref `6ffceeff14ca` (e8c2ec0 merged into `phase03/integration`). Push runs are head-exact on `e8c2ec0`.
- Drafts are written only in never-linked local workspaces. Linked workspaces show drafts read-only until PUB-CR-01/02
  are admitted.
- Non-blocking findings from reviewing the screenshots (cosmetic, no data, authority or integrity effect; tracked for
  the next UI pass, not fixed here):
  - **PUB-F01:** In the phone preview, the whole caption takes one paragraph direction from its first strong character.
    In a Persian-first mixed caption, the English line shows its final period on the left, and the hashtag line
    reorders Latin tags under the RTL base (for example, `travel #kooch# …#`). The caption editor sets direction per line.
    The saved and copied text is exact in logical order (PUB-T04/T11); only the preview's visual order is affected.
  - **PUB-F02:** At 1600x1000, a long media filename (`travel-promo-final-r2.mp4`) overflows the selected media tile's
    outline. The "File missing" status chip is truncated with an ellipsis, and the full reason appears under the tiles.

### Disposition (I01, superseded)
Superseded: QA01 returned CHANGES REQUIRED (QA-B1, QA-B2, QA-M1, PUB-F01); closed by I02 above.
**READY-FOR-PUBLISHING-COMPOSER-ACCEPTANCE** (historical). Every required gate is green on the final executable source `e8c2ec0`:
phase07-pub-i01 (release + debug-asserts), phase03-build push and PR (release, debug-asserts, stubs),
phase03-win-e2e push and PR, phase03-e2e, server-ci, contracts-v1 push and PR, and qa-phase03-backend-validation.
The scope is the local Publishing workspace (SOC-02) and the SOC-03 composer as declared in PLAN.md. Live Instagram
capabilities remain gated. This is not merge approval.

Next integration target: one focused independent acceptance of SOC-02/SOC-03 on the deliverable above. After that,
a scoped merge approval into `phase03/integration`. PUB-CR-01/02 go to the next coordinated contract change.
