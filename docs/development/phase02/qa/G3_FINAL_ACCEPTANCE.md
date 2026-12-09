# Phase 02 — independent G3 acceptance (E-QA), 2026-12-09

E-QA is independent. This is an evidence report, not a merge approval, not a release and not a waiver. No production file
was edited. QA-owned changes only (`tests/acceptance/**`, this report).

## 1. Verdicts

| Question | Verdict |
|---|---|
| **CR-004** (REQ-9 live UI services + final composition entry points) | **GO** (additive, size-gated, implemented as declared; non-blocking findings N-5..N-12 below; CR-004 §3 wording on quarantine must be corrected, N-6) |
| **Integrated implementation** (engineering candidate) | **GO** — technically ready engineering candidate on executable `b9f91f3`. Not a release candidate (DEC-007/008/009, TD-F32/F-33, N-8 open) |
| **Full Phase 02 acceptance against the frozen inventory** | **NO-GO** — blocking acceptance gaps A-1..A-5 (§7). No row is accepted by this report |

Reviewed: PR #28 head `49f7c086103a748930dc3f5b196c99992582821f` (docs-only over) executable source
`b9f91f3f9f9f5679e43004f9f2f0863f04cdff9c`. QA review candidate (b9f91f3 + QA tests only):
`5d36b152448b1040b02a36d36e1b01a2abc8276f` on `review/e-qa-g3-final` (never merged).

## 2. Candidate and evidence provenance (verified)

- `49f7c08` = `b9f91f3` + `docs/development/phase02/G3_HANDOFF.md` only (git diff, all paths).
- `3462da5` (accepted integration) is an ancestor of `b9f91f3`. Its executable tree (`src include tests cmake CMakeLists.txt .github`)
  is **identical** to the accepted combined C+D candidate `b24e0bc` (empty diff). C+D production code is unchanged since GO.
- Delta `3462da5..b9f91f3` (executable): UI merge PR #14 `32dd73f` (`src/ui/**`, `tests/ui/**`, CUI patches 0003–0005), composition
  root (`src/app/bbf_app.c`, `main.c`), CR-004 headers (`bbf_ui.h`, `bbf_app.h`), `tests/core/test_app_compose.c`,
  `test_ui_context.c`, workflow (positive WinHTTP gate), deps lock (Lucide removal).
- Heavy run **48187909736**: `workflow_dispatch`, head_sha `b9f91f3`, branch `phase02/final-candidate`, all 3 jobs success.
  Artifacts not expired: release `16231425527` (digest `sha256:3e0ca7c1…2885`), debug-asserts `16229658057`, stubs `16229094623`.
  Downloaded and re-hashed: ZIP `ff50c33a…cd7a2` (2,256,195 B) and `blueberry.exe` `ddb00947…281f` match `SHA256SUMS.txt` and G3_HANDOFF.
- Actual counts (from `ctest-junit.xml` / `QA-SUMMARY`, not from the handoff):

| Config | CTest | Passed | Skipped | Failed | Notes |
|---|---|---|---|---|---|
| release | 97 (+ heavy 1/1) | 97 | 0 | 0 | registry_real 41/0, cr002 126/0, cr003 17/0, abi 49/0, crypto 26/0, net_policy 69/0, ui 11/0, app 8/0, dll 14/0; fault injection OFF (disk-full/clock NOT RUN) |
| debug-asserts | 97 (+ heavy 1/1) | 97 | 0 | 0 | asserts + fault injection on |
| stubs | 51 | **44** | **7** | 0 | skipped = qa_storage, qa_settings, qa_packages, qa_ui, qa_storage_mp, qa_registry_real (BLOCKED by config) + qa_crypto (UNAVAILABLE-BY-CONFIG). **Not 51/51** (G3_HANDOFF wording, N-10) |

- GUI smoke (release): compose mode on real roots, every service `BBF_OK`, registry bound, `network access: none`; self-test
  997 frames, 21/21 screenshots, 9/9 UIA walks. `--status`: probe mode, storage/settings/packages `BBF_E_ARG`, update unavailable.
- Imports (release exe): system DLLs + api-ms-win-crt sets + `WINHTTP.dll` (positive gate). No `LoadLibraryW` (0005).

