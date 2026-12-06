# Windows validation guide (owner)

All artifacts are **unsigned** feasibility builds (SmartScreen may warn: "More info → Run anyway"). Each ZIP contains
`SOURCE_REVISION.txt` (the exact tested commit) and `SHA256SUMS.txt`; artifact checksums are in the PR description and
`F-evidence/artifact_sha256.txt`.

## 1. Download

From the CI run linked in Draft PR #8 → *Artifacts*:
- `A-subtitle-lab-win64` — the application (required)
- `D-semantic-model-shenavasanj-int8` — optional semantic model pack (~160 MB)
- `B-template-collection`, `C-template-factory-win64`, `F-evidence` — collection, authoring tools, evidence

Verify: `certutil -hashfile BlueberrySubtitleLab-win64.zip SHA256` and compare with the PR.

## 2. Run the Lab (no install, no Python/Rust/Visual Studio/MSYS2 needed)

1. Extract `BlueberrySubtitleLab-win64.zip` anywhere (e.g. `C:\Blueberry\`). Folder `SubtitleLab\`.
2. Start `SubtitleLab\bb_subtitle_lab.exe`.
3. Language: button top-left of the title bar (English/فارسی). The whole UI switches to RTL Persian.

### Basic flow (≈ 5 min)
1. **Open video** → `example\fx_main_portrait30.mp4`.
2. **Import transcription JSON** → `example\fx_main.asr.json` (real tinyasr output; contains a genuine ASR error جعب‌گرایی).
3. Semantic provider *Rules (built-in)* → **Analyse**. The `sem` column fills; `conf` stays empty (ASR gave no confidence) — the two are separate.
4. Templates panel: pick a template → **Install** → **Use this version**. Change parameters (colour, size, vertical position).
5. Click a word in the preview → it is selected in the word table → **Replace** with the correct word (جبرگرایی). Timing does not change; its `sem` turns `—` (stale) until you analyse again.
6. **Play** — the animated preview.
7. **Save project** / **Open project** — the template version stays pinned.
8. **Export mp4** (watch the progress bar, try **Cancel** once), then export srt/ass/txt. Play the MP4: audio must be present and in sync.

### Optional semantic model
Extract `D-semantic-model…zip` into `SubtitleLab\` (it adds `engines\bb_sem_shenavasanj.dll` and `models\shenavasanj\`).
Choose *ShenavaSanj INT8* → Analyse. First load takes a few seconds (model 163 MB). **Unload model** frees it. Works offline.

### Optional transcription with tinyasr (PR #7)
Set environment variable `BB_ASR_LAB_DIR` to the folder of PR #7's portable ASR build (`bbasr.exe` + model pack), restart the Lab,
then **Transcribe (tinyasr)**. It runs as a subprocess on a worker; the UI stays responsive and the run can be cancelled.
This path was **NOT RUN** in CI (PR #7's ASR artifact is not combined with this workflow).

## 3. Headless self-test (same as CI)

```
SubtitleLab\bb_subtitle_lab.exe --auto SubtitleLab\example\fx_main_portrait30.mp4 SubtitleLab\example\fx_main.asr.json C:\temp\lab_out
SubtitleLab\bb_subtitle_lab.exe --auto SubtitleLab\example\fx_main_portrait30.mp4 SubtitleLab\example\fx_main.asr.json C:\temp\lab_out --fa
```
Exit code 0 = all steps passed; `C:\temp\lab_out\lab_auto.json` lists each step; `lab_en.png` / `lab_fa.png` are screenshots.

## 4. Template publication test (Factory, artifact C)

```
tools\bbsi.exe validate post_build\gradient-rise\template.json
tools\bbsi.exe catalog-build post_build C:\Blueberry\SubtitleLab\catalog
```
In the running Lab press **Refresh catalog** (Templates panel): the community templates appear; install and use them. The Lab executable is unchanged.

## 5. What to report back

- Does Persian text look right (joins, ZWNJ, word order with English words, digits)? Screenshot any wrong word.
- Preview vs exported MP4: anything that looks different?
- Audio present and in sync on your own clips (MP3/AAC/WAV/MOV from your phone)? A clip whose audio cannot be decoded must give an explicit error, never a silent video.
- Time for export of a 1-minute 1080x1920 clip and which encoder was used (shown in the export message).
- With the semantic pack: load time and whether highlights feel sensible.

Physical-hardware results (your PC, GPU encoders, real-time playback smoothness, interactive mouse/keyboard use) are **not**
covered by CI and must come from this owner run.
