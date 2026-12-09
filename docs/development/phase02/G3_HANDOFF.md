# Phase 02 — G3-INTEGRATED handoff (final composition candidate)

## Closure (2026-12-09, PH02-DEC-028) — current state

**Phase 02: Engineering foundation ACCEPTED. Full original frozen-requirement acceptance INCOMPLETE, with owner-approved scheduling of the remaining obligations (PH02-DEC-025, `PHASE02_DISPOSITION_REGISTER.md` r1). Production release NOT authorized.**

- Independent E G3 verdicts (`qa/G3_FINAL_ACCEPTANCE.md`): CR-004 **GO**; integrated implementation **GO** as an engineering candidate; full frozen-requirement acceptance **NO-GO**, with the remaining obligations recorded.
- Owner decisions on 2026-12-09:
  - DEC-007: licensing deferred; no blanket licence; dependency notices preserved.
  - DEC-008: Windows 11 x64 primary; Windows 10 22H2 x64 conditional on evidence; ARM64, x86, Linux and macOS outside V1.
  - DEC-009: no paid signing; unsigned engineering EXE/ZIP; Ed25519 architecture kept; production trust empty.
- Since `49f7c08`:
  - QA PR #29 (`phase02/qa @ a786cf8`: deterministic JC-09, `qa_g3`, G3_FINAL_ACCEPTANCE.md) merged with a merge commit.
  - DESIGN_TOKENS revision 0.3.1-dec021-icons with its coupled pins (DEC-026).
  - N-6 report wording, and N-10 counts corrected below.
  - The disposition register, the UI backlog UI-POLISH-04..08 (DEC-027, not implemented), and these records.
- Counts corrected per N-10: the original candidate stubs run had 44 passed + 7 skipped; the QA candidate (`5d36b15`, run 48192689405) had 44 passed + 8 skipped.
- 15-versus-16: reconciled to **15** (register §2). The "16" stated below and in PROGRESS_REGISTER is withdrawn.
- Owner manual evidence on `b9f91f3` is recorded as given in register §4. It is not extrapolated.
- Closure CI: see "Closure evidence (CI)" at the end.
- Not done by design: no merge of PR #28 or PR #11 into main, no release, no signing or key generation, no paid service, no Phase 03 work.


A-owned. This is the handoff for the owner's G3 decision. **It is not acceptance**: nothing here waives, reduces or
accepts a P0 row. The frozen inventory (`docs/freeze/FEATURE_INVENTORY.json`) is unchanged, and every row stays
`NOT_IMPLEMENTED` there until owner acceptance.

## Candidate

