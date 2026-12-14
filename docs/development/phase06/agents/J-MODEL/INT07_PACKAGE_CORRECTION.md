# PH06-SEM-INT07 — Final package identity correction (F-1 closed)

Date: 2026-12-12. Owner decision **O-1 APPROVED**, O-2 rejected. Branch `integration/semantic-fp32-int05`, draft PR #132.
Continues from executable `fff5e8ef` / records `a817a943` (INT06, `INT06_PIN_RESULTS.md`).

| | SHA |
|---|---|
| Issuing tool + one-shot issuing workflow | `82693450a90af91deb5548aa597e6f3379a6ffc4` |
| **Final executable** (re-pin + acceptance) | `3119e6f1476a7c0594c6604ad91cb929a1b1355e` |
| Records | this commit (`[skip ci]`) |

## A. Corrected package (F-1)
F-1: the accepted `runtime.semantic-ort` 1.32.0-bb.1 carries inner `runtime.manifest.json` `runtime_id`
`ort-1.32.0-cpu-win-x64-staticcrt-brepro-bb.1-engineering`, which the unchanged Foundation 1.5.0 package manager
refuses (`src/packages/pkg_runtime.c`: runtime_id must equal the package id). **The package manager was not modified.**

Issued exactly once, in the trusted job of `phase06-semantic-int07-issue` run **49001315860** (source `82693450`),
by `engines/semantic/packaging/make_corrected_runtime_package.py` (deterministic; built twice in the job, byte-identical):

| Field | Value |
|---|---|
| Package | `runtime.semantic-ort` **1.32.0-bb.2** |
| Canonical restricted Draft Release | **479658993** `pkg/runtime.semantic-ort/v1.32.0-bb.2` (draft, never published; anonymous GET 404) |
| Archive | `runtime.semantic-ort-1.32.0-bb.2.zip` `9efc7578fdd4d26838fda2fe84531b51fecca209e360a16e63b7047af3715a73` (8 587 578 B; installed 24 768 339 B), asset 870983271 |
| Manifest | `83129ba3db8b24d248f6c3e23fd237bcd72dd2e66608c139624b891e1fec630d` (1 861 B), asset 870983111 |
| Signature | `77d508a281b802490c5fb307d0b47444574957b60a3c66a0e6c382d7327e107b` (195 B), asset 870983190; TEST key `test-j-semantic-runtime` (`7b9eb51f…a5c2`, existing TEST trust policy) |
| PROVENANCE.json / SHA256SUMS.txt | `e7d57364…0ee0` (870982919) / `bd4e18bc…d030` (870982994) |
| Inner runtime manifest | `runtime_id` = `runtime.semantic-ort`, `version` = `1.32.0-bb.2`; sha256 `a0fe9e83…1841` |
| Plugin `bin/bbss_ort.dll` | `2b90e559ed365f4208394a9d24496bcfd35d42bc9ec6ad039713fb0be6fe1b00` (32 302 B) — byte-identical to the bb.1 member, **not rebuilt** |
| Runtime `bin/bb_onnxruntime_mt.dll` | `67beeb1e504c8b2ea42d5cefd60ef01d0bc3080dd9e6fac72f39e4f653d1b11e` (24 392 192 B) — byte-identical, **not rebuilt** |
| Engineering path-route identity | `ort-1.32.0-cpu-win-x64-staticcrt-brepro-bb.1-engineering`, preserved separately (runtime manifest `provenance.engineering_runtime_id`; `bbsem_pins.h BBSEM_PIN_ORT_STATIC_RUNTIME_ID` unchanged) |

Unchanged from bb.1: both DLLs, licence files, `system_imports`, `libraries`, `interface`, `unload_policy`,
`shadows_system`, `platform`. Recomputed: runtime manifest, archive, package manifest, TEST signature.

**Superseded:** `runtime.semantic-ort` 1.32.0-bb.1 (draft 479430840, archive `0e40d40b…`, manifest `da8b6079…`) is
**not modified or deleted**; it stays recoverable as the immutable record of the accepted bytes and is recorded
**SUPERSEDED — not installable through the package manager** (inventory `status`/`activation`/`superseded_by`).

Records updated: `releases.v1.json` (bb.2 record), `package-inventory.v1.json` (bb.2 entry with members, D4 pin moved to
bb.2; bb.1 superseded), restricted-digest inventory (`check_restricted_boundary.py restricted()` now 51 digests including
the bb.2 archive/manifest/signature), acquisition table (`RELEASE_STORE_AND_ACQUISITION.md`), D4 services-route pins
(`BBSEM_PIN_ORT_STATIC_PACKAGE_VERSION` `1.32.0-bb.2`, `BBSEM_PIN_ORT_STATIC_MANIFEST_SHA256` `83129ba3…`; plugin/runtime
digests and the path-route id unchanged), `FP32_INSTALL_HANDOFF.md` §1, `D4_PIN_DECISION.md`.

