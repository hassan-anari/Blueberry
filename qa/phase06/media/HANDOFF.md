# PH06-G-QA03 — Targeted delta acceptance of PH06-G03 (N1): FINAL-DELTA-VERDICT reached

See [QA02_DELTA_REPORT.md](QA02_DELTA_REPORT.md), section "PH06-G-QA03".

| Verdict | Result |
|---|---|
| N1 | **CLOSED** |
| Component integration at `63c6751` (HEAD `56f7a92`, docs only) | **GO** |
| PCM readiness for ASR | **GO** |
| End-to-end Media→ASR | **NOT RUN** |
| Activation, hardware, legal | **NOT CLEARED** |

- Physical GPU and owner acceptance: **NOT RUN**.
- Final QA03 run 48338778101 (QA source `52cf1e9`): g03 DA0–DA7 8/8 and DB0–DB4 5/5; the g02 control fails DA4/DB1–DB3.
- Author artifacts were verified by QA. Inner harness ZIP `f688c304…2816b` (44,662,948 B) is the sole member of the outer artifact `67360dad…b573`.
- Open items:
  - N2 (plateau test);
  - N4 (two bb.3 runtime packages differ in NOTICE; publish one).
- Next QA action: end-to-end Media→ASR once the adapter exists (DA4/DB1 fixtures through ASR).

---

# PH06-G-QA02 — Delta acceptance of PH06-G02: FINAL-DELTA-VERDICT reached

See [QA02_DELTA_REPORT.md](QA02_DELTA_REPORT.md). Component integration **GO**; D1–D6 **CLOSED**; PCM/`asr@1` readiness
**GO**; Media→ASR integration **NO-GO until N1** (overlapping audio timestamps); activation/legal gates **not cleared**;
physical GPU/owner **NOT RUN**. Final QA02 run 48313047903 (QA source 398a944, matrix remediated/original).
QA source changes in QA02: A1 host fix, version from manifest, A3 adopted with forced SIMD/no-SIMD controls, delta checks
DA0–DA7, memprobe, fixture_oracle.py, Q10 note correction. Engine and contracts untouched. Next QA action if N1 is fixed:
re-run this workflow with the new author run id/ZIP hash; DA4 must PASS.

---

# PH06-G-QA01 — Independent acceptance of the native Media Engine (PR #39) — QA handoff

Status: **FINAL-QA-VERDICT reached** (see [QA_REPORT.md](QA_REPORT.md)). Draft QA PR
[#44](https://github.com/hassan-anari/Blueberry/pull/44) `phase06/qa-media` → `phase06/media`. Not for merge.

| Verdict | Result |
|---|---|
| Component integration of PR #39 | **NO-GO** until R1–R3 (QA_REPORT §7) are fixed and this suite re-run |
| PCM contract as ASR development foundation | **GO (conditional)** |
| Product activation | blocked (N-12, interop CR, host obligations) |
| Physical GPU / owner tests | NOT RUN |

## Frozen review inputs

| Input | Revision |
|---|---|
| Review target | PR #39 `phase06/media` |
| Candidate HEAD | `9519eadbea7d707c067d1c87a6e18b859580b5c3` (docs-only after the tested revision) |
| Tested executable revision | `f4d6742ecd6568c3934d9601f289717af4a22325` |
| Accepted baseline | `001b5419ecad1b202c7d56b09a9263e18f31ed44` |
| Engine build under test | author run 48244650868, bundle SHA-256 `3004f9238d6862cb132be1bd0e1642e54c9253cdcd533e9462048ed9b98a2be1` (unmodified) |

## QA executable revision and CI

| Item | Value |
|---|---|
| Final QA executable source | `73d3d86f4e607b9dd9f654e1bca129f3c5fd2d69` (later commits: report/evidence only, `[skip ci]`) |
| Windows QA run | [48251535522](https://github.com/hassan-anari/Blueberry/actions/runs/48251535522), job 148122859536, success |
| Evidence artifact | `QA-PH06-media-evidence` id 16257993948, `sha256:f35173045ca73766793373bce89dd74d14ff5d00e36f61a6be7f5bc2f7aa279f` (30 days); text copies in `evidence/run-48251535522/` |
| Earlier QA run | 48251071642 (failed at the fixture step: kvazaar option set; fixed in `73d3d86`) |

## Files

| Path | Content |
|---|---|
| `QA_REPORT.md` | final verdict, contract/behaviour/lifecycle/packaging results, defects D1–D6, §6 dispositions, remediation R1–R6 |
| `STATIC_REVIEW.md` | static/artifact review notes (S1–S8; S1→D4, S2→D5 confirmed on Windows) |
| `LOCAL_DEV_EVIDENCE.md` | Linux aarch64 defect localisation (not Windows evidence) |
| `src/qa_media.c`, `src/qa_plat.{c,h}` | independent QA host: `suite` (Q01–Q22), `cancel_read`, `cancel_seek`, `perf`, `reload`, `fuzz1` |
| `tools/qa_fixtures.py` | fixture generator (expected values = generator parameters) |
| `tools/run_qa.py` | driver (suite, cancellation, perf, reload, fuzz) → `qa_summary.json` |
| `tools/verify_artifacts.py` | package/bundle verification |
| `fixtures/*.mp4` | two committed synthetic reordering fixtures (x264 B-frames, x265 open GOP) |
| `.github/workflows/qa-phase06-media.yml` | Windows QA workflow on the author's unmodified build |

## Exact commands

```
# Windows (workflow): download author artifacts (run 48244650868), verify SHA-256, Expand-Archive to C:\qa-clean
python qa/phase06/media/tools/verify_artifacts.py author/packages C:\qa-clean\G-MEDIA-harness-win64
cl /O2 /W3 /WX /std:c11 /utf-8 /D_CRT_SECURE_NO_WARNINGS /Iinclude /Icontracts\v1\native qa\phase06\media\src\qa_media.c qa\phase06\media\src\qa_plat.c psapi.lib
python qa/phase06/media/tools/qa_fixtures.py <BtbN ffmpeg.exe, SHA-256 pinned> C:\qafx ; copy qa/phase06/media/fixtures/*.mp4 C:\qafx
python qa/phase06/media/tools/run_qa.py C:\qa\qa_media.exe <bundle>\module.media\bb_media.dll <bundle>\runtime.ffmpeg-min\bin C:\qafx <bundle>\fixtures <out>
```

## Checkpoints (remote, verified)

| SHA | Content |
|---|---|
| `7500276` | QA branch scaffold + plan |
| `22635be` | artifact verification + static review notes |
| `e73a206` | QA host, fixtures, driver, Windows QA workflow, local-dev localisation |
| `73d3d86` | kvazaar fallbacks; tolerant evidence step — **final QA executable source**, run 48251535522 |
| (this commit) | QA_REPORT.md (FINAL-QA-VERDICT), evidence copies, handoff |

## Next action

Author: R1–R3 (mandatory), R4–R6 (recommended/before release) on `phase06/media`; new author CI run. QA: set `AUTHOR_RUN` and
`BUNDLE_SHA256` in `qa-phase06-media.yml` to the new run and re-run this suite (delta review). Owner: physical GPU
(`hw_diagnostics.cmd`) and owner-media tests; decisions on N-12 / interop CR / runtime-package schema CR.
