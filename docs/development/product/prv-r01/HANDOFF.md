# PRV-R01 — Startup Recovery and Mandatory Workspace Context — HANDOFF

Owner findings: **PRV-001** (startup recovery) and **PRV-011** (mandatory workspace / initial Brand / last-used restore),
Issue #136, binding owner scope decision comment 7674142840 (corrective wave only).

- Branch: `remediation/prv-r01-startup-workspace` — Draft PR #137 → `phase03/integration`
- Frozen base: `phase03/integration` @ `90a37f5862730ea2a3fff028adbe0015b795c1c4`
- No promotion / merge by this task. Engineering/TEST build only; nothing signed or issued.
- The last verified remote SHA is recorded in the PR description and the final handoff message (a commit cannot carry its own SHA).

## Reproduction (base 90a37f58)
`src/app/bbf_app.c` `open_packages()` diagnoses a failed registry open (CR-D1) and records it in the startup report, but
`bbf_app_init` always creates the UI and `bbf_shell` always draws the normal shell; the existing recovery panel is only
reachable inside Packages. Owner observation (PRV-001): Package manager / Update service "could not be opened", normal
shell opened. Reproduced headless on Linux with the owner's exact Phase 01 prototype schema
(`tests/fixtures/packages/n13/spike_r1e_packages_schema.sql`): base `bbf_pkg_open -> BBF_E_FORMAT`, diagnosis
`foreign_prototype, blocks_open:true, set_aside_allowed:true` (test_pkg_n13), and the composition continues to the shell.
Workspaces (PRV-011): base never opens a workspace implicitly (AUTH-03 "reopen last" only) and `bbf_app_workspace_open`
names a brand "Default" for any brandless workspace opened without a brand id; AUTH-03 create takes a workspace name only.

## Fix (what changed)
| Area | Files | Change |
|---|---|---|
| Startup host (composition-internal, no public ABI) | `src/ui/bb_startup.h`, `src/ui/bb_startup.c` | `bb_startup_host` published by the composition like `bb_agent_host`; pure entry decision `bb_su_entry_decide` |
| Composition | `src/app/bbf_app.c`, `src/app/bbf_app_online.h` | critical-service health (data roots, jobs, host, storage, settings, package registry; update/optional/offline/remote are never blockers); `recheck` reopens the registry (busy cleared / data changed) with the same §6 steps 3-5; set-aside / complete / roll back are the EXISTING controller (`rc_*` → `bbf_app__recovery_execute`, fresh diagnosis + token + confirmation, rename-only); brand resolution (preferred → workspace default → only live brand; none → initial Brand; several → choice); `create_initial` (workspace + explicit initial Brand made default; recoverable: a brandless workspace is offered for initial Brand setup next); `add_initial_brand`; host published only for GUI runs; startup report gate line |
| No automatic "Default" | `src/app/bbf_app.c` | `ws_open_impl(allow_default)`: the GUI context operation never names a brand; the public `bbf_app_workspace_open` and headless context operations keep their earlier contract for existing callers |
| Shell | `src/ui/bb_shell_startup.c`, `src/ui/bb_shell.c`, `src/ui/bb_shell_priv.h`, `src/ui/CMakeLists.txt` | the gate owns the frame before any normal shell surface: dedicated recovery screen (reason, diagnosis class, confirmation switch, Set aside / Complete / Roll back, Check again, Exit, data-preserved note); workspace setup; initial Brand setup; brand choice; chooser; closing the workspace returns to the chooser |
| AUTH-03 | `src/ui/bb_shell_workspace.c` | with the host: create needs workspace + initial Brand names; Open goes through the entry rules |
| Strings | `assets/i18n/en.json`, `assets/i18n/fa.json` | `su.*` keys, EN + FA |
| Tests / CI | `tests/ui/test_ui_startup.c`, `tests/ui/CMakeLists.txt`, `.github/workflows/prv-r01-startup.yml` | real composition + real product shell; Windows exe matrix |

