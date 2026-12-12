# PH09-PKG-I02 — Immutable package recovery closure

Continues PH09-PKG-I01 on Draft PR #130. The I01 inventory stays as it is and is not repeated here. Times are +03:30.
Forward-integrated promoted baseline: `phase03/integration` @ `3e6a251760f2e2cc28b5b74516d53533f934c375` (PR #125
merged), merge commit `db5331f6`. PR #124 / #125 branches were not touched.

No package was rebuilt, reissued, re-signed or substituted. The new artifacts are byte-identical preservation copies
(zip inside zip) and evidence. Nothing was transferred outside the repository's Actions storage, and no weights were uploaded.

## A — T-1: GPU runtime 0.7.0 recovered by artifact id (DONE, gate run: see HANDOFF)
- `.github/workflows/phase05-director-studio.yml`: the `run-id: ${{ env.RT_RUN_ID }}` download is gone. The gate now:
  1. downloads kit **16514311812** by artifact id (`tools/release/fetch_artifact_by_id.py`), checks the outer digest `e2229682…e614` and each `RT_SUMS` member, and extracts only the three 0.7.0 files;
  2. recovers the 0.7.1-test.1 refusal identity and the fake doubles (`FAKE_SUMS`) from the Director preservation bundle (B/T-3) by digest;
  3. requires the kit 0.7.0 bytes to equal the historical 0.7.0 bytes, then runs the unchanged `RT_SUMS` / `FAKE_SUMS` check.
- `RT_SUMS`, `FAKE_SUMS`, `12d4c0a4…` and every other digest are unchanged. `RT_RUN_ID` stays as historical evidence and is no longer downloaded.
- Local proof on 2026-12-12: kit by id, then `RT_SUMS` 3/3 OK; doubles from the bundle, then `FAKE_SUMS` 2/2 OK; kit = historical for all three files.

