# PH05-M-QA01 — Independent Director acceptance — HANDOFF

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

## Files
- host/qa_dir_host.c — MSVC host on the exact bb_director.dll (suite | cycles)
- gpu/qa_dir_gpu.c + CMakeLists.txt — session / func / sysgl / fake / mem (rebuilt bb3d_core; exact bb3d_gpu_r3d.dll)
- pm/qa_dir_pm.c + qa_inject.cmake + qa_targets.cmake — real bbf_pkg (test-trust build)
- tools/ — fetch_artifacts.ps1, qa_validate.py, qa_images.py, qa_gpu_mem.py, qa_pkg_static.py, qa_resign.py (diagnostic only), make_scene.py
- evidence/run-48353718987 (authoritative), evidence/run-48352435979 (superseded), evidence/static
- workflow .github/workflows/qa-phase05-director.yml

## Re-acceptance
After fixes, update TESTED_SHA/FINAL_HEAD and the artifact ids/digests in tools/fetch_artifacts.ps1, the canonical hashes in
qa_pkg_static.py (AUTH) and the DLL hashes in the workflow, then re-run. Reviewed artifacts expire 2027-01-08.
