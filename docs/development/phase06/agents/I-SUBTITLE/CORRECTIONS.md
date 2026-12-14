# I-SUBTITLE — PH06-I02 corrections and author-validation harness adaptations

Two kinds of entries: (1) corrections of the PH06-I01 implementation or its own tests that the QA findings required;
(2) every adaptation of the **author validation copy** of the independent QA harness. The QA branch
`phase06/qa-subtitle` and PR #57 are not modified.

## 1. Author validation copy of the QA harness

| Item | Value |
|---|---|
| Copied from | QA executable source `883e36aa12895a2b03358e4ab054f1f69d9c1739` (the revision of the authoritative QA run 48389180892; final QA HEAD `f8400ac` adds only REVIEW/HANDOFF/evidence) |
| Copied paths | `qa/phase06/subtitle/host/*`, `qa/phase06/subtitle/tools/*` → `engines/subtitle/qa_validation/{host,tools}/`; `.github/workflows/phase06-qa-subtitle.yml` → `.github/workflows/phase06-subtitle-qa-validation.yml` |
| Not copied | `REVIEW.md`, `HANDOFF.md`, `evidence/` (QA-owned conclusions) |
| Isolation | own directory and workflow; excluded from the author workflow trigger (`!engines/subtitle/qa_validation/**`); runs on push of `EXPECT_I02.json` |
| Marking | every changed line carries `AUTHOR-VALIDATION ADAPTATION Vn` |

SHA-256 of the copied files at 883e36a (pristine):

```
21f7760c774e2e929c5cfc4c9df4f3ab4e92fd5792d39bbccc5603a95291c972  host/qa_pm_inject.cmake      (unchanged)
bafcd823dd40cb1cd1d8e00ab5abfbe3398e22ae2e4fc04088b35b768eafa495  host/qa_pm_probe.c           (unchanged)
ef5db75de2320adf62019726c71538047a0d8768c670a91d05eb11075b81423d  host/qa_pm_target.cmake      (unchanged)
cdf08f6062e669d33587fa0d64bb4fe4139ab72da7c36b5683de4bdd09943063  host/qa_sub_host.c           (V5)
08fba065a088051bba54088c44198fae9759d7ff2765789add675cc7a73798e4  tools/qa_artifacts.py        (V1, V2)
16223146e7edf678922b6d2bc196ec6dbb24851b1e747d3dafd09f163532d9e2  tools/qa_cases.py            (V3, V4)
a5857e1b2c33b901a5ba1e1ed2404570129fa13600017f3ddb03bf2564d178b4  tools/qa_check.py            (unchanged)
d79e971ef3555cc422fbcf9e975b17de7e64af8844c44950cd5d6edf572b7949  tools/qa_jcs.py              (unchanged)
beb7f166c18c8ca9fd80ec410e5dce1c464d7c488196a3d3885ffb85ebd58f9a  tools/qa_pm_run.py           (V1, V2)
4368db4696d193858637c1d7994d3697a2480dbe2abd3b6cd16c1c658d7097af  tools/qa_png.py              (unchanged)
e28de36f8259920b96340f02528c10c42a8945f6ccbd07e42652fd24119e16b6  tools/qa_sheet.py            (unchanged)
```

The checker (`qa_check.py`), its parsers, the JCS implementation, the package-manager probe and every pass criterion
are unchanged. `git diff 883e36a:qa/phase06/subtitle/tools <branch>:engines/subtitle/qa_validation/tools` shows exactly
the adaptations below.

