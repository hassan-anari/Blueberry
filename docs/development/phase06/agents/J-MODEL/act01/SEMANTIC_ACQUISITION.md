# PH06-SEM-ACT01 — Semantic FP32 acquisition (Personal V1, engineering trust)

Status: **record reconstructed in PH06-SEM-ACT02 from the committed implementation and CI evidence only.** The previous
agent reported unpushed local documents; they were **not** available in this session and nothing here claims to recover
them. Every statement below cites a committed file or a CI run. Not admitted, not promoted, not signed.

Branch `phase06/semantic-personal-activation`; baseline `c0de64948a03d074f7ad5817adcf0e39ba2f88e2` (promoted, not
reopened). Implementation commits: `64edcf46` (ACT01 path), `38bd96b4`, `8e680fb8`, ACT02 fixes (see `ACT01_RESULTS.md`).

## 1. What is acquired, and how

| Package | Identity used by the activation path | Source of the bytes | Trust in this branch |
|---|---|---|---|
| `runtime.semantic-ort` 1.32.0-bb.2 | manifest `83129ba3db8b24d248f6c3e23fd237bcd72dd2e66608c139624b891e1fec630d` (D4 pin, `bbsem_pins.h`; `src/ui/bb_semantic_opt.c` `PINS`) | restricted Draft Release 479658993, recovered **files only, outside the workspace** by `packaging/distribution/release_store.py recover` in CI; never in Git, caches or artifacts | engineering TEST key `test-j-semantic-runtime` |
| `bb.semantic.shenavasanj-fp32` 1.0.0-bb.1 | content pins ONNX `189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2`, vocab `8d960672ac78c1c4c7adcf44dcfe0a4a4073f24ae575fd4ad6b8c7c8d5493a3c` | built **on the user's machine** by `engines/semantic/packaging/build_local_model_package.py` from the pinned upstream snapshot with the unchanged `reference.py`; refuses an output folder inside a git work tree | engineering TEST key `test-j-semantic-model` (local trust path L2 is a proposal, `SEMANTIC_TRUST_CEREMONY_PROPOSAL.md` §3) |

Sizes disclosed before installation (from the manifests, `FP32_INSTALL_HANDOFF.md` §1, decimal MB): about 609 MB to
transfer, 675 MB on disk; memory up to about 1.6 GB while analysing (CI M1 1 564.0 MiB, measured on CI hardware, not a
physical-device figure). **M4 1 752.0 MiB stays CALCULATED** and is never shown as measured. **Historical QA4 stays FAIL.**

## 2. Installation route (user-initiated, no download from the app)

`engines/semantic/activation/bbsem_install.{h,c}` over the existing package manager (`bbf_pkg_*`), driven by the
Studio Optional card (`src/ui/bb_semantic_opt.c`):

1. **Plan** (`bbsem_install_plan_from`, "Check folder"): reads the runtime manifest and the model manifest from the
   user's folder; refuses unless the runtime manifest digest equals the pin and the model carries the content pins;
   computes download / installed / required bytes from the manifests (no guess). Refusal = nothing installed.
2. **Disk preflight**: free space on the package store's volume ≥ required bytes, else `BBF_E_DISK_FULL` with figures.
3. **Install** ("Install"): ONE Job Center job, owner `bb.semantic`, title `sem.job.install`, cancellable from its row;
   the real package manager verifies signature, archive and every file; progress reported to 100 %.
4. **Cancel / failure recovery**: a cancelled or failed run removes what that run added (no half install; H04).
5. **Removal** (`bbsem_install_remove`): refused while a request runs; model first, then runtime. A process-lifetime
   runtime (`unload_policy "process"`) produces one of two truthful `BBF_E_BUSY` outcomes, told apart by the registry
   (ACT02): still active → "remove again after a restart"; committed but files still mapped (Windows) → "deleted when
   Blueberry next starts" (the package manager's open-time recovery finishes it; R30–R33).

Nothing is downloaded, loaded, leased, reserved or submitted at launch or workspace restore (U01, H11/H12, R11/R12).

## 3. What is not acquired here

No weights in GitHub, CI artifacts, caches or releases (restricted boundary job in every ACT01 run). No production
signature, no production trust root, no new engine issuance, no product activation (owner gates E1–E5).
