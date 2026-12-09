# PH06-J01 — Test evidence

Final executable source: **`1829bfacc33fffc56edf6b7554a3b63274d94fb2`** (branch `phase06/semantic`, Draft PR #52).
Final CI: run **[48366354570](https://github.com/hassan-anari/Blueberry/actions/runs/48366354570)** — `phase06-semantic` **SUCCESS** (attempt 1).
- convert (Linux, ubuntu-24.04): job [148526268608](https://github.com/hassan-anari/Blueberry/actions/runs/48366354570/job/148526268608) SUCCESS
- windows (windows-2025, AMD EPYC 7763, 4 logical CPUs): job [148527521815](https://github.com/hassan-anari/Blueberry/actions/runs/48366354570/job/148527521815) SUCCESS

Commits after the final executable source are documentation-only (`docs/development/phase06/agents/J-SEMANTIC/`), outside the workflow's path filter.

Evidence classes: **WIN-CI** = executed natively on the Windows runner; **LINUX-CI** = executed on the Linux convert runner; **LOCAL** = agent sandbox (Linux aarch64), not acceptance; **NOT RUN** = no execution.

## Artifacts (run 48366354570)

| Artifact | Contents | Artifact digest | Inner file SHA-256 |
|---|---|---|---|
| [bbsem-evidence](https://github.com/hassan-anari/Blueberry/actions/runs/48366354570/artifacts/16318703197) | `bbsem-evidence.zip` (all `ev/` outputs below) + SHA256SUMS | `sha256:45752fcd…cbea46` | zip `2b99f2a6ae09250ebadb3dff0728e6bc88da15d56e0d665d22f675701eb3bc09` |
| [bbsem-engineering-win64](https://github.com/hassan-anari/Blueberry/actions/runs/48366354570/artifacts/16318469007) | `bbsem.exe`, `bbsem_tests.exe`, `bb_sem_shenavasanj.dll`, `bbss_fake.dll`, `sem_pkg_probe.exe`, fake fixture, runtime engineering ZIP (no model weights) | `sha256:d07350a7…6ff0224` | zip `e16df0099b529caec3d81418ab13bec35297a4b0325286a516ba8254c12c1581` |
| [tb016-ort-comparison-plugin](https://github.com/hassan-anari/Blueberry/actions/runs/48366354570/artifacts/16318157991) | `bbss_ort.dll`, ORT MIT licence + ThirdPartyNotices (TB-016 only) | `sha256:0e3b9120…0130a8` | — |
| [semantic-references-json](https://github.com/hassan-anari/Blueberry/actions/runs/48366354570/artifacts/16312974267) | Linux references: ONNX hashes, upstream-tokenizer ids, Python-ORT FP32/INT8 scores, pip freeze | `sha256:de362365…2e00f0` | — |

Binary SHA-256 (from SHA256SUMS.txt): `bbsem.exe` `1963cf607a03669a4c2be128b50f0d2ceae66b4a510ab1f71ecf4610ccbcfb0e` (175 597 B); `bb_sem_shenavasanj.dll` `c2f6530de16413730a3b34f46d57e8351635479f106439453b1c5e8732026de9` (18 403 328 B); `bbsem_tests.exe` `f8d5c65337931b94bca38d806593318a4645c1b5089b4ae3ab77450363b14db9`; `bbss_fake.dll` `0176bd788636ee74198cf5dec0684b35dbd1a4c457b45572f76a292da56aa7f3`; `sem_pkg_probe.exe` `d97b7e2aa1829f3d298aa699fd1a2fd6985e5851f0701ffce970189b30df9f57`.

No artifact contains model weights (the assemble step fails on any `.onnx` > 1 MB, `.safetensors`, `.pt` or file > 50 MB).

## Results

| # | Requirement | Evidence | Result |
|---|---|---|---|
| 1 | Tract plugin compiles (`bail!` fix, no dependency change) | WIN-CI `cargo build --release --locked`, Rust 1.100.1 MSVC, static CRT (`ev/cargo_build.txt`) | **PASS** |
| 2 | Frozen model hashes | LINUX-CI conversion with PR #8 `reference.py`: FP32 `189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2`, INT8 `ae0fce4fb1f818bac30efeaa7af2a2c3ecc1bd47947c69a8a7e71380a3694168` = frozen pins (`ev/onnx_sha256.txt`, `int8_pin.txt`); WIN-CI re-hash of the delivered files identical (`ev/model_files.txt`); upstream snapshot verified against `model/PIN.txt`; regenerated FP32 reference vs committed PR #8 FP32 max \|Δ\| 2.98e-7 | **PASS** (hash files inspected for runs 48350987070, 48362467988 and 48366354570; all identical) |
| 3 | Native build, static, dependency closure | WIN-CI MinGW-w64 UCRT GCC 16.2.0; imports only KERNEL32/ntdll/bcryptprimitives/api-ms-win-crt-* (no libgcc, winpthread, MSYS, vcruntime) (`ev/dll_imports.txt`) | **PASS** |
| 4 | Component tests T01–T19 (fake provider) | WIN-CI `ev/component_tests.txt` 19/19; LOCAL 19/19 | **PASS** |
| 5 | Production pins reject non-pinned model | WIN-CI exit 14 = E_INCOMPATIBLE (`ev/prod_pin_rejects_fake.txt`) | **PASS** |
| 6 | Rules-only, no model/runtime, isolated folder, PATH = Windows | WIN-CI rules parity vs PR #8 Windows 115/115, 0 base mismatches, 21 examples changed by documented R1–R4; deterministic repeat (`ev/rules_parity.txt`) | **PASS** |
| 7 | Tokenizer parity vs upstream HF tokenizer | WIN-CI 115/115 + 36/36 identical ids and word maps (`ev/tokenizer_parity.txt`) | **PASS** |
| 8 | Model inference + word alignment (gating) | WIN-CI G1 native ORT FP32 vs Python ORT FP32 5e-6; G2 J4 5e-6; G3 Tract FP32 vs PyTorch FP32 5.1e-6; G4 Tract vs ORT FP32 multi-window 1e-5 (tol 1e-4); G5/G6 Tract vs ORT INT8 0.0329/0.0271; G7 Tract INT8 vs FP32 0.0338; G8 ORT INT8 vs FP32 0.0356 (tol 0.05); G9 Tract determinism 0.0; all with 0 top-word changes, 0 null mismatches, identical word lists (`ev/model_parity.txt`) | **PASS** |
| 8i | Cross-machine INT8 (informational) | I1 native ORT INT8 vs Python ORT INT8 (Linux runner) 5e-6; I2 Tract INT8 vs PR #8 Windows Tract INT8 0.0 (exact). Earlier on an EPYC 9V45 runner: 0.0307 / 0.0303 — INT8 kernels are ISA dependent, so these do not gate | RECORDED |
| 9 | Machine-assisted semantic metrics (AI-authored references, not human) | WIN-CI `ev/semantic/semantic_results.md`: Pearson vs FP32 Rules 0.769, Tract 0.9999, ORT 0.9998; P@K vs machine ref Rules 0.601, Tract 0.749, ORT 0.747, FP32 0.741 | RECORDED (not human acceptance) |
| 10 | Lifecycle with the real model | WIN-CI Tract and ORT: cancel before load E_CANCELLED; cancel during 2 200 words E_CANCELLED (0.3 / 0.8 ms); 2 of 4 admitted, 2 E_BUSY; unload refused with active work and owned results, OK after release (`ev/lifecycle_*.json`) | **PASS** |
| 11 | TB-016 benchmarks, threads 1/2/4, same inputs | WIN-CI `ev/bench/*.json`; see RUNTIME_COMPARISON.md | **PASS** (measured) |
| 12 | Repeated load/analyse/unload memory, 8 cycles | WIN-CI `ev/bench/cycles_*.json`: unload refused while owned, OK after release, every cycle; private after unload Tract 3.54→9.34 MiB, ORT 3.45→4.87 MiB | **PASS** (behaviour); growth recorded, not concluded |
| 13 | Real package manager | WIN-CI P01–P11 (`ev/pkg_probe.txt`): untrusted signer refused, test key accepted, offline import active, verify, idempotent re-import, tampered archive / altered manifest refused, bbsem loads the PM-installed package, PM removal, AUTO falls back to Rules labelled rules | **PASS** (test-trust build only) |
| 14 | Offline + clean extraction | WIN-CI outbound firewall block on `bbsem.exe`, PATH = Windows only, env scrubbed: Rules and model analysis ran (`ev/offline_clean.txt`) | **PASS** |
| 15 | Dependency licence inventory | WIN-CI regenerated, 110 crates, 0 outside allow list (`ev/license_inventory.*`) → DEPENDENCY_LICENSE_INVENTORY.md | **PASS** |
| 16 | Contract CI | `contracts-v1` on `1829bfac`: push run [48366354634](https://github.com/hassan-anari/Blueberry/actions/runs/48366354634) and PR run [48366368187](https://github.com/hassan-anari/Blueberry/actions/runs/48366368187) | **PASS** (no shared contract files changed) |

## Not run / out of scope

- Owner physical machine benchmark: **NOT RUN** (CI vCPUs only).
- Human-labelled semantic quality: **NOT RUN** (references are machine-assisted).
- Production signing, publication of the model package, `semantic@1` public capability, production activation, merge: **out of scope / not done**.
- Long soak (>8 cycles) memory behaviour: **NOT RUN**.

## Reproduce

```
# Windows acceptance (same workflow as the evidence run)
gh workflow run phase06-semantic --ref phase06/semantic -f bench_runs=7
# Local (Linux) component tests
cmake -S engines/semantic -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build
build/bbsem_tests engines/semantic/tests/fixtures build/bbss_fake.so /tmp/semtests contracts/v1/fixtures/native
# Tract plugin
cargo build --release --locked --manifest-path engines/semantic/providers/tract/Cargo.toml
# Licence inventory
python engines/semantic/ci/license_inventory.py engines/semantic/providers/tract inv.json inv.md
```
