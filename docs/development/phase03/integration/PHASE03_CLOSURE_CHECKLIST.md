# Phase 03 — closure checklist (finite)

Historical INT01 checklist below; current INT02/combined disposition in §9 supersedes earlier open statuses (see HANDOFF.md for evidence). ✅ done · ⏳ running/pending · ⛔ gated · ☐ open.

## 1. Accepted component work (independent component acceptance on record)
- ✅ Core PH03-CR-001 / N-7 / N-11 — #36 `a8984d8`, QA #37 GO
- ✅ Storage m0005/m0006, sync storage, outbox, exact ACK — #34 `aa6727f`, QA #43 GO
- ✅ Native UI PH03-B01/B02 — #33 `bf29a61`, QA #47 GO
- ✅ Packages N-12 / N-13 — #35 `02a57d4`, GO (component)
- ✅ Native activation CR-D1..D3, A03, A04 — #38 `0b2b314` / exe `8b32db7`, QA #41 GO, run 48351956307
- ✅ Backend PH03-F01/F02 — #32 `0bf324d`, QA #40 GO

## 2. Integrated and tested behaviour (this candidate)
- ✅ History-preserving assembly, approved order, no duplicate Core/PM changes (INTEGRATION_SEQUENCE.md)
- ✅ `bb_stg_pkgreg.c` verbatim from #38; pre-open gate before every connection; A04 init lock/observer retained
- ✅ Reference tree `869f848` reproduced; storage/packages subtrees identical to it
- ✅ INT4 recovery controller, `test_app_recovery` Windows PASS
- ✅ Coordinated native contract 1.4.0 for owner-approved items (CONTRACT_1_4_ADOPTION.md §A)
- ✅ phase03-build Windows release 123/123, debug-asserts 123/123, stubs 60/60 on `6d9425b` (run 48362577015)
- ✅ contracts-v1, server-ci, qa-phase03-backend-validation, phase03-n13-script
- ✅ A04 targeted gates (run 48361246322, 6/6 jobs) (original suites 10 NOT reproduced, QA strict copy, delta D-1..D-4 ×6, create ×6, author suites, exe/PS parity) on the combined head
- ✅ phase03-native-remediation (A03 R1–R6 gates) on the combined head (run 48361253311)

## 3. Owner decisions (2026-12-09, P03-D-22, P03-D-23, P03-D-11..17) and 1.4.0 completion
- ✅ OD-1 `bbf_storage_sync.h` published (size gates, outs cleared, stubs + seed asserts) — `da03137`
- ✅ OD-4 `bbf_approval_grant_ref` / `bbf_approval_check_ref` (exact rev + sha256) — `da03137`
- ✅ OD-6 `bbf_ui_workspace_ops` · ✅ OD-8 `bbf_ui_account_ops` · ✅ OD-9 `bbf_ui_recovery_ops` + `bbf_app_packages_resume` — `22eb96f`
- ✅ OD-7 brand listing via OD-1 (no rename API) · ✅ OD-3 SPEC §4.3 opaque-key text (delta re-pinned for SPEC.md only)
- ⛔ OD-2 coordinated amendment NOT applied; interim kept; exact delta `OD2_F1_DELTA.md` → obligation **O-OD2** (F then C)
- ⛔ OD-5 deferred (whole-workspace deletion not authorised)
- ☐ OD-10 requested (UI entry points for link / sync now / live / export; CONTRACT_1_4_ADOPTION.md §B.1) — nothing depends on it

