# PH06-J-QA01 — Independent acceptance of the Persian subtitle semantic component — HANDOFF

Status: **FINAL-QA-VERDICT recorded** (REVIEW.md §8). Draft QA PR [#58](https://github.com/hassan-anari/Blueberry/pull/58)
(`phase06/qa-semantic` → `phase06/semantic`), not for merge. QA stops here.

Verdict summary: Rules GO · transcript/recommendation CONDITIONAL GO (F5–F8 Low) · alignment GO, tokenizer NO-GO for upstream parity (F1) ·
INT8: cross-machine reclassification justified, INT8 product acceptance NOT MET (F2) · Tract NOT RECOMMENDED (F3, F9) · ORT RECOMMENDED
(scoped; F15, D4) · lifecycle GO, Tract memory accumulation · model data package GO, runtime trust NO-GO for activation (F4) ·
model-enabled integration NOT READY, Rules-only CONDITIONAL GO · human/physical/legal NOT RUN / NOT CLEARED.

## Frozen inputs
- PR #52 `phase06/semantic`; final HEAD `d9f8dad97e91cd686bf1f62eb528efbb522d9213`; tested executable `1829bfacc33fffc56edf6b7554a3b63274d94fb2`.
- Author run 48366354570 (EPYC 7763). Artifacts 16318469007 (engineering, `d07350a7…`), 16318703197 (evidence, `45752fcd…`),
  16318157991 (ORT plugin, `0e3b9120…`), 16312974267 (reference JSON, `de362365…`) — all verified (REVIEW.md §0).
- ShenavaSanj-v1.0 @ `c1f2c77…`; frozen FP32 `189cd1a5…`, INT8 `ae0fce4f…` reproduced by QA. ONNX Runtime 1.32.0 zip `aaa1d04f…`.

## QA runs
- RUN1 https://github.com/hassan-anari/Blueberry/actions/runs/48387783551 @ `a99217a` (EPYC 9V74) — evidence/run-48387783551/
- RUN2 https://github.com/hassan-anari/Blueberry/actions/runs/48392117399 @ `2e7af77` (EPYC 9V45, confirmation) — evidence/run-48392117399/
- Artifacts: qa-sem-evidence-win64 16329915465 / 16330507103 (full outputs incl. large JSONL not committed); qa-sem-refs 16325594894.
- Job conclusion "failure" in both runs = final evidence-hashing step only (F14).

## Files
- `host/qa_sem_host.c` (MSVC QA host: suite | decide | prodpin), `host/qa_impostor_plugin.c` (trust-boundary test DLL).
- `tools/`: qa_tok_cases.py (170 QA cases), qa_tok_ref.py, qa_tok_diff.py, qa_fp32_ref.py (independent windowed FP32), qa_cmp.py,
  qa_int8.py (decision-level parity), qa_cycles.py (memory classification), qa_cli_checks.py (reviewed bbsem.exe black box).
- `pm/qa_prodtrust.c` + qa_inject.cmake/qa_targets.cmake (production bb_packages negative control).
- `.github/workflows/qa-phase06-semantic.yml` (jobs refs / windows; needs actions:read).

## Commands
- CI: push to `phase06/qa-semantic` (QA paths) or dispatch `qa-phase06-semantic`.
- Local (exploration only): `zig cc -DBBSEM_TEST_PINS -I engines/semantic/include -I engines/semantic/src -I cJSON qa/phase06/semantic/host/qa_sem_host.c engines/semantic/src/*.c cJSON.c`
  then `qa_sem_host suite FIXDIR FAKE_PLUGIN TMP out.json`; `python qa/phase06/semantic/tools/qa_tok_cases.py cases.jsonl`.

## Next action
Owner review of REVIEW.md §8 and decisions D1–D4. For re-acceptance after fixes: update CANDIDATE_RUN/TESTED_SHA, artifact ids,
digests and binary hashes in the workflow env; expected deltas: A5/A6/F3/X3/X7 PASS (F5–F8), tokenizer 170/170 (F1), cycles
classification (F3). Do not change the pre-declared criteria. No merge, no force-push, no implementation/contract/trust/model-policy change by QA.

## Checkpoint log
- CP0 `71efcbd` plan; CP1 `3b73742` QA tools + criteria (before any run); `a99217a` workflow → RUN1; RUN1 evidence commits;
  `2e7af77` workflow fix → RUN2; final: RUN2 evidence + REVIEW/HANDOFF verdict.