### Adaptations
| ID | File | Change | Why | Kind |
|---|---|---|---|---|
| V1 | `qa_artifacts.py`, `qa_pm_run.py` | Frozen expectations (artifact zip, DLL, package/manifest/signature SHA-256, source SHA, artifact id) read from `qa_validation/EXPECT_I02.json` instead of the PH06-I01 constants | retarget to the new exact author artifact; the values are pinned from the author run's own evidence and committed before the validation run (never derived from the artifact under test) | retarget |
| V2 | `qa_artifacts.py`, `qa_pm_run.py` | per-package versions: `bb.subtitle` 1.0.1, `font.base` / `bb.tpl.core` 1.0.0 (archive names, store paths, import/active checks) | new immutable engine version for changed executable bytes; unchanged data packages keep their version | retarget |
| V3 | `qa_cases.py` | QA's default `style_ref` `qa.not-installed@1.0.0` (sha `ab…`) → the explicit built-in default style `bb.static-builtin@1.0.0`, sha `5b765f4efd4ac8a6d72bd57156abd8fde245df8dad3b8b5b4b55e84e6920e07c`, `params {}` | the old default relied on the silent fallback QA reported as F3; QA's own P04 requires `BBF_E_NOT_FOUND` for an id that is not installed, so the two QA expectations contradicted each other once F3 is fixed. Case ids, expectations and checks unchanged; 170 request files differ only in `style_ref`; frames identical to the old fallback (author Q3b, V02) | QA-tooling expectation conflict (not an implementation defect) |
| V4 | `qa_cases.py` | `X_ass_family_comma_newline`, `X_ass_family_css_break`: expect `[BBF_OK, BBF_E_ARG, BBF_E_UNSUPPORTED]`, checks `schema, error_envelope, no_file` (the VTT/SRT family cases are unchanged and still run QA's injection check) | ASS Style lines have no escaping; the engine refuses a family it cannot represent with `BBF_E_UNSUPPORTED` (contract: a capability the engine lacks), which QA's `[OK, ARG]` did not anticipate; QA's REVIEW §7 allowed "reject or escape" | expectation widened to the documented status |
| V5 | `qa_sub_host.c` | N01 descriptor version `1.0.0` → `1.0.1` | engine version | retarget |
| V6 | workflow | name/artifact names, `QA` path, artifact id/run from `EXPECT_I02.json`, `bb.subtitle\1.0.1` store paths, trigger = push of `EXPECT_I02.json` (workflow_dispatch also declared) | retarget + isolation | retarget |
| V7 | `EXPECT_I02.json`, `qa_sub_host.c` (V5 line), `qa_artifacts.py` (V2 comment), workflow `ENGINE_VER` | re-pin to the F2-R1 author artifact: run 48404629407, artifact 16336091584 (zip `f18c30d3…1625`), source `6e6747caad0d2dc36b2becf9b9a58ee7e73bacf6`, `bb.subtitle` **1.0.2** (DLL `0cf73832…a7`); N01 descriptor version `1.0.1` → `1.0.2`; previous pin (run 48399368057 / artifact 16332959134 / source 5919ce0 / 1.0.1) kept in the comment and in TEST_EVIDENCE | executable bytes changed (F2-R1) → new immutable engine version; values copied from the author run's own evidence before the validation run, never from the artifact under test | retarget |

No pass criterion, case, parser or check was changed for F2-R1: `X_srt_mixed` / `X_rt_import` keep QA's literal-word and round-trip criteria (they exposed a real over-correction, see REMEDIATION_I02 F2-R1).

Case accounting: `qa_cases.py` (copy) generates **869** cases with exactly the ids of 883e36a (`A16 C39 T76 R21 P10 M39
S9 B11 X20 I28 K600`); only the two V4 cases differ in expectation (checked locally by diffing both generators' outputs).

## 2. Corrections in the implementation and the author tests (PH06-I02)
| Item | Correction |
|---|---|
| `bbsub_tests.c` C02 | the contract fixture `op-subtitle-render-preview-request.json` pins `bb.tpl.bold-pop@1.2.0`, which no package installs: it now must return `BBF_E_NOT_FOUND` (F3); the same request with the built-in pin must render. The OK result of the built-in pin is the validated `result_render-preview.json`; the refused one is kept as `contract/pinned_not_installed_render-preview.json` |
| `bbsub_tests.c` base compose input | documents rendered by the harness use the built-in pin (was the unresolved bold-pop pin). The golden frames are byte-identical (V02 18/18) |
| `bbsc_render.c` word text buffer | 256 → 1024 bytes: a 200-letter Persian word (400 bytes) was truncated to ~127 letters (found while bounding F1; Q1b) |
| `bbsc_render.c` cue shaping buffer | fixed 8192 code points → sized from the cue: a 64 × 200-letter cue silently dropped its tail (Q1b) |
| `bbsc_png.c` | streaming deflate: identical bytes (all 50 PNG outputs of the Linux selftest compared to the previous encoder), no second full-frame copy, polled |
| `bbs_interchange.c` SRT text (F2-R1) | PH06-I02 F2 wrote every `-->` in SRT cue text as `--`U+2060`>` (author extension beyond QA's F2, which concerned `font_family` only). It changed the literal text: QA validation run 48400516176 failed `X_srt_mixed/srt_content` and `X_rt_import/roundtrip_text` (both passed in the QA run 48389180892 on the PH06-I01 binary). Now `-->` is literal; U+2060 only in a text line that is timing-shaped (`-->` plus a digit-separator-digit). `bb.subtitle` 1.0.2 |
| `bbsub_tests.c` `rd_srt_cues` / Q2b / Q2c (F2-R1) | the author SRT parser counted any `-->` in a text line as structural (too strict: SRT's timing line is positional and has no escape); now a text line counts as bad only when it parses as a timing line (independent `sscanf` timestamp grammars). New Q2c: literal `-->` kept and exact through `import_srt`; timing-shaped line neutralised. Selftest 78 → 79 cases |
| `make_packages.py` | per-package versions and `--data-source-sha`, so unchanged data packages reproduce their PH06-I01 manifests byte for byte (immutability gate in CI) |

## 3. Failed runs (kept)
Recorded in TEST_EVIDENCE.md §5 with the cause and whether it was a QA-tooling or an implementation defect.

## PH06-IJ-ADOPT01 — author validation copy adaptations V8–V11 (QA branch phase06/qa-subtitle not modified)

- **V8** `qa_validation/host/qa_pm_target.cmake`: probe source path `qa/phase06/subtitle/host/qa_pm_probe.c` → the copy's
  own `engines/subtitle/qa_validation/host/qa_pm_probe.c` (root cause of #68 E1: the probe never built in run 48406171455).
- **V9** `qa_pm_probe.c`: `bbf_pkg_native_entry` → `bbf_pkg_native_entry_ex` (native 1.5.0 hands a signed engine
  package out only through the `_ex` entry; same DLL path).
- **V10** `qa_sub_host.c` descriptor version check and workflow `ENGINE_VER`: 1.0.2 → 1.1.0.
- **V11** `EXPECT_I02.json` re-pinned to the PH06-IJ-ADOPT01 candidate artifact (run 48579116775, artifact 16421171790,
  source c7ac979); file name kept so the copied tools stay unchanged.
- Workflow gates (E1): the Windows job fails unless every required step succeeded; the check job fails on missing/empty
  package-manager evidence, any PM FAIL, any unexecuted case, or a failed Windows job.
- **V12** `tools/qa_cases.py`, `tools/qa_check.py` replaced by **QA final** (`8e9e5a8b`, QA src `67b9aab`) byte for byte and
  `QA_TARGET` set, so the validation runs QA's **1 001 cases** (869 original + 132 residual/delta controls, group D);
  `EXPECT_I02.json` gains `builtin_style_ref` (the explicit built-in default style, as V3). The 869-case run 48580477047
  (2 160 PASS / 0 FAIL / 45 INFO, PM probe executed) is kept as evidence.
- **V12 (host)** `host/qa_sub_host.c` replaced by QA final (creates the group-D output folders; descriptor version from
  `QA_ENGINE_VERSION`, replacing V5/V10). Run 48582537495 (QA final cases with the older copied host) is kept: 117 group-D
  FAILs were the harness's missing output folder (`BBF_E_NOT_FOUND`: output directory does not exist), one was the real
  O2 status split (`D1_blur_inf_like_1e308` → ARG), fixed in code.

## PH06-IJ-INT01 — author validation copy adaptation V13 (C3 of PR #57 ADOPTION_REVIEW.md §6; QA branch not modified)

- **V13** checker-FAIL disposition gate moved from the inline workflow script to `tools/qa_disposition_gate.py` and
  **bound to the expected detail**: `DISPOSITIONS.json` entries are objects `{reference, expect}`; the only binding,
  `srt_markup_only_loss`, accepts `D2R1_rt_literal|roundtrip_exact` exactly when the `got` and `want` lists of the
  `roundtrip_exact` detail have the same length, differ, and every `got` cue equals its `want` cue with SRT markup tags
  (`<b> <i> <u> <s>` and their closings, `<font …>`, `</font>`) removed. Any other difference, an unknown binding, a
  string-only (unbound) entry or an unparsable detail fails the gate (fail closed).
- Negative self-test (required by C3): `--self-test` replays the recorded L1 detail of run 48587398337
  (`['الف --> ب', 'a-->b x'] vs ['الف --> ب', 'a-->b <b>x</b>']`, accepted) and the same case/check with a non-markup
  difference (`'a-->b y'`, must be rejected); the check job runs it before the gate and fails if it does not hold.
- L1 is preserved: an accepted FAIL stays FAIL in `qa_report.json` / `qa_report.txt`; the gate prints it as
  `DISPOSITIONED (kept FAIL)`. No claim of zero total failures. `tools/qa_cases.py`, `tools/qa_check.py` (QA final),
  the host sources and `EXPECT_I02.json` are unchanged; the engine, packages and accepted artifact are not touched.
