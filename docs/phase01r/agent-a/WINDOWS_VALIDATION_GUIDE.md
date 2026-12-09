# Windows validation guide — Blueberry ASR Lab (Phase 01R-A)

Owner-hardware status: **NOT RUN**. Everything below is what the owner can do on their own Windows 10/11 x64 PC; no
development tools, Python, browser runtime or installer are needed.

## 1. Get the build
1. Open the Draft PR's final CI run (link in the PR description) → *Artifacts* → `BlueberryASRLab-phase01r-a-win64`
   (GitHub sign-in required to download Actions artifacts; retention 30 days).
2. The download contains `BlueberryASRLab-phase01r-a-win64.zip` and `.zip.sha256`. Check it in PowerShell:
   `Get-FileHash .\BlueberryASRLab-phase01r-a-win64.zip -Algorithm SHA256` — must equal the value in the `.sha256` file
   and in the PR description.
3. Unzip anywhere (e.g. `C:\BlueberryASRLab`). The build is **unsigned**: SmartScreen may show "Windows protected your
   PC" → *More info* → *Run anyway*. `SHA256SUMS.txt` inside lists every file.

## 2. Self-test (1 minute)
Double-click `run_tests.cmd`. Expected last line: `RESULT bb_asr_tests 32 PASS 0 FAIL`, followed by one JSON line per engine
plugin (tinyasr, tract-ctc, vosk, whisper.cpp).

## 3. Install models
Online: double-click `run_install_recommended.cmd` (downloads from upstream and verifies SHA-256), or for a single pack:
```
bbasr.exe packs catalog
bbasr.exe packs install asr.fa.shenava-rizeh-v1.5-tzf
bbasr.exe packs install media.ffmpeg-lgpl-win64        (needed only for video / non-WAV input)
```
Offline / already downloaded: put the files listed for the pack in `catalog.json` (exact names) in a folder and run
`bbasr.exe packs import <ID> <FOLDER>`. Wrong or modified files are rejected with the expected and actual SHA-256.
Remove: `bbasr.exe packs remove <ID>`. After installation, no network access is used.

| Pack | Download | Notes |
|---|---|---|
| asr.fa.shenava-rizeh-v1.5-tzf | 36.8 MB | tinyasr engine, GPL-3.0 |
| asr.fa.shenava-rizeh-v1.6-tzf | 36.8 MB | tinyasr engine, GPL-3.0 |
| asr.fa.tinyasr-en-fa | 32.0 MB | tinyasr engine, GPL-3.0 |
| asr.fa.shenava-rizeh-v1.0-tract-int4 / -int8 / -fp32 | 40.0 / 49.0 / 116.8 MB | tract-ctc engine, Apache-2.0 per card (see GATE_REGISTER) |
| asr.fa.shenava-rizeh-pizeh-v1.0-tract-int4 | 14.5 MB | tract-ctc engine |
| engine.vosk-runtime-win64 + asr.fa.vosk-small-fa-0.42 | 14.9 + 53.4 MB | Vosk |
| asr.fa.whisper-large-v3-turbo-q5_0 | 574 MB | Phase 01A baseline |
| media.ffmpeg-lgpl-win64 | 81.6 MB | FFmpeg LGPL worker (video → audio) |

## 4. Use the lab
`run_lab.cmd` (or `bb_asr_lab.exe`). The language button (فارسی / English) switches for the Persian (Vazirmatn, RTL) or English (Inter) UI.
1. *Open* a local audio or video file (video and non-WAV audio need the media pack).
2. Pick an installed model (or *Download* / *Import folder…* a missing pack): engine, model version, size and capabilities are shown.
3. Optional: paste the reference transcript → WER/CER are shown; without a reference no WER is shown.
4. *Transcribe* (or tick several models and *Compare selected* to run them one after another). Progress, *Cancel*, processing time, RTF and
   peak memory are shown; the window stays responsive (inference runs on a worker thread).
5. Inspect segment and word timestamps; compare transcripts side by side; *Export* TXT / SRT / JSON.

## 5. Owner comparison workflow (what we need back)
For 3–5 of your own rights-cleared Persian recordings (ideally: colloquial speech, a 3-minute talk, a clip with numbers/prices and
English words, a noisy one):
1. Write the correct transcript into `name.txt` (UTF-8) next to `name.wav`/`.mp4`.
2. `run_compare.cmd name.mp4 name.txt` → `out\<pack>.txt|.srt|.json` per model plus WER/CER/RTF/memory printed.
3. Send back the `out` folder (or just the printed lines) and your subjective verdict per model, especially on subtitle timing
   in the SRT (play it in a video player).
Until this is done, **owner-hardware performance and owner-speech quality are NOT RUN**.

## 6. Known limitations
Unsigned; feasibility UI, not product UI; CPU only; Vosk and Whisper are comparison engines only; Whisper is slower than real time on 4-core CPUs.