## Local verification (Linux, Debian 13 sandbox, gcc 14.2, Debug, BB_WERROR=ON, default product configuration)
`ctest -R "^(test_ui_startup|test_ui_workspace|test_ui_i18n|test_ui_router|test_app_compose|qa_g3|test_pkg_n13|test_ui_shell|test_ui_services|test_ui_live_services)$"`
→ 10/10 passed. `test_ui_startup`: 116 checks passed:
clean → setup (create refused without Brand; no "Default"); restart one → opened; two → last restored; invalid last Brand →
chooser → open; legacy brandless → initial Brand; legacy "Default" brand kept; Phase 02 schema-1 registry → migrated, not
blocked; owner foreign prototype → recovery screen, no change before confirmation, set-aside after confirmation, original
packages.db (same SHA-256) beside RECOVERY.json, health rechecked → entry; corrupt → blocked, Check again keeps it
blocked, set-aside → entry; busy (packages.lock held EXCLUSIVELY by a second process) → blocked, Check again while held
→ blocked, after release → entry; newer schema → blocked, no set-aside, file unchanged, Exit; FA + light theme render.
Known unrelated local failure: `test_file` (core platform, `bbf_file_open(... APPEND ...)` at test_file.c:140) fails in this
sandbox filesystem on unchanged platform code; to be confirmed by CI.

## CI (final executable source `77c3663ecfe2fbd7091d009648e395a96af8fa8a`)
| Workflow | Result | Run |
|---|---|---|
| prv-r01-startup (targeted, this task) | success | https://github.com/hassan-anari/Blueberry/actions/runs/49131585151 |
| phase03-build (Windows release / stubs / debug-asserts) | success | https://github.com/hassan-anari/Blueberry/actions/runs/49131589695 |
| phase03-e2e (real backend, incl. UI-driven AUTH-03 flows) | success | https://github.com/hassan-anari/Blueberry/actions/runs/49131589683 |
| phase03-win-e2e | success | https://github.com/hassan-anari/Blueberry/actions/runs/49131589705 |

Artifacts of run 49131585151 (separate deliverable / evidence):
- Deliverable `prv-r01-windows-x64-engineering-1` id 16684103785, sha256 `a2c93aae6a9e3653b7a798e460efc63a20b13078ed27ea198cea6ee380f47299` (engineering, unsigned, staged blueberry.exe folder + SHA256SUMS.txt)
- Evidence `prv-r01-evidence-windows-1` id 16684571871, sha256 `f45795e1c904652bb0ad32e4db0a38d36de7fe2b2761ebebdff9c9245be77d68`
- Evidence `prv-r01-evidence-linux-1` id 16683951314, sha256 `9393d6c5153b8e53662d5794b2a13aeebc4ee77928fc889f69f3ffc893a21df9`

Windows suites: test_app_compose, test_ui_router, test_ui_i18n, test_ui_workspace, test_ui_startup, test_pkg_n13, qa_g3 — 7/7.
Real blueberry.exe, `%LOCALAPPDATA%\Blueberry` data root, hidden Win32 window (`exe_summary.txt`):

| Case | Gate | Entry decision | Opened | Registry file |
|---|---|---|---|---|
| clean | usable | setup | no (setup screen) | created by the normal open |
| one | usable | open the only workspace | yes | normal open |
| multiple | usable | restore last | yes (last workspace + Brand) | normal open |
| invalid_last | usable | restore last → chooser | no | normal open |
| legacy_brandless | usable | only workspace → initial Brand setup | no | normal open |
| phase02 (schema 1) | usable | setup | no | migrated by the existing transactional open |
| foreign (owner prototype) | BLOCKED, BBF_E_FORMAT | — | no | unchanged (digest identical) |
| corrupt | BLOCKED, BBF_E_FORMAT | — | no | unchanged |
| newer schema | BLOCKED, BBF_E_INCOMPATIBLE | — | no | unchanged |
| busy (exclusive packages.lock, 2nd process) | BLOCKED, BBF_E_BUSY | — | no | unchanged |

The window self-test's own assertions target the normal shell (UX03 navigation), so runs that stop at the gate / setup
exit 4 by design; the gate and entry outcome are read from the startup report and the app log, and the PNG captures in
the evidence show the recovery / setup screens.

## Limitations / pending
- The NSIS/MSI installer itself is not re-run: the Windows case matrix uses the staged product executable against the
  installed default data location (`%LOCALAPPDATA%\Blueberry`). Owner physical retest on the installed build is pending.
- Interactive GUI clicks on Windows are covered by the headless shell on the real composition (same CUI input path);
  the Windows window runs record the gate / entry decision, logs and captures, not clicks.
- An updater-restore quarantine (BB_SU_REGISTRY_UPDATE) is shown with Check again / Exit only; finishing it still needs a
  restart (existing step-1 behaviour, unchanged).
- Public `bbf_app_workspace_open(ws, NULL)` and headless `workspace_ops->open(ws, NULL)` keep the earlier "Default"
  fallback for existing callers (e2e suites); every GUI product path refuses it.
- No package-service interface changed (nothing to coordinate with R02).
