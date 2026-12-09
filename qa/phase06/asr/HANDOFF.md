# PH06-H-QA01 — Independent Persian ASR engine acceptance — HANDOFF

Status: IN PROGRESS (checkpoint 1 — independent suite + workflow pushed, first Windows run pending; no verdict yet).

Draft QA PR: https://github.com/hassan-anari/Blueberry/pull/50

## Frozen inputs
- Implementation PR: #46, branch `phase06/asr`
- Final implementation HEAD: `1d4fff89410223940a6343d283709f7de4ac95d7`
- Tested executable revision: `5e617c89fdbe01d1513b459e30baa05d6e87235a`
- Authoritative Windows run: https://github.com/hassan-anari/Blueberry/actions/runs/48327097364
- Evidence artifact 16298921246; test artifact 16298196859
  (expected zip SHA-256 `398fda94d73e058b2e3408068f92d44cfd004af9917e6272195b6bbb0fb4021c`);
  expected bb_asr.dll SHA-256 `a7b19d482d7a942f59b596c3b6cba42cb9623ead82dd16088dfdbdb2da06e58c`
- Frozen feasibility PR #7 @ `03a02128c19406b810ed12cb3151c128bfa93f53`
- Media PR #44 final QA report (branch `phase06/qa-media`)

## Branch
- QA branch `phase06/qa-asr`, based on `1d4fff8`. QA changes only under `qa/phase06/asr/` and `.github/workflows/qa-phase06-asr.yml`.

## Completed
- Verified `git diff --stat 5e617c8 1d4fff8` touches only 4 files under `docs/development/phase06/agents/H-ASR/` (docs-only).

- Verified test artifact 16298196859 zip SHA-256 398fda94… and bb_asr.dll a7b19d48… locally (download via API); evidence artifact digest 0ea86138… = API digest; module zip carries the same DLL; no weights.
- models.lock hashes/revisions all present in the frozen PR #7 catalogue (03a0212).
- Independent per-utterance identity vs PR #7 runs reproduced (520/520 per model; fleurs_long 6/8) and long-file diffs inspected: 1–3 token edits per 180-s file, no omissions/duplications (evidence/static/qa_textid.out).
- Focused numerals / Latin / ZWNJ analysis on the author's exact-SHA outputs (evidence/static/qa_focus.*).
- QA host qa_asr_host.c (MSVC), qa_check.py, qa_pkg.py, qa_pm.py, qa_prodtrust.c, workflow qa-phase06-asr.yml (jobs qa / perf / prodtrust).

## Pending / next action
- Static review of ABI/contracts, artifact provenance verification, independent Windows QA suite.
