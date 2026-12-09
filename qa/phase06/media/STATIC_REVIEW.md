# PH06-G-QA01 — Static review of PR #39 (working notes, checkpoint)

Source reviewed: `9519eadbea7d707c067d1c87a6e18b859580b5c3` (executable sources identical to the tested revision
`f4d6742ecd6568c3934d9601f289717af4a22325`; `git diff --stat f4d6742..9519ead` touches only
`docs/development/phase06/agents/G-MEDIA/{HANDOFF,MEDIA_ENGINE,TEST_EVIDENCE}.md` and `engines/media/README.md`).

Status of this file: working notes, superseded by `QA_REPORT.md` (S1 confirmed as D4, S2 as D5 on Windows; S3–S8 are integration notes there).

## Verified so far (artifact-level, Linux sandbox, no Windows execution)

| Item | Result | How |
|---|---|---|
| CI run 48244650868 | completed/success, head `f4d6742`, event push, both jobs success, no failed/skipped-with-failure steps | GitHub REST `actions/runs/48244650868{,/jobs,/artifacts}` |
| Artifact digests | all four downloaded ZIPs hash to the Actions digests in TEST_EVIDENCE.md §4 | `sha256sum` |
| Owner bundle | `G-MEDIA-harness-win64.zip` 41,444,532 B, SHA-256 `3004f923…be1` = claimed | `sha256sum` |
| Package files | `SHA256SUMS.txt` 6/6 OK; every file in both ZIPs matches its manifest entry (hash, bytes); no extra/missing members; Σ bytes = `archive.unpacked_bytes` (19,734,368 / 87,917); ZIP bytes = `archive.bytes` (7,899,221 / 31,649) | `qa` python check |
| Bundle = packages | every runtime/module file in the bundle is byte-identical to the package payload | hash compare |
| PE closure (independent parser, `pefile`) | `bb_media.dll`: imports avcodec-62, avformat-62, avutil-60, swresample-6, swscale-9, KERNEL32 + 8 UCRT api-sets; **no avfilter, no MinGW/MSVC runtime DLLs, no delay imports**; one export `bbf_module_entry`. Runtime DLLs import only each other + ADVAPI32/KERNEL32/USER32/bcrypt/ole32 + UCRT api-sets. All x64, ASLR+HEVA+NX. No Authenticode (unsigned, as declared) | `pefile` |
| Licence gate | CONFIGURE_FLAGS has no `--enable-gpl/nonfree/version3`; `--disable-autodetect`, `--disable-network`, `--disable-everything`, protocol=file only | evidence `CONFIGURE_FLAGS.txt` |
| Pins | SOURCES.txt commits = DEPENDENCY_LICENSE_INVENTORY.md §1 | compare |

## Code observations (to be confirmed or refuted by execution)

| ID | Area | Observation | Initial severity |
|---|---|---|---|
| S1 | hwdec / perf | `strm_open_decoder` sets `thread_count = 1` whenever a hardware device was created. If the decoder then refuses the hw format (`get_hw_format` fallback), software decoding runs **single-threaded**. Author's own CI evidence: hwdiag `auto` 435.7 fps vs `off` 871.3 fps on the same file (the `auto` path fell back to software). The published bench (410 fps) was measured on this slowed path. | Medium (perf on machines whose GPU refuses the stream: old GPUs, 10-bit/4:2:2 H.264, HEVC on older iGPUs) |
| S2 | seek precision | `seek()` converts the rational `bbf_time` to integer microseconds (round down) before computing the audio trim / video target. A seek expressed in sample units (`{n, 1/48000}`) can land one sample early; video targets in time bases finer than 1 µs can select the previous frame. | Low (sub-ms) — measure |
| S3 | ASR timeline | Gaps > 10 s are not filled and overlaps are not rewritten; `bbf_pcm_source_v1` has only `start_us` + contiguous samples, so the host adapter must detect `time.pts` discontinuities. The reference adapter only counts them; it also always reports `start_us = 0`. | Host obligation — measure |
| S4 | global side effect | `av_log_set_level(AV_LOG_FATAL)` at `create()` changes the process-wide level of the **shared** runtime (affects later render/subtitle engines). | Low (integration note) |
| S5 | production switch | `BBF_MEDIA_HWDEC` (process environment) is honoured in the shipped module; `require` makes every software-decoded stream fail. | Low (integration note) |
| S6 | unload race (contract-level) | `video_release`/`audio_release` decrement the live-object counter as their last statement but still execute module code (epilogue/return) afterwards; a host that unloads on another thread the instant `active_work()` hits 0 has a theoretical window. Inherent in the ABI's release-from-any-thread rule. | Host obligation (unload on the main thread after idle; never race a release) |
| S7 | probe cost | `probe` computes a full-file SHA-256 (1 MiB streamed, cancellable). Bounded memory, but probe time is O(file size). | Informational |
| S8 | display matrix | Mirroring (flip) in the display matrix is ignored; only rotation is reported/applied. | Low (owner media) |
