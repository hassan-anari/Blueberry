# Phase 01R-C — Updated ADR proposals
Revision 0.1.0 | 2026-12-06 | Agent A. Supersedes the listed parts of `../ADR_PROPOSALS.md` (Phase 01A, preserved unchanged).
All remain **PROPOSED** until the owner accepts them; physical-hardware evidence is NOT RUN unless stated.

## ADR-A04 (revised) — Own minimal LGPL-2.1 FFmpeg, built from pinned source, implemented
**Status change:** proposal → implemented in the feasibility spike (`spikes/native_media/ffmpeg/`).
**Decision.** FFmpeg n8.1.4 (`b591b1fc`) built by `build_ffmpeg.sh` from `deps.lock` (every source cloned at a tag, commit verified),
`--disable-everything --disable-autodetect`, explicit component list derived from the code (MINIMAL_FFMPEG_BUILD §2), no
`--enable-version3`, no GPL, no non-free, no network, no programs, no avdevice. External libraries are linked **statically into
the FFmpeg DLLs** (libass, HarfBuzz, FriBidi, FreeType, dav1d, zlib, libvpl dispatcher) so the install has exactly six FFmpeg DLLs
and no other third-party DLL; FFmpeg itself stays dynamically linked and replaceable (LGPL). CI caches the prefix keyed on the
hash of the script + lock file.
**Consequences.** Package size driven by our component list, not a general-purpose build; libass uses only the app's font folder
(no fontconfig/DirectWrite scan); adding a codec is a one-line, reviewed change that rebuilds FFmpeg in CI (~30–40 min, then cached).

## ADR-A05 (revised) — Encoder policy
**Decision.** Preference NVENC → AMF → QSV → Media Foundation (`h264_mf`, Microsoft software MFT when no hardware MFT is requested).
Selection is probed **once per process** and stops at the first encoder that encodes test frames (`bb_select_encoder`), instead of
opening every candidate on every export (Phase 01A loaded every vendor runtime per export). If the selected encoder refuses the
real export size/session, the export walks the remaining candidates (still ending at the OS software encoder). OpenH264 built from
source is **not** shipped (patent coverage, inventory §3) — this resolves the Phase 01A inconsistency where the binary contained it.
`BB_ENCODER=<name>` forces an encoder for QA. Windows N editions without the Media Feature Pack have no CPU H.264 encoder → export
reports "no H.264 encoder available" (documented limitation).

## ADR-A11 (new) — Preview presentation: frame-identity invalidation, media-clock scheduling
**Decision.** The preview texture is updated only when the identity of the displayed image changes: `(pipeline generation, image
serial)` where the generation bumps on any re-open (video source change, style revision) and the serial is issued by the preview
pipeline per new output image (unique across pipelines). Texture size changes re-create the texture. During playback the next frame is
requested with a wake-up at the next frame's pts (media clock = wall clock anchored at the media position); paused, minimized, or
on another tab no decode, filter, upload or redraw happens. Style edits are coalesced (≤ 1 pipeline re-open per 100 ms).
Requires the one-line CUI patch BB-CUI-002 (`cui_image_update` must not request another frame when called while a frame is being built).

## ADR-A12 (new) — Hardware decode: opt-in with measured evidence, download-to-system-memory
**Decision.** D3D11VA → DXVA2 (→ CUDA where an NVDEC hwaccel exists in the build; not in this build) per stream with per-frame path
counting (`hw_frames`/`sw_frames`), recorded fallback reason, and frames downloaded into system memory before the shared
preview/export filter graph (no zero-copy redesign). Default **off** (software decode, deterministic) until owner hardware shows
(a) `hardware_decode_demonstrated=true`, (b) hw-vs-sw export PSNR ≥ 35 dB, (c) a throughput or CPU benefit. Enable with
`BB_HWDEC=auto`. The default D3D11 adapter is used (no forcing of the discrete GPU); Windows' per-app GPU preference applies.

## ADR-A13 (new) — Distribution split: runtime / optional components / QA
See MODULAR_RUNTIME_BOUNDARIES. User runtime contains no CLI tools, no fixture generator, no ASR runtime and no duplicate fonts;
QA tools and the ASR runtime are overlays that never duplicate a runtime file.

## CUI patch maintenance strategy (BB-CUI-001 and BB-CUI-002)
| Patch | Size | What | Upstream status |
|---|---|---|---|
| `0001-textarea-rtl-shaping.patch` (BB-CUI-001) | +110 lines in `src/cui_textedit.c` | shaped, bidi-ordered multi-line text area for RTL/mixed lines (Latin-only LTR lines keep the original path) | not upstream; CUI docs list RTL text areas as unsupported |
| `0002-image-update-no-redraw-in-frame.patch` (BB-CUI-002) | 1 line in `src/cui_widgets.c` | no extra frame request for texture updates made inside a frame | not upstream; small, generic fix suitable for an upstream PR |

Procedure on every CUI upgrade:
1. Bump `BB_CUI_COMMIT` in `cmake/BBDeps.cmake`; `FetchContent` applies the queue with `git apply` and **fails the build** if a hunk does not apply (no fuzz).
2. If a hunk fails: rebase the patch on the new commit (both are isolated to one function each), regenerate with `git diff`, keep the BB-CUI-00x comment markers.
3. Re-run the pinned behaviour tests: `ui_text_probe` TA-* (6) and SL-* (12) for BB-CUI-001; `bb_lab --bench-media` (playing: frames/s ≈ uploads/s ≈ video fps; paused steady state: 0 frames/s) for BB-CUI-002.
4. Record the new pin and test run in DEPENDENCY_LICENSE_INVENTORY and GATE_REGISTER.
5. Upstreaming: offer BB-CUI-002 as-is and BB-CUI-001 as an RTL text-area feature to `yappologistic/CUI`; delete a patch from the queue when the pinned commit contains the equivalent change (the tests above prove it).
Owner: agent A until Phase 02 assigns the desktop shell; patches are MIT like CUI.
