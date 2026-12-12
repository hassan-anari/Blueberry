# PH09-PKG-I04 — Final restricted package custody closure

Status: **READY-FOR-FINAL-RESTRICTED-PACKAGE-PROMOTION** (2026-12-12, +03:30). Draft PR #130, branch
`phase09/package-distribution-readiness`, baseline `phase03/integration` @ `3e6a2517` (the baseline has since moved to
`bbbab5af` through the UX promotion; it touches no PH09 path and was not merged here).

| | SHA |
|---|---|
| Executable / workflow checkpoint | `de05a8835ed92214634b9fb0079498ff406ca4a4` (first I04 checkpoint `95e69400`) |
| Records head | the commit that adds this file (see PR #130 body) |
| I03 inputs reused | executable `a5a566d1`, records `ffd682fb`, runs 48967828394 and 48966260350 |

## 1. Owner decision D-CLEAN: prerequisites (all PASS before any deletion)

| Prerequisite | Result |
|---|---|
| Every accepted identity durably recoverable from Draft Releases | `release_store.py verify-all`: **17 drafts / 88 assets** re-downloaded, plain drafts, digests match (16/83 of I02 plus the adopted Semantic runtime). |
| Archive, manifest, signature, file digests | Every file of every deleted artifact was hashed (nested zips included) before deletion: `evidence/I04_DELETED_ARTIFACT_MANIFESTS.json`. Every restricted file equals a Draft Release asset (named per file). Signatures: I02/I03 drills (Media `check_issued` 4/0, Director gates) unchanged; Semantic TEST signature verified here and in CI. |
| Unique evidence, provenance, source runs | Per-file manifests with run ids, zip digests and names are committed. Non-package members of the 10 I02 gate outputs are this branch's own engineering builds and TEST identities (digests recorded). The 3 inner originals are **byte-identical** (whole zip and every member) inside bundle 16438076294, which is retained. The Director bundle 16608567293's GPU member is byte-identical to 16429669848, which is retained. |
| Consumer fallbacks | Workflows on 12 branches scanned (412 files) for every candidate artifact id and run id. Results drive §2 BLOCKED rows. |
| Replace dependencies with the release source | Director workflow: artifact fallbacks removed (`CANON_RUN_ID` download, T-1 kit-by-id, bundle doubles); the Draft Release is the only source, in both modes. `ph09-pkg-preserve.yml` `director-preserve` job removed (its bundle is deleted). |
| Never delete the only copy | Enforced: no artifact holding content absent from every Draft Release and every retained artifact was deleted. |

## 2. Dispositions

**Before:** 19 confirmed + 198 more found by the bounded inventory (373 Director, Media, ASR, Subtitle, MA-06 and
Product kit artifacts scanned) = 217 live artifacts holding restricted bytes; 3 C-1 caches holding restricted bytes or
FP32 weights.
**After:** 52 deleted (250 969 159 B), 165 retained (every one listed with its reason in
`packaging/distribution/artifact_custody.v1.json`), 0 restricted caches.

### The 19 of RESTRICTED_BOUNDARY.md §4

| Artifact | Disposition |
|---|---|
| 16609918024, 16608567293, 16608254165, 16608209334, 16608333959, 16609174321, 16610536104, 16610705708, 16610456603, 16610960984 (I02 leakage) | **DELETED** (204; now 404) |
| 16423014801, 16431669912, 16425675775 (Media/ASR originals) | **DELETED**; byte-identical inner copies stay in bundle 16438076294; consumers read only the bundle |
| 16514246940 (packages 0.8.2), 16514311812 (kit), 16456518930 (packages 0.8.1) | **BLOCKED-CONSUMER**: contents are fully in Draft Releases, but `phase05-director-studio.yml` on the baseline and on phase05/*, ph06-ms-int02 and product branches, plus `product-i01-integrated.yml`, still download runs 48769611455 / 48646656304 by run id. Delete after PR #130 is promoted and those branches take the release-only workflow. |
| 16429669848 (director-gpu-packages) | **RETAINED-IRREPLACEABLE**: also holds bb.director 0.7.0 (cpu) and 0.7.0-gpueng.1, in no Draft Release. **Expires 2027-01-09 20:25 +0330** — owner: preserve those identities or let them lapse. |
| 16438076294 (Media/ASR bundle) | **RETAINED-IRREPLACEABLE + CONSUMER**: DUR-5 source for phase06-ma-i01, phase06-media-asr-adoption and product-i01-integrated; holds drivers and older test identities in no Draft Release. |
| 16431312166 (Subtitle preservation) | **RETAINED-IRREPLACEABLE + CONSUMER**: RS-1 source for phase06-subtitle-studio, MA-06 and product-i01-integrated; holds 690+ QA files in no Draft Release. |

### Bounded inventory (198 additional)

- **DELETED 39**: 19 `director-combined-kit`, 11 `director-combined-packages-0.8.2`, 8 `director-combined-packages-0.8.1`
  and 1 `director-combined-engineering-win64` (16478982002, packages + index only). Every file is a Draft Release asset or
  index metadata, and no workflow on any of 12 scanned branches reads the artifact or its run (doc citations are kept as
  records; per-file digests are in the manifests evidence).
- **BLOCKED 1**: 16456417253 (kit of run 48646656304 = `HIST_081_RUN_ID`).
- **AMBIGUOUS-RETAINED 158**: restricted bytes mixed with non-release content (engineering builds, TEST identities,
  other versions, evidence): ma06-studio-kit 31, phase06-subtitle-studio-kit-1 25, director-combined-testkit 22,
  director-combined-engineering-win64 19, blueberry-subtitle-studio-eng-win64-* 18, ph06-gh02-media-packages-win64 18,
  product-i02-live-kits-1 8, ph06-gh02-asr-package-win64 6, director-gpu-engineering-kit-win64 4,
  director-gpu-packages 3, and one each of director-combined-packages-0.8.0, director-combined-kit,
  ph06-issued-engineering-bundle-gh-int01 and director-gpu-evidence-build. No `blueberry-product-i01-integrated-eng`
  artifact holds restricted bytes. Not deleted (I04 rule); each needs its workstream to confirm the non-package content
  is disposable.

### Caches (C-1)

| Cache | Key | Disposition |
|---|---|---|
| 12012081031 | sem-fp32-rec-bin-a-48957649165-1 (runtime + plugin, leg a) | **DELETED** 204, absent from the cache list |
| 12011506507 | sem-fp32-rec-bin-b-48957649165-1 (leg b) | **DELETED** 204, absent |
| 12010710666 | sem-fp32-rec-model-48957649165-1 (FP32 weights, 599 789 277 B) | **DELETED** 204, absent |

No run of the Semantic recovery workflows was queued or in progress. None had expired. Cache count 76 → 73; no
`sem-fp32*` key remains. Remaining caches: toolchain/dependency (allowlisted) plus FLEURS fixtures and ASR upstream
weights (`asr-models-*`, 6 entries, G11 class) — **reported**, not authorized for deletion here.

## 3. Semantic C-1 adoption

- Authoritative identities read from PR #131 (`RECOVERY_IDENTITY.json` asset 869709157, digest `d7014cc3…46dd`, and
  `RECOVERY_FP32_I04_RESULTS.md` @ `598e9679`), re-hashed from the downloaded bytes:
  runtime `67beeb1e504c8b2ea42d5cefd60ef01d0bc3080dd9e6fac72f39e4f653d1b11e`,
  plugin **`2b90e559ed365f4208394a9d24496bcfd35d42bc9ec6ad039713fb0be6fe1b00`**,
  archive `0e40d40bb3bbae7ee06e906ba515cbee41b3b2c8d2d57985c3683efe1fe111f7`,
  manifest `da8b607938b32e507bf552e9ba5989c630043a5d1afdea0d294123d2440e267e`,
  signature `0559c35ef6f18cb10a5e5bf862c1ad24fafffd6acc9d81c9c663a89b714d43a6`.
- **The plugin digest in the I04 brief (`…ed365e42…`) differs from the authoritative value (`…ed365f42…`) in one
  character.** The adoption tool was run with the brief's value as a negative control and refused it
  (`FAIL adopt: member:bin/bbss_ort.dll differs`).
- `release_store.py adopt` transferred the archive, manifest and signature byte-for-byte by asset id from draft
  479392646 into **`pkg/runtime.semantic-ort/v1.32.0-bb.1` (draft release 479430840)**, with SHA256SUMS and PROVENANCE
  (source asset ids, acceptance record, member digests). Zip members equal the manifest file list; TEST signature valid
  under `test-j-semantic-runtime` (`7b9eb51f…a5c2`); a tampered manifest is refused. Draft 479392646 is untouched.
- `package-inventory.v1.json` gains `runtime.semantic-ort` 1.32.0-bb.1 (VERIFIED-RECOVERABLE). The historical
  1.32.0 (`5ce3f3fa`/`e9cb84df`/`84a0486d`) stays UNAVAILABLE; Historical QA4 FAIL, the content pin `189cd1a5…f3e6c2`
  and the measurement evidence draft are unchanged. No weights are in any release, artifact or cache.
- This is inventory adoption only: **not D4 pinning, not activation**, not production signing.

## 4. Recurrence prevention

`check_restricted_boundary.py` (gate job `restricted-boundary` in the Director workflow, `custody-audit` and the
workflow check in `ph09-pkg-release-access.yml`):

- **artifacts**: restricted digests now include every package archive/manifest/signature in the canonical store,
  binary members of inventoried packages (the Semantic DLLs) and the FP32 model pin; any `.onnx/.ort/.safetensors/.pt/
  .pth/.gguf/.ckpt` member fails.
- **workflows** (all files): cache paths outside the toolchain allowlist fail unless registered as a legacy use;
  cache or upload paths naming restricted staging dirs (`relpkg`, `rtsrc`, `dist/canon`, `dist/kit`, `issued/`, model
  paths) fail; existing privileged-job rules unchanged. Negative controls: the I03 Director workflow fails (produced
  canon upload) and PR #131's recovery workflow fails (persisted credentials, `model-cache`, `rec-out` caches).
- **audit** (repository-wide, read-only token): ledger-deleted artifacts must be 404; every artifact created after the
  ledger cutoff is downloaded and scanned; every cache key must be allowlisted or reported, and FP32/semantic weight or
  built-runtime keys (`sem-fp32*`, `sem-model-f2*`, `av-sem-onnx*`, `sem-onnx*`, `ort-static-*`, `ffmpeg-min-*`) fail
  outright; ledger-deleted caches must be absent.
- **Newly produced packages**: the Director produce mode no longer uploads its candidate; it records digests and fails
  closed (owner stages new identities into a Draft Release, then reuse mode consumes them).
- Legacy cache uses (24, other workstreams) are registered in `artifact_custody.v1.json` and reported. The 11
  Semantic FP32/ORT ones are **blockers**: those workflows must not be re-run as written.

## 5. Consumer references (after I04)

| Consumer | Package source |
|---|---|
| Director gate (engine, studio, baseline) — this branch | Draft Releases only (`stage_from_release.py`), token on that step only, `_trusted` checkout, persist-credentials false |
| ph09-pkg-release-access drills | Draft Releases only (Media, Director, FP32 evidence, **Semantic runtime**) |
| ph09-pkg-preserve | Media bundle drill (retained 16438076294); FP32 text evidence; Director job removed |
| Media / MA-06 / Subtitle (`phase06-ma-i01`, `phase06-media-asr-adoption`, `phase06-subtitle-studio`) | unchanged: retained bundle 16438076294 and preservation 16431312166 (both RETAINED). Not edited (other workstreams). |
| Unified engineering installer (`product-i01-integrated.yml`, bb-product-i01 branch) | Director by run id 48769611455 (BLOCKED-CONSUMER artifacts), Subtitle 16431312166, Media/ASR bundle. Must move to the release-only path before 16514246940/16514311812 are deleted. |

## 6. Verification

Targeted runs only. I03 acceptance (run 48967828394) is reused for the unchanged engine, Studio and package code.

| Run | Scope | Result |
|---|---|---|
| 48973924089 | phase05-director-studio @ `de05a883` (dispatch) | **success, 6/6**: Draft Release the only source (engine `canon,rt`; Studio `packs,canon,rt,kit,hist081`; baseline `canon,hist081`), dir_tests 208/0, test_packaging 20/0, ds_lifecycle 42/0 and 4/0, GATE PASS x3, Linux sanitizers success, restricted-boundary 1858 files / 0 hits, workflow check PASS |
| 48973941499 | ph09-pkg-release-access @ harness of `de05a883` | **success, 4/4**: 17/17 drafts hidden (anonymous, read-only) and visible (push); VERIFY-ALL 17/88; Media, Director, FP32 evidence and **Semantic** drills PASS (Semantic TEST signature valid, tamper REFUSED, no weights); custody-audit PASS (52 deleted = 404, 35 post-cutoff artifacts clean, C-1 caches absent) |
| 48973941567 | ph09-pkg-preserve @ same harness | success |
| local | `release_store.py adopt` negative control with the brief's plugin digest | refused |
| local | boundary negative controls: Semantic DLL and `.onnx` in an artifact dir; I03 Director workflow (produced canon upload); PR #131 recovery workflow | all FAIL as designed |

## 7. Remaining genuine blockers (owner)

1. Delete 16514246940, 16514311812, 16456518930, 16456417253 after PR #130 promotion and adoption of the release-only
   Director path by the Director/MS-INT02/Product branches.
2. 16429669848 expires 2027-01-09 20:25 +0330 with two identities held nowhere else (bb.director 0.7.0, 0.7.0-gpueng.1).
3. 158 ambiguous mixed artifacts: workstream-by-workstream confirmation needed before deletion.
4. Legacy caches: 6 `asr-models-*` entries hold upstream ASR weights (G11 class) on public-repo caches; 11 Semantic
   FP32/ORT cache uses in workflows are blockers for any re-run; PR #131's recovery workflow fails the boundary check and
   must be retired or changed before it merges.
