# PH03-W-QA01 — QA acceptance matrix

Classes: **AUTHOR** = author evidence, re-verified (hash/log); **QA-RS** = QA probe on the REAL C storage through
`bbf_ui_context` (headless shell); **QA-WIN** = the QA workflow on Windows x64 (see HANDOFF for run ids);
**CODE** = code reading; **VIS** = visual comparison of captures. A storage-level ACK/refusal is never live sync.

| # | Obligation | Author | QA probe / check | Class | QA result |
|---|---|---|---|---|---|
| A01 | No context / no workspace stated honestly | T01 | re-run | AUTHOR, QA-WIN | PASS |
| A02 | Workspace isolation (read) | T04, T06 | Q01b | QA-RS | PASS |
| A03 | Brand isolation (read) | T04, T06 | Q01b | QA-RS | PASS |
| A04 | Scope enforced on write (negative control) | — | Q01c | QA-RS | PASS (`BBF_E_FORBIDDEN` cross-brand; cross-workspace refused) |
| A05 | Canonical UUID only (negative controls) | T06 (`c42`) | Q01a (uppercase, nil, truncated) | QA-RS | PASS |
| A06 | Exact-ID open from card; identity line = storage | T05 | re-run | AUTHOR, QA-WIN | PASS |
| A07 | Requested revision ≠ head stated, head shown | — (D4 untested by author) | Q02 | QA-RS | PASS |
| A08 | Board listing by stage, empty / populated | T02, T03 | re-run | AUTHOR, QA-WIN | PASS |
| A09 | Large list (300 > 256) | — | Q06 | QA-RS | **FAIL — F-04** |
| A10 | Filters stage / format / text / archived | T12 | re-run | AUTHOR | PASS |
| A11 | Quick add / New content create real items | T03 | re-run | AUTHOR | PASS (Latin) |
| A12 | Valid Persian titles (≤ 500 chars) | T03 (short FA) | Q09, Q09b, Q09c | QA-RS | **FAIL — F-02** |
| A13 | Brief create (page) | T07 | re-run | AUTHOR | PASS |
| A14 | Brief update bound to base_rev + base_sha256 | T07, T08 | Q01d | QA-RS | PASS |
| A15 | Unedited members preserved (unknown members) | T07 (`references`) | — | AUTHOR | PASS |
| A16 | Unedited editable members preserved — short | — | Q03a | QA-RS | PASS |
| A17 | Unedited editable members preserved — long FA | — | Q03b, Q03c, Q03d | QA-RS | **FAIL — F-01** |
| A18 | Stale update refused, draft kept, no auto-retry | T08 | re-run | AUTHOR, QA-WIN | PASS |
| A19 | Tombstone during edit refused, draft kept | — | Q10 | QA-RS | PASS (`BBF_E_STATE`) |
| A20 | Duplicate first-brief creation refused | — | Q04 | QA-RS | **FAIL — F-03** |
| A21 | Multiple live briefs → warning, editing refused | — | Q05 | QA-RS | PASS (no resolution path; R-2) |
| A22 | Close / reopen persistence | T09 | re-run | AUTHOR | PASS |
| A23 | Revision history rows | T07 | re-run | AUTHOR | PASS |
| A24 | History beyond 64 revisions keeps head | — | Q07 | QA-RS | **FAIL — F-05** |
| A25 | Pending badge + board pending line while unsent | T10 | re-run | AUTHOR | PASS |
| A26 | Indicators after ACK (no stale "waiting") | T10 capture | VIS of `W01_PLAN-04_synced` | AUTHOR, VIS | **FAIL — F-06.2** |
| A27 | Indicators after server refusal | — | Q08a, Q08b | QA-RS | **FAIL — F-06.1** |
| A28 | Truthful unavailable actions (11 controls) | T11 | CODE | AUTHOR, CODE | PASS |
| A29 | Live backend sync E2E | NOT RUN | NOT RUN | — | **OPEN GATE G-LIVE** |
| A30 | Physical owner GUI with populated workspace | NOT RUN | NOT RUN (CI real window shows no-workspace only, P-1) | — | **OPEN GATE G-OWNER** |
| A31 | REQ-W01-05 V1 authorization boundary | D18 documented | CODE (server authz, fixture 08, migrations) | CODE | PASS for V1; shared = precondition |
| A32 | EN/FA × dark/light, RTL | T13 | VIS | VIS | PASS |
| A33 | 1280×720 board scroll / detail stacking | T13 | VIS | VIS | PASS (D-7 no scroll affordance) |
| A34 | Accessible names / keyboard reach | T05, T11, T13, UIA | re-read UIA | AUTHOR | PASS (focus ring not verified) |
| A35 | Layout fidelity vs approved PLAN-01 / PLAN-04 | — | VIS | VIS | NOTES D-1…D-6 |
| A36 | Reviewed Windows checks reproduced (CTest, 154/0, 35/35, 13/13) | run 48509989941 | QA run 48521553639 (release + debug-asserts) | QA-WIN | PASS — 128/128, 154/0, 35/35, 13/13 in both configs |
| A37 | Agent controller untouched, no new capability | N3 | `git diff ae1ebf1..506236a --name-only` | CODE | PASS |


## PH03-W-QA02 delta (candidate 7a0fa41, QA run 48555482167)

| Probe | release | debug-asserts | trial merge 1.5.0 |
|---|---|---|---|
| qa_w01_content Q01a…Q10 (unchanged source) | 19 PASS / 0 DEFECT | 19 / 0 | 19 / 0 |
| qa_w01_delta X01 astral 2000 / X02 2001 refused / X03 invalid UTF-8 / X04 titles 500-501-empty / X05 untouched + unknown member / X06 first-brief conflict / X07 250 in one column / X08 150 revisions / X09 refusal cleared by ack / X10 FA localized / X11 EN labels | 11 PASS / 0 DEFECT | 11 / 0 | 11 / 0 |
| All CTest | 132/132 | 132/132 | 145/145 |
| Self-test / UIA / window | 35/35, 13/13, 10/10 | same | same |
