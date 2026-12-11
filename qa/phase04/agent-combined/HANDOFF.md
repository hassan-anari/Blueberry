# PH04-AB-QA05 — Final Agent delta acceptance — HANDOFF (top section; QA04/QA03 records below)

Status: **FINAL-AGENT-DELTA-VERDICT delivered — ACCEPTED (engineering); integration RECOMMENDED.** C-03, C-04 and
C-05 are CLOSED, R03 account isolation is ACCEPTED, and there is no blocking finding. Observations QA05-O1..O4 are
non-blocking. See FINAL_AGENT_DELTA_QA05.md.

## Frozen inputs (QA05)
Executable `5218271add1539631ce7af4a57e0b601e0271ef9`; records `3055ea64f411d8573b6e70736700170e0f819987`; R02
executable `37aa7c7c`; runs 48664801569 (attempt 2, 12/12), 48664836701, 48668979420, 48668995925, 48664801543;
artifacts 16463449602, 16465478019, 16467373266 (digests match R03); previous QA `54e372bd`. Promoted baseline
`phase03/integration` = `d16969a0` (Content Domain #81 integrated through #103 = `3e549f73`); PR #67 base
`phase03/integration-candidate` = `07efc78e` (adds Calendar PLAN-02).

## Checkpoints (QA05)
- CP0 (this commit) probes `qa05_r03_probe.c`, `qa05_c01_delta_rebase.c` (QA04 probe, D2 strengthened, D3
  re-baselined), targets appended to `qa_targets.cmake`; record and curated Linux evidence `evidence/qa05/` [skip ci].

## Next action (owners)
1. Integration PR from `5218271` onto the promoted base with IP-1..IP-8 as amended (IP-2 count by landing order,
   IP-5 forward-only merge revision + the listed non-conflicting server tests, IP-8 Agent proposals under W02 stage
   policy). Each merge needs explicit owner approval.
2. Optional, non-blocking: QA05-O1 (edit restore only when modified), QA05-O4 (fixture leak).
3. Unchanged gates: PH04-AG-DRAFT-PERSIST, F09 §12.1, PLAN-04 guide admission, Agent Undo, physical
   Narrator/keyboard/IME/DPI, live providers; visual refinements under BB-UX02.

---

# PH04-AB-QA04 — Final combined Agent delta acceptance — HANDOFF (top section; QA03 record below)

Status: **FINAL-COMBINED-AGENT-DELTA-VERDICT delivered — NOT ACCEPTED** (C-01 PARTIAL: core fixed, residuals QA04-F02 /
QA04-F03; C-02: layout fixed, new regression QA04-F01 in shared CUI patch BB-CUI-008). Corrections C-03 (blocking),
C-04, C-05 on PR #67; integration plan IP-1..IP-8. See DELTA_REVIEW.md.

## Frozen inputs (QA04)
Executable `9997bde0e25673197db1563f4072fd29aa33fb3c`; records `1e85a1021583d0027f5f164a7fcee7eb4c2e656d`; previous QA
`bbc02ccf6102d2e3134c5072a4cc77ca829c63f7`; runs 48619620266 (12/12), 48619627395; artifacts 16444350005
(`sha256:5cc6434e…c617249`, downloaded, matches), 16442725691 (`sha256:51339c97…7554`); promoted baseline
`phase03/integration` = `ac7f57bfc85978a27d2343b7bb54ac5f97ef0c0c`; Content Domain I02 executable `823c1d83`.

## Checkpoints (QA04)
- CP0 `a09c8de` delta probes (`qa_c01_delta.c`, `qa_bidi_oracle.c`, `qa_bidi_render.c`, `delta/`) + workflow
  `qa-phase04-agent-delta` → run 48639445383 failure (workflow only: msys2 `bash -e` stopped at the first probe exit 1;
  build succeeded) — superseded.
- CP1 `5a6efa8` `set +e` → **QA run 48640396912 success**, artifact **16453831948**
  `sha256:8845852a17da4bdee80c3bcb1bc2965920f3ed81a312356ba304f139145928ed` (Windows: qa_c01_delta 27 ok / 1 FAIL
  (D6), qa_sending_probe inverted, author test_ui_agent_bidi 40/0, QA renders 24, oracle pieces EN/FA).
- CP2 (this commit) records + curated evidence `evidence/qa04/` [skip ci].

## Reproduce (QA04)
Linux: configure exact `9997bde` with `-DCMAKE_PROJECT_INCLUDE=<qa>/qa_hook.cmake`; `QA_SHOTS=out ./build/qa_c01_delta`
(`QA04_SKIP_D2=1` for a fast run); `./build/qa_bidi_oracle delta/cases.tsv [fa] > pieces_<ui>.jsonl` then
`python delta/oracle.py` (python-bidi); `QA04_ANSWER_FILE=delta/answer3.md QA_SHOTS=out ./build/qa_bidi_render` shows
QA04-F01. Windows: workflow `qa-phase04-agent-delta` (workflow_dispatch or push of its file).

## Next action (owners)
PR #67: C-03 (B-UI, patch 0008 `md_draw_piece`), C-04 and C-05 (L-AGENT-UI, `bb_agent.c`), R01 restart declaration;
exact-head author CI; then a targeted QA delta (qa_c01_delta D2/D6 must pass; qa_bidi_render answer3 clean in four
looks; oracle unchanged). Then the integration PR per DELTA_REVIEW §6. No merge without owner approval.
Separately tracked: F09 §12.1 owner annotation; physical Narrator / keyboard / IME / per-monitor DPI.

---

# PH04-AB-QA03 — Final combined Agent product acceptance — HANDOFF

Status: **FINAL-COMBINED-AGENT-PRODUCT-VERDICT delivered — CONDITIONAL, NOT YET ACCEPTED FOR INTEGRATION**
(bridge/controller/ledger/lifetime/reporting ACCEPTED; blockers C-01, C-02). See REVIEW.md, FINDINGS.md, VISUAL_MATRIX.md.

Owner: E-QA (independent). Branch `phase04/qa-agent-combined` from PR #67 records head `4710517`. QA-only: no
implementation edits, no merge, no live provider, no signing, no deployment. Earlier QA branches (#70, #72) untouched.

## Frozen inputs
Candidate `e28d3307f6b7a9254b90aaacabbc882fd0e08f4f`; records `4710517f0a8d83ea10e77b813ccadbd175fbbbb0`; QA #72 `b2279be`;
QA #70 `caa985e`; PR #76 `161fa36` (via `c2909ad`); baseline `1b9270d0e1011bf7f86df5ca2b210d786cdddd20`; runs 48586268189,
48586301407; artifacts 16424077926, 16426620660.

## Checkpoints
- CP0 `3b6ac44` probes + workflow → QA run 48600853312 (success; Windows 16430754492, Linux 16430778141)
- CP1 `7f4955c` bidi order probe Q1b, code-token probe fix → QA run 48602660197 (success; Windows 16433378223, Linux 16433246288)
- CP2 (this commit) records + curated evidence [skip ci]

## Reproduce
- Linux: `cmake -S . -B build -G Ninja -DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON -DCMAKE_PROJECT_INCLUDE=<qa>/qa_hook.cmake` on
  exact `e28d330`; `QA_SHOTS=out ./build/qa_sending_probe`; `./build/qa_composer_probe`; with a backend (see the
  author linux-e2e job) `BB_E2E_ORIGIN=... BB_E2E_HARNESS=... BB_E2E_SHOTS=out ./build/qa_combined_connected`
  (`QA03_BIDI_ONLY=1` stops after Q1b).
- Windows: push to this branch (workflow `qa-phase04-agent-combined`).

## Next action (owners)
C-01 (L-AGENT-UI / PH04-AB-INT01) and C-02 (B-UI CUI layout + L-AGENT-UI) on PR #67, exact-head author CI, then a
targeted QA03 delta: qa_sending_probe P1/P3 expectations inverted, Q0, Q1/Q1b in four looks. Integration PR per REVIEW §10.
