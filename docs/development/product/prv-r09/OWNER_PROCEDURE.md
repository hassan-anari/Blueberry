# PRV-R09 — Owner procedure: real model acquisition, preparation and inference in the installed product

Engineering build, TEST trust. Not a release, not production signed. This procedure uses **real weights on the owner's own
machine only**; nothing here uploads, caches or publishes weights (G11). The CI evidence of this task is FIXTURE evidence
and does not establish real-weight reproducibility, FP32 acceptance or Persian quality.

## 0. What changed for the user
- No Python, Git, gh, PowerShell, repository checkout, token or command line is needed to obtain the three ASR model packs
  or to build the Semantic FP32 model package.
- Settings → **Packages & resources** → **Models prepared on this device** lists the existing accepted models:
  `bb.asr.fa.shenava-rizeh-v1.5` 1.5.0 (default), `bb.asr.fa.tinyasr-en-fa` 2026.12.5 (fallback),
  `bb.asr.fa.shenava-rizeh-v1.6` 1.6.0 (optional), `bb.semantic.shenavasanj-fp32` 1.0.0-bb.1 (optional).
- Each row shows the state (Not installed / Paused, can resume / Installed / Another version installed / Not available
  yet + reason), the download size, the free space needed while preparing, the declared licence, and what else is
  needed to *use* it. **Download and prepare** opens a consent dialog (size, sources, free space); only **confirm**
  starts one Job Center job holding a network grant for that job only.
- The job downloads the pinned upstream files (resumable, SHA-256 + exact size), fetches the pinned CPython 3.12.10
  embeddable runtime from python.org (SHA-256 pinned; Semantic additionally the hash-pinned conversion wheels into an
  isolated app-owned environment under `%LOCALAPPDATA%\Blueberry\cache\prep`), runs the UNCHANGED repository tooling
  offline, checks the exact identity (ASR: issued manifest digest; Semantic: content pins `189cd1a5…`/`8d960672…`),
  installs through the existing package manager, then deletes the work files (weights remain only inside the package
  store). Cancel keeps verified/partial downloads; **Resume** continues; **Discard partial download** and
  **Remove preparation tools** clean up.

## 1. Preconditions (outside R09)
- Installed engineering build from the integration of this wave with `BB_ENG_MEDIA_WORKFLOW=ON` and
  `BB_ENG_SUBTITLE_STUDIO=ON` (the TEST keys of the issued ASR packs and of the locally built Semantic model are only
  trusted there; a production build refuses them and the job fails truthfully as untrusted).
- ASR packs declare the dependency `module.asr >=1.0.0`; the row stays **Not available yet — install first: module.asr**
  until the engine module (and, for use, `runtime.ffmpeg-min` + `module.media`) is installed through the shared catalogue
  (R03) or the Package Manager import (R02). R09 never installs engine/module/runtime packages itself.
- Semantic FP32 use additionally needs `runtime.semantic-ort` 1.32.0-bb.2 and `bb.subtitle` 1.2.0-eng.1 (catalogue, R03);
  the model itself can be prepared before them (the row lists them under "To use it you also need").
- Windows 10/11 x64. Free space: ASR ≈ 205 MB while preparing (≈ 48 MB download incl. the 11.1 MB runtime);
  Semantic ≈ 4.2 GB while preparing (≈ 875 MB download: 655 MB snapshot + 208 MB wheels + 11 MB runtime), several GB of
  memory during conversion (not measured by R09).

## 2. ASR (A) — real acquisition, preparation and transcription
1. Packages & resources → Models prepared on this device → `bb.asr.fa.shenava-rizeh-v1.5` → **Download and prepare** →
   confirm. Expected: one Job Center row "Prepare model" with stages *Getting the preparation runtime → Downloading the
   model → Building the package → Verifying → Installing → Cleaning up → Done*; final note "Model installed…".
2. The row shows **Installed**; the Installed packages list shows `bb.asr.fa.shenava-rizeh-v1.5` 1.5.0 with manifest
   `17bfef4a3307f8ee82a93100f76d5fb6fb9e471b4db7b4aa95ffd48d6fbcc1b9` (the issued identity; a different build would have
   been refused before installation).
3. Repeat for 2026.12.5 / 1.6.0 if wanted (`760bd60d…`, `7d9cd9fe…`).
4. Media → import a short Persian clip → choose the model explicitly → transcribe. Nothing loads before that request.
5. Negative checks: cancel during download → **Paused, can resume** → Resume completes; disconnect the network →
   failure message, no install; Discard partial download removes `cache\prep\j\…`.

## 3. Semantic FP32 (B) — real local preparation
1. Same panel → `bb.semantic.shenavasanj-fp32` → **Download and prepare** → confirm (≈ 875 MB).
   Prerequisite (PRV-R09-D02 C): the **Microsoft Visual C++ Redistributable (x64) 14.44 or newer**, installed by the owner from
   Microsoft's permalink https://aka.ms/vc14/vc_redist.x64.exe (administrator/UAC; Blueberry never installs or elevates).
   Without it the panel shows the item *blocked* with that link and nothing is downloaded. Record the installed version
   (`C:\Windows\System32\msvcp140.dll` → Properties → Details).
   Stages: *Getting the conversion tools* (CPython runtime + 46 pinned wheels incl. torch 2.15.0+cpu, transformers 5.26.0,
   tokenizers 0.23.3, onnx 1.23.2, onnxruntime 1.32.0; no msvc-runtime wheel) → *Downloading the model* (pinned
   snapshot `Reza2kn/ShenavaSanj-v1.0@c1f2c771…`, every file per `engines/semantic/model/PIN.txt`, LICENSE pinned) →
   *Building the package* (the unchanged `build_local_model_package.py --skip-download` → `reference.py --export`) →
   *Verifying* (ONNX `189cd1a5…`, vocab `8d960672…`) → *Installing*.
2. If the exported ONNX differs from the frozen content pin on this machine, the job ends with the procedure's own
   **REFUSED** text and nothing is installed (no substitution). Record that outcome; it is a real finding, not a defect of
   the mechanism.
3. After `runtime.semantic-ort` and `bb.subtitle` 1.2.0-eng.1 are installed (R03), Subtitle Studio → Optional shows the
   model as installed; tick the opt-in and choose FP32 explicitly on a document (unchanged INT06 procedure §3 items 1–6).
4. The conversion toolchain is removed after success (≈ 0.8 GB); **Remove preparation tools** clears anything left.

## 3a. Data folder and Windows paths (PRV-R09-D02 A/B)
- Preparation works under the data folder this run was started with (`<data>\cache\prep`, beside `<data>\packages`):
  the default per-user folder, the portable folder, or `--data-root`. Repeat §2 once with `blueberry --data-root
  D:\BB Test Root` and confirm the package appears in *that* profile's Packages list only.
- Deep data folders: with Windows long paths disabled, a data folder whose preparation folder is longer than the item's
  budget shows the item *blocked* with the exact allowed length and nothing is downloaded; with long paths enabled
  (`LongPathsEnabled = 1`) the same folder prepares. The preparation folder itself may not exceed 228 characters.

## 4. What to record (Issue #136, PRV-002)
OS build, Microsoft Visual C++ Redistributable version, LongPathsEnabled, the data folder used, free space before/after, each job's outcome and duration, the installed manifest digests (ASR) and the
content-pin outcome (Semantic), Task Manager memory during conversion, cancel/resume behaviour, and whether ASR/FP32
inference ran. Physical A1–A10, B1 stay open until measured on RD-A/RD-B; historical QA4 stays FAIL.
