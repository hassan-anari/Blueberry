# I-SUBTITLE — test evidence

PH06-I02 (remediation of the independent QA findings F1–F8 and F2-R1) first; the PH06-I01 record follows unchanged
from §1 on. Every failed run is kept (§I02.5).

## I02.1 Tested executable (authoritative)

| Item | Value |
|---|---|
| Executable source | `6e6747caad0d2dc36b2becf9b9a58ee7e73bacf6` (branch `phase06/subtitle`); later commits: author-validation pin (`engines/subtitle/qa_validation/**`, excluded from the author build) and docs/evidence only |
| Engine package | `bb.subtitle` **1.0.2** (new immutable identity; 1.0.1 = `5919ce0`, 1.0.0 = PH06-I01 `9e4c1d3`); `font.base` 1.0.0 and `bb.tpl.core` 1.0.0 byte-identical to PH06-I01 (CI gate `immutable_versions`) |
| Author run | https://github.com/hassan-anari/Blueberry/actions/runs/48404629407 — fixtures, Windows x64, contract validation: all **success** |
| Windows artifact | `phase06-subtitle-windows-x64-1`, id **16336091584**, zip sha256 `f18c30d3ed04d7723388108c6314944d39bc92de1e764041bce99a421a711625` |
| Contracts artifact | `phase06-subtitle-contracts-1`, id 16333658796, zip sha256 `2a85712b9007ebefcdee0b94c594339b24680978c37e2bab2330f3cc284f4d93` |
| `bb_subtitle.dll` | 2 828 509 B, sha256 `0cf73832cd450ad47ac689fb34253b8bab32041cdc460ff6745e36ce13a038a7` |
| `bb.subtitle-1.0.2.zip` | 1 174 237 B, sha256 `175e10b2fcaa4d262973608a6e19f2f7a582c8a56de76350e93b9ae85f7b0e2a`; manifest `abc859fc…f1`, signature `5362cd25…e4` (fixture test key only) |
| Toolchain | windows-2025, MSYS2 UCRT64 lock `bf0b0b5e…ff5f2` (no drift), GCC 16.2.0, CMake 4.5.1, Ninja 1.13.2, Python 3.14.10, meson 1.9.1; text stack from `deps/deps.lock` (unchanged) |
| Evidence copy | `evidence/ci-48404629407/` (verified against the artifacts; `artifact_zips_sha256.txt`) |

| Check | Result |
|---|---|
| Selftest, staged, golden frames | **PASS 79 / FAIL 0 / NOT RUN 0**; V02 compared 18, mismatched 0 |
| Selftest installed layout / clean extraction | 78/0/1 each (V02 by design only in the staged run); installed frames identical to staged (18/18) |
| Real package-manager import | 16/16; F3 remove/re-import probe `pm_pin_probe.txt` PASS (installed OK → removed `BBF_E_NOT_FOUND` → re-imported identical frame; built-in pin unaffected); `pkg_reinstall.txt` 4/4 |
| Exports / imports / DLL closure | `bbf_module_entry` only; KERNEL32 + UCRT api-sets; closure PASS |
| Contract v1 validator / module outputs | 3849 assertions, 0 failed / 43/43 for staged, installed and clean |
| Remediation regressions Q1a–Q8a + Q2c | all PASS (`selftest.txt`); Q6a: cancel returns 2.5/3.2/8.0 ms after the flag, deadline 50 ms → `BBF_E_TIMEOUT` after 52.2 ms (contract target 250 ms) |
| Bench (1 process) | load+create 0.23 ms; compose 6 000 words → 838 cues 89.1 ms; preview 1080×1920 warm mean 39.4 ms (p95 40.1, max 45.3); 1920×1080 33.8 ms; private 8.5 → 8.6 MiB, 3.3 MiB after unload |

## I02.2 Author validation copy of the QA harness (final)

