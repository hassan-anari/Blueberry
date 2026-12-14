# PH09-PKG-I01 — D. Missing evidence and explicit owner decisions

## D.0 Binding owner decisions (PH09-PKG-I02, recorded 2026-12-12 12:42 +03:30)

The owner approved the following direction. It is binding for this workstream and supersedes the recommendations below where they differ.

1. Blueberry is currently developed for **personal engineering use**, not public commercial distribution.
2. No other repository is created.
3. The visibility and settings of `hassan-anari/Blueberry` stay unchanged. The repository is public.
4. **D-ARC settled:** GitHub **Draft Releases in `hassan-anari/Blueberry`** are the durable, access-restricted package store. See [RELEASE_STORE_AND_ACQUISITION.md](RELEASE_STORE_AND_ACQUISITION.md).
5. Every package keeps its independent version and immutable identity: one draft per `pkg/<package-id>/v<version>`.
6. Actions artifacts and caches are temporary build and validation mechanisms. They are not the permanent package source.
7. **D-GPU, D-EV and D-DIR are approved.** D-GPU is implemented by T-1 and the release source. D-EV is in artifact 16608995959 and draft `evidence/semantic-fp32-measurement/run48616018911`. D-DIR is met by the Director drafts, so no artifact renewal is needed for Director.
8. **D-FP32 is approved:** a deterministic `/Brepro` rebuild under **new** identities, run in a separate implementation workstream ([SEMANTIC_FP32_REBUILD_PLAN.md](SEMANTIC_FP32_REBUILD_PLAN.md)). Nothing was rebuilt here.
9. Commercial redistribution, licensing and codec review (D-SRC, D-ASR-GPL, D-CRT, D-FRIBIDI, D-LIC, D-PAT, E-2..E-7) are **deferred**. They stay recorded as obligations. They do not block personal engineering development.
10. No public release, production activation or production signing is authorized (D-SIGN stays open).
11. Model weights stay excluded from Git, public artifacts and release assets. The pinned upstream acquisition and local installation procedures stay the only route (D-WEIGHTS).

> **PH09-PKG-I02 update (2026-12-12):** D-GPU implemented (T-1), D-EV done (16608995959), D-DIR prepared (near-expiry part preserved, full renewal by 2027-02-25). E-1 closed, E-2 captured, E-4 and E-5 partial. D-FP32 now has a finite plan. See I02_RECOVERY_CLOSURE.md.

> **PH09-PKG-I03 (2026-12-12): the restricted-access boundary is closed.** Restricted package bytes are recovered only inside the consuming trusted job. No Actions artifact, cache or log holds them, and CI enforces this with the `restricted-boundary` job. Privileged (`contents: write`) jobs run only on owner `push` and `workflow_dispatch`, with no persisted credentials. Retained plaintext package artifacts are inventoried in [RESTRICTED_BOUNDARY.md](RESTRICTED_BOUNDARY.md) section 4.
> **Open owner decision D-CLEAN (new, not blocking):** whether to authorize deletion of the I02 leakage artifacts (16609918024, 16608567293 and the Director gate outputs of runs 48955623139 and 48957813238) and of the historical accepted source artifacts, now that recovery from the drafts is confirmed. Until then they are kept as evidence and expire on GitHub's schedule.
> **D-CLEAN: APPROVED 2026-12-12 (PH09-PKG-I04, restricted scope) and EXECUTED.** 52 artifacts deleted after the prerequisites passed, 6 of the 19 retained or blocked, 3 C-1 caches deleted, Semantic runtime 1.32.0-bb.1 adopted (draft 479430840; not D4, not activation). Remaining owner items: delete the 4 BLOCKED-CONSUMER Director artifacts after promotion; decide on 16429669848 (bb.director 0.7.0 and 0.7.0-gpueng.1 exist nowhere else; expires 2027-01-09 20:25); the 158 mixed artifacts; the ASR weight caches and the Semantic FP32 cache workflows. See [I04_CUSTODY_CLOSURE.md](I04_CUSTODY_CLOSURE.md).

> **D4 (Semantic FP32 engineering pin): PIN — owner decision recorded 2026-12-12 (PH06-SEM-INT06).** `runtime.semantic-ort` 1.32.0-bb.1 (manifest `da8b6079…`, TEST trust) with plugin `2b90e559…` and runtime `67beeb1e…` is the pinned engineering identity (`engines/semantic/src/bbsem_pins.h`); FP32 content pin `189cd1a5…` unchanged. Not activation, not production trust, no `semantic@1`. See [D4_PIN_DECISION.md](../../phase06/agents/J-MODEL/D4_PIN_DECISION.md).

