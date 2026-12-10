# Director QA — HANDOFF

Status: **FINAL-TARGETED-DELTA-VERDICT delivered** (PH05-M-QA02, DELTA_REVIEW.md §7). The PH05-M-QA01 FINAL-QA-VERDICT
(REVIEW.md) is preserved unchanged. Draft QA PR #54 (`phase05/qa-director` → `phase05/director`); not merged.

## PH05-M-QA03 — final targeted Director CPU adoption acceptance (read first)
Record: [ADOPTION_ACCEPTANCE_QA03.md](ADOPTION_ACCEPTANCE_QA03.md) — **FINAL-DIRECTOR-CPU-ADOPTION-VERDICT: ACCEPT WITH
CONDITIONS** (CPU product integration of bb.director 0.6.0 + packs 1.0.1 on Native 1.5.0; no blocker). Candidate 9ee3102
(PR #49 docs head af8f555, author run 48560765718). Authoritative QA03 run 48581801588 @ 8630362 (jobs 149277270782
candidate, 149277270214 baseline-merge; both success). Harness: `adopt03/` + `.github/workflows/qa-phase05-director-adopt03.yml`;
evidence `evidence/adopt03/`. F4 NO-GO and TB-012 carried forward unchanged. The QA02 status below is history.

## PH05-M-QA02 — targeted delta review of PH05-M02

| Field | Value |
|---|---|
| Reviewed | PR #49 HEAD 54901bdd2dae4954507ad2091da4299629e9fe1f; tested executable 757e2da0a37efa19cf375346f1fcf5704809a813; run 48372999699 |
| Exact DLLs | bb_director.dll 3bb1853f…6d; bb3d_gpu_r3d.dll b4e80240…c5 |
| Authoritative QA delta run | 48394934046 @ 687c5a5 (host, core, pm: success) |
| Preserved QA delta run | 48392500709 @ b70c930 (pm Q03-06 QA test-design error, disclosed) |
| Last verified remote SHA | recorded in the PR #54 body after each push (a commit cannot contain its own SHA) |

Verdict summary: CPU-only Director component GO (engineering, headless, test trust); F1 F2 F3(engine) F5 F6 F7 F11
Resolved; CPU resource ownership GO; validation-copy integrity PASS (D-01, D-02 documentation); L002/I013 process-level and
harness, L001 re-classified as a point-sample criterion limitation on a bounded two-state memory footprint (FAILs and
thresholds kept); real package-manager engineering GO, product package integration not cleared (IR-05, N-12); optional GPU
functional evidence holds (llvmpipe only); GPU memory NO-GO (frozen verdict reproduced); Director Studio CONDITIONAL GO;
open gates: IR-05, IR-07, IR-10, IR-01..IR-11 via CR-002 / 1.4.0, N-12, F8/IR-11 decision, F4, TB-012, production signing,
legal/licence (G11, TB-008, TB-023), photo consent.

### Files (delta)
- DELTA_REVIEW.md — the delta report
- delta/qa_delta_host.c — exact-DLL MSVC host: `checks` (F1 F5 F6 F7 F11) and `res` (bounded L001/L002 experiment); includes host/qa_dir_host.c unchanged
- delta/qa_delta_core.c + CMakeLists.txt — rebuilt bb3d_core: `refuse` (CPU handle ownership) and `idle` (I013 attribution); includes gpu/qa_dir_gpu.c unchanged
- delta/qa_delta_pm.c + pm_inject.cmake + pm_targets.cmake — real bbf_pkg: F2 / F3 / IR-05 probes; includes pm/qa_dir_pm.c unchanged
- delta/tools/fetch_delta.ps1 — exact artifact provenance (digest, run, head SHA, per-file sums, DLL identities)
- evidence/delta-m02/static — artifact provenance, validation-copy baseline and full diff (9f90e46..54901bd)
- evidence/delta-m02/gpu-mem — frozen rule re-applied (identical to the verdict artifact), independent recomputation, series hashes
- evidence/delta-m02/run-48394934046 (authoritative), run-48392500709 (preserved)
- workflow .github/workflows/qa-phase05-director-delta.yml (push to qa/phase05/director/delta/** or dispatch)

### Re-running
The delta workflow pins TESTED_SHA / FINAL_HEAD and the artifact ids/digests in delta/tools/fetch_delta.ps1; it fails if
PR #49's head moves or any implementation path changes after the tested SHA. Reviewed artifacts expire per their run's
retention (run 48372999699).

---

## PH05-M-QA01 — original handoff (unchanged)

Status: **FINAL-QA-VERDICT delivered** (REVIEW.md §11). Draft QA PR #54 (`phase05/qa-director` → `phase05/director`); not merged.

| Field | Value |
|---|---|
| Reviewed | PR #49 HEAD b7eb6369248e67eb1f9ae0d2e7c94491a2b5a5dd; tested executable 839bfb6b7f7ebc04a1bf2c4d33b66374704be8a2; run 48343456856 |
| Authoritative QA run | 48353718987 @ dab10ed (qa, validate, gpu, pm) |
| Superseded QA run | 48352435979 @ a4fc9cb |
| Last verified remote SHA | recorded in the PR #54 body after each push (a commit cannot contain its own SHA) |

Verdict summary: component CONDITIONAL GO (F1, F5–F7); CPU GO; GPU functional GO on llvmpipe only; GPU memory NO-GO (F4),
lifecycle cleanup GO; packaging CONDITIONAL GO (F2); M6 GO; PR #49 integration CONDITIONAL GO; Studio readiness CONDITIONAL GO;
package-manager integration NO-GO (F2, F3, F8); physical/owner NOT RUN; activation/legal NOT CLEARED.

### Files
- host/qa_dir_host.c — MSVC host on the exact bb_director.dll (suite | cycles)
- gpu/qa_dir_gpu.c + CMakeLists.txt — session / func / sysgl / fake / mem (rebuilt bb3d_core; exact bb3d_gpu_r3d.dll)
- pm/qa_dir_pm.c + qa_inject.cmake + qa_targets.cmake — real bbf_pkg (test-trust build)
- tools/ — fetch_artifacts.ps1, qa_validate.py, qa_images.py, qa_gpu_mem.py, qa_pkg_static.py, qa_resign.py (diagnostic only), make_scene.py
- evidence/run-48353718987 (authoritative), evidence/run-48352435979 (superseded), evidence/static
- workflow .github/workflows/qa-phase05-director.yml

### Re-acceptance
After fixes, update TESTED_SHA/FINAL_HEAD and the artifact ids/digests in tools/fetch_artifacts.ps1, the canonical hashes in
qa_pkg_static.py (AUTH) and the DLL hashes in the workflow, then re-run. Reviewed artifacts expire 2027-01-08.