**E1 correction (owner disposition, 2026-12-10):** The workflow concluded success, but the package-manager probe did not build (`pm_build=failure`, `pm=failure`, empty probe output). The 869 original case IDs and 2,127 PASS / 0 FAIL / 45 INFO counts do not constitute PM scenario acceptance; PM was **NOT_RUN**. This is verified in the Windows job 148668918670 logs and independent QA #57 `DELTA_REVIEW.md` §3.1. Author run 48404629407 retains its separate PM import 16/16 evidence. Independent run 48413261090 executed real PM 33/33. Historical logs and reports are preserved; the validation-path and fail-closed accounting fix is scheduled under #68 for the next CR-002 Subtitle adoption.

| Item | Value |
|---|---|
| Workflow / pin | `phase06-subtitle-qa-validation.yml`, pin `EXPECT_I02.json` at `7c244a305daa3c67d0b23dd6c49daaea43c83ea9` (run 48404629407 / artifact 16336091584 / source 6e6747c / 1.0.2) |
| Run | https://github.com/hassan-anari/Blueberry/actions/runs/48406171455 — Windows and output-check jobs concluded **success**; PM probe **NOT_RUN** (build failed; E1 above) |
| **E1 annotation (PH06-IJ-ADOPT01, 2026-12-10)** | This run is **not** evidence of package-manager behaviour: the copied probe target pointed at `qa/phase06/subtitle/host/qa_pm_probe.c` (absent on this branch), the probe never built and every PM scenario was NOT_RUN, yet both jobs were green because the Windows job only recorded outcomes and the check job only failed on checker FAILs. Root cause fixed (adaptation V8) and both jobs now gate: every required step must succeed and missing/empty PM evidence is a blocking NOT_RUN (REMEDIATION_ADOPT01.md §E1). The row above is kept as recorded. |
| Report artifact | `phase06-subtitle-qa-validation-report-1`, id **16336358273**, zip sha256 `d4c58e96d836f98e147fcf83ce929503606a2741bf45b8ec6a1f711cc6e4f626` |
| Windows evidence artifact | `phase06-subtitle-qa-validation-windows-1`, id **16336323141**, zip sha256 `26975eb7c95805ff7ccd9d733e8953cdf4eaf8d8adbb9f006cffcef6b0c0991f` |
| Result | 869/869 executed; **PASS 2 127, FAIL 0, INFO 45** (A01–A11 artifact identity PASS against the V7 pin); `X_srt_mixed/srt_content` and `X_rt_import/roundtrip_text` PASS |
| Evidence copy | `evidence/qa-validation-48406171455/` |

Case accounting is QA's original: 869 cases with the ids of `883e36a` (`A16 C39 T76 R21 P10 M39 S9 B11 X20 I28 K600`).
Adaptations V1–V7 (CORRECTIONS.md) retarget artifact identity/versions (V1, V2, V5, V6, V7), replace the default style
that depended on the F3 fallback (V3) and widen the two ASS family expectations to the documented refusal (V4). No
check, parser or criterion was weakened; `X_srt_mixed` and `X_rt_import` run with QA's own literal-word and round-trip
criteria.

## I02.3 F2-R1 — the two failures of validation run 48400516176 (cause from the actual output)

Run 48400516176 tested `5919ce0` (`bb.subtitle` 1.0.1): 869/869 executed, PASS 2 125, FAIL 2, INFO 45.

| Case / check | Actual output (artifact 16331329905) | Cause |
|---|---|---|
| `X_srt_mixed / srt_content` — "4 missing word '-->'" | `qa-out/x_mixed.srt`, cue 5 line 2: `U+200F` `--` **U+2060** `> &amp; C:\path 100% a,b` (word `w000033` = `-->`) | the PH06-I02 F2 serializer (`esc_plain`) wrote **every** `-->` in SRT text as `--`U+2060`>` |
| `X_rt_import / roundtrip_text` | `qa-out/results/X_rt_import.json`: imported line `‏--⁠> &amp; C:\path 100% a,b`; times equal (roundtrip_times PASS) | the same bytes come back through `import_srt`: the exported text is not the document's text |

