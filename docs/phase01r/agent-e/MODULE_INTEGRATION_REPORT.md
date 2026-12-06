# Module Integration Report — Phase 01R-E

Final evidence: Windows x64 CI run **47669960365**, source **4901a42**, integration job https://github.com/hassan-anari/Blueberry/actions/runs/47669960365/job/146148067783 (e2e phase 1: 9 PASS / 0 FAIL, phase 2: 1 PASS / 0 FAIL; repeated from the extracted Integration Lab ZIP with the same result). Class: **real engines** (actual DLLs, model, media), headless CLI driver `bbf.exe e2e`.

## 1. Engines integrated (frozen revisions, unchanged engine sources)
| Engine | Revision | Adapter | Result |
|---|---|---|---|
| Minimal FFmpeg n8.1.4 + `bb_media.c` | PR #4 @ 0aa0039 | `bbf_media.dll` | probe, waveform, frame, 16 kHz WAV extraction, MP4 export with burned ASS subtitles — PASS |
| tinyasr + Shenava Rizeh v1.5 | tinyasr 70dc778 / PR #7 @ 03a0212 / HF 1ffa079 | `bbf_asr.dll` | real Persian inference on WAV and MP4, native word timestamps — PASS |
| Director 3D (CPU) | PR #6 @ 1bb1044 | `bbf_director.dll` | open, render, edit, save, close, unload — PASS; newer bbb9a9d refused by frozen adapter, works rebuilt — PASS |
| Templates | built-in | fixture-level `subtitle.template@1` | pinned template resolved, static ASS written — PASS |

## 2. E01–E10 (Windows, final run)
| Phase | Evidence |
|---|---|
| E01 clean start | core 10.5 ms, no FFmpeg/module/engine DLL mapped, opening Media without its package reports "no installed module provides media@1" |
| E02 install | 6 packages + dependencies from the signed controlled catalogue in dependency order; installing loads nothing |
| E03 media | minimal FFmpeg mapped from the runtime package; probe/waveform/frame; WAV extraction; clip registered as external asset |
| E04 ASR | non-destructive busy check (E_BUSY, job not cancelled); job completed normally; text "بزرگترین مسابقه سال در ماه دسامبر در زمینهای چوگان لاس کانیگاس اتفاق می‌افتد"; CER 0.075 < 0.35 vs FLEURS reference; 13 native word timestamps, ordered and within the audio; MP4 transcribed via media@1; 81 MB generic FFmpeg pack not installed; transcription + caption rev 1 saved with template pinned at 1.1.0; model unloaded and engine DLL unmapped; module idle-checked, unloaded, unmapped; submission to the unloaded module refused |
| E05 template + export | pinned `template.fa.bold-pop@1.1.0` resolved, ASS written, 6 s MP4 exported in 1.24 s with the shared Vazirmatn package |
| E06 Director | scene opened, 405×720 shot rendered in 28 ms, actor moved (hash changed), scene saved atomically in the content folder and linked, both DLLs unmapped |
| E07 switching | 10/10 cycles; threads/handles/DLLs constant; all module DLLs unmapped |
| E08 idle | 0.000 s CPU in 3 s |
| E09 packages | FFmpeg runtime removal refused while Media loaded/required; Director package removed (user data untouched), opening it reports missing package; reinstall restores it |
| E10 reopen (new process, server stopped, BBF_OFFLINE=1) | phase-1 marker matched; transcription, scene link, template pin, completed caption@1 export, external media, caption rev 1 and edited scene restored |

## 3. Lifecycle remediation (pass 3)
- **Root cause of the previous exit 139, confirmed by reproduction** (`evidence/e04_repro/`): `bbf_registry_unload(asr, 50)` used as a busy probe cancelled the still-queued job (0.00 s, empty text), then succeeded and unloaded the module; the MP4 submit returned NULL and `bbf_job_wait(NULL)` crashed.
- Fixes: contract A/B/C/D (`bbf_registry.h`), `bbf_registry_unload_check` / `unload_if_idle`, NULL-safe mutex-synchronised job accessors, ASR `require(media@1)` moved to the UI thread, atomic ASR work counter, module JSON freed through the module's `free_mem` (E04 used the host `free` before), Lab buffers copied before the module can unload, stale pointers dropped after unload, dependent steps skipped on failed prerequisites, E07 counts fully successful cycles.
- Deterministic regression: synthetic **T25** (Windows 25/25 in both build and integration jobs).

## 4. Director ABI boundary (unchanged behaviour, re-verified)
`director_newer.txt`: A frozen 1bb1044 PASS (360×640 render 24.1 ms), B frozen adapter + bbb9a9d refused ("engine table has another version (adapter expects bb3d_api v1)"), C adapter rebuilt against bbb9a9d PASS (render 70.2 ms). Director DLLs are **not** interchangeable across bb3d_api versions; the version check prevents memory corruption. No Director source was modified.

## 5. Limits
Single short utterance (quality is informational; PR #7 owns the benchmark). Export on the runner used whatever H.264 encoder the minimal FFmpeg could open there (hardware encoders unavailable on the VM); owner check O-6. Template module is fixture-level; the advanced renderer is not integrated (scope). Local Linux runs have environment-only gaps (no H.264 encoder in Debian FFmpeg, glibc keeps the Rust `.so` mapped).
