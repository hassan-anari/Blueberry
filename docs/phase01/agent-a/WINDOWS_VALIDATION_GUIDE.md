# Phase 01A — Windows Validation Guide (owner / pilot)
Revision 0.1.0 | 2026-12-04 | For: the cases CI cannot demonstrate (interactive UI quality, IME, real
hardware acceleration, physical-device benchmarks, owner media). Every case here is **NOT RUN** until the
owner returns the evidence listed. Nothing requires installing development tools.

## 0. Get the build
1. Open the Draft PR → *Checks* → workflow **phase01-a-native-media** → artifact **BlueberryLab-phase01a-win64**
   (a zip inside a zip). Unzip to e.g. `C:\BlueberryLab` (a path with Persian characters is fine and is itself a test).
2. Verify: `certutil -hashfile BlueberryLab-phase01a-win64.zip SHA256` must equal the `.sha256` file next to it.
   Inside, `SHA256SUMS.txt` lists every file.
3. The files are **unsigned**: SmartScreen → *More info* → *Run anyway*. Antivirus may scan `ffmpeg.exe` — expected.

## 1. Reference hardware (Phase 00 TECHNICAL_FEASIBILITY §3)
Record for each machine: Windows edition/build, CPU model + cores, RAM, GPU model + driver, display resolution and
scale %. `run_benchmark.cmd` collects most of this into `bench_out\`.

| Profile | Definition (Phase 00) | Needed for |
|---|---|---|
| A (low end) | Windows x64, 8 GB RAM, 4-core CPU, integrated graphics | release acceptance targets: idle CPU ≈ 0, idle UI RAM < 100 MB, cold launch < 2 s (provisional) |
| B (stronger) | discrete GPU (NVIDIA / AMD) or stronger CPU | GPU decode/encode, 4K export, large Whisper models |

If only one PC is available, run everything on it and say which profile it best matches.

## 2. Automated checks on the physical machine (≈ 5 min)
Double-click `run_selftest.cmd`. Return the whole `selftest_out` folder (zip).
- `media_selftest.txt` ends with `SUMMARY pass=.. fail=.. not_run=..`; any `FAIL` line is a finding.
- `ui_text_probe.txt` ends with `SUMMARY failures=0` on a healthy build.
- `shots\` contains 32 PNGs rendered by CUI's software renderer.
- On a machine with a GPU, `MEDIA-HW-ENCODE` / `MEDIA-DECODE-hw:*` should change from NOT_RUN to PASS — that is the
  first real hardware-acceleration evidence (CI VMs have no usable GPU).

## 3. Interactive checks in `bb_lab.exe` (≈ 30 min)
Do each at 100 %, then repeat the ★ items at 150 % and 200 % (Settings → Display → Scale; sign out/in if Windows asks).
Mark each **PASS / FAIL / PARTIAL** with a screenshot (Win+Shift+S) for every FAIL/PARTIAL.

| # | Gate / features | Steps | Expected |
|---|---|---|---|
| U1 ★ | G07, CORE-003 | Click **فارسی** / **English** several times on each page | Layout mirrors fully; no state lost (typed text, selected page, timeline position stay); no clipped Persian text |
| U2 ★ | G07, CORE-004 | **Text** page → multi-line box: type with the **Windows Persian Standard** keyboard: `سلام، این یک آزمایش است.` Enter `می‌خوام` (Shift+Space for ZWNJ) | Letters join; ZWNJ keeps می separated from خوام; caret visible at the right place; line starts at the right edge |
| U3 | G07 | Same box: mix `Reels ۱۸:۳۰ publish 50٪ «تست»` | English runs read left-to-right inside the Persian line; punctuation/guillemets on the correct side |
| U4 | G07 | Arrow keys, Shift+arrows, Ctrl+arrows, Home/End, Up/Down across lines; mouse click and drag selection | In RTL lines Left moves forward (reading order) like Notepad/Word; selection highlight covers exactly the selected glyphs |
| U5 | G07 | Ctrl+C from the box, paste into Notepad and Word; copy Persian from a browser and Ctrl+V into the box | Text identical (no reordering, ZWNJ kept) |
| U6 | G07, CORE-004 | Ctrl+Z / Ctrl+Y after edits | Undo/redo restores text and caret |
| U7 | G07 (IME) | Switch Windows to a **Japanese** or **Chinese** IME, type into the single-line field | Committed text arrives. Known limitation: the composition string is shown in the IME's own window, not inline (CUI documents this) — record whether the candidate window opens near the caret |
| U8 | G07 | Tab / Shift+Tab through the top bar and the Text page | Visible focus ring; every control reachable; record the controls Tab skips |
| U9 ★ | G07, CORE-005 | Theme button (sun/moon) on every page | Both themes legible; no text in a colour too close to its background |
| U10 | G07 | **Workspace**: drag kanban cards between columns in both languages; month calendar arrows; hover charts | Smooth; drop slot opens; RTL column order mirrored |
| U11 | G07 | **Agent**: drag a dock tab to another side, close/reopen; type in the composer | Docking works; the English chat bubble's word order — known finding: a chat bubble follows the container direction, not its own first strong letter |
| U12 ★ | G08, SUB-* | **Subtitles**: *Open video* → choose your own portrait phone video (MP4/MOV, ideally HEVC from an iPhone and H.264 from Android). Press Play, scrub on the timeline and waveform, step frames | Correct orientation; smooth playback; subtitles visible and correctly shaped; frame steps exact |
| U13 | SUB-009 | Drag a cue and a word clip on the timeline; trim ends | Preview subtitles move with the edit |
| U14 | SUB-008 | Click a cue → edit text in *Selected cue text* (Persian + English) → Enter | Preview updates; timing redistributed inside the cue |
| U15 | SUB-012/014/015/016 | Change animation (Static/Highlight/Pop/Rise), font (Vazirmatn/Inter, *Import font…* with a font you own), size, outline, shadow, box, colours, vertical position; toggle *Instagram safe area* | Each change visible in the preview; safe-area lines visible |
| U16 | SUB-021/022/023, MEDIA-012 | Export SRT, Export ASS, Export MP4; press *Cancel* during one export | Files written to `%TEMP%\BlueberryLab`; MP4 plays in Films & TV with identical subtitles; cancel leaves no partial file |
| U17 | SUB-001 | After `models\download_models.ps1`, *Transcribe (local)* on a 30–60 s Persian clip | Words appear on the timeline; note wall time and Task Manager peak memory |

## 4. Physical benchmark (≈ 10 min + ASR)
1. Reboot, close other apps, plug in power (laptops: *Best performance*).
2. Run `run_benchmark.cmd`. The lab window opens, stays idle 20 s, animates 300 frames and closes by itself.
3. Return `bench_out` (zip). It contains `ui_bench.json` (startup, idle CPU, working set, peak), `caps.json`
   (usable hardware decoders/encoders), decode and export timings.
4. Optional ASR (§5) — results go to `bench_out\asr_bench.txt`.

## 5. Owner Persian speech corpus protocol (G09 — required to close the gate)
FLEURS (read Wikipedia sentences) is the only natural Persian speech measured in Phase 01A; it is **not**
representative of creator speech. To close G09:
1. Collect ≥ 20 clips, 20–60 s each, **with written consent** of every speaker for evaluation use (no training, no
   publication). Cover: clean studio, phone in a quiet room, noisy shop/street, fast speech, at least two non-Tehrani
   accents, mixed Persian/English (product names, "Reels", "publish"), names, numbers/prices/dates, technical vocabulary.
2. For each clip write the exact reference transcript (as spoken, including English words in Latin script) in a UTF-8 text file.
   For 5 clips also mark the start/end time of every 10th word (any audio editor) for timestamp accuracy.
3. Convert: `bbmedia.exe extract-audio clip.mp4 bench_corpus\clip01.wav` (16 kHz mono).
4. Create `bench_corpus\manifest.tsv` with one line per clip: `id<TAB>full path to wav<TAB>reference text<TAB>category`
   (category examples: `clean`, `noisy`, `mixed_en`, `accent_isfahani`, `numbers`).
5. Run `run_benchmark.cmd` (or directly: `bbasr.exe bench models\ggml-large-v3-turbo-q5_0.bin bench_corpus\manifest.tsv out.tsv --threads 4`).
   It prints WER/CER per clip and per category using the documented Persian normalisation (`bbasr.exe norm "text"` shows it).
6. Keep the audio private; send only `out.tsv`/`asr_bench.txt` if the transcripts contain nothing sensitive.

## 6. What to send back
`selftest_out.zip`, `bench_out.zip`, the filled table from §3 with screenshots, machine details (§1), and any crash
(Windows Event Viewer → Application → errors for `bb_lab.exe`). These convert NOT RUN rows in GATE_REGISTER.md
into PASS/FAIL.
