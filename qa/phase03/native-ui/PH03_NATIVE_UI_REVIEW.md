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

---

# PH03-E05-DELTA: targeted final delta review (2026-12-09)

| Field | Value |
|---|---|
| Final implementation HEAD | `bf29a61b26b8382c7ac45ebc34ddfe8ac78dc98f`, docs only over the executable (`B-UI/HANDOFF.md`) |
| Tested executable | `f9c1eaaf0534adf713c82e932a0fc603e290429d` |
| Delta `02a378c..f9c1eaa`, outside the Core merge | `src/ui/bb_shell_workspace.c` (+7/−8, `bb_ws_overlay` Switch button only); `tests/ui/test_ui_workspace.c` (§4b); `B-UI/UI_POLISH_BACKLOG.md`; handoffs |
| Previous QA head | `b8ab77b` |
| QA validation SHA | `622af5a` on the temporary branch `validation/ph03-e05-delta` (not for merge): `bf29a61` plus `qa/phase03/native-ui/**` plus the E-QA hook |
| **FINAL-DELTA-VERDICT** | **GO**: QA-PH03-UI-01 CLOSED; Core ALIGNED; PR #33 GO at `bf29a61` / exe `f9c1eaa`; service integration OPEN |

## D1. QA-PH03-UI-01 closure

**Source (S).** The Switch button now wipes the password, then calls `do_switch()`.

On `BBF_OK`:
- `clear_scoped()`, unchanged, has already cleared `new_ws`, `new_brand`, `form_err` and `switch_err`, the search state, OV-05 and the pins notices;
- the e-mail is cleared and the dialog closes.

On any failure, the workspace, brand and e-mail drafts are untouched:
- quiesce `BBF_E_BUSY` returns before any mutation;
- a service error sets `switch_err` and calls `reload()`, which does not touch the drafts;
- `do_switch()` reports `BBF_E_UNAVAILABLE` without `open` and also before any mutation.

So BUSY and service errors share one path: drafts kept, dialog open with the reason, password wiped on every attempt.

`clear_scoped()`, `preserve_context()`, `bb_ops_quiesce(3000)`, `bb_ws_busy()` and `bb_ws_dirty()` are byte-unchanged against `02a378c`. Existing quiescence and scope-clearing guarantees are preserved.

**Corrected regression (`test_ui_workspace` §4b, `f9c1eaa`).** The two corrected expectations are right:
- the brand is compared with the brand open *before* the attempt;
- AUTH-03 keeps reporting the last failure after Stay, until the next request.

It covers: one service attempt with no switch; dialog and error; workspace and brand drafts kept; Stay keeps them; a failing retry gives the same outcome with no duplicate switch; a later success switches once, clears the drafts, and leaks none into B.

**Independent E-QA cases (`qa_ph03_ui`, new DLT-01..07; GRD-03b now a real PASS):**

| Case | What it shows |
|---|---|
| DLT-01 | Service error: one attempt, still workspace A and brand A, dialog open, both drafts kept |
| DLT-02 | After failure and Stay: the password is wiped, and the e-mail is kept |
| DLT-03 | Drafts still in AUTH-03; the guard is still armed |
| DLT-04 | A retry asks again first |
| DLT-05 | The retry succeeds exactly once and clears the drafts |
| DLT-06/07 | No workspace-A name, brand, e-mail or password draft in workspace B |

DLT-02 works around the fact that the e-mail edit exposes no value to the accessibility tree: Sign in needs both fields, so a disabled button shows the password is empty, and typing one password character to enable it shows the e-mail was kept.

**Negative control (H, Linux headless, non-authoritative).** The final tree was built with only `src/ui/bb_shell_workspace.c` replaced by the original `02a378c` version (the pre-B02 product code):

| Suite | Result on the original product code |
|---|---|
| `test_ui_workspace` | **FAIL**, 127 passed / 10 failed. First failures at lines 309–311: `bb_ws_dirty`, "Half typed", "Draft Brand" after the failed switch |
| `qa_ph03_ui` | **FAIL**: DLT-01 and DLT-03 fail, and GRD-03b reports FINDING QA-PH03-UI-01 |

With the final `bb_shell_workspace.c` restored: `test_ui_workspace` 137/0 and `qa_ph03_ui` 51/0 PASS, run twice.

So the corrected regression detects the original product defect and passes on the candidate. CI run 48316781880, a failure on `415c577`, is not used as a product negative control: it tested the corrected code against two wrong expectations.

**Result: QA-PH03-UI-01 CLOSED.**

## D2. Accepted Core alignment

- `415c577` has parents `772d0d3` and **`a8984d8`**, and `a8984d8` is an ancestor of `f9c1eaa`.
- `git diff 1cd0c21 f9c1eaa -- src/net src/core src/platform include/bbf/bbf_api.h include/bbf/bbf_net.h` is **empty**, so no earlier Core (`d39267b`) code survives.
- Outside Core, `f9c1eaa` differs from the previously accepted combined tree `b3fe581` (minus QA files) only in the B02 files listed above.

