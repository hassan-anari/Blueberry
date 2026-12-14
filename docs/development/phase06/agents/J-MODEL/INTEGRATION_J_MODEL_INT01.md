# PH06-J-MODEL-INT01 — Optional FP32 engineering consolidation (prepare and validate; NOT promoted)

Status: **integration candidate** on `integration/semantic-fp32-int01`. Delivery:
**READY-FOR-SEMANTIC-FP32-ENGINEERING-PROMOTION** — engineering scope only. Nothing is merged into
`phase03/integration` or `main`; promotion is a separate, owner-approved, scoped step. This is **not** product
activation: Rules stays the default and the only available provider in the shared product; the optional FP32 model stays
**unavailable** in every product build. No model optimization, quantization, training, architecture change, public
`semantic@1`, activation, signing, redistribution or deployment. No model weights or runtime/package binaries in git or
in any public artefact. Historical QA4 stays **FAIL**.

Independent QA is recorded separately in `QA03_INDEPENDENT_VERDICT.md` (reviewer's verdict as supplied by the owner).
Everything in this file is **author verification**, not independent QA.

## 1. Exact inputs (verified against the remote, 2026-12-10)
| Input | Identity / state |
|---|---|
| Promoted baseline | `phase03/integration` @ `ac7f57bfc85978a27d2343b7bb54ac5f97ef0c0c` (PH06-GH-INT01 Media/ASR; contains the Rules-only Subtitle promotion `8fbe9f6d`). The superseded J-MODEL03 trial base `8fbe9f6d` is **not** used. `8fbe9f6d..ac7f57bf` touches only Media/ASR paths, its workflows and docs (125 files; nothing under `engines/semantic`, `engines/subtitle`, `include`, `src`, `contracts`) |
| PR #82 executable | `2242120ebc30926eb871b18b511ed97cd65a0ed0` (J-MODEL03 checkpoint 2) |
| PR #82 records head | `a07ec4cfefd6aeacf0279bac51f50a702b46411a`; `2242120e..a07ec4cf` = J-MODEL docs + the probe report fix in `engines/semantic/tests/svcprobe/sem_svc_probe.c` (`cfe8585b`) |
| Reporting correction | `cfe8585b6edf7a76d7bf0a6fb8b8fcf4c2213235`, run [48620181999](https://github.com/hassan-anari/Blueberry/actions/runs/48620181999) success (`phase06-semantic-model-runtime`; fake 17/0 Linux + Windows, Linux ORT 5/0, Windows Rules-only 14/0; Windows official-ORT O00/O01 FAIL as by design, §5 F5) |
| FP32 run | [48616018911](https://github.com/hassan-anari/Blueberry/actions/runs/48616018911) `phase06-semantic-model-fp32` @ `2242120e`, success; artefact 16437793813 zip `a18d7f4c19fc1491d46ac3807051b582570107984e2d9b84d2646aca8c794a12` (re-downloaded and re-hashed: identical) |
| Runtime regression run | [48616019029](https://github.com/hassan-anari/Blueberry/actions/runs/48616019029) `phase06-semantic-model-runtime` @ `2242120e`, success; artefacts 16439925098 (Linux, zip `ee6095b7…fed91`), 16438809541 (Windows, zip `257675f0…2087`) |
| Consolidation trial | [48619578748](https://github.com/hassan-anari/Blueberry/actions/runs/48619578748) `phase06-subtitle` @ trial `ef6a5521` (#82 × `8fbe9f6d`), success — superseded by this candidate |
| Owner policy | Issue #69 comment 7593865922 (FP32 optional V1 model; Rules default; absolute budget; QA4 history FAIL) |
| Independent QA03 | verdict supplied by the owner: accepted for the CI-establishable engineering scope only (`QA03_INDEPENDENT_VERDICT.md`) |
| Coordination | Subtitle Studio PR #93 (`phase06/subtitle-studio`), Media Workflow PR #101 (`ph06-ma-i01-media-workflow`): no UI work here; no file in common with this candidate |

## 2. Candidate assembly
| Step | Identity |
|---|---|
| Branch | `integration/semantic-fp32-int01`, created from `ac7f57bfc85978a27d2343b7bb54ac5f97ef0c0c` |
| Consolidation merge | `c10d5a171e400bac33823d215892f7e46bacc390` — parents `ac7f57bf…` (first, baseline) and `a07ec4cf…` (second, PR #82 records head ⊃ executable `2242120e` + `cfe8585b`); tree `f66378dd4edb4d61fe3fd49f7ab6e88cc8b02935` |
| QA03 follow-up (executable) | `400f8436c13a4ed7fdebaf2e3f0b990893cd52bf` — explicit resource admission mandatory in product variants (§5 F2); tree `29aec55202ea630b7c1fad0e01694826f0d24ef4`. **Executable candidate SHA** |
| Records commit | documentation only (this record, `QA03_INDEPENDENT_VERDICT.md`, corrections to `J-MODEL03_RESULTS.md`, `FP32_INSTALL_HANDOFF.md`, `CLOSURE_PLAN.md`, `HANDOFF.md`) `[skip ci]` |

Resolution (= the J-MODEL03 E trial recipe, re-applied to `ac7f57bf`): `engines/semantic` add/add conflicts (11 files) →
#82 (superset); the Rules-only files `bbsem_plat.c`, `bbsem_plat.h`, `bbsem_rules.c`, `bbsem_text.c`, `bbsem_input.c`,
`bbsem_sha256.c`, `tools/bbsem_cli.c` are **blob-identical to `ac7f57bf`** (private Rules guards, N2 JSON escaping);
`docs/development/phase06/agents/J-SEMANTIC/{CORRECTIONS,TEST_EVIDENCE}.md` → `ac7f57bf` (N1–N3 annotations).

Tree rule (checked locally on the merge tree): `git diff --name-only ac7f57bf f66378dd` lists only `engines/semantic/**`
(63 files), `docs/development/phase06/agents/J-MODEL/**` (9) and `.github/workflows/phase06-semantic*.yml` (7). So
`engines/subtitle/**` (incl. `engines/subtitle/CMakeLists.txt`, which compiles the Rules-only `bbs_semantic_rules` with
`bbsem_model_none.c`), Media/ASR (`engines/media`, `engines/asr`, `integrations/media_asr`), `contracts`, `include`, `src`
and every other workflow are identical to the promoted baseline. Against the trial `ef6a5521`, the merge tree differs only
by the Media/ASR baseline delta and `a07ec4cf`'s docs + probe fix. No `.onnx/.dll/.exe/.zip/.bin/.pt/.safetensors/.ort`
file is added; the largest added file is `engines/semantic/eval/fp32_reference.jsonl` (96 205 B, reference scores).

The `400f8436` change touches only `bbsem_model.c` (services route), `include/bbsem.h` (comment + one declaration),
`CMakeLists.txt` (two probe targets), `tools/bbsem_admission_probe.c` (new), `tests/svcprobe/sem_svc_probe.c` (S15a/S15)
and the runtime workflow (step A). `bbsem_model.c` is **not** compiled into bb.subtitle.

## 3. Latest-baseline regression evidence (exact executable candidate `400f8436`)
| Run | Workflow @ ref | Result | Evidence |
|---|---|---|---|
| [48639394322](https://github.com/hassan-anari/Blueberry/actions/runs/48639394322) | `integration-ph06-j-model-int01-subtitle` (CI-only harness on `ci/ph06-j-model-int01-harness` @ `5b3077de`; every job checks out `400f8436`) = the candidate's `phase06-subtitle` gates, rebuilt packages **not uploaded** | **success** (4/4 jobs) | gated steps selftest, bench, pkg_import, dll_closure, clean_extraction, immutable_versions, product_host, semantic, negative_control = success; selftest staged 85/0/0, installed and clean extraction 84/0 (1 NOT RUN, as in the promoted layout); product host (real PM, 1.5.0 trust gate, real host, asset services) 14/0; PM import 17/0, pin probe 4/0; engines/semantic component tests (incl. T09 manual overrides, T22 digest v2) 24/0; N2 JSON probe exact round-trip; negative control SEM1–SEM4 FAIL on accepted 1.0.2 as expected; module imports Windows system DLLs + UCRT API sets only; contract validation of outputs success. Accepted-bytes job: bb.subtitle 1.1.0 zip/manifest/sig/DLL re-verified (`ac5dd636…`, `d30b4706…`, `709c0cc8…`, `05a79857…`); rebuild `bb_subtitle.dll` `f20fd490f7b04a682b94da7fda2d9b4a58540f40f18e3b5eb38de0aa6cfc6794` (2 919 968 B; differs only through the embedded `BBS_SOURCE_SHA`) → evidence by digest only, `dist/` holds only `NOT_PUBLISHED.txt`. Artefacts: rebuild evidence 16451654100 `sha256:a87f26e9…a324`, accepted identity 16452588620 `sha256:e8f38f45…93b1`, contracts 16451994079, fixtures 16451879538 |
| [48639243305](https://github.com/hassan-anari/Blueberry/actions/runs/48639243305) | `phase06-semantic-model-runtime` @ `400f8436` | **success** | Linux: services route fake 18/0 (incl. S15a admission refusal, S15 activation refusal), real official ORT 1.32.0 + pinned INT8 5/0; admission probe product A0–A6 + R PASS, engineering E0/E1 + R PASS. Windows: fake 18/0; Rules-only variant as bb.subtitle compiles it 14/0 + loader-symbol check, Rules parity, Rules-only = full build, N2, model refused; admission probe PASS (product + engineering). Windows official-ORT and real-model steps **NOT RUN** (no model cache visible to this branch). Artefacts 16453705106 `sha256:77926445…a018` (Linux), 16452404371 `sha256:60c6b490…64d4` (Windows) |
| [48639390461](https://github.com/hassan-anari/Blueberry/actions/runs/48639390461) | `phase03-build` dispatched with `ref` = `400f8436` | **success** | Windows x64 release, debug-asserts, stubs |
| [48639158957](https://github.com/hassan-anari/Blueberry/actions/runs/48639158957) | `server-ci` (push) @ `400f8436` | **success** | |
| [48639158944](https://github.com/hassan-anari/Blueberry/actions/runs/48639158944) | `contracts-v1` (push) @ `400f8436` | **success** | |

Not re-run, by design: FP32 measurement / quality (no model experiment repeated; the FP32 evidence is run 48616018911 at
`2242120e`, whose services-route code is unchanged in the candidate except the admission check, which is inactive in the
engineering builds that measured it and is covered by the probes above); Media/ASR adoption workflows (every Media/ASR
path is blob-identical to the promoted `ac7f57bf`, evidence of PH06-GH-INT01). Windows real inference on the candidate is
therefore **not** re-established by this regression; it rests on 48616018911 (static-CRT route).

## 4. Immutable identities (QA03 findings 6 and 7)
**Rule:** the product binds exact artefacts only. A rebuild with different bytes is a new artefact: it gets a new version
and a new identity and is **never** published, uploaded or installed under an existing package id + version (silent
same-version replacement prohibited; the package manager's immutability refusal is the run-time guard). Rebuilds made by
CI are engineering evidence **by digest only**.

### 4.1 Optional FP32 model — exact identities (engineering, TEST trust; nothing production-signed)
| Item | Identity | Kind |
|---|---|---|
| Frozen FP32 ONNX (content pin, `BBSEM_PIN_FP32_SHA256`) | `189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2`, 649 245 700 B; vocab `8d960672ac78c1c4c7adcf44dcfe0a4a4073f24ae575fd4ad6b8c7c8d5493a3c` | model content (from upstream `Reza2kn/ShenavaSanj-v1.0` @ `c1f2c771…e195`, `model/PIN.txt`) |
| **Distribution-format** model package `bb.semantic.shenavasanj-fp32` 1.0.0 (`make_packages.py model`, TEST key `test-j-semantic-model`, `source-sha` = `2242120e`, empty run URL) | manifest `876162169730d9766651dde0eee9f6916a1fe42b2f0f37455b7709dc09807414`; archive `b33d6ccd0b9c65018fe85839b014d294a9e03965d22a153714e00b47f109af12`, 600 570 165 B; installed 650 474 106 B; built twice → byte-identical (I1) | the layout a release would ship; **not** a production identity: production signing produces a new manifest + signature, and a build at another source SHA produces a different manifest (provenance embedded) → new identity |
| **Fixture** model package used by J3 (`sem_svc_probe` test packager, test key) | manifest `e048c6e1427f9b90e299fc78ef5c36a1ebcb9801e8a87cb7ffb585c79a53cf3a` | test fixture only; differs from the distribution manifest by construction; never a distribution or product pin |
| Static-CRT ONNX Runtime `bb_onnxruntime_mt.dll` (accepted artefact, J-MODEL02 cache) | `5ce3f3fa46c48c85e15158d8282ebe3af1e0281a66e0f3f643cac62c925f3794`, 24 409 600 B; source `fab30a46491a40f5e4c968b80e8a59acbbb91b53`, deps.txt `55d7f2e164b3df46db354d945c028993e301c3dc73b8b8c53b9eae8fd0c129cf` | the only accepted runtime identity |
| I2 independent rebuild | `ffdff52f6bbc4a9f4271e01aec3856c67bcd0081ce70f7ffbbf1e04ba320710a` (same size; `.rdata` + PE timestamp differ) | **NOT FOR USE** under the accepted identity |
| Provider plugin `bbss_ort.dll` (run 48616018911) | `e9cb84dfb9b87b8e5b4b65e82f381f7c85a5450914c2e466de014ee0e5f2b3ca`, 32 302 B | measured artefact; MinGW rebuilds are not byte-reproducible (J-MODEL02 built `d65cd509e68f0234382e21020553f0bf496356c42714440af220f1af82c3f1b0` from the same source) → the production pin must name **one** built artefact (owner D4); `d65cd509…` is not interchangeable with `e9cb84df…` |
| Runtime package payload `runtime.semantic-ort` 1.32.0 (static CRT; `bin/bbss_ort.dll` + `bin/bb_onnxruntime_mt.dll`) | deterministic payload archive `84a0486d2b239e28111394813871455241d190b8a821221cbf28c951b1e53d03`, 8 554 616 B; installed 24 441 902 B; built twice → identical | engineering payload; **no distribution runtime manifest identity has been issued yet** (manifest + signature are created at D4/D6) |
| Measurement artefact | 16437793813, zip `a18d7f4c…4a12` (text/JSON only) | evidence |

### 4.2 Subtitle (unchanged; preserved exactly)
Integration binds only the accepted **bb.subtitle 1.1.0** bytes of run 48585974197 / artifact 16424446582 (zip
`d92e35132517f2d31dd26b2baf16fdc92912eb5e7550705433d9ea99815622f2`, re-downloaded and re-verified 2026-12-10, expires
2027-01-09; preserved copy `int01-subtitle-rules-accepted-bb.subtitle-1.1.0` artifact 16431312166, expires 2027-03-10):
`bb.subtitle-1.1.0.zip` `ac5dd6362a06e67d1817166875076365976fe56e05cfaaf6e01e03bb2fe710c9`, manifest
`d30b47065721ad31a2bf21c74aa9eb5aea2961966918a2f2ecd566229440317b`, `.sig`
`709c0cc8543c6eb05c4fd7c57726af3f0b4b79101c58e97cbd015e2fe16c2f00`, `bb_subtitle.dll`
`05a79857dc848f5dd7af2358e50ebe8d98da14d1cec2ede52e772692ebc3afc3`, `engine.manifest.json`
`475c0cad0db713e95381aff158793fcdad7aa7cfc43dee23d50692c91539827b` (machine pin `engines/subtitle/qa_validation/EXPECT_I02.json`,
unchanged). The candidate's own Subtitle rebuild (§3) differs and is recorded by digest only; the CI harness does **not**
upload rebuilt packages. RS-1 (durable private archive) and RS-3 (immutable-version labelling in `phase06-subtitle.yml`)
remain open as recorded in `INTEGRATION_IJ_INT01.md` §8.

### 4.3 Preserved (unchanged by this candidate)
Rules provider and its parity; digest v2 (T22); manual-override precedence (T09); N2 JSON escaping; #51 compatibility
guards; Rules-only `bbs_semantic_rules` inside bb.subtitle (`bbsem_model_none.c`: path and services routes →
`E_UNAVAILABLE`); no public `semantic@1`; historical QA4 **FAIL**; Media/ASR identities of PH06-GH-INT01.

## 5. QA03 follow-up dispositions (author work; bounded integration and documentation)
| # | Finding | Disposition | Where |
|---|---|---|---|
| F1 | measured memory vs calculated M4 | M4 relabelled **CALCULATED** (M3 measured 1 571.1 + 50 UI target + 128 ASR allowance = 1 749.1 MiB); explicit list of measured items; disclosure text says M4 is not measured | `J-MODEL03_RESULTS.md` §A, `FP32_INSTALL_HANDOFF.md` §2, `HANDOFF.md` |
| F2 | explicit resource admission, no zero/default bypass in product paths | **code**: every product library variant refuses a services-route load whose spec lacks the admission fields or has `min_available_mib`/`min_total_mib` ≤ 0 → `BBSEM_E_ARG` "explicit resource admission required", before the host services, the activation gate or any byte; `bbsem_admission_required()`; engineering/test builds (never shipped) keep the measurement semantics so recorded evidence stays reproducible. Tests: `bbsem_admission_probe` A0–A6 + Rules after refusals (product), E0/E1 (engineering), Linux + Windows; `sem_svc_probe` S15a/S15 (product host module) | `400f8436`; §3 |
| F3 | download disclosure | 609 MB / 675 MB (decimal) or 581 MiB / 644 MiB (binary, labelled); the earlier "581 MB / 644 MB" copy was mislabelled and is replaced; "works offline" removed from user copy until measured | `FP32_INSTALL_HANDOFF.md` §1–§2, `HANDOFF.md` |
| F4 | verified report-field corrections | J05/J06/J09 details and `E1/E2_refusal_message` corrected from `j3.txt` of the immutable artefact (re-hashed); no experiment repeated; verdicts unchanged | `J-MODEL03_RESULTS.md` (harness note table) |
| F5 | historical Windows ORT regression claim | corrected: run 48616019029 (and 48620181999) passed the Windows fake route and Rules-only variant, but the **Windows official-ORT route did not pass** (O00/O01 FAIL, `runtime.vcredist-x64` refused by OD-7; recorded status, not a gate). Windows real inference is evidenced only by the static-CRT route (48616018911) | `J-MODEL03_RESULTS.md` runs table |
| F6 | immutable runtime / plugin / model manifest identities, fixture vs distribution | §4.1 | this record |
| F7 | preserve exact approved artefacts; no silent same-version replacement | §4 rule; accepted bb.subtitle 1.1.0 re-verified; harness never uploads rebuilt packages; I2 rebuild and second plugin build marked not interchangeable | §4, CI harness |
| F8 | stale PR description | PR #82 description replaced (it still showed J-MODEL01 `8a112bc`/INT8 F2) with the current state and a pointer to this candidate | PR #82 |

## 6. Product boundaries (unchanged)
Rules available by default. The optional FP32 model stays unavailable in the shared product (product builds return
`E_UNAVAILABLE`; now also `E_ARG` first when admission is missing). Activation requires: physical device acceptance,
human Persian quality, licensing/redistribution (weights G11, static MSVC runtime), signing and production trust, and an
explicit owner activation decision. Subtitle Studio (PR #93) owns the install/disclosure UI per `FP32_INSTALL_HANDOFF.md`;
Media Workflow / Job Center (PR #101) owns job scheduling and concurrency UI. Neither is duplicated here.

## 7. Outstanding gates (explicit; NOT passed)
| Gate | State |
|---|---|
| Physical 8 GB validation (RD-A: 8 GB, four-core, iGPU; RD-B) | OPEN |
| Cold load on a physical consumer machine (CI L3 8.95 s is warm-ish CI disk) | OPEN |
| Peak commit (commit charge) | OPEN — CI measured working set / private bytes only |
| Measured concurrent full-application memory (UI + ASR + model) | OPEN — M4 is calculated |
| Installation peak (download + verify + extract) | OPEN — packager peak 1 652 MiB was the test-fixture signer, not a product figure |
| Uninstall (removal frees space, refused while in use) | OPEN |
| Offline operation after installation | OPEN |
| Persian human-quality acceptance (#58) | OPEN |
| Licensing / redistribution (G11 weights, static MSVC runtime) | OPEN (owner D3) |
| Production pins (one plugin build; runtime manifest), signing, production trust, activation | OPEN (owner D4/D6) |
| RS-1 / RS-3 (Subtitle durable archive; immutable-version labelling) | OPEN (carried from IJ-INT01) |

## 8. Promotion request (scoped; not executed)
Requested owner approval: fast-forward or no-ff merge of the exact candidate into `phase03/integration`, preconditions:
`phase03/integration` still at `ac7f57bf` (else re-run §2/§3 on the new head), candidate head = records commit whose
executable tree = `400f8436`, CI §3 green. Scope of the approval: engineering integration of the private Semantic
implementation with FP32 **unavailable** in product builds. Explicitly **not** included: activation, public
`semantic@1`, signing, redistribution, deployment, any weights or binaries, Subtitle/Studio/Media UI.
