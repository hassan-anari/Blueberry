# Author validation run 48400516176 (QA harness copy, PH06-I02 candidate 5919ce0)

| Item | Value |
|---|---|
| Workflow | `.github/workflows/phase06-subtitle-qa-validation.yml` at `6b7654e8de8c78e64f5cc5644586fa250253c677` |
| Artifact under test | author run 48399368057, artifact 16332959134 (`phase06-subtitle-windows-x64-1`, zip sha256 `a5481d4d…0186`), executable source `5919ce01b6a88fc068d529f45fe4fc5f8e5f2020`, `bb.subtitle` 1.0.1 |
| Report artifact | 16333486565 `phase06-subtitle-qa-validation-report-1`, zip sha256 `4e0db6dc5c258d695707042d695444b1243e008e57cdea8e60af3ac2ee7d4b18` → `report/` (complete) |
| Windows evidence artifact | 16331329905 `phase06-subtitle-qa-validation-windows-1`, zip sha256 `3a7efdf194a268e1d942b829e10e32fc16d3ace56e42aa141f2a412b2be28728` → `windows/qa-ev`, `windows/qa-pm` (complete), `windows/failing/` (the outputs, results and requests of the two failing cases and their base cases), `windows/MANIFEST_sha256.txt` (SHA-256 of every file in the artifact, 3 761 files) |
| Result | 869/869 cases executed; PASS 2 125, FAIL 2, INFO 45; job "Independent output check" = failure |

Failures (kept, not edited): `X_srt_mixed / srt_content` ("4 missing word '-->'") and `X_rt_import / roundtrip_text`.
Cause and disposition: TEST_EVIDENCE.md §PH06-I02 and REMEDIATION_I02.md (F2-R1).
