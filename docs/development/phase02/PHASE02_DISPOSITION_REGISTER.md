# Phase 02 — scheduling and disposition register

| Field | Value |
|---|---|
| Revision | **r1, 2026-12-09** (PH02-DEC-025). Later changes add a revision row below and never rewrite r1 |
| Owner | A-CORE records it. Every scheduling entry is an **owner** decision (closure instruction of 2026-12-09) |
| Source of truth | The frozen inventory `docs/freeze/FEATURE_INVENTORY.json` (31 rows with `phase: 2`: 26 P0, 5 P1). It is **unchanged**: every row stays `NOT_IMPLEMENTED` there, and every acceptance text stays as frozen |
| Candidate | executable `b9f91f3` (heavy 48187909736), closure candidate on `phase02/final-candidate` (see G3_HANDOFF.md) |

**What this register is not.** It schedules when each remaining obligation is met. It does **not** reduce an acceptance criterion or a priority. It waives nothing, and it marks no deferred or scheduled row as implemented or passed. A row is accepted only on evidence against its full frozen text plus owner acceptance.

Classes (E-QA, G3_FINAL_ACCEPTANCE.md §7):
- **E1**: implemented, and the automated evidence matches the frozen text (owner acceptance pending).
- **E2**: automated evidence only; the frozen text also needs manual, restart, live or physical evidence.
- **E3**: partial implementation.
- **BLK**: BLOCKED on physical Windows evidence.
- **CO**: contract-only.
- **UA**: honest unavailable state.
- **DEF**: deferred.

## 1. All 31 rows

