@echo off
rem Self-test on this Windows machine (QA overlay: extract BlueberryLab-qa-*.zip into the runtime folder).
rem Uses the pre-generated synthetic fixtures in .\fixtures (no FFmpeg CLI needed). Writes .\selftest_out\
setlocal
cd /d "%~dp0"
if not exist bb_lab.exe ( echo Extract this QA zip into the BlueberryLab runtime folder first. & pause & exit /b 1 )
if not exist selftest_out mkdir selftest_out
echo [1/4] media / subtitle / store self-test...
bbmedia.exe selftest "%~dp0fixtures" "%~dp0selftest_out\media" "%~dp0subtitle_fonts" > selftest_out\media_selftest.txt
type selftest_out\media_selftest.txt | findstr /B "SUMMARY"
echo [2/4] CUI Persian text probe...
if not exist selftest_out\ui mkdir selftest_out\ui
ui_text_probe.exe "%~dp0fonts" "%~dp0selftest_out\ui" > selftest_out\ui_text_probe.txt
type selftest_out\ui_text_probe.txt | findstr /B "SUMMARY"
echo [3/4] lab screenshots (software renderer, 100/150/200%%)...
if not exist selftest_out\shots mkdir selftest_out\shots
bb_lab.exe --shots "%~dp0selftest_out\shots"
echo [4/4] lifecycle soak: 20 x import/play/export/close (window opens by itself, several minutes)
bb_lab.exe --soak 20 "%~dp0selftest_out\soak.json" "%~dp0fixtures\h264_1080x1920_30.mp4"
echo Done. Send selftest_out as a zip with your machine details (see WINDOWS_VALIDATION_GUIDE).
pause
