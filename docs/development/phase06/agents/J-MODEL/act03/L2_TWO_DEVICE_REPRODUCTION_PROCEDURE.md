# PH06-SEM-ACT03 — L2 local model construction: two-device reproduction procedure (owner-run)

Status: **procedure only; not executed.** CI proves the deterministic packaging **mechanics** on fixtures only
(`engines/semantic/packaging/test_l2_deterministic.py`: identical archive, manifest and signature bytes across two
processes and across Linux and Windows). That is **not** evidence that the real FP32 conversion and package are
reproducible on two devices; no real weights were downloaded or used in CI, and none may be.

## What changed (implemented)

- `make_packages.py --deterministic`: ZIP_STORED; entries in sorted byte order of their names; one fixed timestamp
  (2026-01-01 00:00:00); create_system 3, versions 20; fixed attributes; no extra fields, no comment. Default mode
  (DEFLATE) unchanged, so existing TEST packages and `1.0.0-bb.1` keep their format.
- `build_local_model_package.py --deterministic --version V`: refuses without a new version (≠ `1.0.0-bb.1`), and
  refuses unless the upstream `LICENSE` is pinned in `engines/semantic/model/PIN.txt`
  (`sha256 LICENSE <sha256> <bytes>`, an owner step) so that every packaged byte is pinned.
- Content pins unchanged and still enforced before anything is emitted: FP32 ONNX
  `189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2`, vocab
  `8d960672ac78c1c4c7adcf44dcfe0a4a4073f24ae575fd4ad6b8c7c8d5493a3c`.

## Procedure (two devices, D1 and D2, different OS if possible)

0. Owner pins the upstream `LICENSE` of `Reza2kn/ShenavaSanj-v1.0 @ c1f2c771…` in `PIN.txt` (reviewed commit).
1. On each device: clean checkout of the same reviewed commit; the pinned conversion toolchain (torch 2.15.0,
   transformers 5.26.0, tokenizers 0.23.3, onnx 1.23.2, onnxruntime 1.32.0; the builder refuses other versions)
   installed by the owner.
2. Work and output folders **outside** any git work tree (the builder refuses otherwise).
3. Run `python engines/semantic/packaging/build_local_model_package.py --work <W> --out <O> --deterministic --version
   1.0.0-bb.2` (the version is the owner's choice; it must be new).
4. Record on each device: `sha256` of `<O>/bb.semantic.shenavasanj-fp32-1.0.0-bb.2.zip`, `.manifest.json`, and the
   five payload files (ONNX, vocab, descriptor, LICENSE, PROVENANCE), OS, Python, toolchain versions.
5. **Pass** = identical ONNX (= content pin), identical archive digest and identical manifest digest on D1 and D2.
   A different ONNX digest is a conversion non-determinism (the builder already refuses a non-pinned ONNX); a
   different archive/manifest digest with identical files is a packaging defect — report it, do not sign.
6. Only after a pass: the manifest bytes are the input of the `prod-bb-model-1` signature (OWNER_DECISION_PACKAGE.md
   §4–5). The signed manifest then lets any user's local build be verified by the package manager without a device
   key; the weights never leave the user's device.

Nothing from steps 3–5 (weights, archives) may be uploaded to GitHub, CI, caches or releases (G11).
