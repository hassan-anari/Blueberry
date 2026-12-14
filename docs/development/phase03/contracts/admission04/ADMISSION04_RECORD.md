# BB-PRODUCT-ADMISSION04 — Coordinated additive admission preparation

**Status: READY-FOR-BOUNDED-RESEARCH-ADMISSION** (PH04-DISC-I02, 2026-12-12: Discovery DA-1 settled as L-B bounded paging and DA-5 settled in code on #121 `a584f02b`; [DISCOVERY_ADMISSION_PACKAGE.md](DISCOVERY_ADMISSION_PACKAGE.md) §1, §2, §5, §7, §9 updated. Previous: DISCOVERY-ADMISSION-PREPARED.) (preparation only; nothing admitted, merged, promoted or re-pinned; no general Discovery re-audit, no independent admission). Previous status of this record: READY-FOR-COORDINATED-ADMISSION-DECISION. Updated 2026-12-11 with the completed Discovery integration (§D) and the research admission package ([DISCOVERY_ADMISSION_PACKAGE.md](DISCOVERY_ADMISSION_PACKAGE.md)).

Baseline `3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb` (phase03/integration head, PH05-DS-INT03, Native 1.6.0 + Director, `BBF_CONTRACT_VERSION 1.6.0`, domain.v1 1.1.0, compat.v1 1.0.0, workspace schema ends at step 9). Native 1.6.0, its independent contract admission and the baseline promotion are not reopened.

## Input state at preparation (first pass; current state in §D.1)

| Input | Head | Based on | State | Admission use |
|---|---|---|---|---|
| PLAN-03 PR #119 | exec `8ad071c9`, records `e690237f` | `f980c75c` (pre-1.6.0) | QA02 accepted, S-W06-1 conditional AC-1..AC-4 | **Candidate**, after fixes A-D1..A-D3 and forward integration |
| Discovery PR #121 | `e6953cc6` (merge of `3c5b00ea`, 20:25 +0330) | `3c5b00ea` | Foundation accepted on `d623304d`; final admission pending; gating CI on `e6953cc6` still running at preparation (contracts-v1, server-ci, e2e, qa-backend green; phase03-build, win-e2e, phase04-discovery-i01 in progress) | **Conditional candidate** (research API + step 10) |
| Publishing PR #120 | `9bfadd62` | `33631e17` (not on `3c5b00ea`) | QA01 CHANGES REQUIRED → I02 self-verified, re-acceptance pending; phase03-build / win-e2e on `9bfadd62` cancelled | **Not admitted** (outstanding) |
| Analytics PR #123 | `254206ad` (exec `1c12627e`) | `33631e17` (not on `3c5b00ea`) | READY-FOR-ANALYTICS-FOUNDATION-ACCEPTANCE, not accepted | **Not admitted** (outstanding) |

## A — PLAN-03 compatibility delta

### AC review against `8ad071c9`
| AC | Verdict | Notes |
|---|---|---|
| AC-1 schema + server one head | **Met on #119's own base; void after integration** | domain.v1 1.2.0 / compat 1.1.0 / examples / server domain.py consistent at `8ad071c9`. But #119 predates `3c5b00ea`: baseline changed `domain.v1.json` (transcript description), `compat.v1.json` (Agent 1.1.0, still version 1.0.0) and `examples/index.json`. Trial merge onto `3c5b00ea`: these three auto-merge (valid JSON, compat 1.1.0, 56 extensible enums) but every pin breaks: P1_P2 pin conflicts, Agent 1.1.0 pin overrides compat (`78c64d6d…`), QA02-C1 union pins domain `c9ac8dc9…`. Merged digests: domain `377cd4eb…`, compat `61dda17a…`, index `57c5ca40…`. |
| AC-2 native emission gate | **Partially met — defects A-D1, A-D2** | Save/Apply and link gated and tested; push path and freshness are not. |
| AC-3 extensible kind | **Met** | six-value enum, fallback `other`, token pattern aligned, verbatim kept. |
| AC-4 server structural rules | **Met** | reversed / >366 days refused; ≤64 and unique days via schema; 7/7 server tests. |

Record defect (docs): I03_RECORD names the members `horizon_days` / `format`; schema, code and gate use `horizon_kind` / `item_format`. Correct in the admission text.

### Capability freshness and scoping (finding)
- The version lives in the **workspace** setting `sync.server.domain_version`, not bound to server origin or tenant.
- `/capabilities` is read only on sign-in / register / verify / recover (`start_caps`). Not on workspace switch, `sync_now`, stream reconnect or link. The code comment "every reconnect" is not true.
- On workspace switch, workspace B keeps whatever version it last recorded, possibly from another server. A stale `1.2.0` **fails open**. The I03 caveat says only "fails closed when none was recorded".
- On a failed capabilities read the previous in-memory value is kept.
- P14 "reconnect" and "switch" are simulated by writing the setting directly. No test drives `parse_caps` → setting, a workspace switch, or an origin change.

### Old server never receives unsupported PlanData fields — **not yet guaranteed**
- **A-D1 (blocking):** no push-time gate. `bb_sync_push_begin` / `bbf_outbox_claim` send queued plan ops regardless of the recorded version. P14b queues plan ops at 1.2.0, switches to 1.1.0 and never asserts they are held. Those ops reach a 1.1.0 server (PlanData `additionalProperties:false`) and are rejected.
- **A-D2 (blocking):** stale or unscoped version (above). Fix: record `{origin, tenant, domain_version, read_at}` per workspace; invalidate on sign-out, origin change and workspace switch; re-read `/capabilities` before link and at the start of each sync round; unknown or mismatched origin = refuse.
- **A-D3 (blocking for evidence):** add maintained tests on the real online path: switch A↔B with different servers, reconnect 1.2.0→1.1.0 with queued ops held (not sent, not discarded, counted), caps failure, and origin change.
- Recommended shape: reuse Publishing's held-ops mechanism (`held_ops` reason) with a second reason `version_gated` rather than a parallel filter.

### Five candidate native functions (opt-in `include/bbf/bbf_content_batch.h`, all stubbed `BBF_E_NOT_IMPLEMENTED`)
1. `bbf_content_create_staged_batch` (N-14, `board_digest` required)
2. `bbf_plan_approve` (N-15, unlinked only)
3. `bbf_plan_approval_state_json` (N-16)
4. `bbf_board_snapshot_json` (N-14 I02)
5. `bbf_board_digest` (N-14 I02)

### Exact ABI layout (I02 layout only; computed by hand from the header)
| Struct | LP64 (Linux x64) | LLP64 (Windows x64) |
|---|---|---|
| `bbf_batch_expect` | 32 | 32 |
| `bbf_content_batch` | 96, `board_digest` @88 | 96, `board_digest` @88 |
| `bbf_content_batch_result` | 152: created @8, failed_index @16 (8 B), plan_id @24, plan_ref @64 | 152: created @8, failed_index @16 (**4 B**), plan_id @20, plan_ref @64 |
| `bbf_rev_ref` (admitted) | 88 | 88 |

- **A-C1 (condition):** `long failed_index` is the only platform-width field in the candidate. Admitted headers use fixed-width types. Before freezing, change it to `int64_t`; the layout stays 152 on both platforms. Or the owner explicitly accepts `long`.
- **A-C2 (condition):** there is no maintained `sizeof`/`offsetof` regression. BA-01 tests only the abi/size refusal. Add the layout to `tools/contracts/native_abi_test.c` and the `contracts/v1/native` mirror at admission, with the `bb.board_digest.v1` canonical form verbatim.

### Regression evidence (maintained, on `8ad071c9`)
phase03-w06-plan 48819508747 (test_storage_batch 259/259, test_ui_plan_w06 319/319, window 23/23); cr002-linux 48819508884 (ASan 153/154, DLL-13 sanitizer diagnostic only; native 154/154); phase03-build 48819508715; win-e2e 48819508753; server-ci 48819518902 (203/1 skipped).

### CI disposition
- **contracts-v1 pull_request run 48819519047: success, attempt 1. Reused as the contracts evidence for `8ad071c9`.**
- contracts-v1 push run 48819508773: cancelled, attempt 2. **Infrastructure history only:** the 15-minute toolchain timeout in `apt-get install gcc-mingw-w64`, with no validation steps run. Not a failure of the head.
- All of this evidence is for `8ad071c9` on `f980c75c`. The forward-integrated head needs its own gate run.

## B — Coordinated admission inventory

### B.1 Native functions and ABI additions
| Owner | Additions | Admit now? |
|---|---|---|
| PLAN-03 (#119) | 5 functions above; structs `bbf_batch_expect`, `bbf_content_batch`, `bbf_content_batch_result`; constants `BBF_CONTENT_BATCH_MAX 200`, `BBF_BOARD_MAX 10000`, `BBF_BATCH_EXPECT_MAX 10500` | Conditional (A-D1..A-D3, A-C1, A-C2) |
| Discovery (#121) | 7 functions in `bbf_storage_research.h`: create, update, delete, get_json, list_json (bounded page: cursor, max_items), history_json (bounded page: cursor, max_items), source_key; `BBF_STORAGE_SCHEMA_RESEARCH 10`, `BBF_RESEARCH_KEY_MAX 2049`, `BBF_RESEARCH_PAGE_MAX 100`, `BBF_RESEARCH_PAGE_BYTES_MAX 1048576`, `BBF_RESEARCH_CURSOR_MAX 96` | Candidate on `a584f02b` (PH04-DISC-I02); integration blockers closed (§D); DA-1 (L-B) and DA-5 settled in code; DA-2..DA-4, DA-6..DA-8 for the owner |
| Publishing (#120) | No new function. **Behaviour change of admitted `bbf_asset_register` v1.1.0** (idempotent per content file) | No. An admitted-behaviour change cannot ship outside an admitted contract change. |
| Analytics (#123) | None | — |
Unchanged: `BBF_STORAGE_SYNC_ABI 1`, `bbf_rev_ref`, module ABI 1, core API 1, every 1.6.0 prototype.

### B.2 Domain schema changes — one transition
- **domain.v1 1.1.0 → 1.2.0:** only S-W06-1 (`horizon_kind`, `publishing_days`, `item_format`, `blocked_dates`, all optional, `x-since 1.2.0`).
- **compat.v1 1.0.0 → 1.1.0:** the S-W06-1 extensible enums, applied on top of the baseline's Agent 1.1.0 entries. This is the first compat version bump; the Agent entries stay unversioned history.
- Not in this transition: `blueberry.publication_draft.v1`, `blueberry.performance_record.v1`, `blueberry.analytics_findings.v1`, `blueberry.research.*.v1`, a new `DocumentKind`, research `EntityKind`s. Any later one is domain 1.3.0 and is not reserved now.

### B.3 Reader/writer compatibility
- PLAN-03: 1.1 readers ignore nothing (`additionalProperties:false`), so the writer gate (B.4) is the protection. 1.2 readers keep unknown `blocked_dates[].kind` verbatim and fall back to `other`. `horizon_kind` is derived from `horizon` when absent.
- Research shapes refuse unknown members (local only, no wire).
- Publication draft and performance record bodies preserve unknown members (not admitted).

### B.4 Local-only versus synchronized bodies
| Body | Classification | Enforcement point | State |
|---|---|---|---|
| PlanData with S-W06-1 members | Synchronized, version-gated (≥ 1.2.0) | UI Save/Apply + link gate; **push missing** | A-D1 |
| research_session/source/finding | Local-only: own tables, never `entity_head`, never outbox | Storage (structural) | OK |
| document `publication_draft.v1`, bound `asset` | Local-only, held ops | Storage policy: link, push, claim, write | #120 outstanding |
| document `performance_record.v1` | Intended local-only | **UI write gate only** | **Defect AN-D1:** records written while unlinked are queued by `bb_sync_link` and pushed after linking. The test links only an empty workspace. Needs the storage local-only classification (extend `BB_STG_LOCAL_ONLY_SQL`). |

### B.5 Server validation requirements
- domain 1.2.0 writer schema plus `plan_structural_errors` (reversed range, span >366). Server advertises `blueberry.domain` 1.2.0.
- None for research, drafts or records this round.
- Future (not now): server-side one-draft-per-content uniqueness (PUB-CR-01); `PublicationRef` link (ANL-CR-01).

### B.6 Asset ownership and registry bindings
- `bb_pub_attach_export` is the sole binding writer (same-id `asset` entity + registry row in one transaction). This depends on the unadmitted `bbf_asset_register` behaviour change. Cross-device relink is undefined, and there is no registry list by content.
- Discovery sources are not assets (URLs only, no files). Analytics owns no assets. Director packages are unchanged.
- Decision deferred with #120.

### B.7 Research storage and migration numbering
- Workspace DB: baseline steps 1–9 (`m0009_revision_provenance` is admitted and promoted). The only claimant of step 10 among the inputs is `m0010_research` (#121); #119, #120 and #123 add no migration.
- **Proposal: assign step 10 = `0010_research` permanently.** Additive, reversible only while `research_revision` is empty; otherwise rolled back by verified pre-migration backup with the whole-database consequence documented.
- The Planning obligation "schema 9 / m0009" is a release decision on the existing step 9, not a new step. It does not compete for 10.
- Server Alembic chain unchanged: no input adds a server migration.

### B.8 Analytics provenance and findings
- ANL-CR-01: manual_entry, `verified_by_user:true` required, `provider_fetched:false`, null ≠ 0, binding to the exact content (rev, sha256).
- ANL-CR-02: deterministic interchange with caveat "observational; not a causal conclusion", no agent tool.
- Both are recorded as proposals only. Open: dedicated `DocumentKind`; AN-D1; branch not on `3c5b00ea`.

### B.9 Server and independent QA pin reconciliation
Three pins disagree after integration:
1. `F-BACKEND/CONTRACT_DELTA_P1_P2.sha256`: #119 re-pinned it against pre-1.6.0 files.
2. `CONTRACT_DELTA_AGENT_1_1_0.sha256`: overrides compat at `78c64d6d…`.
3. `server/qa_validation/tests/test_qa_contract_compat.py` (QA02-C1 union): domain `c9ac8dc9…`, asserts `blueberry.domain == "1.1.0"`.

**Proposal:** re-pin once, on the forward-integrated #119 head, to the merged digests. Compat becomes the S-W06-1 version in the Phase 03 pin, with the Agent override entry retired or updated in the same commit. The QA copy is re-pinned by QA (independent), not by engineering. Requires owner acknowledgement (I03 caveat).

### Overlapping responsibilities
| Surface | Touched by | Resolution |
|---|---|---|
| `bb_sync_link` / push / claim (`bb_stg_sync.c`, `bb_stg_outbox.c`) | #119 link gate; #120 local-only + dependency + held ops; #123 needs the same | One storage emission filter with reasons `local_only` and `version_gated`; owner: storage |
| `src/ui/bb_uia_selftest_win32.c` | #119 owns; #121 carries it byte-identical (`d22ed39d`) | #119 is the owner; re-checked: blob `d22ed39d` identical on `8ad071c9` and `e6953cc6` (baseline `3c5b00ea` has `400cec8a`) |
| router / `bb_shell.c` / `bb_shell_priv.h` / `test_ui_router.c` | all four | Union; the route list is derived once |
| `assets/i18n/en.json`, `fa.json` | all four | Key-level union, EN/FA parity check |
| `src/storage/CMakeLists.txt`, `tests/storage/CMakeLists.txt` | #119, #121 | Union |
| workflows `phase03-build`, `phase03-win-e2e` triggers | all four | Union of branch triggers |
| `DocumentData` carriers (`doc_kind` + `schema`) | #120 caption, #123 note | One DocumentKind decision later; not now |

Trial merge of `8ad071c9` onto `3c5b00ea`: 10 conflicts (2 workflows, P1_P2 pin, 2 storage/ui CMake lists, router, shell, shell_priv, test_ui_router), all union-type except the pin.

## C — Owner decision record

### Accepted behaviour (no decision needed beyond acknowledgement)
- PLAN-03 AC-1 (on its base), AC-3, AC-4; N-14 atomicity and board digest (QA01/QA02 accepted).
- Discovery foundation (accepted `d623304d`): isolation, authority, provenance, G01 states, local-only research, exact-base brief handoff, restore consequence.
- contracts-v1 PR run 48819519047 reused; push run 48819508773 recorded as infrastructure history.

### Conditional admission
| # | Item | Condition |
|---|---|---|
| OD-1 | N-14..N-16 + board snapshot/digest (D-B1) | Admit as one separate additive transition after 1.6.0 (QA02 option b), once A-D1..A-D3 are fixed and A-C1 and A-C2 are done |
| OD-2 | S-W06-1 → domain 1.2.0, compat 1.1.0 (D-B2) | Same transition; members as prepared; push-time hold proven |
| OD-3 | Research API + step 10 | Gating CI on `e6953cc6` green (run 48830404732 SUCCESS). Admit or amend DA-1..DA-8 as prepared in DISCOVERY_ADMISSION_PACKAGE §9; DA-1 settled as L-B (bounded keyset pages) on #121 `a584f02b`, PH04-DISC-I02 CI run [48951312905](https://github.com/hassan-anari/Blueberry/actions/runs/48951312905) phase04-discovery-i01 **SUCCESS** (5/5 jobs: linux-native full regression, ASan+UBSan, linux-stub, Windows x64 release + debug-asserts); phase03-build 48951317566, phase03-win-e2e 48951317586, phase03-e2e 48951317601, server-ci 48951317573, qa-phase03-backend-validation 48951317639, contracts-v1 48951317567 / 48951312862, all success |
| OD-4 | Migration numbering | Fix step 10 = `0010_research`; the next claimant takes 11 |
| OD-5 | Capacity limits | Confirm: 10 000 board heads, tombstones permanently counted (D-B3, §7.3); 200 items per application; 500 PlanData.items; 10 500 expected heads; 64 blocked ranges; span ≤366; note ≤200; research 200 sources/session, 20 sources/finding, 20 tags, URL ≤2048; research list / history paging: 100 items, 1 MiB per page (L-B, no head cap) |
| OD-6 | Sync transitions | PlanData members are version-gated with a push hold. Research stays local-only (never outbox). Drafts and performance records stay local-only until their own admission, with no upload migration now. |
| OD-7 | Pin reconciliation | One re-pin on the integrated head; QA re-pins its copy independently |
| OD-8 | D-B4, D-B5 | Confirm 200/500; test hook only under `BB_STG_TEST_HOOKS` |

### Unresolved implementation defects
| ID | Where | Defect |
|---|---|---|
| A-D1 | #119 storage push/claim | Queued S-W06-1 plan ops not held when the server is older or unknown |
| A-D2 | #119 `bbf_app_online.c` | Version not scoped to server origin or tenant; not refreshed on workspace switch, sync or reconnect; stale value fails open |
| A-D3 | #119 tests | No real-path freshness/switch/reconnect regression (P14 writes the setting directly) |
| A-C1 | #119 header | `long failed_index` is platform-width |
| A-C2 | #119 contracts | No maintained layout probe for the 3 candidate structs |
| A-R1 | #119 records | Member names in I03_RECORD wrong (`horizon_days`/`format`) |
| AN-D1 | #123 | Performance records leak to the outbox on link (no storage local-only rule) |
| PUB-O1 | #120 | Re-acceptance pending; not on `3c5b00ea`; gating runs cancelled; `bbf_asset_register` behaviour change unadmitted |

### Outstanding inputs (marked, not waited for)
- ~~#121 gating CI on `e6953cc6` in progress.~~ Closed: all gating runs success (§D.1).
- #120 and #123: conditional inputs (§D.4), not admitted.
- #119 forward integration onto `3c5b00ea` and its gate run: not yet done.

### Proposed single transition (for the owner to approve or amend)
One additive admission after Native 1.6.0, containing:
- N-14..N-16 plus board snapshot/digest (5 functions, I02 layout, `int64_t failed_index`);
- domain.v1 1.2.0 and compat.v1 1.1.0 (S-W06-1 only);
- the research API plus workspace step 10;
- one storage emission filter (`version_gated` now; `local_only` reserved for #120 and #123 when they are admitted);
- one pin set.

Excluded: PUB-CR-01/02, ANL-CR-01/02, every Publishing/Analytics source change, any `BBF_CONTRACT_VERSION` bump decision, which is left to the owner (1.7.0 suggested).

(First-pass proposal; superseded by the inventory in §D.3.)

## D — Discovery integration completed (update 2026-12-11)

### D.1 Current input state
| Input | Head | On `3c5b00ea` | State | Use |
|---|---|---|---|---|
| PLAN-03 PR #119 | exec `8ad071c9`, records `e690237f` | No (diverged: 14 ahead, 198 behind) | Unchanged since §A | **Candidate**, after A-D1..A-D3, A-C1, A-C2 and forward integration |
| Discovery PR #121 | exec **`a584f02bf2005527a23cd5f5553f05ea39766c43`** (PH04-DISC-I02 bounded retrieval; earlier exec `e6953cc61aaf55761d12f1d6757baeef0200aa4d`, records `bb5eceb7`) | Yes (0 behind `3c5b00ea`) | PH04-DISC-I02: run [48951312905](https://github.com/hassan-anari/Blueberry/actions/runs/48951312905) phase04-discovery-i01 **SUCCESS** (5/5 jobs: linux-native full regression, ASan+UBSan, linux-stub, Windows x64 release + debug-asserts); phase03-build 48951317566, phase03-win-e2e 48951317586, phase03-e2e 48951317601, server-ci 48951317573, qa-phase03-backend-validation 48951317639, contracts-v1 48951317567 / 48951312862, all success. Earlier `e6953cc6`: run **48830404732 SUCCESS** (4/4). **B-1 and B-2 closed.** | **Candidate** (research API + step 10); DA-1 (L-B) and DA-5 settled; DA-2..DA-4, DA-6..DA-8 for the owner |
| Publishing PR #120 | `bb431339` (forward integration `7c67f959` of `3c5b00ea`; `933972be` states admitted `bbf_asset_register` restored) | Yes (18 ahead, 0 behind) | QA01 CHANGES REQUIRED; re-acceptance pending; checks on `bb431339` still running at this update | **Conditional input** |
| Analytics PR #123 | `254206ad` (exec `1c12627e`) | No (diverged: 9 ahead, 67 behind) | Not accepted; AN-D1 open | **Conditional input** |

### D.2 Discovery blockers
- **B-1 forward integration — closed.** Two merges (`72901a84` of `33631e17`, `e6953cc6` of `3c5b00ea`), conflicts resolved as the union; 20 default routes; research header still outside the 1.6.0 contract.
- **B-2 restore consequence — closed.** Whole-database revert documented in `m0010_research.h` and INTERFACE_DELTA §7; way back via verified `pre-restore` snapshot; RS-X `test_restore_consequence` on all four jobs.
- Accepted foundation (`d623304d`) and the local-only research boundary are not reopened. Research admission package: [DISCOVERY_ADMISSION_PACKAGE.md](DISCOVERY_ADMISSION_PACKAGE.md) (seven functions and ownership, bounded listing, delete/revision, duplicate-source identity, stub, record shapes and provenance, provisional 0010 and restore consequence).

### D.3 Coherent additive transition inventory (PLAN-03 + Discovery)
One additive transition after Native 1.6.0. Nothing below removes or changes an admitted 1.6.0 prototype, struct, constant or behaviour.

| Area | PLAN-03 (#119) | Discovery (#121) | Combined |
|---|---|---|---|
| Opt-in headers | `bbf_content_batch.h` | `bbf_storage_research.h` | two new opt-in headers; no existing public header includes either |
| Functions | 5: `bbf_content_create_staged_batch`, `bbf_plan_approve`, `bbf_plan_approval_state_json`, `bbf_board_snapshot_json`, `bbf_board_digest` | 7: `bbf_research_create`, `_update`, `_delete`, `_get_json`, `_list_json`, `_history_json`, `_source_key` | **12** new functions |
| Structs | `bbf_batch_expect` 32, `bbf_content_batch` 96, `bbf_content_batch_result` 152 (with `int64_t failed_index`, A-C1) | none (uses admitted `bbf_rev_ref` 88) | 3 new structs, layout probe A-C2 |
| Constants | `BBF_CONTENT_BATCH_MAX 200`, `BBF_BOARD_MAX 10000`, `BBF_BATCH_EXPECT_MAX 10500` | `BBF_STORAGE_SCHEMA_RESEARCH 10`, `BBF_RESEARCH_KEY_MAX 2049`; `BBF_RESEARCH_PAGE_MAX 100`, `BBF_RESEARCH_PAGE_BYTES_MAX 1048576`, `BBF_RESEARCH_CURSOR_MAX 96` (DA-1, L-B; no `BBF_RESEARCH_HEADS_MAX`); `BBF_STORAGE_RESEARCH_PROPOSAL` removed at admission | — |
| Domain / compat | domain.v1 1.1.0 → 1.2.0, compat.v1 1.0.0 → 1.1.0 (S-W06-1 only) | none (local schema ids `blueberry.research.*.v1` are not contracts/v1 documents) | one domain/compat step |
| Workspace migration | none | step 10 `0010_research` (provisional → fixed, OD-4) | schema ends at 10 |
| Server / Alembic | domain 1.2.0 writer schema + `plan_structural_errors`; advertise 1.2.0 | none | — |
| Sync emission | `version_gated` push hold (A-D1/A-D2) | none — structurally local-only (own tables, never outbox) | one storage emission filter; `local_only` reason reserved for #120/#123 |
| Pins | P1_P2, Agent override, QA02-C1 union need one re-pin on the integrated #119 head (OD-7) | touches no pin and no `contracts/` file | one pin set, made at admission by its owners — **not re-pinned here** |
| Shared files | `bb_uia_selftest_win32.c` owner | carries it byte-identical (`d22ed39d`) | one file |
| Error reasons | `board_too_large` (`BBF_E_STATE`) | `duplicate_source`, `stale_base`, proposed `research_too_large` (`BBF_E_STATE`) | same never-truncate rule |

Order of work before the decision can be taken on one tree: (1) #119 fixes A-D1..A-D3, A-C1, A-C2, A-R1 and forward-integrates onto `3c5b00ea`; (2) #121 settles DA-1 and DA-5 (done: `a584f02b`, PH04-DISC-I02); (3) both on one integration head, the expected conflicts are union-type (storage/ui CMake lists, router, shell, i18n, workflow triggers); (4) one gate run and one pin set on that head.

### D.4 Conditional inputs (recorded, not admitted)
- **Publishing #120:** conditional until its remaining implementation defects are closed and re-accepted (QA01 obligations; `bbf_asset_register` behaviour must stay the admitted 1.1.0 behaviour or come with its own contract change; draft/asset local-only through the storage `local_only` reason). Its forward integration onto `3c5b00ea` is recorded, not evaluated here.
- **Analytics #123:** conditional until AN-D1 (performance records leak to the outbox on link) is fixed in storage, the branch is forward-integrated to the baseline and the foundation is accepted. ANL-CR-01/02 stay proposals.
- Neither adds a native function or migration to this transition; both would use the reserved `local_only` reason.

### D.5 Unchanged boundaries
- Accepted local-only research boundary preserved (DISCOVERY_ADMISSION_PACKAGE §8).
- Canonical sync implementation not modified by this preparation; no contract re-pinned; no file outside this record directory changed.
- **The proposed Native 1.7.0 transition (`BBF_CONTRACT_VERSION` 1.6.0 → 1.7.0) remains an owner decision.**

### D.6 Owner decision items now open
OD-1, OD-2 (PLAN-03, conditional on A-D/A-C); OD-3 with DA-1..DA-8 (Discovery); OD-4 (step 10); OD-5 (research page bounds 100 items / 1 MiB; no head cap); OD-6, OD-7, OD-8 as in §C; OD-9: version — admit the combined inventory as Native 1.7.0, or amend.

**DISCOVERY-ADMISSION-PREPARED**
