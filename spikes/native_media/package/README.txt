Blueberry Lab - Phase 01R-C feasibility prototype (UNSIGNED, NOT A PRODUCT BUILD)
==================================================================================

What this is: the evidence prototype for gates G07 (CUI + Persian) and G08 (local media) of
docs/phase00. No accounts, no network features, no installer. Unzip anywhere and run; nothing is
written outside %TEMP%\BlueberryLab and the folders you choose for output.

Windows SmartScreen will warn because the files are unsigned: "More info" -> "Run anyway".
Verify the download first:  certutil -hashfile <zip> SHA256   and compare with the .sha256 file.

This zip is the USER RUNTIME (core + local media). Optional parts are separate zips that extract
into this same folder (nothing is duplicated between them):
  BlueberryLab-asr-*.zip   local Persian speech recognition (bbasr.exe + model download script)
  BlueberryLab-qa-*.zip    QA tools, synthetic fixtures and the self-test script
The app starts and works without them; "Transcribe (local)" reports that ASR is not installed.

Files
  bb_lab.exe            the lab: Text / Workspace / Agent / Subtitles, English <-> فارسی, light/dark.
                        Subtitles: open MP4/MOV/MKV/WebM, play/scrub, edit cues, timeline, styles,
                        safe-area guides, Export MP4 / SRT / ASS.
  av*.dll sw*.dll       FFmpeg n8.1.4, minimal LGPL build made for this app (licenses\FFmpeg-*.txt)
  fonts\                UI fonts (Inter 4.1, Vazirmatn 33.003; OFL)
  subtitle_fonts\       subtitle font library (Regular+Bold); "Import font" adds yours here
  run_benchmark.cmd     benchmark JSON for your machine:   run_benchmark.cmd C:\path\your_video.mp4
  hw_diagnostics.cmd    hardware decode/encode diagnostics: hw_diagnostics.cmd C:\path\your_video.mp4

Options (environment variables, for testing)
  BB_HWDEC=auto         hardware video decode for preview/export (default: software)
  BB_ENCODER=<name>     force an export encoder, e.g. libopenh264 (CPU) or h264_nvenc
