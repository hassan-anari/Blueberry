# PH09-PKG-I02/I03 — Same-repository Draft Release package store and private acquisition

Status: **implemented and verified 2026-12-12** (decision D-ARC, [OWNER_DECISIONS.md](OWNER_DECISIONS.md) D.0). These are engineering drafts only. None is published, marked latest or marked pre-release, and none carries model weights.

## 1. Store
- One **draft** release per immutable package identity, tag `pkg/<package-id>/v<version>`. A draft creates **no git tag**: `GET /git/refs/tags/pkg` returns 404, and the tag is created only on publish, which is never done. Non-package drafts carry clear prefixes: `fixture/…` holds test doubles and the combined index, and `evidence/…` holds the FP32 measurement. `probe/ph09-pkg-i02-access/r1` is a harmless text asset that proved access control before any package was uploaded.
- Assets per package: the exact accepted archive, the original manifest and `.sig`, `PROVENANCE.json` and `SHA256SUMS.txt`. `PROVENANCE.json` holds the source SHA, producing run, source artifact, compatibility and dependencies from the manifest, download and installed bytes, trust and licence status. `SHA256SUMS.txt` covers every asset. Both generated files are deterministic, so a rerun reproduces identical bytes.
- Record: [`packaging/distribution/releases.v1.json`](../../../../packaging/distribution/releases.v1.json) gives the release ID, asset ID, sha256 and bytes of every asset. The same data is mirrored per package in `package-inventory.v1.json` → `release_store`.
- Tool: [`packaging/distribution/release_store.py`](../../../../packaging/distribution/release_store.py) with the `upload`, `adopt` (I04: byte-for-byte transfer of an accepted package from another restricted draft, checked against the acceptance record), `recover`, `verify-all` and `access-check` commands. **I04:** the store is the only package source for the Director gate (artifact fallbacks removed), and a newly produced package is never handed between jobs as an artifact; the owner stages it into a draft first. See [I04_CUSTODY_CLOSURE.md](I04_CUSTODY_CLOSURE.md).

