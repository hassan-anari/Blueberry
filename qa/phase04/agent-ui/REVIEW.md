# PH04-L-QA01 — Independent component acceptance of the native Agent UI (PH04-L01, PR #48)

| Field | Value |
|---|---|
| Reviewed PR | #48 `phase04/agent-ui` → `phase03/native-ui` (Draft) |
| Reviewed final HEAD | `1ff36a1519c6145d1b30f73644dc24b9623d432c` (docs-only over the executable; verified: `a44523e..1ff36a1` touches `docs/` only) |
| Exact tested executable source | `a44523e1496083486d9b83f535ac3967c6cad148` |
| Reviewed artifact | `blueberry-ph04-agent-ui-review-win64-a44523e14960`, id 16314684933, run 48367018686, digest sha256 `a367cc6c66bfe5b82861e58c55414268725efb9fa48d64da884f85c2ce82ff90` (recomputed by QA on Ubuntu, on Windows and in the QA sandbox) |
| Inner review zip | sha256 `fcd47c3a8bc53b88bacaa06a61216ae3ae6ae4fed30e40bd3919dcb369e10bd3` |
| blueberry.exe (product) | sha256 `9e11df07ebaa487612a838ac8accf3a61f4451a6422c514d3e2858268d5179d3` — recomputed, matches |
| blueberry-agent-preview.exe (engineering preview) | sha256 `109a0fcfe379d6c0f6a047b94e809dc112fe731262b89d302eab3c322d60801b` — recomputed, matches |
| QA branch / PR | `phase04/qa-agent-ui` (from `1ff36a1`) → Draft PR #70 → `phase04/agent-ui`; QA-owned paths only |
| QA workflow | `.github/workflows/qa-phase04-agent-ui.yml` (jobs: identity, windows-reviewed, windows-qa-build) |
| QA Windows runs | **final 48431675459 (QA `c3487e6`): identity, windows-reviewed, windows-qa-build all success**; earlier 48425696813 (`1a82781`, QA regex fail in identity) and 48428486318 (`507653a`, QA-file -Werror in the QA build) are superseded QA-side failures only |

Scope rules honoured: no reviewed source edit, no contract change, no provider call, no deployment, no merge, no
force-push. The reviewed executables were downloaded and hash-verified, never rebuilt for visual acceptance. The source
`a44523e` was rebuilt only to re-run the author's test suites and the QA probes (test execution, not visual evidence).
PR #67 was not used as a baseline and was not touched.

## Evidence classes (kept separate throughout)
| Class | What it is | Where |
|---|---|---|
| **Product executable** | `blueberry.exe`: no transport bound (IR-L-01/02), AGENT-01 and OV-01 say "not connected" | reviewed exe re-run on Windows (selftest, idle probe, UIA probe); headless P-01…P-06, RS-10/11 |
| **Engineering preview executable** | `blueberry-agent-preview.exe`: same shell + LABELLED fixture transport | reviewed exe re-run on Windows (selftest, real-window UIA + SendKeys probe) |
| **Fixture-driven behaviour** | author's `bb_agent_fixture` (synthetic MockProvider profile, no network) through `bb_agent_transport` | `qa_agent_ui` on Windows (headless CUI shell, real CUI input) |
| **Actual backend behaviour** | **NOT TESTED**: no live backend, no product transport, no provider | — |

