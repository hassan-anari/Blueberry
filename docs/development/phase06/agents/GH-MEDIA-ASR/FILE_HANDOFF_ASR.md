# File-level handoff to the ASR owner (PH06-GH02 Stage 2, CR-002 plan 4.2)

`phase06/asr` is not edited. The accepted ASR sources (PR #46 head `d623737e`, tested `4a96d3b9`) were incorporated into
`phase06/media-asr-integration` unchanged; the adoption delta is applied there in exactly these files:

| File | Change |
|---|---|
| `engines/asr/src/assets.rs` (new) | model packs through the 1.5.0 host asset services: `asset_list("asr-model")`, exact `asset_acquire` (id + version + manifest SHA-256, never substituted), inventory, streaming verified reads (`asset_file_read`, no whole-file view), `PackFs` over a lease (F2 read-once rule kept) |
| `engines/asr/src/abi.rs` | size-gated `bbf_host_api.module_ctx/services`; mirrors of `bbf_host_services_v1`, `bbf_asset_ref/info/view`, `bbf_error`; x64 size asserts (host API 72, services 96, asset ref 56) |
| `engines/asr/src/lib.rs` | `MODULE_ID` "module.asr" (= package id, 1.5.0 pm); version 1.1.0; feature `pinned_model`; model source = host services when offered (legacy packages-root scan only on a pre-1.5 host); resident model's lease held (instance-owned, account 3) and released on model switch and in `destroy()` |
| `engines/asr/src/request.rs` | optional `model_pin` {package_id = model_package_id, version, manifest_sha256} |
| `engines/asr/src/catalog.rs` | `check_sizes_listed` (descriptor files present in the host-verified inventory) |
| `engines/asr/packaging/engine_manifest.json` | module_id module.asr, version 1.1.0, feature pinned_model, `consumes: ["asr-model"]` |
| `engines/asr/packaging/make_packages.py` | module version 1.1.0; engine manifest packed as `engine.manifest.json` (1.5.0 pm). Model packages unchanged (byte identity checked in CI) |
| `engines/asr/Cargo.toml`, `Cargo.lock` | crate version 1.1.0 |
| `engines/asr/harness/bba_main.c`, `tests/pkgprobe/asr_pkg_probe.c` | expected id/version module.asr 1.1.0 |