| ID | P | E class | Phase 02 state (evidence) | Owner scheduling (r1) | Remaining obligation (unchanged frozen text) |
|---|---|---|---|---|---|
| BB-CORE-001 | P0 | E3 | portable ZIP, native shell, CI GUI smoke; owner fresh-profile start (all services `BBF_OK`, 61.651 ms, no network) | **Clean-machine acceptance in Phase 09** | clean-machine launch (M-CLEAN) on DEC-008 targets |
| BB-CORE-002 | P0 | E1 | C99 core + CUI shell; DLL import gate | none (current scope) | owner acceptance |
| BB-CORE-003 | P0 | E2 | FA/EN, RTL/LTR automated; owner reported settings persistence across real restarts PASS | none (current scope) | itemised manual bilingual walk (M-I18N) |
| BB-CORE-004 | P0 | BLK | automated IME/RTL regressions; owner Persian multiline/mixed-script editing PASS (qualitative) | **Complete the itemised Persian/English editing acceptance before release.** Remaining IME compatibility evidence stays an open obligation. East Asian IME compatibility is **not** a Phase 02 closure gate | itemised M-IME matrix (composition, ZWNJ, clipboard, undo/redo, reconversion); IME compatibility evidence |
| BB-CORE-005 | P0 | E2 | tokens (now 0.3.1-dec021-icons), router, components, Hugeicons 4.4.0 | none (current scope); UI-POLISH-04..08 next cycle (DEC-027) | keyboard paths across modules |
| BB-CORE-006 | P0 | E3 | storage isolation + `bbf_app_workspace_open` tested; **no user path** (A-3) | **User-reachable workspace switching at the beginning of Phase 03** | switch UI without cross-brand leakage |
| BB-CORE-007 | P0 | E1 | SQLite WAL store, scope, revisions, migrations; qa_storage*, qa_registry_real 41/0 | none | owner acceptance |
| BB-CORE-008 | P0 | E2 | offline start/reopen, no startup network (CI, owner) | none (current scope) | offline project editing once project entities exist |
| BB-CORE-009 | P0 | CO | local transactional outbox only; UI shows sync unavailable | **Sync and conflicts in Phase 03** | full frozen text |
| BB-CORE-010 | P0 | E3 | DB/package/update crash recovery, §6 recovery/quarantine order | **Feature autosave and recovery in Phase 03; final security/recovery acceptance in Phase 09** | autosave; TD-F32/F-33 (mandatory pre-release gate); F-37 |
| BB-CORE-011 | P0 | E1 | jobs/events + OV-03 Job Center with per-row cancel; owner: Job Center reported both GUI operations accurately | none | owner acceptance |
| BB-CORE-012 | P1 | UA | search renders NOT_IMPLEMENTED | not scheduled by r1 (P1, UI-UNAVAILABLE as before) | full frozen text |
| BB-CORE-013 | P0 | BLK | automated DPI/keyboard/UIA (9/9 walks); owner accessibility qualitative PASS | **Complete accessibility, Narrator, contrast and DPI acceptance before release** | M-A11Y (Narrator, high contrast, 100–200 % DPI, cross-monitor), documented screen-reader gaps + release decision |
| BB-CORE-014 | P0 | E2 | logs/rotation/diagnostics; no telemetry | none (current scope) | manual diagnostics/privacy walk |
| BB-CORE-015 | P0 | E2 | update manager on fixtures; owner GUI update-check job ends `BBF_E_UNAVAILABLE` (no release source, correct) | none (current scope); N-5 before a real update source | live release, TLS/revocation (F-30), signed update (DEC-009) |
| BB-CORE-016 | P0 | E1 | capability registry + truthful states | none | owner acceptance |
| BB-CORE-017 | P0 | E2 | signed transactional pm with test trust; owner GUI registry read completed. Existing engineering profile: Packages `BBF_E_FORMAT` (N-13) | none (current scope); N-13 at the beginning of Phase 03 | live resumable download; production trust (DEC-009, empty) |
| BB-CORE-018 | P0 | E1 | host lifecycle with test module, DLL trust gate, soak 300/300 | none; N-12 before native packages | owner acceptance |
| BB-CORE-019 | P1 | CO | language-pack contract | not scheduled by r1 | full frozen text |
| BB-ACC-001 | P0 | UA | AUTH-01 unavailable, continue-local | **Authentication in Phase 03** | full frozen text |
| BB-ACC-002 | P0 | UA | AUTH-02 unavailable | **Sessions and recovery in Phase 03** | full frozen text |
| BB-ACC-003 | P0 | E3 | local brands with isolation in storage; default brand per workspace; **no brand creation UI** (A-3) | **Local brand creation and switching at the beginning of Phase 03; account-dependent isolation with backend development** | brand creation/switch UI; account-level isolation |
| BB-ACC-004 | P1 | DEF | — | not scheduled by r1 | full frozen text |
| BB-ACC-005 | P0 | DEF | — | **Publishing approval in Phase 07** | full frozen text |
| BB-ACC-006 | P1 | DEF | — | not scheduled by r1 | full frozen text |
| BB-ACC-007 | P0 | DEF | — | **Initial entitlements/quota enforcement in Phase 04; final acceptance in Phase 09** | full frozen text |
| BB-ACC-008 | P0 | DEF | — | **Subscriptions in Phase 09** | full frozen text |
| BB-ACC-009 | P1 | DEF | — | not scheduled by r1 | full frozen text |
| BB-ACC-010 | P0 | DEF | — | **Website and downloads in Phase 09** | full frozen text |
| BB-ACC-011 | P0 | DEF | — | **Deletion/retention foundations in Phase 03; final acceptance in Phase 09** | full frozen text |
| BB-ACC-012 | P0 | DEF | — | **Admin and support in Phase 09** | full frozen text |

Totals: 31 rows. By E class: E1 5, E2 6, E3 4, BLK 2, CO 2, UA 3, DEF 9. P0 26, P1 5. No row is accepted by this register.

## 2. The 15-versus-16 P0 count

