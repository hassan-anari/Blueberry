# PH06-J-QA02 — Targeted delta acceptance of PH06-J02 — HANDOFF (latest)

Status: **FINAL-TARGETED-DELTA-VERDICT recorded** (DELTA_REVIEW.md §7). Draft QA PR [#58](https://github.com/hassan-anari/Blueberry/pull/58)
stays Draft, not for merge. QA stops here. QA01 REVIEW.md, criteria and evidence are preserved unchanged (section below).

Verdicts: Rules-only GO · tokenizer + transcript correctness GO (F1, F5–F8 closed) · optional model correctness GO (engineering
scope; F10, F12 closed) · INT8 quality NOT MET (top-1 94.7–95.6 % < 97 %; highlight 98.63 % / 99.21 %, CPU-dependent) · ORT
engineering runtime CONDITIONAL GO (peak WS 424 MiB, memory INCONCLUSIVE, F15 engineering closure verified) · runtime trust NOT
ESTABLISHED (product refusal verified; F4 open in engineering builds; CR-002/D4/N-12) · product activation NOT READY.

## Tested identities
- PR #52 final HEAD `a308d23280da34f19832b5e59d6e05ee5436e742`; tested executable source `48c124848abda6294d32488b5167b6a32c6bb071`.
- Author CI 48404589903 SUCCESS; pre-final 48401796758 SUCCESS (`8bfdeaa5`); author validation 48408147967 SUCCESS (`41b6adfd`).
- Artifacts (API digest = downloaded ZIP): engineering 16334468619 `f7919cde…9c37` (inner `01ff7d4c…40c1`), runtime bundle 16335792215
  `9cd7c3d5…8869` (ZIP `ffce6fc5…cdd7`, manifest `db34e653…d3e9`), evidence 16335167901 `8ad79e8a…a25a` (inner `7e9e65e5…47b8`),
  reference 16335031626 `20d07f0f…23dc`. `bbsem.exe` `314e3069…f2d6`, `bbss_ort.dll` `357c46bb…8d56`, `bbsem_gate_probe.exe` `2ea20e96…782a`.
  Full 64-hex values: DELTA_REVIEW.md and `delta/evidence/run-48418243871/artifact_verification.txt`.

## QA delta run
- https://github.com/hassan-anari/Blueberry/actions/runs/48418243871 @ `0f3df008` (EPYC 7763), SUCCESS; evidence `delta/evidence/run-48418243871/`;
  artifacts qa-sem-delta-evidence-win64 16339929749 `sha256:a9ad564c…c1cc`, qa-sem-delta-refs 16341592689 `sha256:61139987…cc28`.
- LOCAL recomputes (AV raw outputs, QA5 cycles, R4 tie band, tokenizer pre-check): `delta/evidence/local/`.

## Files (delta)
- `DELTA_REVIEW.md` (criteria at CP1, results, verdict); `delta/host/qa_delta_host.c` (suite | digest | prodgate), `delta/host/qa_fail_plugin.c`;
  `delta/tools/`: qa_delta_cases.py, qa_allcp_cases.py, qa_digest_v2.py, qa_fixtures_cli.py, qa_rules_cmp.py, qa_closure.py, qa_procmon.py,
  qa_f2_impact.py; `.github/workflows/qa-phase06-semantic-delta.yml` (push on delta host/tools/workflow paths).
- QA01 workflow: evidence-step F14 fix only (same code as the delta workflow; not re-run).

## Remaining obligations (owner / author / coordinated)
Human Persian semantic quality · physical owner-machine performance · production signing · model (G11) and VC++/ORT redistribution ·
CR-002 / D4 / N-12 runtime trust · F2 INT8 decision quality or alternative artefact (bounded FP32 / per-channel / selective INT8
comparison on ≥ 2 CPU families, DELTA_REVIEW §4) · ORT retention heap diagnosis · author fixes N1 (stray contracts fixture output),
N2 (bench JSON escaping), N3 (misquoted QA01 numbers/criteria). No merge, force-push, implementation/contract/threshold change by QA.

## Delta checkpoint log
- CP1 `3f2348a` plan + pre-declared delta criteria; CP2 `54cb4e8` tools/hosts/workflow + LOCAL evidence + QA01 F14 fix; `0f3df008` trigger →
  run 48418243871; final: run evidence + DELTA_REVIEW.md verdict + this handoff.

---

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