> **O-1 (Semantic package identity correction): APPROVED 2026-12-12 (PH06-SEM-INT07); O-2 rejected.** The pinned services-route identity is `runtime.semantic-ort` 1.32.0-bb.2 (manifest `83129ba3…`, draft 479658993; same DLLs `2b90e559…` / `67beeb1e…`, TEST trust). 1.32.0-bb.1 is superseded and not installable through the package manager; it is kept unchanged. The package manager's runtime identity validation is unchanged. See [INT07_PACKAGE_CORRECTION.md](../../phase06/agents/J-MODEL/INT07_PACKAGE_CORRECTION.md).

> **D-TRUST-FINAL (final product trust and signing): DEFERRED TO FINAL/MAIN RELEASE — owner decision 2026-12-13, PR #31 comment 7662244779; recorded by BB-PRODUCT-INT06.** The final/main product must use real package signing and a production trust policy: the existing Package Manager, manifest/file/archive SHA-256 verification and Ed25519 signatures, project-owned offline private signing keys, only public trust roots shipped; no paid signing service for internal package signing; Windows Authenticode a separate release decision. Final-release preparation defines enforced signer scope (class and package identity as appropriate), validity, rotation/revocation, immutable successor identities and the migration of every required TEST-signed module without enabling TEST keys in production. The current verifier enforces class and validity only, **not package-id scope**. E1/E2 production signing/trust and D-SIGN are **deferred, not passed or waived**; production re-pin/issuance and E5 release stay open; E3/E4 production admission/activation stay separate decisions. This decision authorizes no release, main merge, public distribution, production activation or trust-root change.
> **INT06 engineering issuance under that decision:** `bb.subtitle` **1.2.0-eng.1** (FP32 engineering engine; existing `subtitle@1` + `semantic_model`), restricted draft `pkg/bb.subtitle/v1.2.0-eng.1` (release 480009153, run 49053551674), TEST key `test-bb-subtitle-ci`; zip `56192dd8…`, manifest `3d1353e9…`, signature `f08a525a…`, `bb_subtitle.dll` `5f52fb93…`. Not production, not activated. See [INT06_FINAL_INTEGRATION.md](../../product/bb-product-int06/INT06_FINAL_INTEGRATION.md).

Technical evidence (what this task verified) is kept separate from decisions only the owner or counsel can make.
Decisions marked APPROVED/SETTLED/DEFERRED were made by the owner (D.0). No other item is decided by this task.

## D.1 Owner decisions (ordered by deadline)

