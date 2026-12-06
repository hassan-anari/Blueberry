@echo off
rem Blueberry Director 3D - reproducible self-tests (Phase 01R-B). Output in test_output\
setlocal
cd /d "%~dp0"
if not exist test_output mkdir test_output
echo == self-test (validation, round trip, determinism, malformed input, limits, cancellation, module load/unload)
d3dtool.exe selftest scenes fixtures test_output\selftest director_3d.dll > test_output\selftest.txt 2>&1
set RC1=%ERRORLEVEL%
type test_output\selftest.txt | findstr /b "RESULT SUMMARY"
echo == simulated AI workflow (fixtures only)
d3dtool.exe ai-sim fixtures test_output\ai > test_output\ai_sim.txt 2>&1
set RC2=%ERRORLEVEL%
type test_output\ai_sim.txt | findstr /b "RESULT SUMMARY"
echo == measurements on this PC
d3dtool.exe bench scenes test_output\bench.json director_3d.dll > test_output\bench.txt 2>&1
type test_output\bench.txt
echo == storyboards
for %%S in (scenes\*.json) do d3dtool.exe storyboard %%S test_output\storyboards
echo == UI screenshots (software renderer)
start /wait "" director_lab.exe --shots "%CD%\test_output\lab_shots"
echo.
echo selftest exit=%RC1%  ai-sim exit=%RC2%   (0 = pass)
if not "%RC1%"=="0" exit /b 1
if not "%RC2%"=="0" exit /b 1
exit /b 0
