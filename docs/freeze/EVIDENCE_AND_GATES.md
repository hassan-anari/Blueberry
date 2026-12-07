# Evidence register and gate reconciliation

Verified GitHub metadata on 2026-12-07: main = 04964720fe5229d01b0efa18bfacb961a6421e05. PR #2–9 are open Drafts, unmerged, based on the same main. PR #5 is documentation. Each final CI run below returned completed/success; that does not make skipped or continue-on-error steps successful. No CI rerun or binary rebuild in this documentation task.

| PR / workstream | Final head | Tested/run head | CI | Scope |
|---|---|---|---|---|
| [#2 Instagram](https://github.com/hassan-anari/Blueberry/pull/2) | `b35a95e86509e695b91a89ab17c50f5cc1a654d7` | `b35a95e86509e695b91a89ab17c50f5cc1a654d7` | [47330116091](https://github.com/hassan-anari/Blueberry/actions/runs/47330116091) | 105 deterministic; zero live calls |
| [#3 AI/Discovery/cloud](https://github.com/hassan-anari/Blueberry/pull/3) | `520adf1ca572467162771cf1572ddae4f2112378` | `520adf1ca572467162771cf1572ddae4f2112378` | [47331130671](https://github.com/hassan-anari/Blueberry/actions/runs/47331130671) | 55 deterministic; zero live calls |
| [#4 Media 01R-C](https://github.com/hassan-anari/Blueberry/pull/4) | `0aa0039e59cdadd04ce89f8f8b50afe2a0cb2f7a` | `1cf1377b26c560bb9d8f1dff828fc21e6903e769` | [47578125119](https://github.com/hassan-anari/Blueberry/actions/runs/47578125119) | 86 PASS / 0 FAIL / 20 NOT RUN; owner trial |
| [#6 Director 01R-B](https://github.com/hassan-anari/Blueberry/pull/6) | `1f7250bf15921bf3b2b47cf7149470a1edf63173` | `e765cad3ac41fe55da199e8140605508a00fee52` | [47685970156](https://github.com/hassan-anari/Blueberry/actions/runs/47685970156) | 44 selftests, 11 simulated AI, 12 materials, 8 pack, 8 Lab GPU checks; Mesa software; owner CPU and standalone GPU trial |
| [#7 ASR 01R-A](https://github.com/hassan-anari/Blueberry/pull/7) | `03a02128c19406b810ed12cb3151c128bfa93f53` | `03a02128c19406b810ed12cb3151c128bfa93f53` | [47592249281](https://github.com/hassan-anari/Blueberry/actions/runs/47592249281) | Final build green; earlier real benchmark 47573513113 @ 6150097 had console encoding failure; no full benchmark rerun claim |
| [#8 Subtitle 01R-D](https://github.com/hassan-anari/Blueberry/pull/8) | `62cd866b592a4f49ebb7b83bdc9583dce03d8d0a` | `9cceb5dea7b0da5ddbd0b10956ed58e78a5429a7` | [47663681173](https://github.com/hassan-anari/Blueberry/actions/runs/47663681173) | 88 unit, 115 tokenizer, 19 media, 40 factory; owner trial; playback and semantic latency open |
| [#9 Foundation 01R-E](https://github.com/hassan-anari/Blueberry/pull/9) | `e078bf748b17ebceca0beee26d27562adede5b88` | `4901a42b67a12a98b3a374ea7790b4f0f55b6b84` | [47669960365](https://github.com/hassan-anari/Blueberry/actions/runs/47669960365) | 25 synthetic, 29 headless UI, E01–E10 real engines/offline; owner loading trial |

PR #7 description contains stale intermediate SHA/artifact and placeholder gate fields. Use actual head/run above and [final artifact](https://github.com/hassan-anari/Blueberry/actions/runs/47592249281/artifacts/15963108224). Earlier benchmark evidence is separately attributed, not asserted as all-green: tinyasr 66/66, Tract 39/39, Vosk 10/10 inference rc0; cp1252 print failure interrupted later probes; Whisper dev40/core120 evidence only for those sets. Final job success does not prove a full repeat or every optional probe. Do not overwrite historical reports to hide this.
 
## Owner evidence (reported in conversation, not independent instrumentation)
| Native workstream | Feasibility decision | Remaining evidence boundary |
|---|---|---|
| Media | FROZEN | Owner tested portable build and observed retention; CI 86/0/20, no full physical HW/HEVC acceptance. |
| ASR | FROZEN | Owner reported excellent tinyasr practical accuracy, v1.5 default; no comprehensive owner corpus/word boundary annotation. |
| Director | FROZEN | Owner approved quality, CPU interactive and GPU standalone diagnostics; interactive GPU switch freezes. Hardware FPS/VRAM and exact cause NOT MEASURED. |
| Subtitle | FROZEN | Owner reports all OK except playback stops after tiny advance; holding Space advances intermittently. Model bench measured below. Actual cross-Lab ASR omitted because model/media packs absent; NOT RUN. |
| Foundation | FROZEN | Owner reports loading works and UI needs work. No claim every lifecycle/offline/IME/DPI scenario independently passed on owner's PC. |

## Physical semantic benchmark (sequential, 5 runs per thread, INT8 Tract)
Owner supplied JSON outputs; values recorded without private paths or recordings. MB decimal; times ms.
| Threads | load | first 8w | warm 8w median | warm 220w median | peak WS MB | WS before / after unload MB |
|---|---:|---:|---:|---:|---:|---|
| 1 | 1068.8 | 2032.22 | 2013.86 | 13432.80 | 346.001 | 7.176 / 9.736 |
| 2 | 1016.0 | 1039.17 | 507.82 | 13696.00 | 346.210 | 7.176 / 10.019 |
| 4 | 917.3 | 555.42 | 548.33 | 10478.05 | 346.227 | 7.156 / 10.215 |

Tract latency remains a failed performance target; 4 threads best measured long-text setting; unloaded WS +3.06 MB at 4 threads, not proof of leak-free repeated use. INT8 model ~163 MB. CI FP32 much faster on its runner but >1.3 GB WS; do not infer owner ORT results. Semantic reference machine-assisted, not human acceptance.

## Quantitative evidence (CI unless noted)
- Media runtime inner ZIP ~9.6 MB, extracted ~22.8 MB (QA/ASR separated), old extracted 173.2 MB; paused upload 66→1 over 8s, no engine objects after 20-cycle soak. Private memory alternation remains unexplained. [Artifact](https://github.com/hassan-anari/Blueberry/actions/runs/47578125119/artifacts/15956664631).
- ASR v1.5 FLEURS 871 normalized WER 7.1%, Common Voice 400 WER 20.9%, RTF .0189; v1.6 7.0% / 21.0%; original 7.5% / 21.3%. Matched dev40 Whisper ~23.9% WER/RTF1.984 vs v1.5 7.5%/.0191. Timing median 72 ms and 86% within 200 ms vs machine forced alignment, not human. Provenance/training overlap/mixed-language limitations.
- Director final CPU materials Home Office 1280x720 median 88 ms vs R3D Mesa software 158.5 ms; 16 materials 1.10 MB, 12 GLBs 2.62 MB, optional GPU DLL ~4 MB; CPU default. [CPU](https://github.com/hassan-anari/Blueberry/actions/runs/47685970156/artifacts/16003451073), [GPU](https://github.com/hassan-anari/Blueberry/actions/runs/47685970156/artifacts/16002774268), [assets](https://github.com/hassan-anari/Blueberry/actions/runs/47685970156/artifacts/16003600437).
- Subtitle 21 functional template families + 1 experimental; 3 post-build families tested, immutable pin/update/rollback; 1080x1920 CI export 0.92x real time, peak 206 MB; A/V sync fixture 0 ms; ALAC explicit refusal. [Lab](https://github.com/hassan-anari/Blueberry/actions/runs/47663681173/artifacts/15994426652), [semantic](https://github.com/hassan-anari/Blueberry/actions/runs/47663681173/artifacts/15995231184).
- Foundation CLI WS7.2 MB, real window28.5 MB, core ZIP3.34 MB, installed14.4 MB; E01–10 real engine tests use one FLEURS 9.54s clip (0.238s WAV /0.276s MP4), old Director and ASS. 10 lifecycle cycles handles225→225/threads9→9/DLL29→29, idle0 CPU/3s; ~5.6 MB private retention unresolved. [Core](https://github.com/hassan-anari/Blueberry/actions/runs/47669960365/artifacts/15995897770), [Integration](https://github.com/hassan-anari/Blueberry/actions/runs/47669960365/artifacts/15996388916). All artifacts unsigned; availability may expire.

## Global gate status (Phase 00 G01–G13; not local spike IDs)
| Gate | Feasibility / release status | Closure condition |
|---|---|---|
| G01 Discovery | BLOCKED | Eligible authorized coverage, actual Persian queries, quota/cost/retention; no global parity claim |
| G02 Meta | BLOCKED | Eligible entity/app, OAuth/scopes/review/webhook HTTPS; zero live tests |
| G03 Publication | PARTIAL / live NOT RUN | Actual permitted media types, scheduled desktop-off post, reconciliation |
| G04 Messaging | PARTIAL / live NOT RUN | Eligible real replies, windows, signatures, retry, opt-out |
| G05 Advanced automation | PARTIAL / live NOT RUN | Per-operation capability; timed delete unavailable on selected route, reminders unconfirmed; safe manual fallback |
| G06 Analytics | PARTIAL / live NOT RUN | Actual insights, exact post IDs and missingness |
| G07 CUI/Persian | CONDITIONAL | Pinned patches and headless 29 checks; actual UI issues, IME inline/UIA missing, physical DPI/keyboard |
| G08 Media | PASS bounded CI / release PARTIAL | Actual HW decode/encode, HEVC, 4K, cancellation/recovery and playback |
| G09 Persian ASR | SELECTED / release PARTIAL | Diverse rights-cleared corpus, code-switch, names/numbers, human timing and correction effort |
| G10 AI | BLOCKED | Eligible real provider, Persian multimodal/structured outputs, actual latency/cost and adversarial tests |
| G11 Rights | PARTIAL | Exact compatible license, source/notices, model/asset/dataset rights, codec/patent review |
| G12 Offline/sync | LOCAL PASS / network PARTIAL | Real server outbox/conflict, upload and safe reconciliation; power loss/disk-full, signing trust |
| G13 Hosting/commerce | BLOCKED | Approved lawful hosting, payment, domain/TLS, backup/restore, security/deletion |

PR #2/#3 conclusions reflect their dated research (not new legal verification); do not infer commercial eligibility from mocks. Internal prototypes have 21 Instagram verified-internal capabilities, 30 conditional, no live operations; AI 55 deterministic tests, no live model/discovery. Review possible SENDING recovery and same-workspace cross-brand mutation before production; these are inspection concerns, not reproduced defects.
