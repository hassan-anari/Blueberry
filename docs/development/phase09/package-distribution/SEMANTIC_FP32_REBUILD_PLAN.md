# PH09-PKG-I02 — E. Semantic FP32: deterministic re-issue plan (NOT executed)

Status: **plan only**. No rebuild, no model run and no new inference claim was made. Execution needs an explicit owner
authorization on #105 (decision D-FP32 option a). Rules stays the default; FP32 stays unavailable in product builds.

## E.1 Why
All accepted FP32 binary identities are lost (PACKAGE_INVENTORY.md A.3): the static ORT `5ce3f3fa…` lived only in the
Actions cache `ort-static-1.32.0-mt-v1` (evicted). Plugin `e9cb84df…` and payload `84a0486d…` were never uploaded. Those
identities can never be reproduced byte-for-byte (PE timestamp, `.rdata`, MinGW non-determinism), so they are retired
as **historical, unrecoverable** and are never substituted. The text evidence of their measurement is preserved
(D-EV, `ph09-engineering-evidence-semantic-fp32-run48616018911`).

## E.2 New identities (names fixed in advance; digests unknown until the authorized run)
| Component | New identity | Determinism measure |
|---|---|---|
| Static-CRT ONNX Runtime | `bb_onnxruntime_mt.dll` from ORT 1.32.0 source `fab30a46…` + deps.txt `55d7f2e1…`, label `1.32.0-bb.2` (bb.1 = the lost `5ce3f3fa`) | MSVC `/Brepro` (compiler + linker), `/pathmap:<src>=ort`, `/experimental:deterministic`, no PDB GUID in the image (`/DEBUG:NONE` or `/PDBALTPATH:%_PDB%` with a fixed name), fixed `SOURCE_DATE_EPOCH`, same VS toolset pinned by version |
| Provider plugin | `bbss_ort.dll`, label `plugin 1.0.1` | MinGW `-Wl,--no-insert-timestamp`, `-ffile-prefix-map`, `-frandom-seed=<file>`, static libgcc/winpthread as today |
| Runtime package | `runtime.semantic-ort` `1.32.0-bb.2` (first issued manifest; #105 D3) | deterministic zip (existing `make_runtime_bundle`/I1 rules), `licenses/` added (E.5) |
| Model package | `bb.semantic.shenavasanj-fp32` `1.0.1` (test trust); content pin `189cd1a5…` unchanged | existing I1 determinism (built twice, byte-identical) |

The production identities of #105 D4/E1 remain separate (production signing creates new manifests again).

## E.3 Single verified run (prevents recurrence)
One workflow run, mode `produce`, refuses to start unless `ISSUANCE_AUTHORIZATION` is a #105 comment URL (pattern of
`phase05-director-studio.yml` issuance gate). Jobs:

1. **build-A** and **build-B** (two fresh `windows-2025` runners, no cache restore for ORT or plugin): build ORT and the plugin.
   Each uploads its binaries **immediately** as `semantic-fp32-binaries-{A,B}` (`retention-days: 90`, `compression-level: 0`).
   A cache may still be written to save time, but it is never the only copy and is never read by `produce`.
2. **compare**: download A and B **by artifact id**, require byte-identical DLLs (`/Brepro` proof). On difference: FAIL,
   nothing is issued, and both are kept as evidence.
3. **package**: from the A bytes, build the runtime payload + manifest (test trust) and the model package (weights fetched
   from the upstream pin, verified against `189cd1a5…`, never uploaded). Upload **only** the runtime package
   (`semantic-fp32-runtime-1.32.0-bb.2`, binaries + manifest + sig + licences). The model archive is recorded by digest only.
4. **measure**: download the runtime package **by artifact id**, verify its digest, install it through the real package
   manager, and run the frozen J3 / Q1 / Q2 / I1 checks unchanged (same criteria, no budget change). The measured bytes are
   therefore provably the preserved bytes.
5. **preserve**: the `ph09-pkg-preserve.yml` pattern, in the same run: a bundle of the runtime-package artifact, the A/B
   binaries and the evidence artifact, with outer + inner digests. Then a recovery drill (`recover_from_bundle.py
   --pin`) on that bundle. The pins go into `packaging/distribution/package-inventory.v1.json` in the records commit.
6. **evidence**: a separate text-only artifact (J3, Q1/Q2, identities, SHA256SUMS). Deliverable and evidence are never combined.

Fail-closed rules: any upload failure, digest mismatch, A≠B, or a recovery-drill failure fails the run and issues nothing.
A rerun issues nothing new under an existing version.

## E.4 Exit criteria (finite)
- [ ] Owner authorization comment on #105 (D-FP32 a)
- [ ] A = B byte-identical for both DLLs
- [ ] Runtime package artifact, preservation bundle and recovery drill all green in one run. Pins recorded.
- [ ] J3 26/26, Q1/Q2, I1 on the preserved bytes (targeted acceptance, reusing the frozen criteria)
- [ ] Notices present in the payload (E.5). D1/D2/D3 in #105 then name the new digests.
Out of scope: quantization, model changes, architecture changes, production signing, activation.

## E.5 Notices for the new payload (texts already captured, no accepted bytes changed)
`packaging/distribution/notices/onnxruntime-1.32.0-fab30a46/` holds ORT `LICENSE` and `ThirdPartyNotices.txt` at the
exact source commit. `rust-std-1.100.1/` is not needed for the ORT route. The MinGW runtime texts (GPL-3.0 + GCC
exception, winpthreads) are in `engines/media/packaging/licenses/`. The model LICENSE (Apache-2.0) is captured at
`models/ShenavaSanj-v1.0-c1f2c771-LICENSE`. Static MSVC CRT terms (#105 C2) and weights rights (C1) remain owner/counsel decisions.
