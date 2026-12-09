@echo off
rem Blueberry Director - optional GPU backend diagnostics (Phase 01R-B). Run from the Director Lab folder.
rem Exit codes of the tools: 0 = pass / GPU usable, 5 = GPU refused and CPU renderer used (expected without a capable driver), other = failure.
setlocal
cd /d "%~dp0"
if not exist bb3d_gpu_r3d.dll if exist "%~dp0..\BlueberryDirectorLab\d3dgpu.exe" cd /d "%~dp0..\BlueberryDirectorLab"
if not exist d3dgpu.exe ( echo Copy this file and bb3d_gpu_r3d.dll into the Director Lab folder first. & exit /b 2 )
set OUT=gpu_diagnostics
if not exist %OUT% mkdir %OUT%
echo == capability probe + CPU fallback check
d3dgpu.exe fallback bb3d_gpu_r3d.dll locations\owner_01_home_office.plan.json > %OUT%\probe.txt 2>&1
set RC=%ERRORLEVEL%
type %OUT%\probe.txt
if "%RC%"=="5" ( echo GPU backend refused on this PC - the CPU renderer will be used. See %OUT%\probe.txt & exit /b 5 )
echo == views (GPU and CPU, same framing)
for %%L in (owner_01_home_office owner_02_coffee_shop owner_03_clothing_boutique) do (
  d3dgpu.exe views bb3d_gpu_r3d.dll locations\%%L.plan.json %OUT%\flat_%%L > %OUT%\views_flat_%%L.txt 2>&1
  d3dgpu.exe views bb3d_gpu_r3d.dll locations\%%L.plan.json %OUT%\materials_%%L --materials=packs\bb.materials.core\1.0.0 > %OUT%\views_materials_%%L.txt 2>&1
)
echo == benchmark (60 frames, 1280x720 viewport + 540x960 preview, GPU vs CPU)
d3dgpu.exe bench bb3d_gpu_r3d.dll locations\owner_01_home_office.plan.json --frames=60 > %OUT%\bench_flat.txt 2>&1
d3dgpu.exe bench bb3d_gpu_r3d.dll locations\owner_01_home_office.plan.json --frames=60 --materials=packs\bb.materials.core\1.0.0 > %OUT%\bench_materials.txt 2>&1
type %OUT%\bench_flat.txt %OUT%\bench_materials.txt | findstr /b "renderer bench targets mem RESULT"
echo == lifecycle (10 open/close cycles with scene switching)
d3dgpu.exe lifecycle bb3d_gpu_r3d.dll locations\owner_01_home_office.plan.json locations\owner_02_coffee_shop.plan.json --cycles=10 > %OUT%\lifecycle.txt 2>&1
type %OUT%\lifecycle.txt | findstr /b "lifecycle RESULT"
echo == Director Lab GPU check (drag, preview, targets, resize, scene switch, close/reopen)
start /wait "" director_lab.exe --gpu-check "%CD%\%OUT%\lab" 5
echo Lab check exit code %ERRORLEVEL% (0 = GPU active and all checks passed)
type %OUT%\lab\lab_gpu_check.txt
echo.
echo Results are in %CD%\%OUT%  - send this folder back for the owner-hardware evaluation.
exit /b 0