## Q1 — Scope and evidence integrity: PASS (one evidence-claim correction)
| Id | Check | Result |
|---|---|---|
| ID-01…05 | Artifact name, API digest, producing run 48367018686 at `a44523e`, not expired; PR #48 head = `1ff36a1` | PASS |
| ID-R* | Runs 48367018686 (phase04-agent-ui push), 48367027366 (phase03-build dispatch: release, debug-asserts, stubs), 48367018644 / 48367040499 (contracts-v1 push / PR): head `a44523e`, success, attempt 1 | PASS |
| ID-06…11 | Downloaded zip SHA-256 = digest; inner zip; both exe SHA-256; author SHA256SUMS agree | PASS (Ubuntu + Windows) |
| SEP-01…05 | Fixture label and fixture strings absent from `blueberry.exe`, present in the preview; both embed source `a44523e`; README says NOT A RELEASE | PASS |
| AU-01…08 | Author logs inside the artifact: `test_agent_core` 198/0, `test_ui_agent` 70/0 + 35 shots, ctest -L ui 27/27, product selftest 35/35 + UIA 13/13, preview 32/32 + UIA 6/6, exits 0/0, no invalid-state line | PASS (AU-04 first run: QA regex, fixed) |
| RERUN | Author suites re-run independently on Windows at `a44523e` (same locked toolchain/flags): ctest -L ui **27/27**, `test_agent_core: 198 checks, 0 failed`, `test_ui_agent: 70 passed, 0 failed`, 35 screenshots | PASS |
| SS-01…06 | 32/35/35 screenshots; manifests match files and declared sizes; no pixel-identical captures across different declared states; 13 preview states | PASS |
| CAP | Reviewed exes re-run by QA into fresh folders: product **35/35 byte-identical** to the author's captures and UIA TSVs; preview 24/32 PNG byte-identical, 8 differ only by spinner phase (streaming, run-unknown, failed-partial; ≤150 px in a 14 px box) and the %TEMP% path shown in OV-06 | PASS (not stale; deterministic apart from animation/path) |
| UIA TSV | Author walks: the only focusable unnamed element is the window TitleBar (50037) | PASS |
| Idle | Reviewed product exe idle probe on Windows: 1/3/3 frames (bounds 3/30/45) | PASS |
| Real window | Reviewed exes launched interactively on windows-2025, driven by UIA + SendKeys: product AGENT-01 'not connected' exposed, composer IsEnabled=False, no unnamed focusable element; preview 'Test fixture' exposed, typed text reaches the composer, Shift+Enter newline, Enter sends, Ctrl+J opens the dock (UV-07 PASS in runs 48425696813 and 48431675459, NOT RUN in 48428486318: input timing on the hosted desktop), Tab x40 with no unnamed stop | PASS |
| Contamination | L-O1/L-O5/L-O9 corrections hold in the reviewed captures (consent shows exactly two chips, later states have no stale chips, OV-04 shows a pending verified proposal, OV-04-stale shows the stale warning with Approve disabled). Residual cross-state carry-over is L-O8 (below). | PASS with L-O8 |
| Claim | TEST_EVIDENCE describes the 1280×720 OV-01 capture as an "overlay"; the capture (Win32 and headless) shows the dock **clipped** at the window edge (QA-L-05). | Correction |

## Q2 — Actual UI behaviour (fixture-driven unless marked product)
Windows `qa_agent_ui` final result (run 48431675459, job 148759643485): **117 PASS / 0 FAIL / 8 FINDING / 32 INFO**. Two of 150+ steps set the composer draft programmatically after the headless CUI field did not take the first committed text after a click-focus (T-00, reported as INFO; real keyboard input is separately proven in the real window, UV-04/05). Highlights:

| Area | Checks | Result |
|---|---|---|
| Conversations | C-01…C-14: brand-scoped list, rail search (EN, Persian, no-match text), archived view, archive via row menu and restore, creation by first send, selection loads own history | PASS |
| Delete (OV-09) | DL-01…05: impact text; Escape and Cancel keep; confirm deletes; gone from search | PASS |
| Drafts | D-01…05: per-conversation drafts incl. Persian ZWNJ, kept across selection and route change, new-chat draft separate; draft kept after a refused send (L-04), after consent Cancel (A-08) and after an offline failure (O-03) | PASS |
| Branches | B-01/02/05/06: edit forks a version, regenerate adds a sibling (model + label "Version 2 / 2"); B-04 model switch shows the original history | PASS (model) — **QA-L-01** no UI control switches versions; **QA-L-02** the IR-L-04 note is hover-only |
| Shared AGENT-01 / dock | S-01…06: Ctrl+J dock shows the same conversation and draft (UIA value), a dock send lands in the same conversation, Expand returns to AGENT-01 on it | PASS |
| Attachments / consent | A-01…12: duplicate ignored, PNG sendable / PDF reference-only / EXE not sendable, missing file refused, nothing leaves before consent, Cancel uploads nothing, consent bound to bytes (changed file invalidates), named chip remove, one upload after consent | PASS |
| Streams / recovery | R-00…10: gap, duplicate, malformed, reset, bad offset, offset inside a Persian character, bad hash, early close, 409 snapshot_required, reset+dup+gap → run completes and the final transcript is **identical** to a clean run; R-20/21 must_understand → degraded "Live updates paused" + named Reconnect → terminal | PASS |
| Offline / unknown | O-01/02 offline notice, transcript kept; U-01…04 unknown: no Retry control, model refuses retry, no automatic retry/resend over a long idle period | PASS |
| Cancellation | X-01…03: Stop; "Stopping…" while cancel_requested; "Stopped. The partial answer is kept." | PASS |
| Scroll | V-01: while the reader has scrolled up, new stream output re-pins the transcript to the bottom; no jump-to-latest | **QA-L-03** |
| Keyboard | K-01 Shift+Enter newline (also real-window SendKeys UV-04), Enter sends (UV-05), KB-01/02 Tab traversal: every stop named, no trap (headless 60 presses; real window 40 presses, 0 unnamed) | PASS; focus after Escape on OV-04/OV-09 not restored to the opener (QA-L-06) |
| Responsive / RTL | RS-01 rail → icon rail below 1360; RS-02/03 AGENT-01 at 1280×720 fully inside; RT-01…04 rail and dock mirror in FA; C-12 mixed Persian/English byte-exact | PASS; **QA-L-05** OV-01 dock clipped at 1280×720 and 1366×768 (product and preview) |
| OV-07 truthfulness | L-01 rate_limited + Retry-After countdown; L-03 Enter during Retry-After sends nothing; L-05 quota text without export promise; L-06 capability_unavailable "no paid fallback"; L-07…09 blocked / disabled / not_implemented: honest text, composer disabled, send refused | PASS; L-02 = L-O6 |
| Product exe | P-01…06 (headless product config), real-window UIA probe of the reviewed `blueberry.exe` (UP-*), byte-identical selftest | PASS: honest not-connected, composer disabled, no fixture badge, no send possible |

## Q3 — Approval and consent boundaries: PASS (supported contract behaviour only)
| Id | Check | Result |
|---|---|---|
| AP-01 | Proposal digest differing from the digest the block showed → approval refused (`BBF_E_VERIFY`), no request | PASS |
| AP-02/03 | OV-04 shows the exact 64-hex digest, verified locally (JCS) | PASS |
| AP-04 | States that approval does not resume the run / no undo | PASS |
| AP-05…08 | Reject quotes the exact digest → Rejected; second decision refused without a request; Approve non-actionable | PASS |
| AP-09/10 | 410 on decision → Expired, Approve disabled | PASS |
| AP-11/12 | Approve → Applied; run not resumed; no further decision | PASS |
| (author) | 409 stale → Out of date, Approve disabled (test_ui_agent §5, reviewed captures) | PASS |
| AP-20/21 | Contract example proposal verifies; all contract states incl. `failed` and an unknown future state classified (failed is not producible by the fixture; model-level only) | PASS |
| A-04…12 | Explicit attachment consent (Q2 table) | PASS |
| DL-01…05 | Destructive confirmation (Q2 table) | PASS |
| DW-01…03 | Download intent dialog states staging + verification; tampered bytes refused and the destination never written; `artifact_ref` "Open in its module" disabled with its reason (IR-L-08 metadata limitation honoured) | PASS |
| U-02/04 | Refusal to retry an unknown-effect run; no automatic path | PASS |