On Windows run 48318971114 (release):
- `refresh_single_flight=5/5 calls=1`;
- `test_api_transport` 591/0 (R-1);
- `test_api_origin` 68/0 (R-2 exact loopback);
- `n11_concurrent=8x2000 failures=0` (N-11).

The UI still uses only `bbf_net_grant_acquire`/`release` for actions. Accepted UI behaviour is unchanged: header 373/373, services 84/84, 31/31 screenshots, 11/11 UIA walks.

**Result: ALIGNED.**

## D3. Exact candidate evidence

**Run 48318971114** (`pull_request`, head `f9c1eaa`). Jobs all success: release 148355957534, debug-asserts 148355958117, stubs 148355958080.
- Evidence `source_sha=76b0e35`, the PR merge ref. Its parents are `823c40a` (`phase03/integration`) and `f9c1eaa`, and its tree is **identical** to `f9c1eaa`, since `823c40a` is already an ancestor.
- The current merge ref `96deb42` for `bf29a61` has the same tree as `bf29a61`.

| Item | Result |
|---|---|
| Release | 106/106, 0 skipped |
| Debug-asserts | 106/106 |
| Stubs | 58/58 |
| `test_ui_workspace` | 137/137 |
| `test_ui_services` | 84/84 |
| `test_ui_header` | 373/373 |
| Native self-test | screenshots 31/31, UIA walks 11/11 |

| Artifact | Detail |
|---|---|
| win64, id 16292898286 | `blueberry-ph03-win64-76b0e3561583`. Re-downloaded zip SHA-256 `982239b9…a92b` matches the API digest |
| `blueberry.exe` inside the dist zip | SHA-256 **`03e7d0f4204d6420a36b78de6cfc66c347be2eab97131c64363fc84a39d15fdf`**, recomputed by E-QA. Matches |
| debug-asserts, id 16294442031 | `sha256:2a922c33…` |
| stubs, id 16292157915 | `sha256:793b1799…` |

**Contracts run 48318971068** (`contracts-v1`, `f9c1eaa`): success.

**Targeted independent Windows run:** **run 48323077071** (`workflow_dispatch` on `622af5a`).
- Jobs all success: release 148370655503, debug-asserts 148370655564, stubs 148370654995.
- Release and debug-asserts: 107/107, `test_ui_workspace` 137/0, **`qa_ph03_ui` 51/0 PASS** (GRD-03b and DLT-01..07 included), `refresh_single_flight=5/5`, 31/31 screenshots, 11/11 UIA walks.
- Stubs: 59/59, with `qa_ph03_ui` BLOCKED by design.
- Artifacts: win64 16295656807 `sha256:f2439fda…`; debug-asserts 16294871695 `sha256:f99b7d28…`; stubs 16295020742 `sha256:85972479…`.

## D4. Remaining obligations

**O-1..O-5 and N-1** are retained verbatim in `docs/development/phase03/agents/B-UI/UI_POLISH_BACKLOG.md`. QA-PH03-UI-01 is marked "CLOSED (pending delta review)" there, and this review confirms CLOSED.

New observation, non-blocking: **O-6**. The AUTH-01 e-mail edit reports an empty accessibility value (`bb_a11y(..., "")`), so assistive technology cannot read back the typed address. Fold it into O-1 before the Narrator pass.

The open integration requirements are preserved in the B-UI handoff. They are **not** component defects:
- REQ-B-A-01/02/03 and REQ-B-C-01 account, workspace and brand bindings (A composes, B binds);
- brand `archived` plus storage selection after S-1;
- sync, offline and the 409 `snapshot_required` / SSE reset mapping, with no synthetic "synced";
- service-level package BUSY and recovery;
- root-context replacement and the second-instance singleton;
- hardware Narrator, IME, per-monitor DPI and manual pointer (NOT RUN);
- the legacy `bbf_net_authorized()` diagnostics row.

## D5. Final delta decisions

| # | Decision | Result |
|---|---|---|
| 1 | QA-PH03-UI-01 closure | **CLOSED**: fix verified by source review, the corrected regression, independent DLT cases and a negative control |
| 2 | Accepted Core alignment | **ALIGNED**: `a8984d8` via `415c577`; Core trees equal to `1cd0c21`; R-1, R-2 and N-11 green on Windows |
| 3 | PR #33 integration at `bf29a61` (executable `f9c1eaa`) | **GO**. The earlier ordering condition is resolved: #33 now carries the accepted Core `a8984d8` itself, so either merge order yields the accepted Core. If PR #36 lands first, its commits simply drop out of #33's diff |
| 4 | Phase 03 service-integration obligations | **OPEN**, as listed in D4. Component acceptance only, not final Phase 03 acceptance |

No material defects. No remediation required.