## 4. Implementation obligations R-1..R-11 (INT3 / INT4)
| # | Obligation | Status | Where | Evidence |
|---|---|---|---|---|
| R-1 | `bbf_api` composed in `bbf_app`: origin from setting `api.origin`, offline default, grant only from a user action, released on sign-out/switch, events drained on the main thread (`bb_online_pump` from `account_ops.state/sync_json`; Job Center 0.5 s frames while a tracker runs) | ✅ | `src/app/bbf_app_online.c`, `bbf_app.c install_ops` | E2E 1–5, 15–17 (`bbf_net_authorized()==0` offline, after public calls, after sign-out) |
| R-2 | Sync engine: per scope `bbf_sync_push_begin` (durable in_flight) → POST /sync/push → `bbf_sync_push_result` per OpResult (exact ACK in storage); missing result / lost response / cancel after send → `unknown`; never sent → retry; pull `/sync/changes` → `bbf_sync_apply_changes` | ✅ | same | E2E 7 (local synced_rev/sha256 == server head, both brands), 8 |
| R-3 | Revision-aware reconciliation: `bbf_sync_reconcile_request` (legacy ids stripped) → POST /sync/reconcile → `bbf_sync_reconcile_result`; no obsolete without proof (interim F-1, O-OD2) | ✅ (interim F-1) | same | E2E 11 (cancelled in flight → `unknown`=1, failed/blocked unchanged, next round reconciled → exact head) |
| R-4 | Workspace/brand ops + switching (quiesce, scope republish, stream stop/sync cancel on close, previous account's online workspace closed on sign-out) | ✅ | `bbf_app.c` ops; `bb_online_workspace_closing` | E2E 6, 16, 17; `test_ui_live_services` |
| R-5 | Account/session (register + verification, sign in, wrong password, recover, sign out), sync state never synthetic (`local_only`/`pending`/`syncing`/`conflict`/`paused`+`another_account`/`error`/`idle` only after a completed round) | ✅ | same + `bb_workspace.c` binding | E2E 3–5, 7, 10, 11, 17 |
| R-6 | `stream.reset` / 409 `snapshot_required` / gap → `bbf_api_recovery_*` → snapshot (GET /workspaces/{id}/entities, `snapshot_begin/page/finish` with Blueberry-Sync-Seq) → live; 401 → EXPIRED, no resubscribe loop | ✅ | same | E2E 12 (purge floor → 409 → snapshot), 13 (live, `sync.changed` drives the pull), 15 (revocation → EXPIRED) |
| R-7 | Account export: POST /account/export → job poll (Retry-After) → download intent → DOWNLOAD to staging with expected size+sha256 → verified file placed (never replaces), mismatch discarded | ✅ | same | E2E 14 (file digest == intent sha256, contains the account id) |
| R-8 | Job Center: each sync round / export is a `bbf_jobs` job with the engine's real result and stage; Job Center cancel honoured before queued results (in-flight batch → `unknown`) | ✅ | trackers in `bbf_app_online.c` | E2E 11 (job DONE, result `BBF_CANCELLED`, stage "cancelled …") |
| R-9 | Recovery UI: fresh diagnosis only on request, token of the shown diagnosis, explicit confirmation, BUSY → retry = re-diagnose, CONFLICT → new diagnosis shown, STATE, interrupted → Complete/Roll back only, nothing automatic or destructive | ✅ | `bb_shell_packages.c` recovery panel; `bbf_app.c rc_*` → `bbf_app__recovery_execute` | `test_ui_live_services`, `test_app_recovery` (real child at `pkg.setaside.marked`) |
| R-10 | Approvals bound to RevisionRef | ✅ API + storage + E2E; no approval UI route exists in the Phase 03 build (OV-04 approval row is design-only), so there is no UI to bind | `bbf_storage_sync.h` | m0006 suite, E2E 9 |
| R-11 | UI process-singleton note in `bbf_ui.h` | ✅ (doc-only) | `include/bbf/bbf_ui.h` | — |

Open, explicit: **O-OD2** (coordinated F-1 amendment, `OD2_F1_DELTA.md`), **OD-10** (UI entry points), UI-polish
backlog O-1..O-5 and review observations ΔO3/ΔO4/ΔO7 (unchanged, not in scope of this pass).

## 5. Final independent combined-head acceptance
- ☐ E-QA review of the exact candidate head after §2 is green (and again after any OD adoption).

## 6. Owner-profile validation
- ☐ Owner runs `blueberry --diagnose-packages` / `n13_profile_diagnose.ps1` (read-only) on the real profile. Not done here; no owner data touched.

## 7. PH03-CR-002
- ☐ Separate CR; not enabled; `bbf_interop.h` not added. Engine activation disabled; no engine package in any catalogue or trust store.

## 8. Production signing and trust
- ☐ DEC-009; production trust roots empty; no signing, release, deployment or provider call performed.

## 9. Current INT02 disposition (2026-12-10)
- Independent #61 `8b99c51`: R1–R5 technically PASS; foundation GO; A04 6/6. Reviewed `5382803`, docs `374d616`; PR-event evidence tree-exact rather than commit-exact (QA02-O6).
- O-OD2 applied and both exact digests confirmed (P03-D-27). E-QA guard patch applied at `81d4de6f`; actual backend validation 50/50 still required.
- OD-10 approved for coordinated native 1.5.0 (P03-D-24); adoption and exact ABI checks pending.
- Origin policy approved (P03-D-25), no exact staging/production endpoint approved. Automated Windows TLS E2E accepted (P03-D-28); manual smoke separate.
- R-10: explicit owner-approved Phase 03 scope exception (P03-D-26): API/storage/E2E accepted, content approval UI deferred to Phase 04; OD-5 unchanged.
- C-STORAGE acknowledgement and QA02-F1 fix before combined acceptance mandatory (P03-D-29); #71 tracks all finite follow-ups, no separate comprehensive INT03.
- QA02-O2/O3/O6/O7 at combined closure; O4/O5 release backlog. Owner profile, physical/staging smoke, production trust/signing and activation remain open.