## Q4 — Known observations, independently classified
| Id | QA classification | Affects |
|---|---|---|
| L-O6 Send during Retry-After | Confirmed. Send is drawn enabled and is also exposed **enabled/focusable to UIA** (shell sets the a11y state from `ready`, ignoring `retry_at`). Pressing it sends nothing and the draft is kept. Low, non-blocking. | **Product** renderer (any transport) and preview evidence |
| L-O7 running step in an unknown run | Confirmed: a `tool_status` block left `started` keeps "running" + spinner after the run ends `unknown`; the outcome-unknown notice below is correct. Low; owner visual-spec decision. | **Product** renderer (data-dependent; occurs with any backend that leaves a step open) and preview evidence |
| L-O8 preview duplication / cosmetics | Confirmed harness-only: locale variants share conversations, so run-unknown shows two "Publish the reel now" turns, failed-partial shows the previous unknown turn, the rail repeats "Rebalance pillars". Per-state validity asserts still hold; no product code involved. Cosmetic. | **Preview evidence only** |
| L-O1 / L-O2 / L-O3 / L-O4 / L-O5 / L-O9 (corrected) | Verified fixed: L-O1 reviewed captures clean; L-O2 A-01; L-O3 rate-limited/quota notices in view (L-01, captures); L-O4 L-05; L-O5 OV-04 captures show a pending verified proposal; L-O9 OV-04-stale captures show stale + Approve disabled. L-O2/L-O3/L-O4 were product fixes; L-O1/L-O5/L-O9 fixture/harness. | Closed |

## Q5 — Design and accessibility
Reviewed: all 32 preview and 35 product Win32 captures from the artifact, the QA headless captures, and the real-window
captures from the UIA probe, against AGENT-01 / OV-01 / OV-04 / OV-06 / OV-07 / OV-09 and CHAT_VISUAL_SPEC.
* Hierarchy, spacing, typography, tokens: consistent with the accepted shell; no redesign; transcript max width,
  quiet surfaces, user bubbles vs flat answers, typed cards as specified. No clipping on AGENT-01 at 1600×1000 or
  1280×720 (EN/FA).
* RTL: chrome, rail and dock mirror; code, digests, URLs and ids stay LTR; mixed Persian/English runs read correctly.
* Disabled states: composer/attach disabled when unavailable (UIA IsEnabled=False in the real window for an empty
  draft); Approve disabled for stale/expired/decided; exception L-O6.
* Accessible names: every focusable control named (headless tree, author's Win32 TSVs except the TitleBar, real Tab
  traversal).
* Findings: QA-L-01, QA-L-02, QA-L-03, QA-L-05, QA-L-06 below. Cosmetic: OV-06 "Destination" and the context panel
  show raw brand UUIDs and OV-04 a raw ISO expiry (fixture scope has no display names; owner to decide for the
  product binding).
* **NOT RUN** (not genuinely exercised): Narrator / screen-reader session; physical IME (Persian keyboard
  composition); per-monitor DPI, 125/150/200 % scale and multi-monitor; manual pointer hover / tooltips. The real-window
  probe used UIA + SendKeys on a hosted runner: it is not any of these.

