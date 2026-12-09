# I-SUBTITLE — test evidence (PH06-I01)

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
