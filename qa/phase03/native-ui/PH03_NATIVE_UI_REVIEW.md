# PH03-E05: independent Native UI acceptance of PR #33 (E-QA)

| Field | Value |
|---|---|
| Reviewed candidate HEAD | `fbedc2be530409c689b3a2696241d24fb458a486` (`phase03/native-ui`). Docs-only over the executable |
| Tested executable | `02a378c807c1af3a14a097917242ed1a454200d6` |
| QA branch / Draft PR | `phase03/qa-native-ui` → `phase03/native-ui`, Draft PR #47 (do not merge) |
| QA validation SHAs | **(a)** `40e1e39`: candidate + `qa/phase03/native-ui/**` + E-QA hook. **(b)** `b3fe581` on the temporary branch `validation/ph03-e05-combined` (not for merge): the tree of `02a378c` merged cleanly with the accepted Core `a8984d8`, so `src/net`, `src/core`, `src/platform`, `bbf_api.h` and `bbf_net.h` are equal to `1cd0c21`, plus the same QA files |
| Date | 2026-12-09 |
| **Verdict** | **GO for PR #33 component integration**, on one ordering condition (§2): it lands after PR #36 `a8984d8`. No material defects; one Low finding. Not final Phase 03 acceptance. |

## 1. Evidence classes

| Class | Meaning |
|---|---|
| **W** | Real Windows x64 `phase03-build` job: native Win32 window self-test, UIA walks, ctest |
| **H** | Headless software-rendered native shell with real CUI input and the CUI accessibility tree (the tree the UIA provider serves). On Windows CI it is also class W for logic, **not** a Narrator/IME/DPI result |
| **V** | Visual review of PNG evidence by E-QA |
| **S** | Source inspection |
| **NOT RUN** | Hardware Narrator, physical Persian IME, multi-monitor per-monitor DPI changes, manual pointer hover |

### 1.1 Author evidence, run 48233535930 (verified)

| Item | Detail |
|---|---|
| Event | `pull_request` on `02a378c` |
| Evidence `source_sha` | `c174bc5`, the PR merge ref with `phase03/integration@823c40a` |
| Jobs | release 148062975365, debug-asserts 148062975177, stubs 148062975009: all success |
| win64 artifact | Re-downloaded; zip SHA-256 `7283714697f0edd8227e47d43ed9cb9f2ff45c50d6b26b691f2934e696fd3bb3` matches the API digest and the handoff |
| Release ctest | **105/105**, skipped=0 |
| Native self-test | **screenshots 31/31**, **UIA walks 11/11**, 1442 frames, backend win32, fonts ok (`smoke_gui.txt`) |

## 2. Provenance finding (integration order)

`b9d48a3` merged `phase03/core` at **`d39267b`**. That is the Core candidate that received the original **NO-GO** (QA-PH03-01 High, refresh single-flight broken by cancel; QA-PH03-02 Low). It is not the accepted `1cd0c21`/`a8984d8`, so `02a378c` contains the pre-fix `src/net/bbf_api.c`.

This is not a UI defect, and the merge is clean:
- The three-way merges into the accepted Core and into Storage `d43e07c` produce no conflicts (checked locally).
- Validation SHA (b) proves the UI works on the accepted Core.

**Obligation:** PR #33 must not land in `phase03/integration` before PR #36 (`a8984d8`). Alternatively, B merges `a8984d8` into `phase03/native-ui` first. If #33 landed first, the integration branch would temporarily carry the NO-GO Core.

## 3. Independent evidence

### 3.1 `qa/phase03/native-ui/qa_ph03_ui.c` (`qa_ph03_ui`, headless H)

44 checks plus 1 reproduced finding. It uses an E-QA **labelled** adapter for the workspace and account cases.