## Findings
| Id | Severity | Surface | Finding | Evidence | Owner / disposition |
|---|---|---|---|---|---|
| QA-L-01 | Medium | AGENT-01 versions | The version selector is display-only ("Version 2 / 2"): no control switches to the previous version or sibling; `prev_version`/`next_version` strings are unused and `bb_agent_switch_branch` is never called by the UI, so after Edit/Regenerate the earlier branch is unreachable from the UI (kept server-side). AGENT_CHAT_UX / CHAT_VISUAL_SPEC call for a version selector. | B-03b; B-04 (model works) | L-AGENT-UI: add prev/next on the label, or owner waiver |
| QA-L-02 | Low | AGENT-01 versions | The IR-L-04 limitation "versions known on this device" is only a hover tooltip: not visible, not in the UIA tree. | B-07 | L-AGENT-UI |
| QA-L-03 | Medium | AGENT-01 / OV-01 transcript | Stream output always re-pins to the bottom, even when the reader scrolled up; there is no jump-to-latest (`jump_latest` string unused; code comment says "follow only near bottom"). Spec: "Scroll follows stream only if user near bottom; show jump-to-latest otherwise." | V-01 | L-AGENT-UI |
| QA-L-04 | Low | Composer | = L-O6, plus the UIA state is also enabled during Retry-After. | L-02, L-03 | L-AGENT-UI (open, non-blocking) |
| QA-L-05 | Medium | OV-01 dock frame | At 1280×720 and 1366×768 the dock is pushed past the window edge: its Close button and composer Send are off-window (1440×900 fits). Same at the accepted shell `bf29a61` (negative control) — **pre-existing**, not introduced by PR #48; TEST_EVIDENCE calls the capture an overlay. | RS-10…12 on Windows (run 48431675459); `qa_dock_control.c` at bf29a61 and a44523e (Linux headless, NOT Windows evidence): 1280/1366 OUTSIDE, 1440 inside on both; reviewed captures HOME-01_OV-01-dock_en-dark_1280x720 (Win32) and OV-01_dock_en-dark_1280x720 (headless) | B-UI (shell dock frame); TEST_EVIDENCE wording |
| QA-L-06 | Low | OV-04 / OV-09 | After Escape closes OV-04 or OV-09, keyboard focus is not returned to the control that opened it (headless; not confirmed in a real window). | AP-13i, DL-03i | L-AGENT-UI |
| L-O7 | Low | Transcript | Confirmed (Q4). | U-05 | owner decision |
| L-O8 | Cosmetic | Preview evidence | Confirmed harness-only (Q4). | captures | L-AGENT-UI harness |

No Critical or High finding. No finding in the approval, consent, destructive-confirmation, download-verification or
unknown-effect boundaries.

## Q6 — Integration obligations (disposition, unchanged by this review)
| Item | Status | QA note |
|---|---|---|
| IR-L-01/02/03 | OPEN (A-CORE) | Verified the product binds nothing: fixture absent from `blueberry.exe`, AGENT-01/OV-01 "not connected", send refused, startup "network access: none" |
| IR-L-04 | OPEN (API) | UI shows device-local versions; see QA-L-01/02 |
| IR-L-05 | OPEN (API) | No server job in OV-03; label helper only (author test) |
| IR-L-06 | OPEN (B-UI) | Strings still local to `bb_shell_agent_strings.h` |
| IR-L-07 / CP-K1…K8 | UNAPPLIED | No export, no route modes beyond the contract's (only when capabilities list >1), no memory history, no artifact versions/delete, no revert/undo ("not available in this version"), no reconcile, unknown never retried, approval semantics unchanged |
| IR-L-08 | OPEN (API) | `artifact_ref` open disabled with reason; `file_ref` download verified |
| Contracts | UNCHANGED | `contracts/`, `server/`, `include/` unchanged `bf29a61..1ff36a1`; diff vs `bf29a61` limited to `src/ui`, `tests/ui`, `docs/development/phase04`, the phase04-agent-ui workflow |
| Separate gates | NOT IN SCOPE | Product transport binding, operational local actions, live providers (G10), Discovery (G01), full Agent operational acceptance, real Windows/backend integration, PR #67 |

## Acceptance matrix
| Requirement | Product exe | Preview exe | Fixture behaviour | Live backend |
|---|---|---|---|---|
| Identity / provenance | PASS | PASS | — | — |
| Honest not-connected | PASS | n/a | n/a | NOT RUN |
| Conversations, search, archive, delete | n/a (unbound) | PASS (captures, UIA) | PASS | NOT RUN |
| Drafts, shared dock state | n/a | PASS (UV-07) | PASS | NOT RUN |
| Branches / versions | n/a | — | PASS model; QA-L-01/02 | NOT RUN |
| Attachments + consent | n/a | PASS (captures) | PASS | NOT RUN |
| Streams, recovery, unknown | n/a | PASS (captures) | PASS | NOT RUN |
| Scroll / focus / keyboard | — | PASS keyboard (real window) | QA-L-03, QA-L-06 | NOT RUN |
| Responsive / RTL / mixed text | PASS AGENT-01; QA-L-05 dock | PASS AGENT-01; QA-L-05 dock | PASS | — |
| Quota / rate limit / offline truth | n/a | PASS (captures) | PASS; L-O6 | NOT RUN |
| Approvals / digest / stale / expired / applied / rejected / failed | n/a | PASS (captures) | PASS (failed: model only) | NOT RUN |
| Downloads intent + verification | n/a | — | PASS | NOT RUN |
| Accessibility names / disabled | PASS | PASS | PASS; L-O6 | — |
| Narrator, IME, DPI, manual pointer | NOT RUN | NOT RUN | NOT RUN | NOT RUN |

