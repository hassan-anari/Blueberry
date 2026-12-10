# PH06-J-MODEL03 — optional FP32 product readiness: results

Criteria: `J-MODEL03_CRITERIA.md` (declared at `24fca13`, amendment A1 at `2242120` — both before any J-MODEL03 run).
Delivery: **READY-FOR-OPTIONAL-FP32-TARGETED-ACCEPTANCE** (engineering evidence). The optional model stays
**unavailable** in the shared product; Rules stays default. No weights or runtime binaries uploaded or committed; no
merge, shared-baseline change, activation, signing, redistribution or deployment. Historical QA4 stays **FAIL**.

## Runs and identities
| Item | Value |
|---|---|
| Executable source (J-MODEL03) | `2242120ebc30926eb871b18b511ed97cd65a0ed0` (checkpoint 2) |
| FP32 run | [48616018911](https://github.com/hassan-anari/Blueberry/actions/runs/48616018911) job `fp32` success; artefact `semantic-model-fp32` id 16437793813, zip SHA-256 `a18d7f4c19fc1491d46ac3807051b582570107984e2d9b84d2646aca8c794a12` (text/JSON only; checked: no .onnx/.dll/.exe/.zip) |
| Regression on the same head | `phase06-semantic-model-runtime` [48616019029](https://github.com/hassan-anari/Blueberry/actions/runs/48616019029) workflow success. **Corrected (PH06-J-MODEL-INT01, QA03 finding 5):** Linux fake route 17/0 and real official-ORT route 5/0; Windows fake route 17/0 and Rules-only variant (component tests 14/0, parity, N2, refusal) passed; the **Windows official-ORT route did not pass** - O00/O01 FAIL by design (`runtime.vcredist-x64` refused by OD-7: `vcruntime140.dll shadows a system library`; status `ort exit 1`, recorded, not a gate), the same OD-4×OD-7 block as J-MODEL01. Windows real inference is evidenced **only** by the static-CRT route of run 48616018911. The earlier wording "Linux + Windows: … real ORT route" was wrong. |
| Machine | CI-W: Windows Server 2025 10.0.26100, AMD EPYC 7763 (`amd-zen3-milan`), 2 cores / 4 logical, 16 378 MiB physical (13 426 MiB available at start) |
| Runtime | static-CRT ORT 1.32.0 `5ce3f3fa46c48c85e15158d8282ebe3af1e0281a66e0f3f643cac62c925f3794` (24 409 600 B; source commit `fab30a46…b53`, deps.txt `55d7f2e1…129cf`) from the J-MODEL02 cache, identity asserted by the workflow; packaged as `bin/bb_onnxruntime_mt.dll`; **no VC++ runtime package** (OD-4/OD-7 unchanged) |
| Plugin built in this run | `bbss_ort.dll` `e9cb84dfb9b87b8e5b4b65e82f381f7c85a5450914c2e466de014ee0e5f2b3ca` (32 302 B). J-MODEL02 run 2 built `d65cd509…f1b0` from unchanged plugin source: **MinGW plugin rebuilds are not byte-reproducible** → a product pin must name one built artefact (see owner decision D4) |
| FP32 model | frozen pin `189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2`, 649 245 700 B; vocab `8d960672…3a3c` |
| Model data package (I1, `make_packages.py model`, source-sha = run head, empty run URL) | `bb.semantic.shenavasanj-fp32` 1.0.0: archive **600 570 165 B** SHA-256 `b33d6ccd0b9c65018fe85839b014d294a9e03965d22a153714e00b47f109af12`, installed **650 474 106 B**, manifest SHA-256 `876162169730d9766651dde0eee9f6916a1fe42b2f0f37455b7709dc09807414`; built twice → **byte-identical** (archive, manifest, sig, SIZES) |
| Runtime package payload (I1) | `bin/bbss_ort.dll` + `bin/bb_onnxruntime_mt.dll`: deterministic archive **8 554 616 B** SHA-256 `84a0486d2b239e28111394813871455241d190b8a821221cbf28c951b1e53d03`, installed **24 441 902 B**; built twice → byte-identical (manifest + signature add < 4 KiB) |
| svcprobe test-trust package used by J3 | model manifest `e048c6e1427f9b90e299fc78ef5c36a1ebcb9801e8a87cb7ffb585c79a53cf3a` (fixture packager, test key; differs from the `make_packages.py` manifest above by construction) |
| Component tests on the same build | `bbsem_tests` 24 PASS / 0 FAIL; `sem_svc_probe fake` 17 / 0 |

## A — Resource-aware acceptance (CI-W; services route, real PM / trust gate / host, `unload_policy: process`)
| Id | Criterion (declared) | Measured (M4: calculated) | Verdict |
|---|---|---|---|
| R1 | no model memory before an explicit load | host + component up: WS 7.2 MiB, private 2.4 MiB, `loaded=0` | PASS |
| M1 | model-attributable peak ≤ 1 700 MiB | **1 563.7 MiB** (process peak 1 571.1, WS before load 7.3) | PASS |
| M2 | loaded steady state ≤ 800 MiB | **660.2 MiB** (WS 667.5, private 655.3) | PASS |
| M3 | full host-process peak ≤ 1 900 MiB incl. 2 concurrent analyses | **1 571.1 MiB** (P2 did not raise the peak) | PASS |
| M4 | M3 + 50 MiB UI + 128 MiB concurrent ASR ≤ 2 100 MiB — **CALCULATED** | **1 749.1 MiB (calculated** = measured M3 1 571.1 + UI target 50 + ASR allowance 128; nothing measured beyond M3) | PASS (calculation only; **not** a measurement of full-application memory; measured concurrent full-app memory is an OPEN gate) |
| M5 | private after unload ≤ before + 64 MiB | 19.9 MiB vs 2.4 MiB (+17.5) | PASS |
| L1 | 8 words p50 < 100 ms | p50 **14.4 ms**, p95 23.4 ms | PASS |
| L2 | 220 words p50 < 2 000 ms | p50 **365.3 ms**, p95 378.2 ms | PASS |
| L3 | cold load ≤ 15 s | **8 950 ms** (verify 649 MB + stream into one buffer + lease + session) | PASS |
| L4 | unload ≤ 2 s | 25.7 ms | PASS |
| P2 | two concurrent 220-word analyses on one session | both model output, identical digest; 655 / 703 ms each, 717 ms wall (runs serialised on the session) | PASS |
| R2 | 20 cycles, growth cycle 10→20 < 8 MiB | 21.1 → 22.4 → 25.8 MiB, max 26.2 (growth 3.4) | PASS |
| C1 | pre-cancelled load | `E_CANCELLED`, nothing loaded, no lease | PASS |
| C2 | cancel 50 ms into 2 200 words | `E_CANCELLED`, no result, 0.1 ms after the request (53.5 ms total) | PASS |
| C3 | cancel-and-unload in flight | OK in 29.1 ms, analysis `E_CANCELLED`, unloaded | PASS |
| E2 | load-time admission | forced: `E_NOMEM insufficient memory for the optional semantic model: 13426 MiB available < 1073741824 MiB required; Rules remains available`; product values (2 048 / 7 168) admitted on CI-W | PASS (logic); **RD-A low-memory behaviour OPEN (physical)** |
| E1 | device suitability | forced: `E_NOMEM device not suitable for the optional semantic model: 16378 MiB physical memory < 1073741824 MiB required; Rules remains available` | PASS (logic); install-time check is a host/Studio item (handoff) |
| F1 | explicit model request without model / after refusal | `E_UNAVAILABLE`, **result=none** (no Rules result substituted) | PASS |
| F2 | explicit Rules | provider `rules`, no fallback reason | PASS |
| F3 | AUTO (host-internal) | provider `rules`, `fallback=model not loaded` (visible) | PASS |

**Measured vs calculated (PH06-J-MODEL-INT01, QA03 finding 1).** R1, M1, M2, M3, M5, L1–L4, P2, R2, C1–C3 are
**measured** on CI-W (Windows Server 2025, EPYC 7763, 16 GB) in one host process. **M4 is calculated**, not measured: no
UI shell and no ASR engine ran beside the model. None of these is a physical 8 GB (RD-A) measurement, a cold-load
measurement on a consumer disk, a commit-charge (peak commit) measurement, or an installation-peak measurement.

Packaging process (separate, not part of the measured process): peak WS 1 652 MiB while signing the 649 MB package in
memory — a test-fixture packager property, not a product runtime figure.
Harness note: the J05/J06/J09 detail strings and the `E1/E2_refusal_message` JSON fields of run 48616018911 show the
following `state` reply (shared reply buffer); verdicts were evaluated on the load replies, which are in `j3.txt`
lines 11, 14, 21 (quoted above). Fixed in checkpoint 3 (report text only; not re-run).

**Verified report-field corrections (PH06-J-MODEL-INT01, QA03 finding 4; no experiment repeated).** Source: artefact
16437793813 (zip `a18d7f4c…4a12`, re-downloaded and re-hashed), `j3.txt` (`c64cee32…5e60`) and `j3.json` (`009cdbe1…c527`)
of run 48616018911; the probe fix `cfe8585b` (regression run 48620181999 success: fake 17/0 Linux and Windows, Linux ORT
5/0, Windows Rules-only 14/0) makes future runs report the load reply. Corrected values of the recorded run:

| Field (run 48616018911) | Recorded (wrong: next `state` reply) | Correct (load reply, `j3.txt`) |
|---|---|---|
| J05 detail (C1) | `OK loaded=0 active=0 leases=0` | `E_CANCELLED cancelled before load` (then state `loaded=0 active=0 leases=0`) |
| J06 detail (E2) and `j3.json` `E2_refusal_message` | `OK loaded=0 active=0 leases=0` | `E_NOMEM insufficient memory for the optional semantic model: 13426 MiB available < 1073741824 MiB required; Rules remains available` |
| J09 detail (E1) and `j3.json` `E1_refusal_message` | `OK loaded=0 active=0 leases=0` | `E_NOMEM device not suitable for the optional semantic model: 16378 MiB physical memory < 1073741824 MiB required; Rules remains available` |
Verdicts are unchanged (they were evaluated on the load replies). The artefact itself is immutable and keeps the
original strings; this table is the authoritative reading.

Not established by CI (**OPEN, physical**): RD-A (8 GB, four-core, iGPU) and RD-B latency/peak; Windows 10/11 desktop
background load; real low-memory refusal and paging behaviour; the UI shell's real idle WS beside the model; ASR and
the model actually concurrent on one machine; long soak (> 20 cycles).

## B — Runtime and model identity
- Accepted static-CRT route reused byte-for-byte (cache identity asserted); OD-4/OD-7 protections unchanged; plugin
  reaches `OrtGetApiBase` only via `runtime_symbol`; exact model pin (package + version + manifest + ONNX content);
  verified bytes re-hashed before the runtime sees them; no unrestricted loading.
- I1 packaging reproducibility: **PASS** (model data package and runtime payload byte-identical when rebuilt).
- I2 independent static ORT rebuild: **not bit-identical**; `.text`/`.data`/imports identical, `.rdata` + timestamp differ (see I2).
- No weights or runtime binaries left the runner.

## C — Quality (no new search)
| Id | Check | Result | Verdict |
|---|---|---|---|
| Q1 | static-CRT ORT FP32 vs frozen PyTorch FP32 reference (115 examples, 1 152 words), tol 1e-4 | max_abs_diff **5.2e-06** (`fa115[14]`), top-word mismatches 0, null mismatches 0 | PASS |
| Q2 | services route vs path route, fa001, same runtime and bytes (bound 5e-6, A1) | max_abs_diff 4.906e-06 (path route printed at 5 dp) | PASS |
| R4 (carried) | official vs static runtime on 321 cases | bit-identical (run 48593536597) | carried |
Human Persian quality acceptance: **OPEN**, separately tracked (#58 / owner review).

## I2 — independent static ORT rebuild (informational, reported as found)
Job `ortrebuild` of run 48616018911, success; artefact `semantic-model-ortrebuild` id 16445069266
`sha256:072945f4d5f1f4d9936ee4cba9e79040ffc32d6a52ac4c1c9bec5c8f196ee72a`. Same tag commit `fab30a46…`, deps.txt
`55d7f2e1…`, VS 18.12.12412.261, MSVC 14.52.37025, same flags, no cache; build 47.6 min.
| Item | Accepted (J-MODEL02) | Rebuild |
|---|---|---|
| `onnxruntime.dll` SHA-256 | `5ce3f3fa…3794` | `ffdff52f6bbc4a9f4271e01aec3856c67bcd0081ce70f7ffbbf1e04ba320710a` |
| size | 24 409 600 B | 24 409 600 B |
| bit-identical | — | **no** |
| PE TimeDateStamp | 1796919194 | 1796930084 |
| sections identical | — | `.text`, `.data`, `.pdata`, `_RDATA`, `.fptable`, `.rsrc`, `.reloc` **identical**; `.rdata` **differs** |
| import table | — | identical |
**I2: NOT bit-reproducible; code and data sections reproduce exactly.** The `.rdata` difference is most likely the
debug directory (CodeView PDB GUID/age and timestamp), which MSVC writes per build without `/Brepro` — inferred, not
verified byte by byte. Consequence for D4: the production identity is the one accepted built artefact
(`5ce3f3fa…3794`), not "whatever a rebuild produces"; a deterministic rebuild would need `/Brepro` (+ path mapping),
i.e. a new artefact and new identity — not done here.

## E — Consolidation trial (Rules-only Subtitle source)
Trial merge commit `ef6a5521ee0297bcef5388f1ad76f4e08ab63c5e` on branch `trial/ph06-j-model03-consolidation`
(parents: #82 `2242120e`, promoted `8fbe9f6d`; **trial only, not for merge**). Resolution: `engines/semantic` add/add
conflicts → #82 (superset); `bbsem_plat.c`, `bbsem_plat.h`, `bbsem_rules.c`, `bbsem_text.c`, `bbsem_input.c`,
`bbsem_sha256.c`, `tools/bbsem_cli.c` **blob-identical** to `8fbe9f6d` (private Rules guards, N2 JSON escaping);
`J-SEMANTIC` docs → `8fbe9f6d` (N1–N3 annotations). Every path outside `engines/semantic`, the J-MODEL docs and the
`phase06-semantic*` workflows is identical to `8fbe9f6d`. CI: `phase06-subtitle` (unchanged promoted workflow) dispatched on the trial commit:
[48619578748](https://github.com/hassan-anari/Blueberry/actions/runs/48619578748) **success** (fixtures, Windows x64,
contract validation). Windows artefact `phase06-subtitle-windows-x64-1` id 16440503473
`sha256:d389da2acbfdc376d1a77e7e856add5ee910d6079e1d6a982a69058459a60f45`.

| Check on the consolidated tree (bb.subtitle 1.1.0, Rules-only private Semantic) | Result |
|---|---|
| every gated step (selftest, bench, pkg_import, dll_closure, clean_extraction, immutable_versions, product_host, semantic, negative_control) | success |
| selftest (staged layout) | 85 PASS / 0 FAIL / 0 NOT RUN |
| product-host integration (real PM, 1.5.0 trust gate, real host, asset services) | 14 PASS / 0 FAIL; product frame = layout frame (`89cbca2f…c0dc`) |
| engines/semantic component tests (incl. T09 manual overrides, T22 digest v2) | 24 PASS / 0 FAIL |
| N2 JSON escaping probe (backslashes, quote, tab) | valid JSON, exact round-trip |
| negative control (new regression tests vs accepted 1.0.2 DLL) | SEM1–SEM4 FAIL on 1.0.2 as expected → PASS |
| module imports / DLL closure | Windows system DLLs + UCRT API sets only; no loader-added import |
| `bb_subtitle.dll` (trial build) | `1ce233f4d72d555066ad3aca96320042668680d488b2a1f9c950a9fcb82081ba`, 2 919 968 B |
Optional model stays unavailable inside bb.subtitle (`bbsem_model_none.c`: path and services routes → `E_UNAVAILABLE`).
**E verdict: trial consolidation PASS** (engineering; no merge into the shared baseline).
(An intermediate API commit `2e53033c…` with the wrong tree was created and its ref deleted within a minute; nothing
references it.)

## QA4 (unchanged): FAIL
Historical QA4 (≥ 10× Tract, ≤ 110 % Tract footprint) is not relabelled. FP32 meets the owner-approved absolute
budget on CI-W only; device suitability needs the physical gates.
