@echo off
rem G-MEDIA engineering harness: full media@1 regression suite on this PC (no install, no network, no admin).
setlocal
cd /d "%~dp0"
set BBM_EXPECT_MINIMAL=1
if not exist evidence mkdir evidence
harness\bbmedia_harness.exe selftest fixtures evidence
set RC=%ERRORLEVEL%
echo.
echo Results: %~dp0evidence\results.json  (exit code %RC%)
pause
exit /b %RC%
