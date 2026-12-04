@echo off
rem Physical-device benchmark. Close other apps; keep the window untouched during the idle phase.
setlocal
cd /d "%~dp0"
if not exist bench_out mkdir bench_out
systeminfo > bench_out\systeminfo.txt
wmic cpu get Name,NumberOfCores,NumberOfLogicalProcessors /format:list > bench_out\cpu.txt 2>nul
wmic path win32_VideoController get Name,DriverVersion /format:list > bench_out\gpu.txt 2>nul
echo [1/3] UI: startup, 20 s idle CPU/RAM, responsiveness (a window opens and closes by itself)
bb_lab.exe --bench 20 "%~dp0bench_out\ui_bench.json"
type bench_out\ui_bench.json
echo [2/3] media: hardware capability probe + decode benchmarks
bbmedia.exe caps > bench_out\caps.json
type bench_out\caps.json
if not exist selftest_out\fixtures bbmedia.exe make-fixtures "%~dp0ffmpeg.exe" "%~dp0selftest_out\fixtures"
for %%f in (h264_1080x1920_30.mp4 hevc_1080x1920_30.mp4 h264_2160x3840_30.mp4) do (
  bbmedia.exe decode "%~dp0selftest_out\fixtures\%%f" hw > "bench_out\decode_hw_%%f.json"
  bbmedia.exe decode "%~dp0selftest_out\fixtures\%%f" none > "bench_out\decode_sw_%%f.json"
)
bbmedia.exe export "%~dp0selftest_out\fixtures\h264_2160x3840_30.mp4" "%~dp0bench_out\export4k.mp4" --size 2160x3840 > bench_out\export_4k.json
bbmedia.exe export "%~dp0selftest_out\fixtures\h264_1080x1920_30.mp4" "%~dp0bench_out\export1080.mp4" --size 1080x1920 > bench_out\export_1080.json
echo [3/3] ASR (only if a model is installed and bench_corpus\manifest.tsv exists; see guide)
if exist bench_corpus\manifest.tsv (
  for %%m in (models\ggml-small-q8_0.bin models\ggml-large-v3-turbo-q5_0.bin) do (
    if exist %%m bbasr.exe bench %%m bench_corpus\manifest.tsv bench_out\asr_utterances.tsv --threads 4 --label %%~nm >> bench_out\asr_bench.txt
  )
)
echo Done: bench_out
pause
