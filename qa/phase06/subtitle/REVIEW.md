# PH06-I-QA01 — Independent acceptance review of PR #51 (`subtitle@1`, I-SUBTITLE PH06-I01)

> PH06-I-QA02 note (added, verdict below unchanged): the PH06-I02 remediation (`bb.subtitle` 1.0.2) was reviewed separately in DELTA_REVIEW.md (FINAL-TARGETED-DELTA-VERDICT: CONDITIONAL GO, component engineering).

**FINAL-QA-VERDICT: NOT ACCEPTED — changes required.** One Critical and two Major defects in the exact reviewed DLL
(F1 process crash on a contract-valid request; F2 ASS/WebVTT output injection; F3 pinned template silently replaced by
the default style). The rest of the acceptance scope passes, most of it with margin. Fixing F1–F5 needs a new
executable source, a new author Windows run and a QA re-run of this workflow against that run's artifact. PR #51 stays
Draft; nothing is merged or activated.

## 1. What was reviewed (frozen inputs, verified)
| Item | Value | Verification |
|---|---|---|
| PR #51 HEAD | `02c191e5e6a503ffecd153a281ededa89c80cf36` | docs/evidence only after the executable source |
| Executable source | `9e4c1d3f8f017f699bd9bb7088b4d1c106c4dc5b` | `source_sha=` in the artifact's toolchain evidence (A06); embedded in the DLL (A13); artifact API `head_sha` |
| Author run / artifact | 48362910337 / 16314436363 `phase06-subtitle-windows-x64-1` | artifact belongs to that run (API), not expired |
| Artifact zip | SHA-256 `58a0e8fd006d769e3983a898b61634028ebb76c20836c553c97913787b80ebeb`, 11 790 683 B | downloaded by the QA job, equals TEST_EVIDENCE and the API digest (A01) |
| `bb_subtitle.dll` | 2 814 579 B, `9a43e0316e41bb7088fd38c9c4df432cd1a8574edd5a6d0874c149df970e887b` | taken from the signed `bb.subtitle-1.0.0.zip` (A12) — **not rebuilt** |
| Packages | `bb.subtitle` `de401db9…`, `font.base` `6a8db242…`, `bb.tpl.core` `e34e7d08…` + manifests/signatures | file SHA-256 (A03), independent Ed25519 (RFC 8032, self-tested) over the domain-separated manifest (A08), archive hash/size vs signed manifest (A09), safe member names (A10), every file vs the signed inventory (A11) — 32/32 PASS |

Read: AGENTS.md; the six I-SUBTITLE documents (SUBTITLE_ENGINE, INTERFACE_REQUIREMENTS, COMPOSITOR_INTERFACE,
DEPENDENCY_LICENSE_INVENTORY, TEST_EVIDENCE, HANDOFF); frozen contract v1 (`contracts/v1`, `include/bbf`).

## 2. How (independence)
- **Host:** `host/qa_sub_host.c`, written from the frozen headers only, built with **MSVC 19.52** (`/MT`, second compiler;
  the module is MinGW-built). Shares no code with `engines/subtitle/harness`.
- **Cases:** 869 QA-authored requests (`tools/qa_cases.py`) from the frozen schemas; templates indexed from the reviewed
  `bb.tpl.core` payload. Every case expected to succeed was validated against `EngineRequest` + contract semantic rules.
- **Checker:** `tools/qa_check.py` (own SRT/VTT/ASS parsers, PNG reader, RFC 8785 JCS) + the contract owner's
  hash-pinned validator for `EngineResult` schemas; runs on Linux over the Windows outputs.
- **Package manager:** `host/qa_pm_probe.c` linked against the real D-PACKAGES manager (`bb_packages_testtrust`,
  `BBF_PKG_TEST_TRUST=1`, `BB_PKG_TEST_DEFS` recorded) through a QA-owned deferred target; root build unchanged.
- **Workflow:** `.github/workflows/phase06-qa-subtitle.yml`, GitHub-hosted `windows-2025` (AMD EPYC 9V74, 4 vCPU, 16 GB),
  not a physical owner machine.

## 3. Authoritative QA run
| Item | Value |
|---|---|
| QA source | `883e36aa12895a2b03358e4ab054f1f69d9c1739` (branch `phase06/qa-subtitle`) |
| Run | https://github.com/hassan-anari/Blueberry/actions/runs/48389180892 |
| Windows artifact | 16326578864 `phase06-qa-subtitle-windows-1`, zip SHA-256 `2e8671213dcb6b3f567bb1a4ad251a2f83b8ee75f1249ef134a051dfceca3852` |
| Report artifact | 16329395910 `phase06-qa-subtitle-report-1`, zip SHA-256 `fdd8bcfb120bf472191fdc9651532df9714908edf3d70fb4d57c4915ea0f808b` (`qa_report.txt` `9af192b4…`, `qa_report.json` `83c47f81…`) |
| QA binaries | `qa_sub_host.exe` `9206c974…`, `qa_pm_probe.exe` `d9000735…` |
| Totals (`qa_check`) | 869/869 cases executed; **2 143 PASS, 15 FAIL, 42 INFO** checks |
| Step outcomes | native ✔, plan ✔, reverse ✔, clean ✔, pm build ✔, pm ✘ (PM15b = F3) |

