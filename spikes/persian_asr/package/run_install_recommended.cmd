@echo off
rem Downloads (from upstream, SHA-256 verified) the recommended Persian model packs and the FFmpeg media pack.
cd /d "%~dp0"
for %%P in (asr.fa.shenava-rizeh-v1.5-tzf asr.fa.tinyasr-en-fa media.ffmpeg-lgpl-win64) do bbasr.exe packs install %%P
bbasr.exe packs list
pause
