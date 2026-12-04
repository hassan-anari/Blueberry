@echo off
rem Phase 01A self-test on this Windows machine. Writes .\selftest_out\
setlocal
cd /d "%~dp0"
if not exist selftest_out mkdir selftest_out
echo [1/4] generating synthetic fixtures (ffmpeg, LGPL build)...
bbmedia.exe make-fixtures "%~dp0ffmpeg.exe" "%~dp0selftest_out\fixtures"
echo [2/4] media / subtitle / store self-test...
bbmedia.exe selftest "%~dp0selftest_out\fixtures" "%~dp0selftest_out\media" "%~dp0subtitle_fonts" > selftest_out\media_selftest.txt
type selftest_out\media_selftest.txt | findstr /B "SUMMARY"
echo [3/4] CUI Persian text probe...
if not exist selftest_out\ui mkdir selftest_out\ui
ui_text_probe.exe "%~dp0fonts" "%~dp0selftest_out\ui" > selftest_out\ui_text_probe.txt
type selftest_out\ui_text_probe.txt | findstr /B "SUMMARY"
echo [4/4] lab screenshots (software renderer, 100/150/200%%)...
if not exist selftest_out\shots mkdir selftest_out\shots
bb_lab.exe --shots "%~dp0selftest_out\shots"
echo Done. Send selftest_out as a zip with your machine details (see WINDOWS_VALIDATION_GUIDE).
pause