- **E's 15** (G3_FINAL_ACCEPTANCE.md §7) is an enumerated list: P0 rows without full Phase 02 implementation **and** without an owner-approved disposition. They are CORE-001, 004, 006, 009, 010, 013 and ACC-001, 002, 003, 005, 007, 008, 010, 011, 012.
- **The earlier "16"** (PROGRESS_REGISTER.md scheduling note, repeated in G3_HANDOFF.md) was a count of P0 rows "not fully IMPLEMENT" by disposition. It was never enumerated and cannot be reproduced exactly from the dispositions, so **it is withdrawn**.
- **Reconciled count: 15.** It equals the owner-scheduled set in §1 exactly, so all 15 now have an owner-approved schedule (r1).
- There is a second, wider group of P0 rows whose frozen text still needs manual, live or physical evidence. CORE-003, 005, 008, 014, 015 and 017 (E2) are not in the 15, because their current-phase implementation is complete. Their remaining obligations are listed in §1 and stay open.
- **Scheduled is not accepted.** After r1, 15 P0 rows are scheduled, 6 P0 rows (E2) have evidence obligations, 5 P0 rows (E1) await owner acceptance, and 0 rows are accepted against the frozen inventory.

## 3. Technical findings schedule

The original findings, severities and evidence references stay as recorded (G3_FINAL_ACCEPTANCE.md §8, CR003_COMBINED_ACCEPTANCE, earlier E reports). This table adds only the owner-approved timing. No finding is waived.

| Finding | Sev (original) | Owner | Disposition (r1) |
|---|---|---|---|
| N-6 | P3 | A | **Current closure**: CR-004 §3 and the startup report line corrected (recovery vs newer-schema quarantine). Whether a binding failure blocks trial confirmation stays a recorded open question, with behaviour unchanged |
| N-10 | P3 | A | **Current closure**: stubs counts corrected. Original candidate 44 passed + 7 skipped; QA candidate 44 passed + 8 skipped |
| N-13 | P2 | D (A composition) | **Beginning of Phase 03**: classify and resolve existing-profile compatibility/recovery |
| N-7 | P3 | A | **Beginning of Phase 03**: network revocation before the undrained pool join |
| N-11 | P3 | B | **Before real backend/network operations are enabled** |
| N-12 | P3 | A/D | **Before native packages are enabled** |
| N-5 | P2 | A | **Before a real update source is configured** |
| N-8 | P2 security | A/B | **Mandatory security gate before external distribution** |
| N-9 | P3 | B | **Before release** |
| N-1, N-2 | P3 | D | technical backlog |
| N-4 | — | C | technical backlog; the bounded atomic-write retry is **retained** |
| TD-F32 / F-33 | security | A/E | **Mandatory pre-release security gates** (non-elevated, no waiver) |
| JC-09 | QA | E | resolved by the QA-owned deterministic test (PR #29, `631783f`), with no assertion weakened |

## 4. Owner-reported manual evidence on `b9f91f3` (recorded as given, 2026-12-09)

These are owner observations. They are not E-run results, and nothing beyond them is inferred.

| Observation | Result as reported |
|---|---|
| Settings persistence across actual application restarts | PASS |
| Persian multiline and mixed-script editing | PASS (qualitative) |
| Accessibility | PASS (qualitative) |
| Idle CPU/GPU behaviour | PASS (qualitative) |
| RAM | approximately 45 MB |
| Existing profile startup | Packages `BBF_E_FORMAT`, Update unavailable (N-13) |
| Fresh profile | every service `BBF_OK`, startup 61.651 ms, no startup network |
| Package registry read through the GUI | completed successfully |
| Update-check job through the GUI | ends `BBF_E_UNAVAILABLE` (no release source configured, correct) |
| Job Center | reports both operations accurately |

Still not performed (unchanged): itemised M-IME, M-A11Y (Narrator, high contrast, physical DPI matrix), M-CLEAN, the itemised M-I18N walk, M-PERF on a physical GPU with measurements, Windows 10 22H2 evidence (DEC-008), TD-F32/F-33, F-37, live network/TLS (F-30), launcher restart/trial, and signing.

## 5. Revisions

| Rev | Date | Change |
|---|---|---|
| r1 | 2026-12-09 | Initial register. Owner scheduling of the 15 P0 rows, finding schedule, owner manual evidence, 15/16 reconciliation |
