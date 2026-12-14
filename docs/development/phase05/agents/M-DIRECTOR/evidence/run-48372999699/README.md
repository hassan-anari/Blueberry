# Preserved evidence — run 48372999699 (tested executable `757e2da0a37efa19cf375346f1fcf5704809a813`)

Text-only copies of the safe evidence of Windows run [48372999699](https://github.com/hassan-anari/Blueberry/actions/runs/48372999699)
(11 jobs, all success), taken from the run's artifacts after verifying each artifact zip against the digest GitHub
recorded. Kept in git because the artifacts expire on 2027-01-08. No binaries, images, keys or secrets. `SHA256SUMS.txt`
lists every file here. The artifacts themselves remain the primary record (IDs and digests in TEST_EVIDENCE.md).

| Folder | From artifact | Content |
|---|---|---|
| `gpu-mem/` | `director-gpu-mem-{switch,raw,precheck,cpu,switch_pinned,raw_threads}`, `director-gpu-mem-verdict` | the six frozen-criterion series (CSV per iteration, validity JSON, provenance with backend/Mesa/mapped-GL hashes, run log) and the verdict (`NO-GO — a rule failed`) |
| `pm/` | `director-evidence-windows-pm` | real `bbf_pkg` (test trust) 17/17, test-only backend resolver (Mesa 12/12, system GL 5/5), canonical verification |
| `cpu/` | `director-evidence-windows-cpu` | `dir_tests` 194/0 (incl. F1/F3/F5/F6/F7/F11 and the handle-ownership regression), `dir_interact` 25/0, packaging 20/0, toolchain |
| `gpu/` | `director-evidence-windows-gpu` | installed R3D backend on Mesa 12/0, system GL 5/0, layout smoke 5/0, identity checks 7/0, revisions |
| `contract/` | `director-evidence-contract-outputs` | `validate_outputs` 98/0 |
| `packages/` | `director-engine-cpu-win64`, `director-asset-packs`, `director-gpu-r3d-win64` | signed manifests (bytes as produced), `packages.json`, `SHA256SUMS.txt` |

Re-check performed for PH05-M02 (no experiment re-run): `tools/director/gpu_mem_rule.py mem --min-switch 500
--expect-renderer llvmpipe` applied to the downloaded series reproduces `gpu_mem_verdict.json` exactly (JSON equal) and
the same text verdict.
