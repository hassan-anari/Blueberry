# PH06-SEM-ACT01 — Physical-device and Persian acceptance procedure (owner-run)

Status: **procedure only, reconstructed in PH06-SEM-ACT02; nothing here has been executed.** No physical-device result
and no Persian human-review result exists for ACT01. It applies the open exit criteria of Issue #105 (A1–A10, B1) to
the ACT01 activation path. Historical **QA4 stays FAIL**; **M4 1 752.0 MiB stays calculated** until A5 measures it.

## 0. Preconditions (owner)

- Devices RD-A and RD-B as #105 A1/A2 define them (Windows 11 x64, 8 GB, 4-core, iGPU, normal background load).
- Build: the engineering Studio build of the accepted ACT01/ACT02 executable (TEST trust; never a release).
- **End-to-end FP32 inference through the Studio needs an admitted hosting engine** (Option A: a new immutable
  `bb.subtitle` version declaring `semantic_model`, `SEMANTIC_ADMISSION_PROPOSAL.md`). In the ACT01 build an FP32
  request ends in the truthful error `sem.err.hosting_not_admitted`. Until E3/E4 are decided, steps P5–P7 run with
  `sem_svc_probe j3` (component route, product admission 2048/7168) exactly as #105 A1 specifies, and the Studio steps
  verify lifecycle, disclosure, refusal and removal only.
- Packages prepared by the owner on the device: runtime 1.32.0-bb.2 (Draft 479658993) and the locally built model
  (`build_local_model_package.py`, content pins `189cd1a5…`, `8d960672…`). Never copied into a repository.

## 1. Studio activation path (EN, then repeat in FA)

| Step | Action | Expected (record exactly what is seen) |
|---|---|---|
| P1 | Launch; open Subtitle Studio → Projects; Optional card | state "Not installed" / «نصب نشده»; Task Manager: no `bb_onnxruntime_mt.dll`, no Semantic job |
| P2 | Details → folder → Check folder | "Verified. 609.x MB to copy, 675.x MB on disk; … MB of free space needed." (FA digits Persian); refusal text for a wrong folder |
| P3 | Install; cancel once from the Job Center row, then install again | cancel: "Installation cancelled. Nothing was changed."; install: progress to 100 %, state "Installed – inactive" |
| P4 | Restart the app; restore the workspace | still "Installed – inactive"; no module, runtime, job or reservation (#105 A10 and RA-5) |
| P5 | Opt in; choose "FP32 model + manual" | one Job Center row "Semantic FP32 analysis"; Loading → result **or** a truthful error; **never** a Rules result |
| P6 | Low memory (#105 A6): allocate until available < 2 048 MiB, request FP32 | "Insufficient resources" with the reason, nothing loaded, Rules not substituted |
| P7 | Remove while a request runs, then when idle | refused while running; idle: model removed; runtime: "deleted when Blueberry next starts" or "remove again after a restart"; after restart nothing left (#105 A8, frees ≈ 644 MiB) |
| P8 | Network disabled (#105 A9) | P4–P7 behave the same |

## 2. Measurements (#105 A1–A7, unchanged budgets, no reruns to "improve" a figure)

A1/A2 `sem_svc_probe j3` with admission 2048/7168 on RD-A and RD-B; A3 cold load ≤ 15 s (after reboot); A4 peak commit
and hard faults; A5 **measured** concurrent peak (Studio + ASR 1 200 s + FP32 load + 220-word analysis) ≤ 2 100 MiB;
A7 installation peak (working set, commit, time, disk delta). Report each value as found, with device, build SHA and
timestamp; a miss is a FAIL, not a re-run.

## 3. Persian human-quality review (#105 B1, #58)

An owner-named native linguist independent of J-MODEL; the 321 frozen cases; blinded and randomised between Rules and
FP32; threshold predeclared by the owner **before** unblinding; result recorded on #58. The FA UI copy of §1 is
reviewed in the same session (terminology, digits, RTL in an LTR window, mixed Persian/Latin transcripts).

## 4. Recording

One table per device with P1–P8 and A1–A10 outcomes, evidence file names (screenshots, ETW/Process Explorer exports)
and SHA-256 of every evidence file; no model bytes, no weights, no package archives in the evidence.