## B. Final targeted acceptance — run 49001668349 (`3119e6f1`): success, 3/3 jobs
| Check | Result |
|---|---|
| Canonical draft recovery (bb.2 from 479658993; bb.1 from 479430840) | PASS (`release_store.py recover`, every asset digest) |
| Exact binary identity preservation | PASS: bb.2 DLLs byte-identical to the bb.1 members (2b90e559 / 67beeb1e) |
| Package identity (archive, manifest, signature, inner runtime_id/version, members, no weights) | PASS |
| TEST signature (key re-derived from public seed; tampered manifest refused) | PASS |
| Untrusted signer refused (P01), tampered manifest (P03), tampered archive (P04) | PASS |
| **Real package-manager import of 1.32.0-bb.2 (P05)** | **PASS — BBF_OK**; installed as exactly 1.32.0-bb.2 (P06); installed bytes = pins (P07); re-verify BBF_OK (P08) |
| **Real host-services runtime acquisition + symbol resolution on Windows (P09–P10)** | **PASS**: host module loads through the trust gate; runtime leased; plugin ABI 3 and `OrtGetApiBase` resolved past the D4 pin; the 112 B fake TEST model is then rejected by the real ORT (E_INFERENCE). This is **not** FP32 inference acceptance |
| Superseded bb.1 refused by the unchanged package manager (P02b) | PASS: `runtime manifest runtime_id differs from the package id` |
| Wrong runtime / wrong plugin / missing runtime (T25), wrong package bytes under the pinned id (F02) | PASS (refused) |
| Component tests | Linux 25/0, Windows 25/0 (T25 accepted pair passes the gate) |
| Rules-only product behaviour | Rules-only build 14/0 (each OS); P11/P14, F03/F05, S16 |
| Product refusal of the pinned runtime (services P13, path route gate step) | PASS |
| **Windows `sem_svc_probe fake` / `pinfixture`** (skipped in INT06) | **PASS 18/0 and 6/0**; Linux 18/0 and 6/0 |
| Pin probe totals | Windows `pin` 16/0 |
| Restricted boundary | artifact scan 24 files vs 51 restricted digests, 0 hits; workflow check PASS; custody audit PASS (recovery caches absent; 355 artifacts scanned) |

Evidence artifacts (text only): issue 16628181559; acceptance Linux 16627983736, Windows 16628263958, boundary 16629001701.
No model weights downloaded, uploaded or cached; no numerical benchmark repeated; no DLL rebuilt; no production signing.

## D. Repository-wide Semantic workflow disablement (done in INT06; documented here)
Scope: exactly these 8 legacy Semantic workflow definitions were disabled in GitHub Actions on 2026-12-12 (state
`disabled_manually`), so no branch (including held/unretired ones) can run them. No other workflow was touched; no other
repository-wide administrative change was made in INT06 or INT07.

| Workflow ID | Path | Name |
|---|---|---|
| 451021137 | `.github/workflows/phase06-semantic-fp32-recovery-stage.yml` | phase06-semantic-fp32-recovery-stage |
| 450940793 | `.github/workflows/phase06-semantic-fp32-recovery.yml` | phase06-semantic-fp32-recovery |
| 448786906 | `.github/workflows/phase06-semantic-model-fp32.yml` | phase06-semantic-model-fp32 |
| 448585112 | `.github/workflows/phase06-semantic-model-ortstatic.yml` | phase06-semantic-model-ortstatic |
| 448475984 | `.github/workflows/phase06-semantic-model-runtime.yml` | phase06-semantic-model-runtime |
| 448459614 | `.github/workflows/phase06-semantic-model.yml` | phase06-semantic-model |
| 447531506 | `.github/workflows/phase06-semantic-validation.yml` | phase06-semantic-validation |
| 447193100 | `.github/workflows/phase06-semantic.yml` | phase06-semantic |

Reversible: `PUT /repos/hassan-anari/Blueberry/actions/workflows/<id>/enable` (or Actions UI → Enable workflow).
Not disabled: `qa-phase06-semantic*` (#58 QA), `phase06-semantic-int06-pin`, `phase06-semantic-int07-issue`
(one-shot; a rerun cannot replace an asset — `upload_spec` refuses differing bytes).

## C. Activation handoff
`SEMANTIC_ACTIVATION_CHECKLIST.md` (from #105 comment 7655376728 and PR #31 comment 7655409679). Activation not started.

## Preserved
Historical QA4 **FAIL** unchanged. M4 1 752.0 MiB remains **calculated, not measured**. Open: physical 8 GB (#105 A1–A10),
Persian review (#58/B1), production signing/trust (E1/E2), production model packaging (D4 production), semantic@1 (E3),
activation (E4), release (E5); licensing C1–C3 deferred. Historical identities `5ce3f3fa…`, `e9cb84df…`, `d65cd509…`,
`84a0486d…`, `87616216…`, `ffdff52f…` NOT FOR USE. `phase03/integration` (`829e4509`) not advanced; promotion of #132 is
coordinated with BB-PRODUCT-INT05.

**Verdict: `SEMANTIC-ENGINEERING-PINNED-AND-READY-FOR-INTEGRATION`** (engineering identity; not activation, not FP32
inference acceptance).