| Item | Value |
|---|---|
| Branch / PR | `phase02/final-candidate` → `phase02/integration`, **Draft PR #28** (do not merge; owner decision) |
| Integration checkpoint | `3462da596c6429b02d1a0e45dc7f09b54b602a38` (PR #15 `f03009b`, PR #16 `b205fca`, QA PR #27 `3462da5`) |
| UI merge | `1ed9a74a26120485209c765d3c771c8eee75ee16` (exact PR #14 head `32dd73f`, history preserved, REST merges API) |
| Executable candidate | see "Final evidence" (the SHA the final heavy run tested) |
| Not done by design | no merge of PR #28 or PR #11, nothing on `main`, no signing, no release, no live provider/endpoint call, no elevation, no waiver, no Phase 03 |

## What the final composition adds (A, owner-authorized)

- **REQ-9 / CR-004 (ACCEPTED 2026-12-09 on E GO, PH02-DEC-024; N-6 wording applied):** additive, size-gated `bbf_ui_services.context` (live `bbf_ui_context`), `bbf_ui_quiesce`, `bbf_app` config fields, `BBF_SVC_UPDATE`, and workspace/restore entry points (`contracts/CR-004.md`).
- **Composition root (`src/app/bbf_app.c`):** CR-003 r2 §6 steps 0–8 as specified, plus a probe mode for `--status`, quarantine, exclusive registry restore ordering, workspace restore with reconciliation, trial health after the first usable idle frame, and a drained shutdown.
- **UI wiring (minimal B-path edits):** `bb_services.c` binds the real `bbf_pkg_*`, `bbf_pkg_reconcile_pins`, `bbf_update_*` and verified workspace pins. The unavailable adapters are removed where a real service exists; fixtures stay in tests only. `bb_shell_packages.c` adds per-generation pin reconciliation and quiesce. `bb_shell.c` adds the first-idle hook. `bbf_ui.c` / `bb_ui_state.c` add the size gate. The i18n keys added are `svc.pkg_quarantined`, `svc.pkg_failed`, `svc.update_failed` and `svc.busy`.
- **DEC-021 sync:** the unused `BB_LUCIDE_*` lock entry and the Lucide notice row are removed. Hugeicons 4.4.0 is now stated in VISUAL_DIRECTION, COMPONENT_SPECIFICATIONS and DEVELOPMENT_DECISIONS. **DESIGN_TOKENS.json is not changed:** it is SHA-pinned as frozen by E's G0 check and its hash is embedded by the UI generator, so it needs a token revision plus an E pin update (OPEN-OWNER/E).
- **Workflow:** a positive WinHTTP gate. A real composition (`real_packages=1`) must import `WINHTTP.dll`, because the update check is now wired to the WinHTTP backend.

## 31-row inventory accounting (frozen Phase 02 rows)

Legend: **IMPL-EVID** means implemented with automated evidence in this candidate's CI and awaiting E/owner acceptance against the full frozen text. **PARTIAL-LOCAL** means the local part is implemented and the full acceptance needs items marked NOT RUN. **CONTRACT-ONLY**, **UI-UNAVAILABLE** and **DEFERRED-OWNER** are as in `PROGRESS_REGISTER.md`. No row is claimed accepted.

| ID | P | Disposition | Phase 02 state in this candidate | Evidence / what is still missing |
|---|---|---|---|---|
| BB-CORE-001 | P0 | IMPLEMENT | PARTIAL-LOCAL | Windows x64 portable ZIP, native shell, self-test smoke. **NOT RUN:** clean-machine launch (E/manual), signed distribution, launcher restart path |
| BB-CORE-002 | P0 | IMPLEMENT | IMPL-EVID | C99 core + CUI shell, DLL import gate (system DLLs only, WinHTTP positive) |
| BB-CORE-003 | P0 | IMPLEMENT | IMPL-EVID (automated) | FA/EN, RTL/LTR UI suites + screenshots (UI runs 48176197816/48176207097; final run). **NOT RUN:** manual M-* bilingual review |
| BB-CORE-004 | P0 | IMPLEMENT | **BLOCKED (P0, no partial acceptance)** | IME inline composition / reconversion patch + automated tests. **NOT RUN:** real IME on physical Windows, Narrator/UIA with assistive tech (TB-001/TB-002/G07) |
| BB-CORE-005 | P0 | IMPLEMENT | IMPL-EVID | tokens, router, components; Hugeicons 4.4.0. DESIGN_TOKENS `icons` text sync OPEN (see above). Owner polish items (Overview alignment, transitions/Reduce Motion, Skeleton/Thinking) kept as B items |
| BB-CORE-006 | P0 | IMPLEMENT (local) | IMPL-EVID (local) | local workspace create/open/switch/close (`test_app_compose`, C suites). No workspace switcher UI flow beyond the existing shell; account workspaces are ACC scope |
| BB-CORE-007 | P0 | IMPLEMENT | IMPL-EVID | C SQLite WAL store, scope, revisions, migrations; `qa_storage*`, `qa_registry_real` |
| BB-CORE-008 | P0 | IMPLEMENT (local) | IMPL-EVID (local) | offline start/reopen, no startup network (`qa_app` APP-07/08, compose tests, `network access: none`) |
| BB-CORE-009 | P0 | CONTRACT-ONLY | CONTRACT-ONLY | local outbox only; server sync/conflict is Phase 03; UI shows sync as unavailable |
| BB-CORE-010 | P0 | IMPLEMENT | PARTIAL-LOCAL | DB/package/update crash recovery (C/D suites, S1–S19 in E heavy 48174241266; §6 recovery order + quarantine in `test_app_compose`). **NOT RUN:** TD-F32 junction race (mandatory pre-release gate), F-37 non-NTFS fallback, feature-level autosave (later phases) |
| BB-CORE-011 | P0 | IMPLEMENT | IMPL-EVID | jobs/events (A) + OV-03 Job Center with per-row cancel (B REQ-6); JC-09 flake recurrence left to QA (`qa_cr002`) |
| BB-CORE-012 | P1 | UI-UNAVAILABLE | UI-UNAVAILABLE | search renders NOT_IMPLEMENTED |
| BB-CORE-013 | P0 | IMPLEMENT | **BLOCKED (P0, no partial acceptance)** | DPI/scaling/keyboard automated, 9 UIA walks. **NOT RUN:** Narrator, high contrast, physical DPI matrix |
| BB-CORE-014 | P0 | IMPLEMENT | IMPL-EVID | logs/rotation/diagnostics export; no telemetry upload |
| BB-CORE-015 | P0 | IMPLEMENT (fixtures only) | IMPL-EVID (fixtures) | D update manager on fixtures; SET-05 explicit check on a job, network only while it runs; no release source configured (DEC-009) so it fails honestly. **NOT RUN:** live release, TLS/revocation (F-30), signed update |
| BB-CORE-016 | P0 | IMPLEMENT | IMPL-EVID | capability registry + truthful states (`test_stubs`, `qa_app`, host suites) |
| BB-CORE-017 | P0 | IMPLEMENT (test trust only) | IMPL-EVID (test trust) | signed transactional pm, storage binding, verified pins (`test_ui_live_services`, `qa_registry_real` 41/0 in E heavy); production trust roots empty (DEC-009) |
| BB-CORE-018 | P0 | IMPLEMENT | IMPL-EVID | host load/unload with the injectable test module, DLL trust gate, lifecycle soak (heavy) |
| BB-CORE-019 | P1 | CONTRACT-ONLY | CONTRACT-ONLY | language-pack kind/packaging contract; none shipped |
| BB-ACC-001 | P0 | UI-UNAVAILABLE / DEFERRED-OWNER | UI-UNAVAILABLE | AUTH-01 unavailable; continue-local path |
| BB-ACC-002 | P0 | UI-UNAVAILABLE / DEFERRED-OWNER | UI-UNAVAILABLE | AUTH-02 unavailable |
| BB-ACC-003 | P0 | IMPLEMENT (local brands only) | PARTIAL-LOCAL | C brands with isolation; the composition root creates a default brand per workspace. **Not done:** brand switcher UI, account-level workspaces |
| BB-ACC-004 | P1 | DEFERRED-OWNER | DEFERRED-OWNER | needs account server |
| BB-ACC-005 | P0 | DEFERRED-OWNER | DEFERRED-OWNER | needs roles |
| BB-ACC-006 | P1 | DEFERRED-OWNER | DEFERRED-OWNER | needs team model |
| BB-ACC-007 | P0 | DEFERRED-OWNER | DEFERRED-OWNER | commerce (G13) |
| BB-ACC-008 | P0 | DEFERRED-OWNER | DEFERRED-OWNER | commerce (G13) |
| BB-ACC-009 | P1 | DEFERRED-OWNER | DEFERRED-OWNER | commerce (G13) |
| BB-ACC-010 | P0 | DEFERRED-OWNER | DEFERRED-OWNER | external web surfaces |
| BB-ACC-011 | P0 | DEFERRED-OWNER | DEFERRED-OWNER | needs account server; local data deletion is C scope |
| BB-ACC-012 | P0 | DEFERRED-OWNER | DEFERRED-OWNER | external ops surfaces |

Counts: 31 rows. 19 CORE (2 CONTRACT-ONLY, 1 UI-UNAVAILABLE, 2 BLOCKED P0, 2 PARTIAL-LOCAL, 12 IMPL-EVID or IMPL-EVID-local/fixtures) and 12 ACC (2 UI-UNAVAILABLE, 1 PARTIAL-LOCAL, 9 DEFERRED-OWNER). The 16 P0 rows that are not fully implemented have **no** owner decision approving reduced acceptance (OPEN-OWNER).

## Owner decisions still open (unchanged)

DEC-007, DEC-008 and DEC-009 were **decided by the owner on 2026-12-09** (see "Closure" below). TD-F32 / F-33 remain **mandatory pre-release gates**: non-elevated, no waiver. Further items: DESIGN_TOKENS `icons` revision; E review of CR-004; whether PR #14's PR object is closed after PR #28's decision.

## Findings carried (CR003_COMBINED_ACCEPTANCE)

- **N-1:** `from_registry_format` absent in D backups fails closed. Suggested as required. D-owned, open.
- **N-2:** diagnostic count text. D-owned, open.
- **N-3:** `verification_pending` entries listed inside `stale`. Handled: the UI keeps them apart and never offers release (B view + REQ-9 adapter).
- **N-4:** C may retire the bounded atomic-write retry. It is kept (assignment), and C decides.
- **JC-09:** the cancel-race flake (`qa_cr002`) is QA-owned. Recurrences are kept as evidence. Observed locally on aarch64 Linux on the unmodified baseline too (not authoritative).

## NOT RUN / BLOCKED (carried, not claimed)

Final-candidate items: physical-GPU M-PERF and every manual M-* test; IME, DPI, Narrator and high contrast with real assistive tech; PW-03 non-elevated; TD-F32 junction race; F-37 non-NTFS / older Windows; live network, TLS and revocation (F-30); cloud placeholders; launcher restart; signed distribution; an authoritative Linux (GCC) run. S1–S19 on real C+D are E evidence (heavy 48174241266 on `b24e0bc`), not final-candidate evidence, unless the final heavy run repeats them.

## Final evidence (CI)

| Item | Value |
|---|---|
| Executable candidate | **`b9f91f3f9f9f5679e43004f9f2f0863f04cdff9c`** (later commits on the branch are docs-only `[skip ci]`) |
| Run | [48187909736](https://github.com/hassan-anari/Blueberry/actions/runs/48187909736): workflow_dispatch, `heavy=true`, **success**. Jobs: release 147907749489, debug-asserts 147907749059, stubs 147907749640 |
| release | CTest 97/97 (`-LE heavy`) + heavy 1/1 (`soak cycles=300 ran=300`). qa_registry_real 41/0, qa_cr002 126/0, qa_ui 11/0, qa_app 8/0, abi 49/0, crypto 26/0 (real Ed25519), net_policy 69/0. Self-test: `997 frames, fonts ok, backend win32, screenshots 21/21, uia walks 9/9`, gui_exit=0. launcher_exit=3 (no activation). `winhttp_import=present` with the positive gate enforced. test_pkg_f04_artifacts PASS (no fixture trust in production lib/exe) |
| debug-asserts | CTest 97/97 + heavy 1/1. qa_registry_real 41/0, qa_cr002 126/0. Self-test 1000 frames, 21/21 screenshots, 9/9 UIA |
| stubs | CTest 51 = **44 passed + 7 skipped** (corrected per N-10; the skips are not passes). qa_crypto UNAVAILABLE-BY-CONFIG (exact). Storage/settings/packages/ui/registry_real BLOCKED by configuration, as gated. gui_exit=3 (no native UI). winhttp_import=present (the gate applies only to real compositions) |
| `--status` (release) | probe mode, `network access: none`. storage/settings/packages report `BBF_E_ARG` (no root configured, unchanged accepted probe behaviour), update `BBF_E_UNAVAILABLE`, registry not bound |
| Artifact (unsigned, engineering) | `blueberry-ph02-win64-b9f91f3f9f9f.zip`: **2,256,195 bytes**, SHA-256 `ff50c33a5b2f06e8d497c59dec475c6adeefd14e8adcc636671b6070514cd7a2`. `blueberry.exe`: **4,636,672 bytes**, SHA-256 `ddb00947e03b11e7177a40c4587b82ac3691d473ee5d369553dc00ad0754281f` (matches `evidence/SHA256SUMS.txt`) |
| Actions artifacts | `blueberry-ph02-win64-b9f91f3f9f9f` (id 16231425527, 16,736,759 bytes, digest `sha256:3e0ca7c1…2885`, ZIP + release evidence), `blueberry-ph02-evidence-debug-asserts-1` (16229658057), `blueberry-ph02-evidence-stubs-1` (16229094623) |
| Earlier attempts on this branch | 790ab17 heavy 48186772456: release and stubs failed the build on a GCC `-Wformat-truncation` in `hk_backup` (fixed in b9f91f3); debug-asserts 97/97. 78104b3 runs cancelled (superseded) |

Not shown by this run, and not claimed: settings/theme persistence across a real process restart, and the SET-02/SET-05/OV-05 flows driven through the GUI on Windows. They are covered by unit/integration tests (`test_ui_settings`, `test_ui_live_services`, `test_ui_services`), not by a GUI walk. Real IME, Narrator and high contrast, manual M-*, clean machine, TD-F32, F-37, F-30/live network, the launcher restart and signing are still on the NOT RUN list above.

## Closure evidence (CI)

| Item | Value |
|---|---|
| Exact closure SHA | `4bd8a16a3ea23169a118fd98ff17d645f0846fea`, which is `b9f91f3`, QA PR #29 (merge `dfb1bb3`), closure commit `ab5ca37` (tokens 0.3.1, N-6 report text, records) and the records commit. Only docs follow (this section, `[skip ci]`) |
| Run | [48198002725](https://github.com/hassan-anari/Blueberry/actions/runs/48198002725): workflow_dispatch, standard matrix (`heavy=false`), **success**. Jobs: release 147942754959, debug-asserts 147942754750, stubs 147942754384 |
| release | CTest **98/98 passed, 0 skipped**. test_ui_tokens 339/0 (revision 0.3.1-dec021-icons). qa_g3: probe 6/0, compose 8/0, incompat 5/0, g3_all 3/0. qa_registry_real 41/0, qa_cr002 126/0 (JC-09 PASS, 81,077 cancel calls during 500 submits), qa_ui 11/0, qa_app 8/0. Self-test: 996 frames, 21/21 screenshots, 9/9 UIA walks. gui_exit=0, launcher_exit=3, `winhttp_import=present` |
| N-6 wording on Windows | `QUARANTINED (recovery: no binding, no package manager, no pins)` (test_app_compose) and `QUARANTINED (newer registry schema: storage binding kept, storage refuses pins; no package manager)` (qa_g3 incompat) |
| debug-asserts | CTest **98/98 passed, 0 skipped**. qa_g3 22/0. JC-09 PASS (421,276 calls during submits). Self-test: 983 frames, 21/21, 9/9 |
| stubs | CTest 52 = **44 passed + 8 skipped**. Skips: qa_crypto UNAVAILABLE-BY-CONFIG; qa_storage, qa_settings, qa_packages, qa_ui, qa_storage_mp, qa_registry_real and qa_g3 BLOCKED by configuration. Skips are not passes |
| Heavy | **not re-run** (justified). The executable change since `b9f91f3` is one startup-report string; tokens and tests changed, and production behaviour did not. Heavy run 48187909736 (soak 300/300, lifecycle) stands |
| Artifact (unsigned engineering build, **NOT A RELEASE**) | `blueberry-ph02-win64-4bd8a16a3ea2.zip`, 2,256,192 bytes, SHA-256 `d08cfa9ed691ae794e18a2dc66eacac119b4fd6f75df2d27675d53646af0c178`. `blueberry.exe` SHA-256 `b67731967a70e9aeebd19176c06234f15118276aaa0ef2b7906c82c323be7f42` |
| Actions artifacts | `blueberry-ph02-win64-4bd8a16a3ea2` id 16234878009 (16,757,993 bytes, `sha256:2dca83b1…c5c9a5`); `blueberry-ph02-evidence-debug-asserts-1` id 16235800535 (`sha256:b0ffab4c…0ac0a`); `blueberry-ph02-evidence-stubs-1` id 16235165225 (`sha256:dcd7fbcc…3ef9`) |
| Owner manual evidence | recorded on `b9f91f3` (register §4). The closure build differs only in the report text and token metadata, so this is recorded, not re-run |
