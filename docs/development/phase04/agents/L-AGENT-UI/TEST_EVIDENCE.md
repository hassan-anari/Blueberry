# PH04-L01 — L-AGENT-UI test evidence

All results below are for the **exact executable revision `a44523e1496083486d9b83f535ac3967c6cad148`** on branch
`phase04/agent-ui` (2026-12-09). Later commits on the branch are documentation only (`[skip ci]`).
Fixture data is synthetic (labelled MockProvider fixture); no live provider, no network in tests.

## Windows x64 CI (MinGW-w64 UCRT64, locked toolchain) — PASS

| Workflow / run | Job | Result |
|---|---|---|
| phase04-agent-ui (push) **48367018686** | 148528624657 Agent UI release | success — ctest `-L ui` 27/27; test_agent_core 198 checks 0 failed; test_ui_agent 70 passed 0 failed, 35 screenshots; product selftest 35/35 screenshots, UIA 13/13; Agent preview selftest 32/32 screenshots, UIA 6/6, every state validity check passed (`preview_selftest_exit=0`); system-DLL imports only |
| phase03-build (workflow_dispatch) **48367027366** | 148528674072 release | success — 108/108, gui_exit=0, screenshots 35/35, UIA 13/13 |
| | 148528674702 debug-asserts | success — 108/108, gui_exit=0, screenshots 35/35, UIA 13/13 |
| | 148528674788 stubs | success — 59/59 (incl. test_agent_core 198), gui_exit=3 by design (no native UI) |
| contracts-v1 push **48367018644** / PR **48367040499** | contracts | success (contracts/v1 unchanged) |

## Review artifact (unsigned engineering build, NOT A RELEASE)

| Item | Value |
|---|---|
| Actions artifact | `blueberry-ph04-agent-ui-review-win64-a44523e14960`, id **16314684933**, 57,116,638 bytes, digest sha256 `a367cc6c66bfe5b82861e58c55414268725efb9fa48d64da884f85c2ce82ff90` (= sha256 of the downloaded zip) |
| Inner review zip | `blueberry-ph04-agent-ui-review-win64-a44523e14960.zip` sha256 `fcd47c3a8bc53b88bacaa06a61216ae3ae6ae4fed30e40bd3919dcb369e10bd3` |
| **blueberry.exe** (product, AGENT-01 honestly "not connected") | sha256 **`9e11df07ebaa487612a838ac8accf3a61f4451a6422c514d3e2858268d5179d3`** |
| **blueberry-agent-preview.exe** (owner review, labelled fixture) | sha256 **`109a0fcfe379d6c0f6a047b94e809dc112fe731262b89d302eab3c322d60801b`** |
| Screenshots in the zip | `win32-agent-preview` 32, `win32-product` 35, `headless-agent` 35 |
| UIA walks | preview 6 (AGENT-01 en-dark ×3, fa-light, fa-dark; HOME-01 OV-01 dock); product 13 (incl. AGENT-01 en-dark, fa-light) — every focusable control named |
| phase03-build release artifact | `blueberry-ph03-win64-a44523e14960` id 16316555843; inner zip sha256 `ea675b20840013b92aeaa2dabf703c4df0a2fcf530129422fa1d21bcd3877c67`; blueberry.exe sha256 `031ad8636a85cc58bc3a9920a549b6787ebd925bf1068564c3f84a47211aa19a` (different link flags from the review build; same source) |
| Debug-asserts / stubs evidence | ids 16315603499 / 16313724912 |

## Win32 preview states captured (EN/FA × Dark/Light, 1600×1000 and the 1280×720 minimum)
empty; rich (all eight block kinds, untrusted Markdown, raw HTML shown as text); streaming (Stop); OV-04 proposal
(digest verified locally) and OV-04 stale (409 re-read, Approve disabled); OV-06 consent (PNG leaves the device, PDF
reference-only); OV-07 rate-limited (Retry-After countdown 42 s); OV-07 run-unknown (no Retry); failed-partial (Retry,
partial kept); unknown blocks (optional dropped, required notice); OV-01 dock (shared conversation/draft; **wording corrected by
PH04-L02:** the 1280×720 capture at `a44523e` is NOT an overlay — it shows the dock pushed past the window edge, its Close
and composer Send clipped off-window, inherited from the accepted shell `bf29a61`: independent QA finding QA-L-05, fixed in
PH04-L02, see `L02/DISPOSITIONS.md`); OV-09 delete; stopped (cancel → cancelled). Reviewed visually on the downloaded artifact; each state is also
asserted in the harness (a state that does not reach its claim exits non-zero).

## Requirement coverage
See TRACEABILITY.md (L1–L8 → implementation → tests). Streaming recovery (snapshot → Last-Event-ID → byte offsets,
gap/malformed/bad-offset/Persian-split recovery, terminal reset without cursor reuse, duplicates, replay, 409
snapshot_required, must_understand), digest-bound approvals, consent and verified downloads (ok / tamper / intent
mismatch) are covered by test_agent_core 198 and test_ui_agent 70 on Windows.

## Defects found in this session's evidence review and fixed
L-O1 … L-O5, L-O9 in OBSERVATIONS.md (commits `eea3ec6`, `626f3eb`, `4edca5a`, `4d18c4f`, `a44523e`). Product code
changes: duplicate attachment ignored; transcript keeps the end (incl. OV-07 notice) in view; EN quota text no longer
promises export. The rest are fixture / harness fixes. Earlier runs on `af6193d` (48351278358, 48351372716) remain
prior evidence; their Win32 preview screenshots after OV-06 are **invalid** (L-O1).

## Local (NOT Windows evidence)
Linux aarch64 headless, zig cc (musl, `-fno-sanitize=all`): test_agent_core 198/198, test_ui_agent 70/70, 35
screenshots on the final source.

## NOT RUN
Narrator / screen-reader session; physical IME (Persian keyboard composition); per-monitor DPI and multi-monitor;
real-pointer hover/tooltips; live backend (product transport unbound, IR-L-01/02); live providers (G10).
