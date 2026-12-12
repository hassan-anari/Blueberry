# PH09-PKG-I01 — D. Missing evidence and explicit owner decisions

Technical evidence (what this task verified) is kept separate from decisions only the owner or counsel can make.
None of the items below is decided by this task.

## D.1 Owner decisions (ordered by deadline)

| ID | Decision | Options / recommendation | Deadline (+03:30) | Tracking |
|---|---|---|---|---|
| D-GPU | Approve T-1 (Director GPU runtime 0.7.0 recovery source moves off the expiring run-id artifact) | Recommend: switch to the kit artifact 16514311812 **by id** now, then to a Director bundle (T-3) | **2026-12-26** (artifact expires 2027-01-09 20:25) | #79 / Director workflow owner |
| D-EV | Preserve FP32 measurement evidence 16437793813 (text, 27 965 B; the only real Windows FP32 inference record) | Recommend: include in the next preservation bundle or the archive; no weights involved | 2026-12-26 (expires 2027-01-09 22:05) | #105 |
| D-ARC | Choose the private durable store and its access list (C.4) | S1 private repo Release assets (no new service) recommended; S2 only if object storage already exists | before 2027-02-24 (otherwise renew per #97/#89) | #98, #89 RS-1 |
| D-DIR | Bring Director identities under the same durability regime (T-3 + tracking issue) | Recommend yes | 2027-02-25 | new issue (owner to approve opening) |
| D-FP32 | Accepted Semantic FP32 binaries are **unrecoverable** (A.3). Decide: (a) authorize a deterministic `/Brepro` rebuild of the static ORT and one plugin under **new** identities with fresh targeted acceptance (#105 D1/D2/D3), or (b) withdraw FP32 activation | No rebuild performed or substituted here | none (activation not scheduled) | #105 |
| D-SRC | How LGPL/GPL corresponding source is offered: ship with binaries vs. written offer (≥ 3 years) vs. same-place network access; who hosts it | Drafts in `packaging/distribution/notices/` | before any distribution | #80 / G11 |
| D-ASR-GPL | GPL boundary: non-GPL Core loading GPL `module.asr` via module ABI | counsel | before ASR distribution | G11 / PR #7 L-01 |
| D-CRT | **Static MSVC CRT** redistribution terms — applies to `bb_onnxruntime_mt.dll` (#105 C2) **and to `bb_asr.dll`** (MSVC 14.52, static CRT, no UCRT import; newly recorded), including GPL-3.0 System Library treatment for `bb_asr.dll` | counsel | before ASR/FP32 distribution | #105 C2, G11 |
| D-FRIBIDI | RS-5: FriBidi route for Subtitle | A (separate DLL), B (relinkable objects), C (replace); every compliant route is a **new version** — the accepted 1.1.0 bytes can only be archived (RS-1), not redistributed compliantly | before Subtitle distribution | #89 RS-5 |
| D-LIC | First-party licence (PH02-DEC-007); note `bb.director` 0.8.2 manifest already declares `MIT` and `bb.director.gpu.r3d` 0.7.0 `Zlib AND MIT` for packages containing first-party code, while Media/Subtitle declare `LicenseRef-Blueberry-pending` | confirm MIT for Director or plan a new Director version with the decided licence | before any distribution | PH02-DEC-007 |
| D-WEIGHTS | Model weights: Shenava v1.5/v1.6, tinyasr en-fa, ShenavaSanj-v1.0 — training-data rights, CC-BY-NC card history, YODAS CC BY attribution, "preferred form" for GPL weights | counsel; until then no weights in Git, artifacts or archives | before any model distribution | G11, #105 C1 |
| D-PAT | Codec patent review (H.264/HEVC/AAC decode, H.264 encoders via NVENC/AMF/QSV/MF) | counsel | before FFmpeg distribution | G-MEDIA §5 |
| D-SIGN | Production signing authority, key ceremony, trust roots; production re-issue creates **new** manifest identities for every package | — | release | #80 R-1, #105 E1 |

## D.2 Missing evidence (no redistribution right is claimed for these)

| ID | Missing | Affects | How to close |
|---|---|---|---|
| E-1 | Per-crate MIT/Apache-2.0 texts with copyright lines for the 20+ crates in `bb_asr.dll` (NOTICE names them only) | module.asr 1.1.0 | generate a licence bundle from `Cargo.lock` @ 3ed2ee57 (distribution-level supplement; the package cannot change) |
| E-2 | ONNX Runtime 1.32.0 ThirdPartyNotices for the static build's dependency set (deps.txt `55d7f2e1…`) | Semantic FP32 | capture at the D-FP32 re-issue |
| E-3 | Link-map confirmation of winpthreads in `bb_director.dll`, `bb3d_gpu_r3d.dll`, `bb_subtitle.dll` (string scan: present / present / inconclusive) | Director, GPU, Subtitle | link map from the producing configuration; notice supplement drafted |
| E-4 | raylib `src/external` libraries compiled into `bb3d_gpu_r3d.dll` | GPU 0.7.0 | list the compiled modules for raylib `c1ab645c` with the GPU build flags |
| E-5 | Model-card / tokenizer attribution texts (ShenavaSanj vocab/tokenizer, Shenava cards, Silero VAD MIT text) | model packages | capture with the pinned upstream revisions (text only) |
| E-6 | Corresponding source archives (not built; procedure in `CORRESPONDING_SOURCE.md`) | FFmpeg, FriBidi, module.asr | build inside the approved archive workflow (D-ARC, D-SRC) |
| E-7 | Complete SBOM per shipped package | all | DEPENDENCY_REGISTER release requirement |

## D.3 What this task did not do
No engine rebuild, package reissue or renewal, signing, publication, artifact transfer, activation, deployment,
baseline promotion, merge, or change to another agent's owned paths. No paid service created. No weights touched.
