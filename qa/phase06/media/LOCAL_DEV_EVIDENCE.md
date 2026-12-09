# PH06-G-QA01 — local development evidence (NOT Windows evidence)

Class: **local dev** — Linux aarch64 sandbox, Debian FFmpeg 7.1 shared libraries, engine sources of `9519ead`
(= executable sources of `f4d6742`) built with the PR's own `engines/media/CMakeLists.txt` into a scratch directory outside
the repository. Used only to develop the QA host and to localise defects quickly. Every acceptance claim in `QA_REPORT.md`
rests on the Windows x64 run of the author's unmodified build (workflow `qa-phase06-media.yml`).

| Observation (local) | Detail |
|---|---|
| Cancellation during accurate video seek | `cancel_seek` (seek to the last frame of a GOP-60 file, I420): worker never returns — **hang 5/5** delays; module `active_work` stays 2 |
| Cancellation during sequential video read | `cancel_read` I420: process aborts in libswscale (`Assertion desc failed`, FFmpeg 7.1); BGRA: abort or OK depending on timing |
| Root cause (code) | `strm_decode()` returns `1` for "frame decoded" but `BBF_CANCELLED == 1`; callers treat a cancellation as a decoded frame (empty `AVFrame`, format -1): `convert_frame()` passes it to swscale; the accurate-seek loop in `video_next()` keeps it as a candidate (`pts == AV_NOPTS_VALUE`) and loops forever. The audio path survives only because the frame sanity check counts it as a decode error until the 64-error limit. |
| Open-GOP HEVC seek | x265 (open GOP, CRA + RASL leading pictures), keyint 25: exact seeks to frames 22, 23, 24 return frame 25; x264 with B-frames (closed GOP) 100/100 correct |
| > 10 s audio gap | `bbf_audio_buffer.time` ends at 8.00 s for 20 s of media (gap neither filled nor reflected in time); after `seek(17 s)` time = 17.000 s |
| Sample-unit audio seek | 9/11 seeks `{n, 1/48000}` deliver sample n-1 |
| Sub-tick video target | a target 1 µs before a frame selects that frame (target rounded to the nearest stream tick) |

Commands: `cmake -S engines/media -B /tmp/bm-build -DBB_FFMPEG_DIR=<debian ffmpeg prefix>`; `qa_media suite|cancel_read|cancel_seek ...`
(see `tools/run_qa.py`).
