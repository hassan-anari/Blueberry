# PH05-M-GPU-QA01 — HANDOFF

Status: **FINAL-DIRECTOR-GPU-TARGETED-VERDICT: ACCEPT WITH CONDITIONS** (engineering, Windows software GL). Record:
[GPU_TARGETED_ACCEPTANCE_QA01.md](GPU_TARGETED_ACCEPTANCE_QA01.md). QA-only Draft branch `phase05/qa-director-gpu`; do not merge.

| Field | Value |
|---|---|
| Reviewed | PR #85 records head 64afe08; functional SHA 66bb562 (run 48602844271); F4 SHA 47d910e (run 48598081727, conclusion failure, reconciled §2.6) |
| QA run | 48610480950 @ 29281f5b (success): exact pair, nothing rebuilt; evidence artifact 16437050035 → `evidence/run-48610480950/` |
| Authoritative (engineering) | `bb.director.gpu.r3d` 0.7.0 = `12d4c0a4…e10b`; GPU-track engine evidence `bb.director` 0.7.0 `eeda2631…3640` (ENGINEERING-ONLY, never published as 0.7.0) |
| Blockers (publication / combined product) | bb.director 0.7.0 identity collision (GPU ×2, Studio #86); director_view@1 not admitted; TB-012 not run |
| Next | consolidation C1–C7 (§7) → one combined candidate under a new bb.director version → one targeted QA |

Files: `tools/fetch_gpu_qa01.ps1` (exact artifacts + pins), `tools/f4_independent.py` (criterion re-implemented from the
text), `.github/workflows/qa-phase05-director-gpu-qa01.yml`, `evidence/f4/` (recomputation, frozen rule re-applied, raw
series hashes), `evidence/run-48610480950/`.