Classification: **implementation over-correction, not a harness defect.** QA's F2 concerned `font_family` only; the
`-->` rewrite was an author extension. SRT has no escape mechanism, the timing line is the line after the index, and
blank lines cannot occur after F2 (controls → space, whitespace-only lines start with U+200B), so a literal `-->` in a
text line cannot add a block. Both cases PASS in QA's own run 48389180892 on the PH06-I01 binary (QA report artifact 16329395910, zip sha256 `fdd8bcfb120bf472191fdc9651532df9714908edf3d70fb4d57c4915ea0f808b`: `X_srt_mixed/srt_content` PASS, `X_rt_import/roundtrip_text` PASS). U+2060 kept the
*visible* text (default-ignorable) but changed the interchange text (search, copy, re-import, QA's literal check).

Fix (`6e6747c`, `bb.subtitle` 1.0.2): text is literal; U+2060 is inserted only into the arrows of a text line that a
lenient reader could take for a timing line (`-->` together with a digit-separator-digit sequence, a superset of every
SRT/VTT timestamp form). Security property kept and tested: Q2b (the QA-style injection `خط\n\n2\n00:00:05,000 -->
00:00:09,000\nINJECTED` stays one cue; independent parser counts timing-shaped text lines = 0) and Q2c (timing-shaped
line neutralised; literal `-->` kept and exact through `import_srt`). VTT (`--&gt;`) and ASS handling unchanged.
Evidence: `evidence/ci-48404629407/remediation/{lit,tsh,txt}.srt`.

Observation (unchanged behaviour, not a finding, for the delta review): SRT export writes HTML-like word text such as
`<b>…</b>` literally; SRT players treat `<b>`/`<i>`/`<font>` as markup, so such a word displays differently. SRT has
no standard escape; QA's checks exclude words with `<`/`{`. Kept as a documented SRT limitation.

## I02.4 F8 — active-word animation vs Style `highlight: null` (historical author observation)

**Owner resolution:** independent QA #57 confirmed separate semantic emphasis and template-owned active-word animation; D1 is recorded in OWNER_DISPOSITION_IQA02.md. No executable change is needed for this interpretation.

Fact (validation artifacts 16331329905 and 16336323141, `qa-out/s_bb.outline_null.png`, byte-identical in both runs; Style `outline/shadow/background/highlight`
all `null`, template `bb.outline` with `states.active {fill,stroke: #FF4D6D}`): 1 457 px of #FF4D6D (±40) remain on the
active word (absent: 3 101 px; value: 2 950 px). QA's check `style_null_disables` passes because it measures the Style
test colours (green/magenta) only. Author interpretation (COMPOSITOR_INTERFACE §4): Style `highlight` governs
`states.highlight` (words with `CueWord.highlight`), which `null` removes (Q8a word-pop: 1 538 → 0 px); the
active-word colour is template animation and is kept. QA REVIEW F8 wording ("`highlight: null` still renders
`bb.outline`'s highlight colour") can also be read as requiring `null` to suppress the active-word colour. **Left
unresolved for the independent delta review**; no behaviour was changed for it in F2-R1.

## I02.5 Runs of PH06-I02 (all kept)

| Run | Source / pin | Outcome | Notes |
|---|---|---|---|
| 48399368057 | `5919ce0` (1.0.1) | author: all jobs PASS (selftest 78/0/0) | evidence `evidence/ci-48399368057/`; artifact 16332959134 (zip `a5481d4d…0186`) |
| 48400516176 | pin `6b7654e` → 48399368057 | validation: **FAIL 2** (PASS 2 125, INFO 45, 869/869) | F2-R1; evidence `evidence/qa-validation-48400516176/`; report 16333486565 (`4e0db6dc…b18`), Windows 16331329905 (`3a7efdf1…728`) |
| 48404629407 | `6e6747c` (1.0.2) | author: all jobs PASS (selftest 79/0/0) | §I02.1 |
| 48406171455 | pin `7c244a3` → 48404629407 | validation: 2 127 PASS / 0 FAIL / 45 INFO, 869/869; PM **NOT_RUN** despite green workflow | §I02.2 / E1 |

Linux dev (not authoritative, Debian 13 arm64, system FreeType 2.13.3 / HarfBuzz 10.2.0 / FriBidi 1.0.16 / libass
0.17.3): selftest 79/0/0 with the Windows golden file (18/18 identical).


# PH06-I01 record (unchanged)

## 1. Authoritative Windows x64 run (final executable source)

| Item | Value |
|---|---|
| Source | `9e4c1d3f8f017f699bd9bb7088b4d1c106c4dc5b` (branch `phase06/subtitle`; later commits are docs/evidence only) |
| Workflow | `.github/workflows/phase06-subtitle.yml` |
| Run | https://github.com/hassan-anari/Blueberry/actions/runs/48362910337 — all three jobs **success** |
| Runner / toolchain | windows-2025, MSYS2 UCRT64, A-CORE lock `tools/ci/msys2-ucrt64.lock` (sha256 `bf0b0b5e…ff5f2`, verified, no drift): GCC 16.2.0, CMake 4.5.1, Ninja 1.13.2, Python 3.14.10; build-only meson 1.9.1 (sdist SHA-256 pinned), msys git/make |
| Text stack | built from `deps/deps.lock`, commits verified at clone: zlib 1.3.1, FreeType 2.14.3, FriBidi 1.0.16, HarfBuzz 11.5.1, libass 0.17.4 (`evidence/…/textdeps_sources.txt`) |
| Artifact (Windows job) | `phase06-subtitle-windows-x64-1`, id 16314436363, zip sha256 `58a0e8fd006d769e3983a898b61634028ebb76c20836c553c97913787b80ebeb` |
| Artifact (contracts job) | `phase06-subtitle-contracts-1`, id 16312982296, zip sha256 `e88e8a84392d59feb73f3e6331017c577b59a2d167a61ce409b34e981b0f9239` |
| Copied evidence | `evidence/ci-48362910337-final/` (logs, results.json, bench, import, closure, sizes, hashes) |

### Results
| Check | Result | Evidence |
|---|---|---|
| Fixtures generated + validated (Linux, hash-pinned contract toolchain), byte-verified on Windows | PASS | job `fixtures`; `fixtures_sha256.txt` check |
| Build `bb_subtitle.dll` + `bbsub_harness.exe`, C99, `-Werror` | PASS | `build.log` |
| Export table = `bbf_module_entry` only | PASS | `exports.txt` (fixed in this session: 78 cJSON exports had leaked, `CJSON_HIDE_SYMBOLS`) |
| DLL imports = KERNEL32 + UCRT api-sets only | PASS | `imports.txt` |
| Selftest, staged layout, **with golden frames** | **PASS 67 / FAIL 0 / NOT RUN 0** (V02 compared=18 mismatched=0) | `selftest.txt`, `selftest_results.json` |
| Real package-manager import (D-PACKAGES `bb_packages_testtrust`, root build unchanged) | PASS 16/16 | `pkg_import.txt`; `pkg_import_config.txt` (`BB_PKG_TEST_DEFS=BBF_PKG_REGISTRY_PKGREG=1;BBF_PKG_MEMBERSHIP=1;BBF_PKG_HAVE_STORAGE_EXT=1;BBF_PKG_HAVE_PIN_VERIFIED=1`, `BBF_PKG_TEST_TRUST=1`) |
| Selftest on the installed layout (module loaded via `bbf_pkg_native_entry`) | PASS 66/0/1 (V02 not passed there by design), frames identical to staged (18/18) | `selftest_installed.txt` |
| DLL closure (payload + harness) | PASS (no package or redistributable runtime DLLs) | `dll_closure.txt` |
| Clean extraction (archives extracted to `C:\bbsub-clean`, PATH = System32 + Windows only, no MSYS2) | PASS 66/0/1, `info` OK | `clean_selftest.txt`, `clean_env.txt`, `clean_info.txt` |
| Contract v1 validator (frozen contract, unchanged) | PASS 3849 assertions / 13 checks | `contract_validate.txt` |
| Module outputs vs contract v1 (`tests/validate_outputs.py`) for staged, installed and clean runs | PASS 43/43 each | `contract_outputs_*.txt` |

V02 is NOT RUN in the installed and clean runs only because those invocations do not pass the golden file; the
golden comparison is made in the staged run on the same binary, and the installed run's 18 frame hashes are compared
to the staged run's in the import step (identical).

## 2. Measurements (Windows x64, GitHub-hosted runner; not a physical owner machine)
Bench = `bbsub_harness bench`, 50 warm iterations, two separate processes.

| Metric | Process 1 | Process 2 |
|---|---|---|
| module load + create (LoadLibrary + entry + create) | 0.22 ms | 0.20 ms |
| compose, synthetic_creator_fa (cold / warm) | 0.98 / 0.99 ms | 0.91 / 0.63 ms |
| compose, 6 000 words → 838 cues | 105.1 ms | 104.1 ms |
| render_preview 1080×1920, cold (first call in process) | 51.5 ms | 63.1 ms |
| render_preview 1080×1920, warm mean / p50 / p95 / max | 51.4 / 51.1 / 52.7 / 59.7 ms | 58.1 / 51.8 / 86.5 / 156.8 ms |
| render_preview 1920×1080, warm mean | 45.7 ms | 49.5 ms |
| private bytes: start / before warm / after warm / after unload | 0.84 / 8.46 / 8.54 / 3.32 MiB | 0.80 / 8.39 / 8.25 / 3.53 MiB |
| peak working set | 12.88 MiB | 12.96 MiB |
| 150 × render_preview (L02): mean, private after 20 → after 150 | 52.1 ms, 4.69 → 4.69 MiB | |
| 25 load/create/compose/preview/unload cycles (L03) | memory plateau, `active_work` 0 at every unload | |

Notes: `render_preview` builds a fresh compositor scene per request (fonts opened and the PNG written and verified
each call), so "warm" differs from "cold" only by process/OS caches — there is no hidden engine cache; process 2's
p95/max reflect runner noise (shared VM). Times include PNG encode + verified write. Not measured: physical hardware,
low-end CPUs, GPU (none used).

## 3. Package sizes and hashes (run 48362910337)
| File | Bytes | SHA-256 |
|---|---|---|
| `bb_subtitle.dll` | 2 814 579 | `9a43e0316e41bb7088fd38c9c4df432cd1a8574edd5a6d0874c149df970e887b` |
| `bbsub_harness.exe` (engineering only) | 4 364 602 | `72f833e42d41929dd7354f6c5390a3ad7b3b85e44353af9747a62cee05a4e337` |
| `bb.subtitle-1.0.0.zip` (11 files, 2 857 218 B unpacked) | 1 168 444 | `de401db995801c604492c266d0658c3f534877dfb6a20c997f31f8196ba2037a` |
| `font.base-1.0.0.zip` (12 files, 4 156 173 B unpacked) | 2 313 891 | `6a8db242ca1a9163263ace6a044e36a44bef5c949b41e825391012696b2faa61` |
| `bb.tpl.core-1.0.0.zip` (13 files, 44 721 B unpacked) | 19 449 | `e34e7d08c07fb177e8ade83a1ed1ca55b8c1879d64eb1016a4407e39c3995fc4` |

Manifests and signatures: `evidence/ci-48362910337-final/artifact_sha256.txt`, `SHA256SUMS.txt`, `packages.json`.
The DLL hash changes with every source SHA (embedded `BBS_SOURCE_SHA`); data packages are reproducible
(identical archive hashes across runs 48361003523 and 48362910337). Signatures use the `test-bb-subtitle-ci`
fixture key only (public seed; refused by the production verifier).

## 4. Golden frames — technical and visual validation
Golden file `engines/subtitle/tests/golden/windows-x64.json` (18 frames: 9 representative Persian shots × vertical
1080×1920 and landscape 1920×1080) was accepted from run 48361003523 (source `a1f4062c`) only after:
1. **Technical** — `tests/golden/check_frames.py` (independent PNG decoder): 18/18 pass F1 size, F2 transparent
   background/corners, F3 ink ratio 0.27–3.70 %, F4 ink inside the safe area and lower half, F5 colour sanity
   (report: `evidence/ci-48361003523/golden_check_report.json`).
2. **Cross-stack** — the same frames rendered on Linux arm64 with distribution FreeType 2.13.3 / HarfBuzz 10.2.0 /
   FriBidi 1.0.16 are byte-identical to the Windows pinned static stack (18/18; IoU 1.000, mean |ΔA| 0.00). Shaping,
   bidi and placement therefore do not depend on the platform or these library versions.
3. **Visual review** (reviewer: I-SUBTITLE agent; contact sheets `evidence/ci-48361003523/contact_sheet_*.png`,
   full-resolution crops of `frames/`):
   - joining forms and lam-alef correct; ZWNJ (`می‌خواهم`, `نسخه‌ی`, `کسب‌وکار`) keeps the word unjoined at the ZWNJ
     only; kasra and tanwin on their bases (`کِتابِ`, `واقعاً`, `حدوداً`);
   - mixed direction: `در Excel با تابع VLOOKUP و / نسخه‌ی iOS 18 کار می‌کنیم؛` reads correctly right-to-left with
     LTR runs intact; Persian digit `۳` and Latin `250,000` in logical order; `(` mirrored correctly in RTL; `؟ ، ؛ !`
     at the correct line ends;
   - karaoke: spoken words in the highlight colour, remaining words in the fill; neon glow and word pop legible;
   - all text inside the safe area in both orientations; two-line wraps balanced except one orphan (`بود!`), which is
     the documented greedy wrap rule (SUBTITLE_ENGINE §3), not a rendering defect.
   By-design observations (recorded, not defects of this task): the animated-pill frame is captured during the
   140 ms pill glide between words (template behaviour from PR #8: the pill straddles the previous and current word
   and the active word's dark text is briefly partly outside the pill); phrase-stacking alternates lines right/left
   ("Lines stack alternately from right and left"), which spreads widely at 1920×1080.
4. **Regression** — run 48362910337 (final source) compared all 18 frames to the golden file: 0 mismatches.

## 5. Earlier runs in this session (bring-up, kept for traceability)
| Run | Source | Outcome | Cause / fix |
|---|---|---|---|
| 48357318797 | `36b09f50` | FAIL (toolchain step) | locked Python has no pip → meson from SHA-256-pinned sdist |
| 48358036242 | `b8a7d063` | FAIL (text stack) | libass `-Dasm=enabled` needs nasm (not in lock) → asm disabled (harness-only dependency) |
| 48359413095 | `6cb81aa3` | FAIL (module surface gate) | 78 cJSON symbols exported → `CJSON_HIDE_SYMBOLS` |
| 48361003523 | `a1f4062c` | PASS (V02 NOT RUN: no golden yet) | golden candidates produced and validated (§4) |
| 48362910337 | `9e4c1d3f` | **PASS, 67/0/0** | final |

## 6. Linux development checks (not authoritative)
Linux arm64 (Debian 13, system text libraries) in the agent sandbox: selftest 66/0/1 (V02 no golden), on both the
staged and the package-manager-installed layout; `bbsub_pkg_import` 16/16 with the real D-PACKAGES library
(`linux-arm64` platform tag); `validate_outputs.py` 41/41 on an earlier output set. The previous session's reported
"66 PASS / 0 FAIL / 1 NOT RUN; 91/91 contract checks" could not be re-derived: its output validator was never pushed;
the recreated validator performs 43 checks per run.

## 7. Not run / limits
- No physical owner-machine test; no GPU; no long-duration soak beyond L02/L03/K05.
- No production signing, catalogue publication or product activation (out of scope).
- `render@1` integration of the compositor: not in scope (interface documented).
