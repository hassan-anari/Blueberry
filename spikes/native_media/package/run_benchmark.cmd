@echo off
rem Physical-device benchmark (Phase 01R-C). Usage: run_benchmark.cmd [your_video.mp4]
rem Close other apps. A window opens and runs by itself (about 2-3 minutes); do not touch it.
rem Results: bench_out\  (send the whole folder back).
setlocal
cd /d "%~dp0"
if not exist bench_out mkdir bench_out
set "VIDEO=%~1"
if "%VIDEO%"=="" if exist fixtures\h264_1080x1920_30.mp4 set "VIDEO=%~dp0fixtures\h264_1080x1920_30.mp4"
systeminfo > bench_out\systeminfo.txt
powershell -NoProfile -Command "Get-CimInstance Win32_Processor | Select Name,NumberOfCores,NumberOfLogicalProcessors | Format-List; Get-CimInstance Win32_VideoController | Select Name,DriverVersion | Format-List" > bench_out\machine.txt
echo [1/4] UI: startup, 20 s idle CPU/RAM, responsiveness (same as Phase 01A)
bb_lab.exe --bench 20 "%~dp0bench_out\ui_bench.json"
type bench_out\ui_bench.json
if "%VIDEO%"=="" (
  echo No video given: pass one, e.g.  run_benchmark.cmd C:\path\clip.mp4   - media phases skipped.
  goto diag
)
echo [2/4] media session: loaded/paused, playing, minimized, other tab, export, after export (10 s phases)
bb_lab.exe --bench-media 10 "%~dp0bench_out\media_bench.json" "%VIDEO%"
type bench_out\media_bench.json
echo [3/4] same session with the Phase 01A preview behaviour (texture re-upload every frame) for comparison
set BB_PREVIEW_LEGACY=1
bb_lab.exe --bench-media 10 "%~dp0bench_out\media_bench_legacy.json" "%VIDEO%"
set BB_PREVIEW_LEGACY=
echo [3b] same session with hardware decode for preview/export (BB_HWDEC=auto)
set BB_HWDEC=auto
bb_lab.exe --bench-media 10 "%~dp0bench_out\media_bench_hwdec.json" "%VIDEO%"
set BB_HWDEC=
:diag
echo [4/4] hardware diagnostics
bb_lab.exe --hwdiag "%~dp0bench_out\hwdiag.json" "%VIDEO%" > nul
type bench_out\hwdiag.json
if exist bbmedia.exe if exist fixtures (
  echo [QA overlay present] decode/export throughput on the synthetic fixtures
  for %%f in (h264_1080x1920_30.mp4 hevc_1080x1920_30.mp4 h264_2160x3840_30.mp4) do (
    bbmedia.exe decode "%~dp0fixtures\%%f" hw > "bench_out\decode_hw_%%f.json"
    bbmedia.exe decode "%~dp0fixtures\%%f" none > "bench_out\decode_sw_%%f.json"
  )
  bbmedia.exe export "%~dp0fixtures\h264_2160x3840_30.mp4" "%~dp0bench_out\export4k.mp4" --size 2160x3840 > bench_out\export_4k.json
  bbmedia.exe export "%~dp0fixtures\h264_1080x1920_30.mp4" "%~dp0bench_out\export1080.mp4" --size 1080x1920 > bench_out\export_1080.json
)
echo Done: bench_out
pause