| ID | Decision | Options / recommendation | Deadline (+03:30) | Tracking |
|---|---|---|---|---|
| D-GPU | **APPROVED + DONE** (T-1 run 48955623139; release source primary) — Approve T-1 (Director GPU runtime 0.7.0 recovery source moves off the expiring run-id artifact) | Recommend: switch to the kit artifact 16514311812 **by id** now, then to a Director bundle (T-3) | **2026-12-26** (artifact expires 2027-01-09 20:25) | #79 / Director workflow owner |
| D-EV | **APPROVED + DONE** (16608995959; draft release 479335503) — Preserve FP32 measurement evidence 16437793813 (text, 27 965 B; the only real Windows FP32 inference record) | Recommend: include in the next preservation bundle or the archive; no weights involved | 2026-12-26 (expires 2027-01-09 22:05) | #105 |
| D-ARC | **SETTLED 2026-12-12: same-repository Draft Releases** (15 drafts, `releases.v1.json`). Was: choose the private durable store and its access list (C.4) | S1 private repo Release assets (no new service) recommended; S2 only if object storage already exists | before 2027-02-24 (otherwise renew per #97/#89) | #98, #89 RS-1 |
| D-DIR | **APPROVED + DONE** (Director 0.8.2, packs, GPU 0.7.0, 0.8.1 control, doubles and index in drafts) — Bring Director identities under the same durability regime (T-3 + tracking issue) | Recommend yes | 2027-02-25 | new issue (owner to approve opening) |
| D-FP32 | **APPROVED (b-option rejected): new-identity `/Brepro` rebuild, separate workstream** — Accepted Semantic FP32 binaries are **unrecoverable** (A.3). Decide: (a) authorize a deterministic `/Brepro` rebuild of the static ORT and one plugin under **new** identities with fresh targeted acceptance (#105 D1/D2/D3), or (b) withdraw FP32 activation | No rebuild performed or substituted here | none (activation not scheduled) | #105 |
| D-SRC | **DEFERRED** (not a blocker for personal engineering use) — How LGPL/GPL corresponding source is offered: ship with binaries vs. written offer (≥ 3 years) vs. same-place network access; who hosts it | Drafts in `packaging/distribution/notices/` | before any distribution | #80 / G11 |
| D-ASR-GPL | **DEFERRED** (not a blocker for personal engineering use) — GPL boundary: non-GPL Core loading GPL `module.asr` via module ABI | counsel | before ASR distribution | G11 / PR #7 L-01 |
| D-CRT | **DEFERRED** (not a blocker for personal engineering use) — **Static MSVC CRT** redistribution terms — applies to `bb_onnxruntime_mt.dll` (#105 C2) **and to `bb_asr.dll`** (MSVC 14.52, static CRT, no UCRT import; newly recorded), including GPL-3.0 System Library treatment for `bb_asr.dll` | counsel | before ASR/FP32 distribution | #105 C2, G11 |
| D-FRIBIDI | **DEFERRED** (not a blocker for personal engineering use) — RS-5: FriBidi route for Subtitle | A (separate DLL), B (relinkable objects), C (replace); every compliant route is a **new version** — the accepted 1.1.0 bytes can only be archived (RS-1), not redistributed compliantly | before Subtitle distribution | #89 RS-5 |
| D-LIC | **DEFERRED** (not a blocker for personal engineering use) — First-party licence (PH02-DEC-007); note `bb.director` 0.8.2 manifest already declares `MIT` and `bb.director.gpu.r3d` 0.7.0 `Zlib AND MIT` for packages containing first-party code, while Media/Subtitle declare `LicenseRef-Blueberry-pending` | confirm MIT for Director or plan a new Director version with the decided licence | before any distribution | PH02-DEC-007 |
| D-WEIGHTS | Model weights: Shenava v1.5/v1.6, tinyasr en-fa, ShenavaSanj-v1.0 — training-data rights, CC-BY-NC card history, YODAS CC BY attribution, "preferred form" for GPL weights | counsel; until then no weights in Git, artifacts or archives | before any model distribution | G11, #105 C1 |
| D-PAT | **DEFERRED** (not a blocker for personal engineering use) — Codec patent review (H.264/HEVC/AAC decode, H.264 encoders via NVENC/AMF/QSV/MF) | counsel | before FFmpeg distribution | G-MEDIA §5 |
| D-SIGN | Production signing authority, key ceremony, trust roots; production re-issue creates **new** manifest identities for every package | — | release | #80 R-1, #105 E1 |

## D.2 Missing evidence (no redistribution right is claimed for these)

| ID | Missing | Affects | How to close |
|---|---|---|---|
| E-1 | **CLOSED in I02** — Per-crate MIT/Apache-2.0 texts with copyright lines for the 20+ crates in `bb_asr.dll` (NOTICE names them only) | module.asr 1.1.0 | generate a licence bundle from `Cargo.lock` @ 3ed2ee57 (distribution-level supplement; the package cannot change) |
| E-2 | ONNX Runtime 1.32.0 ThirdPartyNotices for the static build's dependency set (deps.txt `55d7f2e1…`) | Semantic FP32 | capture at the D-FP32 re-issue |
| E-3 | Link-map confirmation of winpthreads in `bb_director.dll`, `bb3d_gpu_r3d.dll`, `bb_subtitle.dll` (string scan: present / present / inconclusive) | Director, GPU, Subtitle | link map from the producing configuration; notice supplement drafted |
| E-4 | raylib `src/external` libraries compiled into `bb3d_gpu_r3d.dll` | GPU 0.7.0 | list the compiled modules for raylib `c1ab645c` with the GPU build flags |
| E-5 | Model-card / tokenizer attribution texts (ShenavaSanj vocab/tokenizer, Shenava cards, Silero VAD MIT text) | model packages | capture with the pinned upstream revisions (text only) |
| E-6 | Corresponding source archives (not built; procedure in `CORRESPONDING_SOURCE.md`) | FFmpeg, FriBidi, module.asr | build inside the approved archive workflow (D-ARC, D-SRC) |
| E-7 | Complete SBOM per shipped package | all | DEPENDENCY_REGISTER release requirement |

## D.3 What this task did not do
No engine rebuild, package reissue or renewal, signing, publication, artifact transfer, activation, deployment,
baseline promotion, merge, or change to another agent's owned paths. No paid service created. No weights touched.
