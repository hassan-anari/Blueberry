# Phase 01R-C — Hardware acceleration report
Revision 0.1.0 | 2026-12-06 | Agent A. Code: `src/media/bb_media.c` (`hw_attach`, `hw_download`, `bb_select_encoder`,
`bb_hw_diagnose`), `apps/bb_lab.c --hwdiag`, `tools/bbmedia.c hwdiag|export --hwdec`.
**Physical GPU validation: NOT RUN** (CI VMs have no GPU). Owner command: `hw_diagnostics.cmd your_clip.mp4`.

## 1. What is in the build and why
| Path | In minimal FFmpeg | Runtime dependency | Justification |
|---|---|---|---|
| D3D11VA decode (H.264, HEVC, VP9, AV1) | hwaccels `*_d3d11va`, `*_d3d11va2` | `d3d11.dll` (OS), loaded on use | primary Windows decode API on NVIDIA/Intel/AMD, Windows 10+ |
| DXVA2 decode | hwaccels `*_dxva2` | `dxva2.dll`, `d3d9.dll` (OS) | fallback for drivers/adapters without D3D11 video; tiny |
| NVDEC / CUDA decode | **not built** (no `*_nvdec` hwaccels) | — | D3D11VA already uses the same NVIDIA hardware; no benefit without zero-copy |
| NVENC (H.264) | `h264_nvenc` (+ nv-codec-headers n12.2.72.0, driver ≥ 550) | `nvEncodeAPI64.dll`, `nvcuda.dll` from the NVIDIA driver | owner's RTX 4050 used NVENC in Phase 01A |
| AMF (H.264) | `h264_amf` (AMF headers v1.5.0) | `amfrt64.dll` from the AMD driver | AMD GPUs/APUs |
| QSV (H.264) | `h264_qsv` + libvpl v2.15.0 dispatcher (static, ~1 MB incl. libstdc++ parts) | oneVPL/MediaSDK runtime from the Intel driver | Intel iGPU (owner machine has one); candidate for removal if `h264_mf` hardware MFT proves equivalent |
| Media Foundation (H.264) | `h264_mf` | `mfplat.dll` + MFTs (OS) | **CPU fallback** (Microsoft software MFT) on every Windows edition with Media Foundation |
| CPU decode | native H.264/HEVC/VP8/VP9 decoders, dav1d for AV1 | — | always available |
| Zero-copy (GPU frames into the filter graph / texture) | not implemented (out of scope) | — | frames are downloaded to system memory before the shared graph |

## 2. Selection and fallback
* **Decode** (`hw_attach`): per stream, try D3D11VA → DXVA2 (→ CUDA only if a hwaccel exists for the codec; none in this build) with
  the **default adapter** (`av_hwdevice_ctx_create(..., NULL, ...)`: DXGI adapter 0, i.e. what Windows assigns the app; the discrete
  GPU is **not** forced; Windows' per-app graphics preference is respected). `get_format` falls back to software per stream when the
  driver does not offer the hardware format for that profile, and records why. Every delivered frame is counted as hardware or software
  (`hw_frames`/`sw_frames`) — device initialisation alone is never reported as hardware decode. Default for preview/export: **software**
  (deterministic); `BB_HWDEC=auto` enables hardware decode in the lab, `--hwdec` in `bbmedia export`.
* **Encode** (`bb_select_encoder`): NVENC → AMF → QSV → MF; each candidate must open **and** encode 8 test frames; the first success is
  cached for the process; export walks the rest of the list if the selected encoder refuses the real size/session.
* **Without a discrete GPU** everything works on the iGPU or CPU (Media Foundation software encoder + software decode) — the CI VM is
  exactly that case.

## 3. Diagnostics output (`bb_lab --hwdiag out.json [video]`)
`adapters` (DXGI: name, vendor/device id, VRAM, software flag, LUID) · `device_init` (each hw device type: ok/error, ms, and for
D3D11VA the adapter it landed on) · `encoders_ok`, `encoders_failed` (reason per encoder), `export_encoder`, `export_encoder_skipped` ·
`video` (codec/profile/pix_fmt/size/rotation) · `decode_hw_auto` / `decode_sw` (device, hw_frames, sw_frames, frames, fps,
`fallback_reason`, `hardware_decode_demonstrated`) · `export_hwdec` / `export_swdec` (3 s export through the real graph: encoder,
frames per path, fps) · `hwdec_vs_swdec_export_psnr_db`.

## 4. Results
Source: CI-Win, GitHub `windows-2025` VM (software renderer, no GPU), run [47576232528](https://github.com/hassan-anari/Blueberry/actions/runs/47576232528), artifact `phase01rc-evidence-windows`; `bb_lab --hwdiag hwdiag_ci.json h264_1080x1920_30.mp4` (same command in the clean-environment step: `evidence/clean/hwdiag_clean.json`).

Adapters: #0 Microsoft Basic Render Driver (0x1414:0x008c, VRAM 0 MB, software=False); #1 Microsoft Basic Render Driver (0x1414:0x008c, VRAM 0 MB, software=True)

| HW device | init | ms | detail |
|---|---|---:|---|
| cuda | failed | 0.2 | Operation not permitted |
| dxva2 | ok | 8.6 | ok |
| qsv | failed | 7.4 | Unknown error occurred |
| d3d11va | failed | 3.6 | Unknown error occurred |
| amf | failed | 0.1 | Unknown error occurred |

Encoders usable: `h264_mf`; failed: `h264_nvenc:open: Operation not permitted;h264_amf:open: Unknown error occurred;h264_qsv:open: Unknown error occurred;libopenh264:not in build`; export encoder: **h264_mf**.

* `decode_hw_auto`: device=dxva2, hw_frames=0, sw_frames=240, frames=240, seconds=0.516, fps=465.5, fallback_reason=decoder did not offer dxva2_vld for this stream (profile/format unsupported by driver): software fallback, hardware_decode_demonstrated=False
* `decode_sw`: device=none, hw_frames=0, sw_frames=240, frames=240, seconds=0.508, fps=472.4, fallback_reason=hardware decode not requested, hardware_decode_demonstrated=False
* `export_hwdec`: result=OK, encoder=h264_mf, hw_decode=none, hw_frames=0, sw_frames=91, frames=90, seconds=0.851, fps=105.8, error=
* `export_swdec`: result=OK, encoder=h264_mf, hw_decode=none, hw_frames=0, sw_frames=91, frames=90, seconds=0.847, fps=106.3, error=
* `hwdec_vs_swdec_export_psnr_db`: 99.0

Interpretation: the CI VM exposes only the Microsoft Basic Render Driver. A DXVA2 device opens, but the driver offers no decode profile, so every frame is decoded in software and the diagnostics say so (`hw_frames=0`, `hardware_decode_demonstrated=false`) instead of reporting hardware decode because a device initialised. NVENC/AMF/QSV fail to open (no vendor driver); export uses the Media Foundation H.264 encoder (Microsoft software MFT) — the CPU fallback path of ADR-A05 — and succeeds.

## 5. Not run / open
* Physical NVIDIA/Intel/AMD validation of D3D11VA frames, NVENC/AMF/QSV encode and the hw-vs-sw PSNR — **NOT RUN** (owner hardware).
* Whether hardware decode reduces CPU or memory for preview at 540×960 (download + scale may cost more than software decode at 1080p) — to
  be decided from the owner's `media_bench_hwdec.json` vs `media_bench.json`; the default stays software until then (ADR-A12).
* 10-bit HEVC/HDR phone footage through D3D11VA (P010 download) — code path exists, NOT RUN.
