# PH09-PKG-I01 — C. Durable recovery: verified paths, retention schedule, private archive plan

No artifact was renewed, re-uploaded, copied elsewhere, deleted or rebuilt by this task. Every bundle in scope has
≥ 88 days of retention left on 2026-12-12, so no renewal is due now (brief: no unnecessary renewal).

## C.1 Existing recovery paths (re-verified 2026-12-12)

| Path | Tool / workflow | Covers | Verified now | Gap |
|---|---|---|---|---|
| Media/ASR DUR-5 bundle 16438076294 | `integrations/media_asr/recovery/recover_from_bundle.py` + `bundle.json`; `phase06-media-asr-adoption.yml` (drill run 48645130378: `RECOVERY OK`) | module.asr 1.1.0 (pinned), bb.3/1.0.2 byte source (pinned), module.asr 1.0.1 (pinned) | Outer `52f2240c…b46e` OK; all 12 inner zips match `EXPECTED.txt`; every package digest recomputed | **G-1:** `bundle.json` pins only 3 of the 12 inner artifacts. The issued `runtime.ffmpeg-min` 8.1.4-bb.4 and `module.media` 1.1.1 bytes (inner 16423014801 / 16431669912) are inside the bundle but cannot be recovered through the pinned tool; the gate re-issues them reproducibly instead. Recovery *by digest* needs the pin. |
| Subtitle RS-1 artifact 16431312166 | preserve job of `INTEGRATION_IJ_INT01.md` §4; consumers on #93 / #101 branches | bb.subtitle 1.1.0, font.base 1.0.0, bb.tpl.core 1.0.0 (+ QA03 evidence) | Outer `cd1ee046…be5c8` OK; inner zips `d92e3513…22f2`, `a9ab9272…eb6` OK; package and DLL digests OK | None for availability. Retention only (expires 2027-03-10 20:33). |
| Director reuse gate | `phase05-director-studio.yml` reuse mode: downloads `CANON_RUN_ID` 48769611455, `RT_RUN_ID` 48598081727, `HIST_081_RUN_ID` 48646656304 **by run-id** | bb.director 0.8.2, packs 1.0.1, GPU 0.7.0, 0.8.1 | All digests OK in every copy (A.1) | **G-2 (urgent):** `RT_RUN_ID` artifact 16429669848 expires **2027-01-09 20:25**; after that the Director gate fails closed although the same bytes stay available inside kits 16514311812 / 16532929424 until 2027-03-11. **G-3:** Director has no preservation bundle, no renewal procedure and no tracking issue; all its copies expire 2027-03-11. |
| Semantic FP32 | `phase06-semantic-model-fp32.yml` (`ort-static-1.32.0-mt-v1` cache, `fail-on-cache-miss`) | static ORT, plugin, payload, FP32 package | Cache absent; no binary artifact exists | **G-4:** unrecoverable (A.3). The workflow cannot run again on the accepted runtime identity. |
| All identities | **new** `tools/release/verify_package_inventory.py` (this task; read-only) | every entry of `package-inventory.v1.json`, by artifact id + nested path + digest | `RESULT: OK`, 0 failures, self-test PASS (accept / flipped outer / inner mismatch) | Offline (`--cache-dir`) and online (`--download`, `GH_TOKEN`) modes both exercised. Not yet wired into CI (see T-4). |

## C.2 Retention and renewal schedule

Renewal rule (DUR-2, unchanged): renew a copy that is the **only** copy at least 14 days before it expires; never
rebuild instead of preserving; never upload weights.