## B — T-2: Media recovery pins completed (DONE)
- The promoted baseline (PR #125) had already added inner `16423014801` (`2e0fda64609bdfb7e38c71b908bf041d99aeb2dc94e24368a4c62a9ed55ef46b`). PH09-PKG-I02 adds `16431669912` (`3e66e8ccab6ce41c87242c5501dd6b1bdd5cc5867ad27b91c9ab34fc5ca9aa2b`), full digest = the bundle's `EXPECTED.txt` line = the artifact's API digest. No other line changed.
- Drill (run 48954964663 `media-recovery-drill`, and repeated on every harness run): `recover_from_bundle.py` recovers 16423014801 + 16431669912 + 16425675775. `check_issued.py`: 4 packages, 0 refused. 5/5 issued copies match pins.json. A tampered bundle and a wrong 16431669912 pin are both REFUSED. Verifier self-test PASS.

## C — D-EV: FP32 measurement evidence preserved (DONE)
| | Value |
|---|---|
| Original | 16437793813 `semantic-model-fp32`, run 48616018911, `a18d7f4c19fc1491d46ac3807051b582570107984e2d9b84d2646aca8c794a12`, expires 2027-01-09 22:05 |
| Contents verified | 24 files, all text/JSON; inner `SHA256SUMS.txt` 23/23 (Windows paths normalized); no binaries or weights |
| **Preserved** | **16608995959** `ph09-engineering-evidence-semantic-fp32-run48616018911`, `b2a4869faa207381f5a765a99561974b26a688186049211c101cc01fe8354b65`, 29 001 B, expires **2027-03-12 12:26**, run 48954964663 |
| Pin / recovery | `packaging/distribution/recovery/semantic-fp32-evidence.json`; `fetch_artifact_by_id.py --id 16608995959 --sha256 b2a4… --require semantic-model-fp32.artifact-16437793813.zip=a18d…` (drill green in the same run) |
| Renewal | by 2027-02-26, or archive (#98) |

## D — T-3: Director durable recovery (PREPARED; near-expiry part DONE)
- `packaging/distribution/recovery/director/preserve_director.py`: downloads by id, checks the zip digest and every accepted file (CANON / PACKS / RT / FAKE / HIST_081 sums), refuses weight-like files, and stages the zips unchanged. **It preserves only sources inside the renewal window** (default 30 days; `all=true` for the full renewal).
- `.github/workflows/ph09-pkg-preserve.yml`: preservation runs only on dispatch (`preserve_director` / `preserve_fp32`). Push runs are drill-only.
- Inventory of sources: 16514246940 (0.8.2 + packs), 16514311812 (kit, incl. GPU 0.7.0), 16429669848 (GPU + doubles), 16456518930 (0.8.1 control).
- First preservation (run 48954964663): only **16429669848** (28.3 days left) was preserved. 16514246940, 16514311812 and 16456518930 (~89 days left) were deliberately skipped.
  - **Bundle 16608567293** `ph09-director-preservation-bundle`, `31248ed2f3a1f290bb5414424704fb907a2c4e9ce752a39ee348173d65102934`, 13 797 793 B, expires **2027-03-12 12:26**.
  - Pin: `packaging/distribution/recovery/director/bundle.json`, recovered with the existing `integrations/media_asr/recovery/recover_from_bundle.py --pin …`.
- Recovery drill: verified locally 2026-12-12 (outer, inner, 11 accepted members). In run 48954964663 the `director-preserve` job's drill step **failed**: it ran before the new bundle pin was committed, so the run concluded `failure` after both preservation uploads succeeded. Run 48955632018, after the pin update, reported DIRECTOR RECOVERY DRILL PASS (tampered copy REFUSED).
- **Full renewal due by 2027-02-25** (`preserve_director=true, all=true`, then replace the pin in one change). Afterwards the gate's `CANON_RUN_ID` / `HIST_081_RUN_ID` run-id downloads can move to the bundle (same change).

## E — Semantic FP32 and distribution preparation
- Re-issue plan (not executed): [SEMANTIC_FP32_REBUILD_PLAN.md](SEMANTIC_FP32_REBUILD_PLAN.md). It covers new identities, `/Brepro`, A/B determinism, and upload plus preservation plus measurement of the same bytes in one run.
- Notice texts captured without changing accepted bytes ([notices/README.md](../../../../packaging/distribution/notices/README.md)):
  - **E-1 closed:** 19/19 crate licence files for `bb_asr.dll`, each `.crate` digest equal to Cargo.lock, plus the Rust std texts.
  - **E-2 captured:** ORT LICENSE and ThirdPartyNotices at `fab30a46`, for the new payload.
  - **E-4 partial:** GLFW, uthash and tinycthread texts plus the candidate raylib external set. The compiled subset is unconfirmed.
  - **E-5 partial:** ShenavaSanj LICENSE.
- Still open: E-3 (link map), E-6 (source archives, wait on D-ARC/D-SRC), E-7 (SBOM). No redistribution right is claimed.

## F — Same-repository Draft Release store (owner decisions of 2026-12-12)
The owner's binding decisions (OWNER_DECISIONS.md D.0) settled D-ARC as Draft Releases in this repository. They also approved D-GPU, D-EV, D-DIR and D-FP32 (rebuild in a separate workstream). The implementation is in [RELEASE_STORE_AND_ACQUISITION.md](RELEASE_STORE_AND_ACQUISITION.md):
- 12 package drafts (`pkg/<id>/v<version>`), 2 fixture drafts, 1 evidence draft and 1 access probe: 83 assets in total, each verified before upload and after authenticated re-download. The idempotent rerun made 0 uploads, and a mismatched asset is refused.
- Access control was verified before any package upload. Anonymous and read-only callers cannot list, read or download a draft. Push access is required.
- The Director gate now takes the release source as primary, with T-1 kit-by-ID and `CANON_RUN_ID` as fallback. The Media, Director and FP32 drills recover from the drafts only.

## G — Verification summary
See HANDOFF.md for run ids and outcomes.