### 2.1 Owner-side evidence on `b9f91f3` (reported 2026-12-09, recorded as given; not re-run by E)

- **Fresh profile:** startup succeeds, every service `BBF_OK` including Packages and Update; startup 61.651 ms; no network access.
  Consistent with the CI GUI smoke on a fresh runner profile.
- **Existing (original) profile — compatibility finding N-13:** Packages `BBF_E_FORMAT`, therefore Update `BBF_E_UNAVAILABLE`
  (update opens only with a package manager). Existing data reported untouched. The behaviour is fail-closed and truthful
  (no JSON fallback, no rewrite, run not quarantined because only `BBF_E_INCOMPATIBLE` quarantines), but a profile created by an
  earlier engineering build no longer opens its package registry. Root cause not determined by E (no copy of the profile);
  classification needs the `packages/` listing (`packages.db`, `-wal`, `registry.json`, staging) and the startup log line from D's open.
- **Manual checks reported passed (qualitative):** settings persistence, Persian text editing, accessibility (qualitative), idle
  performance; RAM ≈ 45 MB. These are recorded as owner observations. They narrow but do not close A-1/A-2: the frozen BB-CORE-004
  and BB-CORE-013 texts need the itemised matrix (IME/half-space/clipboard/undo; Narrator, high contrast, 100–200 % DPI, and the
  documented screen-reader gaps + release decision), see §7.

## 3. CR-004 review (declarations and implementation)

| Item | Result | Evidence |
|---|---|---|
| ABI / size gate `bbf_ui_services` | PASS | `BBF_UI_SERVICES_V1_SIZE = offsetof(context)`; `bbf_ui_new` refuses `< V1` (INCOMPATIBLE); `bb_ui_state_init` copies `min(size, sizeof)` and zeroes the rest. test_ui_context (garbage beyond v1 never read) on Windows release/debug |
| ABI / size gate `bbf_app_config` | PASS | `V1_SIZE = offsetof(launch_version)`; new fields read only when `size >= sizeof`. **qa_g3 G3-P1..P6** (independent): v1-sized config with 0xA5 garbage beyond size → probe, no trial; `V1-1` and abi 2 → INCOMPATIBLE |
| `BBF_SVC_UPDATE` appended | PASS (additive) | old binaries see `COUNT` 8 and never index 8; `bbf_app_service_status` bounds-checks |
| Borrowed live context lifetime | PASS | context owned by `bbf_app`, never copied by the UI (`bb_services_*` re-read `g_ctx` each call); `bbf_ui_free` unbinds before the root frees it; context accepted only when `size >= sizeof` (abi 1) |
| Workspace switch + generation | PASS | root writes only on the main thread after `bbf_ui_quiesce`; `ctx_sync` bumps `generation`; UI resets list/plan/pins per generation. **G3-C4**: a failed switch keeps the previous workspace and reconcile report; **G3-C5** close clears the pin context |
| Quiesce cancel / timeout / BUSY | PASS (code) | `bb_ops_quiesce` cancels all, waits bounded, returns BUSY and keeps the op; root returns BUSY without touching handles (`workspace_open/close/restore`, `registry_restore`) |
| Registry quarantine | PASS with N-6 | recovery failure → no binding, no pm, no update, no pins (test_app_compose quarantine). Newer schema → **G3-I1..I5**: quarantined, pm INCOMPATIBLE, update unavailable, restore refused, file byte-identical. In this path the binding **was** made in step 2 (storage refuses pins itself, RR-19), so CR-004 §3 "no registry binding" and the report line "QUARANTINED (no binding …)" are inaccurate (N-6) |
| Workspace-scoped verified pins | PASS | UI pin = `bbf_pin_add_verified(store, scope, "workspace", <ws id>, …)`; not bound while quarantined or without a workspace |
| Holder semantics | ACCEPTED as recorded | `project_id` field carries the **workspace** id with holder_kind `workspace` (Phase 02 has no project entity). Field name is misleading; a future project holder needs a new field, not a reinterpretation (record in CR-004) |
| pm serialisation / thread ownership | PASS with N-12 | D: "one thread at a time". UI adapters serialise via mutex/cond; UI thread never waits (BUSY). Root calls pm only after quiesce. The host trust gate calls into pm outside the UI serialiser (latent: no production-trusted native package can exist, DEC-009) |
| Safe public entry points | PASS | NULL/ARG checks, probe → STATE (G3-P3), 36-char id validation (G3-C3), restore refused while quarantined (G3-I3) |
| N-3 (`verification_pending`) | PASS | `bb_pin_report` splits by reason; pending rows rendered as text only, release button only on stale rows |

