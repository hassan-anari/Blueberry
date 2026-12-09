# PH06-H-QA01 — Independent Persian ASR engine acceptance — HANDOFF

Status: **FINAL-QA-VERDICT recorded** (REVIEW.md §10). Draft QA PR #50 (`phase06/qa-asr` → `phase06/asr`), not for merge.

Verdict: component H1–H6 **GO**; PR #46 integration at `1d4fff8`/`5e617c8` **GO**; PCM/transcript contract **GO** (F1 Low);
Media→ASR integration **NO-GO** (Media N1 open, host obligations); accuracy/performance **GO within tested scope**;
activation / redistribution / legal **NOT CLEARED**.

## Frozen inputs
- PR #46 `phase06/asr`; final HEAD `1d4fff89410223940a6343d283709f7de4ac95d7`; tested executable `5e617c89fdbe01d1513b459e30baa05d6e87235a`
- Author run 48327097364; test artifact 16298196859 (zip `398fda94…021c`, `bb_asr.dll` `a7b19d48…e58c`); evidence artifact 16298921246
- PR #7 @ `03a02128c19406b810ed12cb3151c128bfa93f53`; Media PR #44 FINAL-DELTA-VERDICT (`phase06/qa-media` @ `0593e26`)

## QA runs
- RUN1 https://github.com/hassan-anari/Blueberry/actions/runs/48337470336 @ `b26f062` — evidence/run-48337470336/ (perf superseded)
- RUN2 (authoritative) https://github.com/hassan-anari/Blueberry/actions/runs/48339667990 @ `afb6d9d` — evidence/run-48339667990/:
  suite 103 PASS / 1 FAIL (Q111 = F1) / 2 INFO; qa_check 11/1/2; qa_pkg 14/14; qa_pm 7/7; prodtrust 6/6; offline rc 0;
  memlong 120 min peak WS 120.3 MB / private 131.2 MB; switch 15 cycles plateau; A/B module/direct 0.95–1.06.
  Job status "failure" is solely the F1 gate.
- Static analyses: evidence/static/qa_textid.out (PR #7 identity + long-file diffs), evidence/static/qa_focus.* (numerals/Latin/ZWNJ).

## Findings
F1 Low (start_us near 2^53 → schema-invalid times), F2 Low (hash-then-reread), F3 Info (list_models lists packs that fail at load),
F4 Info (worker drain after cancel), F5 Info (context-dependent model timing), F6 Low coverage (forced-cut fallback never exercised),
F7 Info (heap retention after unload). No Critical/High/Medium.

## Files
- host/qa_asr_host.c (MSVC QA host: suite | bench | tx1 | memlong | switch), tools/qa_check.py, tools/qa_pkg.py, tools/qa_pm.py,
  tools/qa_textid.py, tools/qa_focus.py, tools/make_clips.py, tools/ab_summary.py, pm/qa_prodtrust.c + qa_inject.cmake/qa_targets.cmake,
  .github/workflows/qa-phase06-asr.yml (jobs qa / perf / prodtrust).

## Commands
- Local: `python qa/phase06/asr/tools/qa_textid.py PR7_DIR RUNS_DIR`; `python qa/phase06/asr/tools/qa_focus.py --refs PR7_DIR --runs RUNS_DIR --out f.json`;
  `python qa/phase06/asr/tools/qa_check.py --suite DIR --contracts contracts/v1 --manifest engines/asr/packaging/engine_manifest.json --lock engines/asr/packaging/models.lock.json --report r.json`.
- CI: dispatch `qa-phase06-asr` (needs actions:read). Fixtures artifact 16295073378 expires 2026-12-11 14:43 UTC; afterwards
  regenerate with engines/asr/bench/prepare.py (pinned, checksum-verified) and point the workflow at the new artifact.

## Next action
Owner review of REVIEW.md §10. For re-acceptance after fixes: re-run the workflow against the new exact-SHA artifact (update
REVIEWED_RUN/SHA, artifact ids and hashes in the workflow env); expected deltas: Q111/C01 PASS (F1), a forced-cut case (F6).
No merge, no force-push, no implementation/contract/trust/model-policy change by QA.
