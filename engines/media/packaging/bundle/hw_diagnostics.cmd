@echo off
rem Hardware decode diagnostics: decodes the same file with hwdec=auto, off and require and reports frames by path.
rem PASS for physical GPU acceleration only when "hardware_frames": true in auto/require mode on a real GPU.
setlocal
cd /d "%~dp0"
if not exist evidence mkdir evidence
set F=%1
if "%F%"=="" set F=fixtures\cfr_1080p_h264.mp4
harness\bbmedia_harness.exe hwdiag "%F%" > evidence\hwdiag.json
type evidence\hwdiag.json
pause
