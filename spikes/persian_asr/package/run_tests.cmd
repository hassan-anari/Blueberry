@echo off
cd /d "%~dp0"
bb_asr_tests.exe "%TEMP%\bb_asr_selftest"
bbasr.exe engines
pause
