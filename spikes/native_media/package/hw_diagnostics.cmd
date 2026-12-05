@echo off
rem Hardware decode/encode diagnostics (Phase 01R-C). Usage: hw_diagnostics.cmd [video.mp4]
rem Writes bench_out\hwdiag.json: DXGI adapters, hw device init per type, REAL hardware-decoded vs
rem software frame counts with fallback reason, decode fps, encoder probe, 3 s export hw-decode on/off.
setlocal
cd /d "%~dp0"
if not exist bench_out mkdir bench_out
set "VIDEO=%~1"
if "%VIDEO%"=="" if exist fixtures\h264_1080x1920_30.mp4 set "VIDEO=%~dp0fixtures\h264_1080x1920_30.mp4"
bb_lab.exe --hwdiag "%~dp0bench_out\hwdiag.json" "%VIDEO%"
echo.
echo Written: bench_out\hwdiag.json
pause
