@echo off
rem Startup, probe, decode (1080p NV12/BGRA/I420), 16 kHz PCM, seek, memory and teardown measurements.
setlocal
cd /d "%~dp0"
if not exist evidence mkdir evidence
harness\bbmedia_harness.exe bench fixtures evidence
harness\bbmedia_harness.exe soak fixtures 60 > evidence\soak.json
type evidence\soak.json
pause
