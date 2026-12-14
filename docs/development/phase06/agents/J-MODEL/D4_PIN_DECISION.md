# PH06-SEM-INT05 — Owner decision D4: exact pin proposal for the recovered Semantic FP32 candidate

Status: **DECIDED: PIN (owner, PH06-SEM-INT06 brief, 2026-12-12). §3a APPLIED** in `5df93499` (final executable
`fff5e8ef`) on `integration/semantic-fp32-int05` (draft PR #132). **§4 targeted acceptance: INCOMPLETE** — all pin,
refusal, identity, signature, product-refusal and boundary checks PASS (runs 48997553033, 48999512065), but the real
package manager refuses the accepted `runtime.semantic-ort` 1.32.0-bb.1 (inner `runtime_id` ≠ package id, finding F-1).
Results, deviations and owner options O-1/O-2: [`INT06_PIN_RESULTS.md`](INT06_PIN_RESULTS.md).

**PH06-SEM-INT07 (owner O-1 APPROVED, 2026-12-12): F-1 CLOSED, §4 COMPLETE.** The services-route identity (D3) is now
`runtime.semantic-ort` **1.32.0-bb.2**, manifest `83129ba3db8b24d248f6c3e23fd237bcd72dd2e66608c139624b891e1fec630d` (TEST trust),
draft release 479658993 — the same two DLLs (D1 `2b90e559…`, D2 `67beeb1e…`) byte for byte; the path-route runtime id
(D2) is unchanged. 1.32.0-bb.1 (`da8b6079…`) is SUPERSEDED, not installable through the package manager. Real
package-manager import PASS (run 49001668349, executable `3119e6f1`). See [`INT07_PACKAGE_CORRECTION.md`](INT07_PACKAGE_CORRECTION.md).

(Original PH06-SEM-INT05 preparation text follows unchanged.)

Authority: Issue #105 §D (D1–D4), PR #131 verdict comment 7650731735 (§D "D4 owner pinning decision: OPEN (owner)"),
`RECOVERY_FP32_I04_RESULTS.md` §5/§8 @ `598e9679`, `I04_CUSTODY_CLOSURE.md` §3 (canonical store adoption, draft
release 479430840).

## 1. Decision text (for the owner to answer)

> **D4 (Semantic FP32 engineering pin).** Pin, for engineering use only, the recovered identities below as the single
> D1 plugin and D2 runtime, adopt the TEST-signed `runtime.semantic-ort` 1.32.0-bb.1 manifest as the engineering D3
> identity, and keep the FP32 model content pin `189cd1a5…f3e6c2` unchanged. A production-signed runtime manifest and a
> production model package are **new** identities issued later under D6/E1 and are not part of this pin. The pin does
> not activate anything: Rules stays the default and only product provider; product builds keep refusing runtime
> plugins (`BBSEM_E_UNAVAILABLE`); no public `semantic@1`.
>
> Answer: **PIN** (apply §3 as one scoped change with targeted acceptance) or **DO NOT PIN** (identities stay
> VERIFIED-RECOVERABLE, unpinned; activation remains withdrawn).

## 2. Exact identities to pin (all already accepted; none rebuilt, re-measured or re-signed)

| #105 row | Item | Exact identity | Size | Source of truth |
|---|---|---|---|---|
| D1 | Provider plugin `bin/bbss_ort.dll` | `2b90e559ed365f4208394a9d24496bcfd35d42bc9ec6ad039713fb0be6fe1b00` | 32 302 B | verdict §A; inventory `members` |
| D2 | Static-CRT ORT `bin/bb_onnxruntime_mt.dll` (ORT 1.32.0 `fab30a46`, /Brepro) | `67beeb1e504c8b2ea42d5cefd60ef01d0bc3080dd9e6fac72f39e4f653d1b11e` | 24 392 192 B | verdict §A; inventory `members` |
| D2 | Runtime id | `ort-1.32.0-cpu-win-x64-staticcrt-brepro-bb.1-engineering` (inner `runtime.manifest.json` `2005ec0eb448c396e617bb6dc0a988be50fb06429996fb995c16e0d8c638379d`, `unload_policy` process) | — | results §5 |
| D3 | `runtime.semantic-ort` **1.32.0-bb.1** manifest (TEST key `test-j-semantic-runtime`, `7b9eb51f…a5c2`) | `da8b607938b32e507bf552e9ba5989c630043a5d1afdea0d294123d2440e267e` | 1 614 B | release 479430840 |
| D3 | archive | `0e40d40bb3bbae7ee06e906ba515cbee41b3b2c8d2d57985c3683efe1fe111f7` | 8 587 311 B | release 479430840 |
| D3 | signature | `0559c35ef6f18cb10a5e5bf862c1ad24fafffd6acc9d81c9c663a89b714d43a6` | 195 B | release 479430840 |
| D4 | FP32 model **content pin** (unchanged) | `189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2` | 649 245 700 B | `bbsem_pins.h` `BBSEM_PIN_FP32_SHA256` |
| D4 | Model package used for measurement (TEST trust, **never uploaded**, engineering reference only) | `bb.semantic.shenavasanj-fp32` 1.0.0-bb.1 manifest `afc80cf59b0431d44cd6cc224af6b911dc109588de1f165901caa3ba42a74763`; archive `b33d6ccd0b9c65018fe85839b014d294a9e03965d22a153714e00b47f109af12` | 600 570 165 B | results §5 |

Never substituted or relabelled: historical `5ce3f3fa…3794`, `e9cb84df…b3ca`, `d65cd509…f1b0`, payload
`84a0486d…3d03`, model 1.0.0 manifest `87616216…7414`, I2 `ffdff52f…` (NOT FOR USE). Historical QA4 stays **FAIL**.
M4 stays **calculated** (1 752.0 MiB), never quoted as measured.

## 3. Every affected file

### 3a. Changed only if the owner answers PIN (one scoped change, then targeted acceptance)

| File | Exact change |
|---|---|
| `engines/semantic/src/bbsem_pins.h` | Inside the existing `#if defined(BBSEM_ENGINEERING_RUNTIME) && !defined(BBSEM_TEST_PINS)` block add `BBSEM_PIN_ORT_STATIC_RUNTIME_ID "ort-1.32.0-cpu-win-x64-staticcrt-brepro-bb.1-engineering"`, `BBSEM_PIN_ORT_STATIC_DLL_SHA256 "67beeb1e…1b11e"`, `BBSEM_PIN_ORT_STATIC_PLUGIN_SHA256 "2b90e559…1b00"`. `BBSEM_PIN_FP32_SHA256` stays `189cd1a5…f3e6c2`. |
| `engines/semantic/src/bbsem_model.c` | In the runtime-bundle check (today only `BBSEM_PIN_ORT_RUNTIME_ID` is pinned, line ~265) also refuse, with `BBSEM_E_INCOMPATIBLE`, a bundle whose `runtime_id` is the static id unless the runtime library equals `BBSEM_PIN_ORT_STATIC_DLL_SHA256` and the plugin equals `BBSEM_PIN_ORT_STATIC_PLUGIN_SHA256`. The product-build `#ifndef BBSEM_ENGINEERING_RUNTIME` refusal stays first and unchanged. |
| `engines/semantic/tests/bbsem_tests.c` | Test-pin refusal cases for a wrong static runtime digest and a wrong plugin digest (fake fixtures only). |
| `packaging/distribution/package-inventory.v1.json` | `runtime.semantic-ort` 1.32.0-bb.1 `activation`: `"NOT pinned (D4 open), NOT activated; inventory adoption only"` → `"D4 PINNED (engineering identity, owner decision <date>), NOT activated; TEST trust"`. Optionally add a `bb.semantic.shenavasanj-fp32` 1.0.0-bb.1 entry with `locations: []`, status `UNAVAILABLE: weights never stored (G11)`. |
| `docs/development/phase06/agents/J-MODEL/FP32_INSTALL_HANDOFF.md` | Re-issue §1–§2 against the pinned identities (QA verdict minor observation 1): new runtime/plugin/package digests, 609.2 MB / 675.2 MB, M4 1 752.0 (calculated), offline = CI scope only (A9 open). |
| `docs/development/phase06/agents/J-MODEL/CLOSURE_PLAN.md` | D4 line: replace the historical example identities by the pinned ones (keep the historical ones named as unrecoverable). |
| `docs/development/phase09/package-distribution/PACKAGE_INVENTORY.md` | Semantic row for 1.32.0-bb.1: "pinned (D4), not activated". |
| `docs/development/phase09/package-distribution/OWNER_DECISIONS.md` | Record the D4 answer and date. |
| Issue #105 (GitHub, not a file) | §D: tick D1, D2 (new identity route), D3 (engineering form; production successor at E1); D4 row stays open for the production model package. Comment with this record's SHA. |

### 3b. Verified unaffected by either answer (no edit needed)

`packaging/distribution/releases.v1.json` (already records 479430840), `packaging/distribution/check_restricted_boundary.py`
(already treats both DLL members and the model pin as restricted digests), `.github/workflows/ph09-pkg-release-access.yml`
(already drills the 1.32.0-bb.1 recovery and TEST signature), `engines/semantic/packaging/make_packages.py`,
`engines/semantic/packaging/make_runtime_bundle.py` (official-ORT route, `BBSEM_PIN_ORT_RUNTIME_ID` unchanged).

### 3c. Historical records — never edited by D4

`INTEGRATION_J_MODEL_INT01.md`, `J-MODEL03_RESULTS.md`, `QA03_INDEPENDENT_REPORT.md`, `QA03_INDEPENDENT_VERDICT.md`,
`RECOVERY_FP32_I04_*.md`, `evidence/fp32-run-48616018911/**`, `I04_CUSTODY_CLOSURE.md`.

## 4. Acceptance that a PIN answer still needs (targeted, not broad QA)

1. Build of the §3a change; `bbsem_tests` pass with the new refusal cases (Linux + Windows component tests already in
   `phase06-subtitle.yml`).
2. Real package-manager import of the exact distribution package `runtime.semantic-ort` 1.32.0-bb.1 (`da8b6079…`) from
   release 479430840, recovered through `release_store.py`, no cache (verdict §B: "left for D4/activation acceptance").
3. No re-measurement: J3/Q1/Q2 figures of run 48957649165 stand.

## 5. What D4 never decides

Physical 8 GB RD-A/RD-B validation (#105 A1–A10), Persian human review (#58 / B1), licensing C1–C3, production signing
and trust (E1/E2), public `semantic@1` (E3), activation (E4), release (E5). All stay **OPEN**.