## 4. Composition review (actual behaviour of `src/app/bbf_app.c`)

- Data roots: compose uses `bbf_paths_init(data_root)` (portable/per-user default when NULL); probe creates nothing. PASS.
- Offline start / no startup network: `bbf_net_authorize(0)` at step 0, never 1 in the root; **G3-C2/C7/C8** counting transport 0 calls. PASS.
- §6 order: paths/log → jobs → pm-less `bbf_update_resume_restore` → `bbf_pkgreg_bind_storage` only when recovery permits → settings/storage →
  pm + storage binding (failure closes pm) → update (only with pm) → trust gate (else host fails closed) → host → UI. PASS.
- Restore: `registry_restore` quiesces UI, refuses with jobs active, closes host→update→pm, restores, reopens; **G3-C6** a failed restore
  still reopens pm/update/host. `workspace_restore` closes/reopens/reconciles, never releases. PASS.
- Trial health: `first_idle` only from the shell's first frame with nothing to redraw, never in self-test or idle probe; confirms only when
  all required services are OK, not quarantined, update present; otherwise `health_failed`/`activation_fail`. PASS by code review.
  **No automated test drives a trial (launcher restart NOT RUN).** Registry binding failure is not part of the "required" set (N-6).
- Shutdown: UI free → cancel/drain jobs 15 s → (undrained: join pool first) → net revoke → host → update → pm → workspace → settings →
  jobs → log. Safe against use-after-free; revoke should precede the join (N-7).
- Fixture trust / JSON fallback: production lib/exe free of test trust (test_pkg_f04_artifacts PASS); newer schema never falls back (G3-I5). PASS.
- Host trust-gate lifetime: gate borrowed from pm, host freed before pm in every close path. PASS.

## 5. Native UI delta

| Item | Result |
|---|---|
| BB-CUI-SEC-01 (patch 0005) | **PASS (independent review)**: one loader, bare `*.dll` names only, `LoadLibraryExW(…, LOAD_LIBRARY_SEARCH_SYSTEM32)`, resolved path must equal `GetSystemDirectoryW()\name`, fail closed, no `LoadLibraryW` in the exe; test_ui_sysdll PASS (Windows). **Residual N-8**: static imports of non-KnownDLLs (`WINHTTP.dll`, `dwmapi.dll`, `OPENGL32.dll`, `bcrypt.dll`) still resolve application-directory-first at process load; the portable ZIP extracted into a user-writable folder is exposed to DLL planting. Not covered by 0005 |
| RTL / IME automated regressions | PASS (automated): test_ui_textedit, test_ui_i18n, IME composition screenshots. Physical IME **NOT RUN** |
| UIA / accessibility | PASS (automated): patch 0003, test_ui_a11y, 9/9 UIA walks. Narrator, high contrast, physical DPI **NOT RUN** |
| Hugeicons provenance / coverage | PASS: npm tarball re-downloaded, SHA-256 `c69dae55…c3d1` and SHA-1 match `HUGEICONS.lock`; font/map/licence hashes match the lock; generator pins name/version/MIT; all CUI icon code points mapped (configure check). Font not regenerated here |
| Alignment, transitions, Reduce Motion, skeleton | PASS (automated: test_ui_motion, test_ui_loading, screenshots). Owner qualitative approval of the standalone UI is recorded; it is **not** manual M-*/GPU/IME/accessibility evidence |
| Event-driven idle | PASS: test_ui_idle (+ win32 software/OpenGL) on Windows; title-redraw loop fixed |
| Settings persistence | PASS (unit/integration: test_ui_settings, test_ui_settings_store, test_app_compose restart). Not shown by a GUI restart walk |
| SET-02 / SET-05 / OV-05 bindings | PASS (integration: test_ui_live_services on real C+D). In the product GUI **no workspace can ever be opened** (no caller of `bbf_app_workspace_open`), so SET-02 pins always show "no workspace" (A-3) |
| Pending pins never offered | PASS |
| No fixture data / fake activity | PASS: home/package fixtures settable only by tests (`bb_services_set`, `bb_shell_set_home_fixture`), labelled. `BB_UI_SELFTEST=1` engineering hook remains reachable in the product exe (N-9) |