Earlier runs on this branch were QA-tooling bring-up (48386004716: verifier formatting bug; 48386941456: host N08/N09b
stale-output bug, non-persistent PM trust, two fixture errors). Every fix was in QA code; the module was never touched.

## 4. Results by area
| Area | Result | Evidence |
|---|---|---|
| Artifact integrity, signatures, inventories | **PASS** 32/32 | `evidence/run-48389180892/artifact_check.txt` |
| Native ABI / lifecycle (N01–N07, N13, N15, N16): ABI 1 only, descriptor, foreign host ABI/short table/core API refused, single instance, size-gated table, describe ownership, `run` argument errors, free_mem misuse, destroy refused with held results, no module threads, image unmapped, 25 load/compose/preview/export/import/unload cycles with identical frames and flat memory | **PASS** | `native.txt` |
| Cancellation / deadline (N08a–e, N09a/c/d, N11, N12): host flag at every reported stage → `BBF_CANCELLED`, nothing under the final name, no temp files; cancel_all; deadlines | **PASS** (latency see F6) | `native.txt` |
| Concurrency (N10): 4 threads × 15 previews of different documents, byte-identical to serial | **PASS** | |
| Envelope / dispatch (A01–A16) | **PASS** | malformed JSON/UTF-8 → `BBF_E_FORMAT` without a result (INFO, acceptable) |
| Compose (C01–C36): verbatim words, complete/ordered, transcript JCS identity, verbatim copies, segment/sentence/pause/line rules, 30 000 words → 5 095 cues, 20 001 cues refused, SHA/asset/content mismatches refused | **PASS** except C29 (F5) | |
| Persian typography (T, 76 cases + visual review): joining, lam-alef, ZWNJ (`می‌خواهم`, `کتاب‌ها`, `پژوهشگاه‌چی`), harakat/tanwin/hamza/heh-yeh, tatweel, Persian/Arabic/Latin digits, `؟ ، «» ()` mirroring, mixed RTL/LTR with highlight on every word index, 200-char words, wrapping in 3 lines, custom position, straight-alpha PNG (premultiplication undone exactly) | **PASS** except safe-area margin (F7) | contact sheets in the report artifact (`sheet_*.png`) |
| Composition / render (R, M, S, B): determinism twice, empty frame, sizes 16..8192 (8193 refused), output-path policy (relative, `..`, UNC, `\\?\`, ADS, device, extension, missing dir, directory, trailing dot), font not installed, overlapping cues, 13 templates × 3 times (2 refused by design), Style absent/null/value | **PASS** except R23 (F4), S animated-pill value (F8), B03 (F1) | |
| Template identity (P01–P10, PM11–PM15) | **FAIL** (F3); installed-but-modified template is refused correctly (P02, PM13a) | |
| Import / export (I01–I35, X): encodings incl. UTF-16 BOMs/CP1256, warnings, sorting, limits, Persian paths, SRT/VTT/ASS structure, escaping, word timestamps, round trip | **PASS** except F2, F4 | |
| Seek / playback (K): 4 animated templates × 150 frames, forward in process 1 vs reverse in process 2 | **PASS** 600/600 byte-identical; frames change with media time only | |
| Real package manager (PM01–PM16): empty trust store fail-closed, data-only key cannot sign native, tampered archive refused, session trust not persisted, import + verify of the exact packages, active dirs, native entry = reviewed DLL, module loaded from the store renders identical frames, tamper of installed template/DLL detected by `bbf_pkg_verify`, font package removal → `BBF_E_UNAVAILABLE` | **PASS** 31/32, PM15b = F3 | `pm_probe.txt` |
| Clean environment (PATH = System32 + Windows, host + packages outside the workspace) | **PASS** frame identical | `clean_probe.txt` |
| Performance (QA budget ≤ 2 × author's Windows figures) | **PASS**: preview 1080×1920 p50 33.0 / p95 38.4 ms; 1920×1080 p50 44.0 ms; compose 30 000 words 286 ms; load+create 0.38 ms; 200 previews private bytes 7.68 → 7.78 MB | `native.txt` L01/L02 |

## 5. Findings
| ID | Severity | Finding | Reproduce (QA case) | Evidence / cause |
|---|---|---|---|---|
| **F1** | **Critical** | `render_preview` with `Style.shadow.blur = 1000000` (contract-valid: `minimum 0`, no maximum) crashes the host process (**0xC0000005 access violation**). `blur = 2000` takes **13.7 s** for one 1080×1920 preview with no effective cancel/deadline. | B03 (isolated child), B02 | `bbsc_render.c` `box_blur`: radius `lroundf(blur·em·0.5)` unbounded, `W*H` int overflow, `calloc` unchecked, O(r) per pixel; `bbs_model.c` accepts blur 0..1e300 while template blur is clamped to 0.5 em |
| **F2** | **Major** | Output injection through `Style.font_family` (schema: any string ≤ 128). ASS: written raw into `Style:` → a newline adds an `[Events]` section and a forged `Dialogue:` line. WebVTT: written raw into the CSS string → breaks out of `STYLE`, ends the block and adds a forged cue. | X_ass_family_comma_newline, X_vtt_family_css_break | `bbs_interchange.c` lines 118/181 print `font_family` unescaped; exported file no longer represents the document |
| **F3** | **Major** | A `style_ref` pinned to a template id/version that is **not installed** renders `BBF_OK` with the default style (no error, no warning); also after the real package manager removes `bb.tpl.core`. Contradicts SUBTITLE_ENGINE §2 (`BBF_E_NOT_FOUND` font/template) and the pinned-identity claim (M04). | P03, P04, P06, PM15b | `bbs_find_template` returns 0 (not found) → `bbs_scene_open` renders without template; only a SHA mismatch of an installed template is refused |
| **F4** | Moderate | Validation gaps vs "strict validation": (a) `export_srt`/`export_vtt` accept a non-null `Cue.style_override` (only ASS refuses) — contradicts SUBTITLE_ENGINE §6 / IR-05 ("never silently ignored"); (b) `render_preview` accepts a cue with `words: []` (contract `minItems 1`). | X_srt_style_override, X_vtt_style_override, R23 | `bbs_interchange.c` refuses `style_override` under `if (!strcmp(op, "export_ass"))` only |
| **F5** | Minor | `compose` with `rules.min_cue_us = 2^53−1` (contract-valid) returns `BBF_E_INTERNAL` ("composed document invalid: end_us out of range"): overflow is caught by the self-check but the status is not truthful (expected clip, `BBF_E_ARG` or `BBF_E_UNSUPPORTED`). | C29 | |
| **F6** | Minor | Cancellation/deadline are not observed inside a single large render: `cancel_all` honoured 515 ms later, `deadline_ms = 1` overshoots by ~1 005 ms on a 4096×4096 preview (SUBTITLE_ENGINE §2 says polled "inside rendering"). | N09b, N09c | result still correct (`BBF_CANCELLED` / `BBF_E_TIMEOUT`, no output) |
| **F7** | Minor | `top_center` anchor: ink of the first line (dots/diacritics) extends 5 px (1080×1920) / 6 px (1920×1080) above the safe-area top. | T_wrap_*_top_center | other anchors and orientations inside the safe area |
| **F8** | Minor | Style-vs-template precedence (IR-02, COMPOSITOR §4 "Style always wins") is not uniform: `background` value does not replace `bb.animated-pill`'s pill; `highlight: null` still renders `bb.outline`'s highlight colour; with `background: null` the pill disappears but the active word keeps the template's dark text (black on transparent). | S_bb.animated-pill_value, S_bb.outline_null, S_bb.animated-pill_null | colour statistics of the frames |

Observations (INFO, not defects of this task): SRT import drops a cue fully covered after trimming (I12, reported as
`overlap_trimmed`), truncates a 501-char line to the contract's 500 without a warning (I17), merges blocks without a
blank line (I14); exports shift sub-millisecond cues by whole units to keep them positive and non-overlapping (documented
rule); malformed requests return no result envelope (A02–A05). Engine-side frame rendering of all Persian samples was
reviewed visually and is correct.

## 6. Not run / limits
No physical owner machine; no GPU; no long soak beyond N14 (200 previews) / N16 (25 cycles); no production signing,
activation or `render@1`. DEPENDENCY_LICENSE_INVENTORY open decisions (FriBidi LGPL, release license, signing authority)
remain owner decisions; the native package carries the notices and licence texts (A11 inventory). IR-01…IR-06 remain
proposals; no contract file was changed by QA.

## 7. Required before re-review
1. F1: bound `shadow.blur` (and every blur/glow radius) in validation or the compositor, check allocations, poll cancel/deadline inside blur.
2. F2: reject or escape control characters, `,`, `"`, `{`, `}` and newlines in `font_family` for ASS/VTT (or validate the family against installed fonts first).
3. F3: return `BBF_E_NOT_FOUND`/`BBF_E_UNAVAILABLE` when a pinned template is not installed (or document and get owner approval for a fallback, which QA does not recommend).
4. F4–F8 as listed. Then a new executable SHA, a new author Windows run, and this workflow re-run against that artifact (update `EXPECT` in `tools/qa_artifacts.py` and the run/artifact ids in the workflow).

FINAL-QA-VERDICT: **NOT ACCEPTED — changes required (F1 Critical; F2, F3 Major).**