| Draft (tag) | Release ID | Archive asset | Archive sha256 | Source / producing run |
|---|---|---|---|---|
| `pkg/bb.assets.interior/v1.0.1` | 479332595 | `bb.assets.interior-1.0.1.zip` asset 869409660 | `37ef1d9c0dfdf04ff25a0de96f523f3b9dba14e864dc00550f2cc40a7473f12c` | `0f17e0b3abd5` / run 48769611455 |
| `pkg/bb.director.gpu.r3d/v0.7.0` | 479332800 | `bb.director.gpu.r3d-0.7.0.zip` asset 869410596 | `12d4c0a49ff901261af81dd147184a7d7acba899aedb1c57682bf24b51a6e10b` | `47d910e80710` / run 48598081727 |
| `pkg/bb.director/v0.8.1` | 479332990 | `bb.director-0.8.1.zip` asset 869411359 | `0554be4d5e70803d5c246f1a5ecf12be47fd984870c9161649a89c7772ce2d28` | `1aedea2cfe1d` / run 48646656304 |
| `pkg/bb.director/v0.8.2` | 479332195 | `bb.director-0.8.2.zip` asset 869407856 | `e2aec9903598e11a9b5a60f22cd11fb32e9c0b4bf63c73b4d54184d4fc4a9485` | `66431dfd444a` / run 48769611455 |
| `pkg/bb.materials.core/v1.0.1` | 479332383 | `bb.materials.core-1.0.1.zip` asset 869408725 | `8f97d808b2f63b9c68c9900f95ec55cd9fa855cc238b8889badfa7a9a5543e4f` | `0f17e0b3abd5` / run 48769611455 |
| `pkg/bb.subtitle/v1.1.0` | 479334467 | `bb.subtitle-1.1.0.zip` asset 869418919 | `ac5dd6362a06e67d1817166875076365976fe56e05cfaaf6e01e03bb2fe710c9` | `5a83c716fcfb` / run 48585974197 |
| `pkg/bb.tpl.core/v1.0.0` | 479334847 | `bb.tpl.core-1.0.0.zip` asset 869420646 | `e34e7d08c07fb177e8ade83a1ed1ca55b8c1879d64eb1016a4407e39c3995fc4` | `9e4c1d3f8f01` / run 48585974197 |
| `pkg/runtime.semantic-ort/v1.32.0-bb.1` (I04) | 479430840 | `runtime.semantic-ort-1.32.0-bb.1.zip` asset 869906695 | `0e40d40bb3bbae7ee06e906ba515cbee41b3b2c8d2d57985c3683efe1fe111f7` | adopted byte-for-byte from draft 479392646 (PR #131, run 48957649165); TEST-signed, not pinned (D4), not activated; SUPERSEDED by 1.32.0-bb.2 (not PM-installable) |
| `pkg/runtime.semantic-ort/v1.32.0-bb.2` (INT07) | 479658993 | `runtime.semantic-ort-1.32.0-bb.2.zip` asset 870983271 | `9efc7578fdd4d26838fda2fe84531b51fecca209e360a16e63b7047af3715a73` | issued by `82693450` / run 49001315860 from the bb.1 DLLs (byte-identical; corrected identity, O-1); D4-pinned services-route identity |
| `evidence/semantic-fp32-measurement/run48616018911` | 479335503 | 3 assets (see record) | — | non-package (evidence) |
| `fixture/bb.director.gpu.r3d-test-doubles/r1` | 479335015 | 15 assets (see record) | — | non-package (fixture) |
| `fixture/director-combined-index/v0.8.2` | 479335728 | 4 assets (see record) | — | non-package (fixture) |
| `pkg/font.base/v1.0.0` | 479334674 | `font.base-1.0.0.zip` asset 869419761 | `6a8db242ca1a9163263ace6a044e36a44bef5c949b41e825391012696b2faa61` | `9e4c1d3f8f01` / run 48585974197 |
| `pkg/module.asr/v1.1.0` | 479334286 | `module.asr-1.1.0.zip` asset 869417954 | `a06bbf07dedc8f18f552d22edfd145a6b94d4f546e88efbee9d236129f5e21af` | `3ed2ee578afb` / run 48585386164 |
| `pkg/module.media/v1.1.1` | 479333955 | `module.media-1.1.1.zip` asset 869416076 | `3da78ea4d0b25781c249e17da4a8cb03fd9a2bca0fe835fb807753dfff3c5ff4` | `3ed2ee578afb` / run 48585386164 |
| `pkg/runtime.ffmpeg-min/v8.1.4-bb.3` | 479334109 | `runtime.ffmpeg-min-8.1.4-bb.3.zip` asset 869416970 | `0dd81119bffc828a67d2ce695e1b5c9bb8ba08bd7347b5dbdf8c1b5477bc8eb1` | `63c67513b022` / run 48328783730 |
| `pkg/runtime.ffmpeg-min/v8.1.4-bb.4` | 479333186 | `runtime.ffmpeg-min-8.1.4-bb.4.zip` asset 869415203 | `6921126d7b7661fc7f3e318ce9a6fd3ff2e453e59c6bd03303cd5e8316893b50` | `cc34052a5c1b` / run 48573437112 |

## 2. Transfer rules (as executed)
1. Bytes were taken from the verified local copies of the accepted artifacts (inventory `locations`). Each file was checked against the inventory's full digest **before** upload. The outer artifact digest was checked too. Nothing was rebuilt, re-signed or re-zipped.
2. After each upload, the asset was **re-downloaded through the authenticated API** and compared byte-for-byte.
3. **Idempotent:** a rerun creates nothing. Every existing asset is re-downloaded and compared: 82 present, 0 uploaded (`evidence/RELEASE_UPLOAD_IDEMPOTENT_RERUN_2026-12-12.txt`).
4. **Never overwritten:** an existing asset whose bytes differ fails the run and is never replaced. This was proven against the probe draft (`evidence/RELEASE_MISMATCH_REFUSAL_2026-12-12.txt`). An unexpected extra asset also fails the run. An interrupted upload (state `starter`, no accepted bytes behind it) is the only thing ever deleted. The record refuses to rewrite a recorded release or asset ID.
5. Signed download URLs (302 `Location`) are followed in-process and never printed. CI logs show only HTTP status codes and digests.

## 3. Access control (verified from GitHub-hosted runners)
| Caller | Release / asset metadata / asset download / listing | Result |
|---|---|---|
| Anonymous (no token) | 404 / 404 / 404 / not listed | hidden |
| Read-only token (`GITHUB_TOKEN`, `contents: read`, no push) | 403 / 403 / 403 / not listed | hidden |
| Token with push access (`contents: write`) | 200 / 200 / 200 + digest match / listed | visible |
| Anonymous, `github.com/.../releases/download/untagged-…/<asset>` and the release page | 404 | hidden |

Probe run (before any package upload): run 48956691238 (anonymous 404 and push 200 as expected; read-only answered 403, so the check was widened to count 401/403/404 as denied). Full store (all drafts): run 48959767206 (`ph09-pkg-release-access`, harness @ `cdb42dbd` = PR tree `9077f6f0`). It found 16 drafts hidden from anonymous and read-only callers and visible with push access. The earlier full run 48957813556 also passed, but 3 of its anonymous probes were answered 403 by the unauthenticated rate limit. Since then, rate-limited answers are counted as inconclusive (FAIL), never as denied, and anonymous mode uses 2 requests per draft.

**Permission requirement (verified, not assumed):** GitHub serves draft releases and their assets **only to callers with push (write) access** to the repository. A read-only token, whether fine-grained `Contents: read` or `GITHUB_TOKEN` with `contents: read`, gets 403. So there is **no read-only acquisition path** for unpublished drafts.

## 4. Private acquisition interface (personal engineering use)
Acquisition is a two-step process. It reuses the Package Manager's existing offline import, integrity verification and installation path unchanged.

1. **Owner-side authenticated download (outside the application):**
   `GH_TOKEN=$(gh auth token) python3 packaging/distribution/release_store.py recover --package <id>@<version> --dest <folder> --files-only`
   - This fetches by **release asset ID** from `releases.v1.json` and verifies each file against both the release record and the inventory digest. It refuses on any mismatch before writing.
   - It writes exactly `<id>-<version>.manifest.json`, `<id>-<version>.manifest.json.sig` and the archive. That is the layout `bbf_pkg_import` expects.
   - The code path performs **GET requests only**. Upload (`upload`) is a separate command, run only by the owner.
2. **Local import in Blueberry:** `bbf_pkg_import(pm, "<folder>", "<id>", "<version>", …)` (`src/packages/pkg_ops.c` `pkg_u_import`). This is the existing offline import. It requires a local path and refuses an unsigned package. It verifies the signed manifest against the trust store, then `pkg_install_verified` checks the archive digest, dependency closure and installation. Engineering packages carry **test** signatures, so they need the engineering test trust (as `bb_ds_install_engineering` does today). That trust is not production trust.

**Director engineering kit (I03):** `GH_TOKEN=$(gh auth token) python3 packaging/distribution/recovery/director/stage_from_release.py --root <tmp> --parts canon,rt,kit`. Copy `<tmp>/kit/*` into `engineering/director` next to `blueberry.exe`, then use **Install engineering packages**. The engineering build artifact no longer contains packages; it contains `ACQUIRE_PACKAGES.txt`.

**Credential rules:** the desktop application embeds **no** repository credential and **no** write-capable PAT. It never calls the GitHub API for drafts. Because drafts require push access, the acquisition token is the owner's own CLI credential (`gh auth token`, or a fine-grained PAT limited to this repository with `Contents: read and write`). It is held in the owner's credential store and used only for step 1. Upload authorisation (the owner running `upload`, or a CI job with `contents: write`) is a separate step from application acquisition. The application only ever sees a local folder.

**For later product integration:** if a non-owner device ever needs acquisition, the drafts cannot serve it without a write credential. A product feed would then need a separately approved channel (published releases or another store). That needs the deferred licensing review (D.0 item 9) and production signing (D-SIGN). Nothing here authorizes that.

## 5. Recovery from the release source (no Actions artifact)
- Director gate `phase05-director-studio.yml` (**corrected by PH09-PKG-I03**, see [RESTRICTED_BOUNDARY.md](RESTRICTED_BOUNDARY.md)):
  - Each consuming Windows job recovers the restricted bytes itself, directly from the drafts, with `stage_from_release.py`. That runs from a trusted checkout of the workflow commit, and the token goes to that step only.
  - **No** Actions artifact carries restricted package bytes. The I02 hand-off artifact `director-release-recovered-packages`, the kit artifact and the runtime and doubles inside the testkit are gone.
  - The new `restricted-boundary` job scans every artifact of the run.
  - The kit-by-ID path (T-1) and the `CANON_RUN_ID` download remain an engine-job fallback. They only *read* historical artifacts.
  - I02 evidence for the release-source switch (run 48957813238, @ `7da68dff`): all 6 jobs succeeded, both fallback steps were skipped, `dir_tests` 208/0, `test_packaging` 20/0, GATE PASS. The I03 run is listed in HANDOFF.md.
- Drills in `ph09-pkg-release-access.yml` (`release-recovery-drill`):
  - `verify-all`: every draft is still a plain draft, and every asset re-downloads to its digest.
  - Media: bb.4, bb.3, module.media 1.1.1 and module.asr 1.1.0 are recovered from the drafts, then `check_issued.py` is run. The checks expect a tampered copy to be REFUSED and a wrong release-record digest to be REFUSED.
  - Director: all workflow-pinned digests are checked, and the 0.8.1 control is recovered.
  - FP32 evidence: the measurement artifact is recovered and confirmed to be text/JSON only.
  - Run 48959767206: `VERIFY-ALL OK: 16 drafts, 83 assets`, `check_issued: 4 packages, 0 refused`, `MEDIA RELEASE RECOVERY DRILL PASS`, `DIRECTOR RELEASE RECOVERY OK (14 workflow-pinned digests)`, 0.8.1 control recovered, FP32 evidence recovered with 24 members, all UTF-8 text/JSON.