## 6. JC-09

Root cause: the canceller thread was started and the 500 submissions ran immediately; on a loaded runner the OS could finish all
submissions before scheduling the canceller (stubs 48172088925: 0 calls), so the race was never exercised. QA-owned fix
(`tests/acceptance/qa_cr002.c`, phase02/qa `631783f`): wait (≤5 s) until the canceller has made a call; submit at least 500 jobs and continue
until ≥1000 cancel calls happened **during** submissions (bounded 20 000 submits / 20 s); assertion now also requires
`started && during > 0`. Nothing weakened, no production change. Local Linux pinned to one CPU (`taskset -c 0`), 5/5 PASS; the
extension engaged in 2/5 runs (501 and 706 submits), i.e. exactly the case that previously proved nothing.

## 7. Inventory accounting (31 rows, 26 P0) — E-QA classification

| Class | Rows |
|---|---|
| Implemented, automated evidence matches the frozen text (owner acceptance pending) | CORE-002, CORE-007, CORE-011, CORE-016, CORE-018 |
| Automated evidence only; frozen text also needs manual, restart, live or physical evidence | CORE-003 (restart + manual bilingual), CORE-005 (keyboard paths across modules; DESIGN_TOKENS icons), CORE-008 (local start only; no project editing exists yet), CORE-014, CORE-015 (fixtures; live release/TLS NOT RUN), CORE-017 (test trust; live resumable download NOT RUN) |
| Partial implementation (current-phase acceptance incomplete) | CORE-001 (clean machine NOT RUN), **CORE-006** (no switch UI), CORE-010 (TD-F32 NOT RUN; autosave later), **ACC-003** (no brand creation UI) |
| BLOCKED (physical Windows evidence, no partial acceptance) | CORE-004, CORE-013 |
| Contract-only | CORE-009; P1: CORE-019 |
| Honest unavailable state | ACC-001, ACC-002; P1: CORE-012 |
| Deferred (owner disposition needed) | ACC-005, ACC-007, ACC-008, ACC-010, ACC-011, ACC-012; P1: ACC-004, ACC-006, ACC-009 |

