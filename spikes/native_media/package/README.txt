Blueberry Lab — Phase 01A feasibility prototype (UNSIGNED, NOT A PRODUCT BUILD)
==============================================================================

What this is: the evidence prototype for gates G07 (CUI + Persian), G08 (local media),
G09 (Persian ASR) of docs/phase00. It is not Blueberry, has no accounts, no network
features and no installer. Unzip anywhere and run; nothing is written outside
%TEMP%\BlueberryLab and the folder you choose for test output.

Windows SmartScreen will warn because the files are unsigned: "More info" -> "Run anyway".
Verify the download first:  certutil -hashfile <file> SHA256  and compare with SHA256SUMS.txt

Programs
  bb_lab.exe          the interactive lab: Text / Workspace / Agent / Subtitles pages,
                      English <-> فارسی switch, light/dark theme. Subtitles page: open an
                      MP4/MOV, play/scrub, edit cue text, drag cues/words on the timeline,
                      style controls, safe-area guides, Export MP4/SRT/ASS.
  bbmedia.exe         media engine CLI + self-test (probe, decode, seek, export, store crash test)
  bbasr.exe           local Persian speech recognition (whisper.cpp), needs a model (MODELS.md)
  ui_text_probe.exe   automated CUI Persian text editing checks (writes PNG evidence)
  ffmpeg.exe/ffprobe.exe  FFmpeg LGPL build used only to generate synthetic test fixtures

Quick start
  1. Double-click run_selftest.cmd           -> results in .\selftest_out\  (about 2-5 minutes)
  2. Double-click bb_lab.exe                 -> try the pages; see WINDOWS_VALIDATION_GUIDE.md in the PR
  3. Optional: models\download_models.ps1    -> then "Transcribe (local)" on the Subtitles page
  4. Optional: run_benchmark.cmd             -> benchmark JSON for your physical machine

Licenses are in .\licenses\. FFmpeg is LGPL-2.1-or-later/LGPL-3 (version3 build), dynamically
linked; the corresponding source is FFmpeg n8.1.4 (see licenses\LICENSE-FFmpeg-LGPL.txt and
DEPENDENCY_LICENSE_INVENTORY.md in the PR for the exact build and source links).
