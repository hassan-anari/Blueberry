# PH06-J-MODEL-INT01: scoped engineering promotion and closure record

**Result:** SEMANTIC-FP32-ENGINEERING-INTEGRATED. This is engineering integration only.
- Rules is the default.
- FP32 is **unavailable** in product builds.
- Nothing is activated, signed, redistributed or deployed.
- No weights or binaries are in Git.
- There is no public `semantic@1` and nothing is merged to `main`.

## Approval
The owner approved the scoped FP32 engineering promotion on 2026-12-11. The approval covers a fast-forward of `phase03/integration` from `ac7f57bfc85978a27d2343b7bb54ac5f97ef0c0c` to `a7887d73efad1cf10092e38ea65fbbe2cc20b25e`, or to its strictly documentation-only successor that contains the full QA03 report. This commit is that successor.

## Promoted head
- **Promoted head:** this commit, the documentation-only successor of `a7887d73`. Its exact SHA is recorded in the #104, #82, #52 and #69 closing comments, because a commit cannot contain its own SHA.
- **Executable tree:** identical to the validated executable candidate `400f8436c13a4ed7fdebaf2e3f0b990893cd52bf`. Everything outside `docs/` has the same tree objects.
- **Documentation-only delta from `a7887d73`:** `QA03_INDEPENDENT_REPORT.md` (verbatim), `QA03_INDEPENDENT_VERDICT.md` (completeness and attribution), `CLOSURE_PLAN.md` (status line), and this file.
- **Pre-promotion check:** `phase03/integration` was re-read just before the fast-forward and was still `ac7f57bf`. Had it advanced, the promotion would have stopped and a validated combined candidate would have been prepared.

## Coordination
- The active Content Domain integration candidate is PR #103 (`phase03/content-domain-int01`, `68cc9bf8`, also based on `ac7f57bf`). It was notified on #103 at comment 7599849533.
- Its path delta (69 files) does not overlap #104 (`engines/semantic/**`, `docs/development/phase06/agents/J-MODEL/**`, `.github/workflows/phase06-semantic*.yml`).
- After this promotion, #103 is no longer a fast-forward of `phase03/integration`. It must be re-merged onto the new head and re-validated before its own promotion. No conflicts are expected.
- Subtitle Studio #93 and Media Workflow #101 are untouched.

## Evidence distinction
Two different kinds of evidence are involved:
- **Real Windows FP32 inference (earlier, historical):** run 48616018911, PR #82 executable `2242120e`, static-CRT ORT `5ce3f3fa…3794`, plugin `e9cb84df…b3ca`. The QA03 report is the independent review of it.
- **Current integration regression (latest baseline):** runs 48639394322, 48639243305, 48639390461, 48639158957 and 48639158944 on `400f8436`. These used the fake and Rules-only routes, the Linux ORT route and the admission probes. The Windows official-ORT/real-model steps were **NOT RUN** on `400f8436`. This regression does not re-establish real Windows inference.
- **Official-ORT Windows route:** it did **not** pass in 48616019029 (OD-4×OD-7 refusal control) or in 48620181999.

## Preserved
- Historical QA4 stays **FAIL**.
- The accepted bb.subtitle 1.1.0 bytes are unchanged (zip `ac5dd636…10c9`, DLL `05a79857…afc3`). The rebuild `f20fd490…` is digest-only evidence.
- Rules, digest v2, manual overrides and N2 escaping are unchanged.
- QA03 is kept separately attributed (`QA03_INDEPENDENT_REPORT.md`). Author verification is not independent QA.

## Closure
| # | Action | Status |
|---|---|---|
| #52 | Closed as superseded. Rules went in at `8fbe9f6d` ⊂ `ac7f57bf`. The model part was integrated through #82 and #104 at the promoted head. Not merged. | closed at promotion |
| #82 | Closed as integrated through the promotion, with no direct merge. Evidence, tags and artifacts are kept. | closed at promotion |
| #104 | Closed: its exact head was fast-forwarded into `phase03/integration`. | at promotion |
| #69 | Closed with pointers. Its remaining product gates moved to #105. | closed at promotion |
| #58 | **Kept open** until the Persian human-quality review is recorded (#105 B1). | open |
| #105 | Product activation tracking issue (finite). It covers physical, resource, quality, licensing, redistribution, immutable packages, signing and trust. | open |