**A11Y sweep (24 cases).** Routes HOME-01, AUTH-01/02/03, SET-01 and LIB-01, in EN/FA, at 1600x1000 (dark) and the 1280x720 minimum (light). It checks that:
- every visible interactive control has an accessible name;
- every control lies inside the window horizontally;
- enabled controls are at least 24 px (WCAG 2.5.8). This is gated for the Phase 03 routes and reported only for the Phase 02 SET/LIB controls;
- FA trees are RTL-flagged;
- no FA button carries a Latin-only name (a language's own name is allowed).

**Keyboard.**
- **KB-01/02:** Ctrl+K opens the palette; Escape closes it.
- **KB-03/04:** Alt+Left goes back; Back is enabled and a Tab stop when there is history.
- **KB-05:** Tab reaches Search, Jobs, Notifications and Account.
- **KB-06:** Help is reported to assistive technology as disabled (it is not a silent dead control).

**Mixed script.** MIX-01/02: a Persian workspace name in the EN UI, and Latin plus Persian names in the FA chooser, are intact.

**Guard.**
- **GRD-01:** a typed account e-mail guards the switch.
- **GRD-02:** Escape on the confirmation equals Stay: no switch, draft kept.
- **GRD-03a:** a failed switch stays on the current workspace with the failure named.
- **GRD-03b:** finding QA-PH03-UI-01 reproduced (section 5).

**Scope.**
- **SCP-02:** a confirmed switch discards the drafts it warned about and shows no information from the previous workspace.
- **SCP-01:** the palette closes and the query is cleared after a switch.

**Account.**
- **ACC-01:** the typed password never appears in any accessible name or value, and the field is flagged PASSWORD.
- **ACC-02:** no signed-in claim while signing in.
- **ACC-03/04:** expired shows the warning and is not presented as signed in.
- **ACC-05:** error is shown as an error.
- **ACC-06:** the product binding says accounts are not in this build.

Results:

| Run | Result |
|---|---|
| Linux headless | 43 PASS + 1 FINDING, run twice |
| Windows | Two dispatch runs; every job succeeded.

**Run 48311826100 (SHA a)**

| Job | Result |
|---|---|
| release 148330726867 | 106/106 |
| debug-asserts 148330727647 | 106/106 |
| stubs 148330727579 | 58/58, 9 skips; `qa_ph03_ui` BLOCKED by design |

- `qa_ph03_ui`: 43/0 + 1 FINDING in release and in debug-asserts.
- Native self-test: 31/31 screenshots, 11/11 UIA walks.
- win64 artifact 16288648236: `sha256:e90f936e…`.

**Run 48311839725 (SHA b, combined with the accepted Core)**

| Job | Result |
|---|---|
| release 148330777636 | 107/107 |
| debug-asserts 148330777069 | 107/107 |
| stubs 148330777500 | 59/59, 9 skips |

- `qa_ph03_ui`: 43/0 + 1 FINDING.
- `refresh_single_flight=5/5`.
- Native self-test: 31/31 screenshots, 11/11 UIA walks.
- win64 artifact 16291091604: `sha256:e4dfc145…`. |

### 3.2 Independent analysis of the author's UIA walks (W)

The 11 TSVs were parsed by E-QA:
- 0 unnamed interactive CUI elements in every walk;
- FA walks carry Persian names, except version strings and raw `BBF_OK` status texts on SET-05 FA. SET-05 is a Phase 02 page and these are pre-existing technical values (observation O-3).

Non-focusable but invokable buttons:
- **Help** on every page, which is disabled;
- **Back** on HOME-01 at the history start, which is disabled;
- **New content** on HOME-01, which is disabled with no workspace storage;
- **Create** on AUTH-03, which is disabled and explained as unavailable.

Duplicate accessible names: "Job center" (HOME-01), "Account" (AUTH-03: header button and page button) and "Notifications" (LIB-01). See O-1.

### 3.3 Visual review (V)

Reviewed:
- native self-test HOME-01 EN-dark and FA-light at the 1280x720 minimum;
- the FA tooltip clamped at the edge;
- AUTH-02 FA at 1280x720;
- AUTH-03 FA.

Findings:
- Approved layout preserved: shared Back plus title, contextual Ask Agent and New content beside it, compact 38 px header icons in reading order, and mirrored RTL with Back on the trailing edge.
- The tooltip stays inside the window at the edge.
- Truthful unavailable copy is shown everywhere.
- Observation O-2: the FA sidebar workspace status is ellipsised at 1280x720 ("هیچ فضای کاری ب..."). The full text is in the accessible name.

## 4. Decisions

| # | Decision | Result |
|---|---|---|
| 1 | **GO/NO-GO, PR #33 component integration** | **GO**, on the condition in §2: land after PR #36 `a8984d8`, or merge it first |
| 2 | **Visual and interaction acceptance** | **ACCEPTED** for UI-POLISH-04..08: tooltips RTL/LTR, shortcut and edge clamp; shared header and palette; shared Back and keyboard; approved Overview actions; semantic icons and fonts. Headless, native self-test and UIA evidence. NOT RUN: Narrator, physical IME, multi-monitor DPI, manual pointer |
| 3 | **Adapter-driven account/workspace behaviour** | **ACCEPTED (adapter-driven)**: selection, guarded switching, quiescence, scoped clearing, account/auth/recovery, expired, error and unavailable states. Labelled adapter only, not service integration. Finding QA-PH03-UI-01 (Low) is open and non-blocking |
| 4 | **Remaining service-integration requirements** | **OPEN** (§6). Their documented absence is not a defect |
| 5 | **Material defects** | **None.** One Low finding, with optional remediation listed in §5 |

## 5. Findings

**QA-PH03-UI-01, Low (non-blocking).** In `src/ui/bb_shell_workspace.c`, `bb_ws_overlay` (Switch button, around lines 276–283), the code clears `v->new_ws`, `v->new_brand` and `v->password` **before** `do_switch()` and restores only `v->email` when the switch fails.

So when a confirmed switch fails (for example `BBF_E_BUSY` from `bb_ops_quiesce`, or a service error), the user stays on the current workspace with the dialog open, but the typed workspace or brand name drafts are silently gone. Wiping the password is correct.

Reproduction: `qa_ph03_ui` GRD-03b, where the adapter `open()` returns `BBF_E_IO`.

Remediation (B, one change): clear the drafts only after `do_switch() == BBF_OK`, or restore `new_ws`/`new_brand` on failure, as is already done for the e-mail. Add a regression check.

**Observations (not defects):**
- **O-1:** duplicate accessible names for different controls on the same page ("Account" on AUTH-03; "Job center" on HOME-01; "Notifications" on LIB-01). Give them distinguishing names, for example "Account menu" and "Account settings". Recommended before the hardware Narrator pass.
- **O-2:** FA sidebar workspace status ellipsised at 1280x720. The accessible name is complete.
- **O-3:** SET-05 FA shows raw `BBF_OK` and version strings (Phase 02 page, pre-existing).
- **O-4:** Phase 02 SET-01 "Reduce motion" switch (36x20) and LIB-01 segmented options (20 px high) are below 24 px. Pre-existing, unchanged by PR #33, reported only.
- **O-5:** `sync_json` states cover local_only, idle, pending, syncing, conflict, paused and error. There is no explicit "offline" or "snapshot/stream-reset recovering" state, so these would fall to "error" (`sync.error`). This is an integration requirement (§6), not a defect today, because no sync service is bound.

## 6. Remaining integration obligations

- **Order with Core:** see §2.
- **Network grant API:** the UI uses only `bbf_net_grant_acquire`/`release` (`bb_shell_packages.c` 74/92), one grant per action. This is compatible with the accepted Core N-11. Residual: `bb_shell_packages.c:408` still reads the legacy `bbf_net_authorized()` for a diagnostics row only.
- **Account/workspace/brand services (REQ-B-A-01/02/03, REQ-B-C-01):**
  - A composes `workspace_ops`/`account_ops` in `bbf_ui_context`;
  - B binds them in `bb_workspace.c`;
  - storage now offers `bb_brand_list_json` with `archived` and `bb_selection_*` (PR #34). After S-1, the UI brand row should carry `archived` and use storage selection.
- **Sync and stream-reset recovery:** map storage/transport states to the UI, including offline and the 409 `snapshot_required` / SSE reset recovery from PR #34 and PR #36. Never show a synthetic "synced".
- **Native package BUSY and recovery:** the UI-side `bb_ops_quiesce` BUSY path exists. Service-level BUSY from the real package manager and recovery after a failed or partial operation need integrated execution.
- **Singleton and context switch:** a context switch currently quiesces UI operations and clears scoped UI state. A real root context replacement (A) and singleton behaviour with a second app instance are NOT RUN.
- **Hardware acceptance:** Narrator, physical IME, per-monitor DPI and manual pointer, all NOT RUN.
