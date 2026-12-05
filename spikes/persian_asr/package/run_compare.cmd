@echo off
rem usage: run_compare.cmd MEDIA_FILE [REFERENCE.txt]
rem Runs every installed Persian ASR pack on MEDIA_FILE sequentially (one model loaded at a time).
cd /d "%~dp0"
if "%~1"=="" ( echo usage: run_compare.cmd MEDIA_FILE [REFERENCE.txt] & pause & exit /b 2 )
if not exist out mkdir out
for /d %%D in (packs\asr.fa.*) do (
  echo === %%~nxD
  if "%~2"=="" (
    bbasr.exe transcribe %%~nxD "%~1" --threads 4 --txt "out\%%~nxD.txt" --srt "out\%%~nxD.srt" --json "out\%%~nxD.json"
  ) else (
    bbasr.exe transcribe %%~nxD "%~1" --threads 4 --txt "out\%%~nxD.txt" --srt "out\%%~nxD.srt" --json "out\%%~nxD.json" --ref "%~2"
  )
)
echo Results in %CD%\out
pause
