# PRV-R03 — How packages are acquired (product and engineering)

## Normal product use (no GitHub account, token, Git, gh, Python, PowerShell or checkout)
1. Install Blueberry: `blueberry-setup.exe install` (core only, < 8 MB).
2. Essential media (video/audio import, inspection, preview): **Settings > Packages & resources > Essential media >
   Download and install** (anonymous HTTPS from the public package index), or **Install from a folder** with package
   files you already have. Alternatively at install time: `blueberry-setup.exe install --download-essentials` or
   `blueberry-setup.exe install --essentials <folder>`; repair: `blueberry-setup.exe provision --essentials <folder>`.
3. Optional extensions (Subtitle, speech-recognition engine, Director) — same card, **Download** per group, only on
   your explicit choice. Language models: R09 (app-managed local preparation).
4. Progress and **Cancel** are on the card and in the Job Center. A failed or cancelled run leaves nothing half
   installed; **Retry** resumes a partial download. **Verify** re-checks every installed file (repair = Download again).

Every package is accepted only when id, version, manifest SHA-256 and archive SHA-256/size equal the pins compiled into
the build; the package manager then verifies the signature and every file. The public index is only a URL map.

## Owner test unblock today (verified files you already acquired)
Folder from `acquire_installer_packages.py` (`<dest>` or `<dest>\engineering`) works as is:
- In the app: Packages > Essential media > Install from a folder > `<dest>` > Install essential media (or Install
  everything in the folder for Subtitle/ASR/Director as well).
- Or: `"%LOCALAPPDATA%\Programs\Blueberry\blueberry-setup.exe" provision --essentials <dest>`
- Headless check: `blueberry.exe --provision status --deep`, `blueberry.exe --provision check-media <file>`.

## Public route status
| Identity | Public | Note |
|---|---|---|
| module.media 1.1.1, font.base 1.0.0, bb.tpl.core 1.0.0, bb.director 0.8.2, bb.materials.core 1.0.1, bb.assets.interior 1.0.1 | published by `prv-r03-public-packages` | eligible (first-party / MIT / CC0 / OFL) |
| runtime.ffmpeg-min 8.1.4-bb.4 | hold D-R03-1 | LGPL source attachment ready; codec patent posture decision |
| bb.subtitle 1.1.0 | hold D-R03-2 | static FriBidi LGPL §6 |
| module.asr 1.1.0 | hold D-R03-3 | GPL-3.0 corresponding source + MSVC CRT |
Until D-R03-1 is decided, essential Media installs from a local verified folder; the app reports "not available for
download yet" truthfully for held identities.

## Engineering tooling (developers only; PRV-003)
```
python -m venv .venv
.venv\Scripts\python -m pip install --require-hashes -r tools/release/requirements-engineering.txt
python tools/release/eng_preflight.py
```
A missing dependency ends with one message naming it and this bootstrap (exit 3), never a traceback.