## Reproducible commands
```
# CI (all three jobs): push to phase04/qa-agent-ui or dispatch the workflow
gh workflow run qa-phase04-agent-ui.yml --ref phase04/qa-agent-ui
# identity only (needs a token with actions:read for the artifact zip)
curl -sSfL -H "Authorization: Bearer $GITHUB_TOKEN" \
  https://api.github.com/repos/hassan-anari/Blueberry/actions/artifacts/16314684933/zip -o review-artifact.zip
python3 qa/phase04/agent-ui/verify_identity.py --artifact-zip review-artifact.zip --out out --extract out/x
# QA probes against the exact source (any platform with the native shell; Windows evidence comes from CI)
git worktree add ../a44523e a44523e1496083486d9b83f535ac3967c6cad148
cmake -S ../a44523e -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_FETCH_DEPS=ON \
  -DCMAKE_PROJECT_INCLUDE=$PWD/qa/phase04/agent-ui/qa_hook.cmake
cmake --build build --target qa_agent_ui qa_dock_control && ./build/qa_agent_ui && ./build/qa_dock_control
# negative control: the same qa_dock_control.c against bf29a61 (no Agent UI) -> 1280/1366 OUTSIDE, 1440 inside
```

## Verdicts
### FINAL-AGENT-UI-QA-VERDICT

**1. UI component verdict (PH04-L01 native Agent UI at `a44523e`, reviewed head `1ff36a1`): GO WITH CONDITIONS.**
* Identity and evidence: exact. Artifact digest, inner zip and both executables independently recomputed; product and
  preview separation confirmed inside the binaries; author counts (198/0, 70/0 + 35, 27/27, 35/35 + 13/13,
  32/32 + 6/6) confirmed from the author's logs and **reproduced** on Windows; reviewed captures are not stale (product
  re-run byte-identical, preview differences limited to spinner phase and %TEMP% path).
* Behaviour (fixture-driven), approval / consent / destructive / download / unknown-effect boundaries: no defect.
* No Critical or High finding. Conditions before merge (fix or explicit owner waiver):
  QA-L-01 (version switching not exposed) and QA-L-03 (stream always re-pins; no jump-to-latest), both Medium
  spec deviations in product UI code. Tracked, non-blocking: QA-L-02, QA-L-04 (= L-O6), QA-L-06, L-O7, L-O8.
  QA-L-05 (dock clipped at 1280/1366) is pre-existing in the accepted shell `bf29a61` (owner B-UI) and the
  TEST_EVIDENCE "1280×720 overlay" wording should be corrected; it does not block this component.

**2. Product integration verdict: NOT ACCEPTED — BLOCKED (out of scope of this component review).**
* `blueberry.exe` binds no transport (IR-L-01/02/03 open): it honestly shows "not connected" and sends nothing. No live
  backend, provider, Discovery, product transport or real Windows/backend integration was exercised. Combined product
  acceptance (shell + Agent UI + backend), live providers (G10), Discovery (G01) and full Agent operational acceptance
  remain separate gates. IR-L-04/05/06/08 open; CP-K1…K8 unapplied; contracts unchanged.

**NOT RUN:** Narrator / screen reader; physical IME; per-monitor DPI, scale factors and multi-monitor; manual pointer
hover / tooltips; live backend and providers; PR #67 (not the baseline, untouched).

Stopped at FINAL-AGENT-UI-QA-VERDICT. No merge, no deployment, no reviewed source or contract change.