| Date (+03:30) | Event | Action required | Owner |
|---|---|---|---|
| 2026-12-26 | 14 days before the first original expiries | **T-1** must be merged/active (Director GPU runtime source switched from `RT_RUN_ID` to a copy that outlives 2027-01-09). Decide whether evidence artifact 16437793813 (only Windows FP32 measurement, text-only, 27 965 B) is preserved (D-EV). | M-DIRECTOR-STUDIO / owner |
| 2027-01-08 18:23 – 2027-01-10 | Originals expire: 16297403212, 16311140382, 16417892839, 16423014801, 16425675775, 16424446582, 16427347964, 16429669848 (GPU 0.7.0 primary), 16437793813, Director testkits, PR #124 artifacts | None for packages already covered by the bundle (Media/ASR), 16431312166 (Subtitle) or the kits (GPU 0.7.0). Do not renew originals. | — |
| **2027-02-24** | 14 days before 2027-03-10 | Renew Media/ASR bundle (#97, DUR-2 steps 1–6) **unless** DUR-3 archive holds the bytes; renew Subtitle 16431312166 (#89) **unless** RS-1 archive holds them. Update `bundle.json` and PR #101 `PRESERVE_*` in the same gated change. | owner / GH-MEDIA-ASR / I-SUBTITLE |
| **2027-02-25** | 14 days before 2027-03-11 | Renew a Director bundle (0.8.2 + packs 1.0.1 + GPU 0.7.0 + 0.8.1) **unless** archived; update `CANON_RUN_ID`/`RT_*`/`HIST_081_*` sources in the same change (T-3). | owner / M-DIRECTOR-STUDIO |
| 2027-03-10 20:33 / 21:46, 2027-03-11 00:31–18:25 | Current preservation copies expire | — (must be renewed or archived by the dates above) | — |

## C.3 Required technical changes (proposed; none applied to another agent's paths)

| ID | Change | Why | Where / owner | By |
|---|---|---|---|---|
| T-1 (**DONE, I02**) | Point the Director reuse gate's GPU runtime source at a non-expiring-first copy: either a Director preservation bundle (T-3) or the kit artifact 16514311812 by **artifact id**, verifying `RT_SUMS` unchanged | G-2: gate breaks 2027-01-09 | `.github/workflows/phase05-director-studio.yml` (M-DIRECTOR-STUDIO), through the normal gate | 2026-12-26 |
| T-2 (**DONE, I02**; 16423014801 came with PR #125) | Add inner pins for 16423014801 (`2e0fda64…f46b`) and 16431669912 (`3e66e8cc…aa2b`) to `integrations/media_asr/recovery/bundle.json` (additive; inner identities never change) | G-1: recover issued bb.4 / 1.1.1 bytes by digest | GH-MEDIA-ASR via promotion gate (DUR_RECOVERY_I01 §1 already anticipates it for #101) | with next DUR-2 renewal or earlier |
| T-3 (**PREPARED, I02**; near-expiry 16429669848 preserved in 16608567293) | Director preservation bundle reusing the GH-INT01 preserve-job pattern (download by id → verify → re-upload unchanged, `retention-days: 90`) + a `bundle.json`-style pin + a tracking issue (DUR-2 analogue) | G-3: no durable Director recovery | M-DIRECTOR-STUDIO; run only when owner approves (it creates a new Actions artifact) | 2027-02-25 |
| T-4 | Run `tools/release/verify_package_inventory.py --download` on a schedule (e.g. weekly, `workflow_dispatch` + cron) and fail on any digest mismatch or a `WARN expires in < 30 d` for a sole copy | single cross-package check; early warning | new workflow under PH09 ownership — **not added in this task** (owner may approve) | optional |
| T-5 (**PLANNED, I02**: SEMANTIC_FP32_REBUILD_PLAN.md) | Future static-ORT / plugin route: upload the produced DLLs as a digest-pinned artifact in the same run that measures them; never rely on an Actions cache as the only copy | G-4 root cause | J-MODEL, only after #105 D2 decision | at re-issue |
| T-6 | Future versions: package-level notice completeness check (winpthreads text, per-crate licence bundle via `cargo about`/equivalent, ORT ThirdPartyNotices) | B gaps | per engine owner, new versions only | before any release |

## C.4 Durable store: SETTLED (D-ARC, 2026-12-12) — same-repository Draft Releases

The owner chose GitHub Draft Releases in `hassan-anari/Blueberry`. The private-repository plan (options S1 and S2 below) is **superseded** and no other repository was created. The implementation, access verification and recovery procedure are in [RELEASE_STORE_AND_ACQUISITION.md](RELEASE_STORE_AND_ACQUISITION.md). Its record is `packaging/distribution/releases.v1.json`, and each release ID is mirrored in `package-inventory.v1.json` under `release_store`.

Recovery order from now on is: (1) the Draft Release asset by asset ID, digest-verified; (2) **fallback** to the Actions artifacts and preservation bundles below. The fallback stays until the owner promotes the release source. Retention renewals in C.2 are needed only while the fallback is kept. With the drafts verified, letting the fallback lapse loses no package.

### Superseded proposal (kept for the record)

Purpose: hold the exact accepted bytes beyond 90-day Actions retention, closing #98 (DUR-3) and #89 RS-1, and
optionally Director (G-3). Interim Actions retention stays the authorized location until the owner approves this plan.

**Store (owner chooses one; no new paid service is created by this task):**
- Option S1 (recommended, no new service): a new **private** GitHub repository under the owner account, e.g.
  `hassan-anari/Blueberry-artifacts`, holding GitHub **Release assets** on immutable, never-reused tags
  (`archive/<package-id>/<version>`). Release assets are not subject to Actions retention. Storage/bandwidth limits of
  the owner's existing plan apply; check before upload.
- Option S2: organisation object storage with object lock / legal hold (compliance mode) — only if it already exists;
  otherwise it is a new paid service and needs separate approval.

**Content (exact bytes, content-addressed):** for each A.1 identity: the package archive, manifest and signature;
the Media/ASR bundle 16438076294 and Subtitle 16431312166 outer zips as received (they carry the original artifact
zips and their QA evidence); `ph_e2e.exe` (inside 16423014801); the corresponding source archives of
`CORRESPONDING_SOURCE.md` (FFmpeg + deps, FriBidi, tinyasr + vendored crates, Blueberry sources at the producing SHAs);
`package-inventory.v1.json` and a `SHA256SUMS.txt` over everything. Optional: Director copies (T-3).
**Excluded:** all model weights (A.2/A.3), `asr-fixtures`, private keys, any production signature, user/owner media.

**Layout:** `sha256/<first2>/<sha256>` blobs plus `index/<package-id>/<version>.json` → digests; each release asset
named `<sha256>__<original-file-name>`.

**Access controls:** repository private; collaborators limited to the owner and named release engineers;
no public forks; no Pages; Actions disabled or restricted to the archive workflow; tag protection for `archive/*`
(no deletion, no update); branch protection on the index branch; a fine-grained token scoped to that repository with
`contents: write` only, held in the main repository's environment secret with required reviewers; downloads use a
read-only token. No asset is ever deleted; corrections are new assets.

**Integrity verification:** (1) before upload, `verify_package_inventory.py --download` must report `RESULT: OK`;
(2) the upload job recomputes SHA-256 of each file and refuses on mismatch; (3) after upload it re-downloads each asset
via the API and compares digests; (4) a scheduled monthly job re-downloads and re-verifies; (5) the index commit
records the source artifact id, run id, producing SHA and the verification run URL. Signature verification with the
test trust (`pins.json test_keys`, `test-director-ci`, `test-bb-subtitle-ci`) is part of the recovery drill, not of
production trust.

**Recovery procedure (archive → CI):** download by digest from the archive → verify SHA-256 → run the existing checks
(`check_issued.py` against `pins.json`; Director `CANON_SUMS`/`RT_SUMS`/`PACK_CANONICAL_SUMS`; Subtitle
`EXPECT_I02.json`) → verify test signatures → use. Never rebuild in place of recovery.

**Approval needed before any step:** store choice (S1/S2), the list of named people with access, whether the
LGPL/GPL corresponding-source archives are stored there (recommended) and whether that same location will later serve
recipients' source requests (D-SRC). Public distribution remains blocked on G11 and #80 R-1.
