# PH09-PKG-I01 — Package preservation and distribution readiness

**PH09-PKG-I01 status: READY-FOR-PACKAGE-DISTRIBUTION-DECISIONS.** **PH09-PKG-I02:** owner decisions in [OWNER_DECISIONS.md](OWNER_DECISIONS.md) D.0. Same-repository Draft Release store and private acquisition: [RELEASE_STORE_AND_ACQUISITION.md](RELEASE_STORE_AND_ACQUISITION.md). Recovery closure (T-1, T-2, D-EV, T-3): [I02_RECOVERY_CLOSURE.md](I02_RECOVERY_CLOSURE.md). FP32 rebuild plan: [SEMANTIC_FP32_REBUILD_PLAN.md](SEMANTIC_FP32_REBUILD_PLAN.md). **PH09-PKG-I04 status: READY-FOR-FINAL-RESTRICTED-PACKAGE-PROMOTION** ([I04_CUSTODY_CLOSURE.md](I04_CUSTODY_CLOSURE.md): D-CLEAN executed, Semantic C-1 closed). **PH09-PKG-I03 status: RESTRICTED-PACKAGE-DISTRIBUTION-READY-FOR-PROMOTION.** Restricted acquisition boundary: [RESTRICTED_BOUNDARY.md](RESTRICTED_BOUNDARY.md). Engineering records only; Draft PR #130; not merged, not a release.

Baseline `phase03/integration` @ `3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb`. Independent of PR #124 (no file in common).

| Deliverable | File |
|---|---|
| A. Verified immutable-package inventory (human) | [PACKAGE_INVENTORY.md](PACKAGE_INVENTORY.md) |
| A. Machine-readable inventory | [`packaging/distribution/package-inventory.v1.json`](../../../../packaging/distribution/package-inventory.v1.json) |
| A/C. Read-only recovery-by-digest verifier | [`tools/release/verify_package_inventory.py`](../../../../tools/release/verify_package_inventory.py) |
| A. Availability evidence (2026-12-12) | [evidence/VERIFY_OFFLINE_2026-12-12.txt](evidence/VERIFY_OFFLINE_2026-12-12.txt), [evidence/VERIFY_ONLINE_DIRECTOR_2026-12-12.txt](evidence/VERIFY_ONLINE_DIRECTOR_2026-12-12.txt) |
| B. Distribution obligations by package | [DISTRIBUTION_OBLIGATIONS.md](DISTRIBUTION_OBLIGATIONS.md) |
| B. Draft notices and source-offer materials | [`packaging/distribution/notices/`](../../../../packaging/distribution/notices/) |
| C. Recovery paths, retention schedule, technical changes, private archive plan | [RECOVERY_AND_ARCHIVE_PLAN.md](RECOVERY_AND_ARCHIVE_PLAN.md) |
| D. Missing evidence and owner decisions | [OWNER_DECISIONS.md](OWNER_DECISIONS.md) |
| Handoff | [HANDOFF.md](HANDOFF.md) |

## Headline findings
1. **Recoverable (bytes verified on GitHub, every digest recomputed):** bb.director 0.8.2, packs 1.0.1, GPU runtime 0.7.0, runtime.ffmpeg-min 8.1.4-bb.4, module.media 1.1.1, module.asr 1.1.0, bb.subtitle 1.1.0 (incl. Rules), font.base 1.0.0, bb.tpl.core 1.0.0 (+ historical 0.8.1, bb.3).
2. **Unrecoverable:** every accepted Semantic FP32 binary identity — static ORT `5ce3f3fa…` (its only copy, an Actions cache, is evicted), plugin `e9cb84df…`, payload `84a0486d…` (never uploaded), FP32 test-trust package (weights, never uploaded). Nothing was rebuilt in their place.
3. **Identity only, not authorized:** the three ASR model packages (weights; reproducible from upstream pins).
4. **Urgent:** the Director reuse gate reads GPU runtime 0.7.0 by run-id from an artifact that expires **2027-01-09 20:25**; the bytes survive in kit artifacts until 2027-03-11, but the gate would fail closed (T-1, decide by 2026-12-26).
5. Media/ASR and Subtitle preservation copies run to 2027-03-10; renewal due 2027-02-24 unless archived. Director copies run to 2027-03-11 with no renewal regime (T-3, 2027-02-25).
6. New licensing evidence: `bb_asr.dll` statically links the MSVC CRT (same question as #105 C2); winpthreads notice texts are absent from Director/GPU (and likely Subtitle) packages; corresponding-source offers for FFmpeg (LGPL) and module.asr (GPL-3.0) do not exist yet (drafts prepared).