P0 rows without full implementation **and** without an owner-approved scheduling disposition: CORE-001, 004, 006, 009, 010, 013,
ACC-001, 002, 003, 005, 007, 008, 010, 011, 012 (15 by E's count; G3_HANDOFF states 16 — A to reconcile the list). None is
accepted or waived here.

**Workspace/brand switcher:** BB-CORE-006 (P0, phase 2) reads "Switch brands without cross-brand state or data leakage" and BB-ACC-003
(P0, phase 2) "Owner can create brands with isolated settings, accounts and assets". Storage isolation and the root's
`bbf_app_workspace_open` are implemented and tested, but **no user path exists**: startup never opens a workspace and nothing in the UI
calls the entry point. This is an incomplete current-phase acceptance item, not future scope. Account-level workspaces and
"accounts" in ACC-003 depend on ACC-001 (deferred) and need an owner disposition.

**Blocking acceptance gaps (full Phase 02 NO-GO):**
- A-1 BB-CORE-004 physical IME/Persian editing evidence NOT RUN.
- A-2 BB-CORE-013 Narrator/high-contrast/physical DPI NOT RUN, and the required documented screen-reader gaps + release decision are absent.
- A-3 BB-CORE-006 / BB-ACC-003 have no user-reachable switch or brand creation.
- A-4 15 P0 rows lack owner-approved disposition (list above).
- A-5 BB-CORE-001 clean-machine launch NOT RUN; TD-F32/F-33 mandatory pre-release gate NOT RUN.

**Minimum owner-side manual tests** (on the exact ZIP `ff50c33a…`, physical Windows 10 22H2 and 11 x64, record build SHA):
Owner reported (§2.1) settings persistence, Persian editing, qualitative accessibility and idle performance as passed; record the
itemised results below against those reports rather than repeating them.
1. M-IME (CORE-004): Persian (standard) keyboard + one TSF composition IME in a LIB-01 multi-line field: mixed FA/EN selection and caret,
   copy/paste, undo/redo, ZWNJ half-space, composition commit/cancel, reconversion; screenshot each.
2. M-A11Y (CORE-013): keyboard-only walk with Narrator on HOME-01, SET-01, SET-02, SET-05, LIB-01, Job Center; High Contrast on;
   100/125/150/200 % and a cross-monitor move. Write the screen-reader gap list and the release decision.
3. M-CLEAN (CORE-001): unzip and launch on a fresh VM without developer tools; note SmartScreen behaviour.
4. M-I18N (CORE-003): switch FA/EN and theme, close, relaunch, confirm persistence and route.
5. M-PERF: idle CPU/GPU after the first frame on a physical GPU.
CORE-006/ACC-003 cannot be tested manually until a switch/creation path exists or the owner rules on it.

## 8. Findings

Blocking (implementation): **none**. Blocking (full acceptance): A-1..A-5.

| ID | Sev | Owner | Finding | Disposition |
|---|---|---|---|---|
| N-5 | P2 | A | `hk_backup` reads at most 64 workspace ids and silently ignores the rest (manifest sized for 64): an update backup/rollback could omit workspaces | Unreachable in Phase 02 (no release source, DEC-009). Must fail closed or be unbounded before any release source is configured |
| N-6 | P3 | A | Step-2 binding failure does not quarantine and is not in trial "required" services; INCOMPATIBLE path reports "no binding" although binding was made | Correct CR-004 §3 text and report line; decide whether binding failure blocks trial confirmation |
| N-7 | P3 | A | Undrained shutdown joins the pool before `bbf_net_authorize(0)` | Revoke before join |
| N-8 | P2 security, release gate | A/B | Static imports of non-KnownDLLs resolve app-directory-first (DLL planting for the portable ZIP) | Delay-load + `SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)`, or a protected install location; verify on DEC-008 targets. Pre-release gate, not a G3 implementation blocker |
| N-9 | P3 | B | `BB_UI_SELFTEST=1` engineering hook in the product exe | Compile out of release builds or document |
| N-10 | P3 | A | G3_HANDOFF "stubs CTest 51/51" counts 7 skipped as passed | Correct to 44 passed + 7 skipped |
| N-11 | P3 | B | `bbf_net_authorize` is a process-wide flag: concurrent Check + Install, the first to end revokes the other (fail closed) | Reference-count grants or serialise network actions |
| N-12 | P3 | A/D | Host trust gate calls pm outside the UI serialiser; UI service state is a process singleton (one `bbf_ui` per process) | Latent in Phase 02; route through one pm owner before native packages ship; document singleton |
| N-1/N-2 | P3 | D | carried | open |
| N-4 | — | C | carried | C decides |
| N-13 | P2 | D (A for composition) | Existing engineering profile: Packages `BBF_E_FORMAT` -> Update unavailable on `b9f91f3` (owner, §2.1); fresh profile all OK. Fail-closed, data untouched, but no migration path from that profile and no user-facing recovery guidance | D to classify from the profile's `packages/` contents and log; migrate/verify it, or state the unsupported pre-release format explicitly in the UI and docs. Not an implementation blocker for the engineering candidate (pre-release profiles carry no compatibility promise); resolve before any user-facing build (BB-CORE-010/017) |
| L-1 | info | — | Local Linux (non-authoritative): test_file hard-link sandbox artifact; test_ui_shell/overlay/idle time out under -j6 software rendering. Windows authoritative runs pass | none |

## 9. Design tokens (DEC-021) — exact minimal revision

Change only `revision` and the `icons` object of `docs/design/DESIGN_TOKENS.json`:

```diff
-  "revision": "0.3.0-final-design-closure",
+  "revision": "0.3.1-dec021-icons",
@@
   "icons": {
-    "family": "Lucide",
+    "family": "Hugeicons",
+    "style": "Stroke Rounded",
     "sizes": [
       18,
       20
     ],
-    "library": "lucide-static 0.468.0 (vendored SVG subset, design prototype only)"
+    "library": "@hugeicons/core-free-icons 4.4.0 (MIT; PH02-DEC-021, supersedes the Lucide prototype set of PH02-DEC-005)"
   },
```

SHA-256 before `5a27cfbb73d438e43fe448e4efabff5467b839947dac6810e32d19c337030656`, after
`dbae4252e51533a3e741c6028263e57a30f6c100d4a5f6008ec9b15c0c37a828` (byte-exact, LF, no other change; JSON valid).
Coupled one-line updates, in the same commit, owner-approved: `src/ui/tools/bb_ui_gen.py` `EXPECTED_TOKEN_REVISION` and
`tests/ui/test_ui_tokens.c` revision check (B); `docs/development/phase02/agents/E-QA/tools/g0_baseline_check.py` `FROZEN_SHA256`
entry for DESIGN_TOKENS.json to the new hash, keeping the old hash recorded as the `main@dc5f729` baseline (E). Sizes and every other
token unchanged; the generated provenance hash follows automatically. Not applied here (owner revision of a frozen file).

## 10. Final verification on the QA review candidate

QA changes: `qa_cr002.c` (JC-09), new `qa_g3.c` + CMake entry. Executable unchanged, so heavy 48187909736 (soak 300/300, lifecycle)
is reused; a normal matrix (release, debug-asserts, stubs) runs on `5d36b15`: see §11. Local Linux (non-authoritative): qa_g3 19/0
(probe 6, compose 8, incompat 5), qa_cr002 PASS ×5 single-CPU.

## 11. CI on the QA review candidate

Run **48192689405** (`workflow_dispatch`, ref `review/e-qa-g3-final`, head `5d36b152448b1040b02a36d36e1b01a2abc8276f`, heavy=false): **success**.

| Job | id | Conclusion | CTest | Notes |
|---|---|---|---|---|
| release | 147924326636 | success | 98/98 passed, 0 skipped | qa_g3: probe 6/0, compose 8/0, incompat 5/0, g3_all 3/0; JC-09 PASS (117 591 cancel calls during 500 submits); self-test 983 frames, 21/21 screenshots, 9/9 UIA walks; no `LoadLibraryW` import; WinHTTP import present |
| debug-asserts | 147924326902 | success | 98/98 passed, 0 skipped | qa_g3 same 22/0; JC-09 PASS (284 747 during); self-test 997 frames, 21/21, 9/9 |
| stubs | 147924326870 | success | 52 total = **44 passed + 8 skipped** | skipped: qa_crypto (UNAVAILABLE-BY-CONFIG); qa_storage, qa_settings, qa_packages, qa_ui, qa_storage_mp, qa_registry_real, qa_g3 (BLOCKED-by-config, exit 79). JC-09 PASS (65 948 during); skips are not passes |

Artifacts: release `blueberry-ph02-win64-5d36b152448b` id 16232900645 (`sha256:cfc8e6d6…2ec9`), ZIP SHA-256
`b1e0f6467be433bde077875f3db0d4d1a7aaba36ffb83860890cb159217ad95a`; evidence debug-asserts 16233690911, stubs 16231444537.
`--status` probe output identical in shape to 48187909736 (storage/settings/packages `BBF_E_ARG` in probe mode, network none).
The review ZIP is QA evidence only; the candidate artifact remains `b9f91f3` / 48187909736 (`ff50c33a…d7a2`).
Heavy soak not re-run: executable sources unchanged from `b9f91f3`; heavy 48187909736 (300/300) stands.

## 12. Minimal actions before closure

1. Owner: dispositions for the 15 P0 rows (§7), DEC-007/008/009; decide CORE-006/ACC-003 (implement switch + brand creation in Phase 02, or approve a recorded re-scope).
2. Owner: manual tests 1–5 (§7) on the exact ZIP; TD-F32/F-33 non-elevated run before any release.
3. A: correct CR-004 §3 / report wording (N-6), G3_HANDOFF counts (N-10); mark CR-004 ACCEPTED only with this GO.
4. A/B: N-8 before any distribution; N-5 before any release source.
5. Owner/B/E: apply the §9 token revision with its three coupled pins.
6. Merge QA PR for `phase02/qa` (JC-09, qa_g3) into integration after owner approval. No merge of #28/#11, no main change, no release.
