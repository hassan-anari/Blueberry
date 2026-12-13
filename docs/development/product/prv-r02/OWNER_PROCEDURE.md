# PRV-R02 — Owner acceptance procedure: Settings > Packages & resources (engineering, TEST trust)

Replaces the package steps of `bb-product-int06/OWNER_ACCEPTANCE_PROCEDURE.md` §2 ("Director Studio and Subtitle Studio
→ *Install engineering packages*; Packages → import Media/ASR folders"). Everything else in that procedure is unchanged.
Accepted identities, signers and trust gates are the existing ones. Nothing here is production signed.

## Screen layout (R02 owns the composition)
Top to bottom, Settings > **Packages & resources** shows:
1. **Get packages** (R03 card, only in builds with the provisioning service): the one catalogue of the accepted set
   (Essential media, then the optional Subtitle / Speech recognition / Director groups) and the only **Download** path
   (anonymous public index, pinned identities).
2. **Add packages from a folder** (R02): a folder or one `.manifest.json` from this device.
3. **Installed packages** (R02): one row per installed version with *Installed*, *Active* and *In use* badges, *Needs:*
   dependencies, and **Verify**, **Roll back** (only when another version is installed) and **Remove**.
4. Workspace pins.
5. **Models prepared on this device** (R09, only in builds with the preparation service).

There's no other catalogue, download or install control on this screen.

## Preconditions
Core installed as in INT06 §1. Optional packages acquired once with the existing tooling (push access needed: the
packages are restricted Draft Release assets):
```powershell
$env:GH_TOKEN = gh auth token
python tools\release\acquire_installer_packages.py --dest D:\blueberry-eng
```
`D:\blueberry-eng\engineering` then holds the nine accepted identities: runtime.ffmpeg-min 8.1.4-bb.4, module.media 1.1.1,
module.asr 1.1.0, font.base 1.0.0, bb.tpl.core 1.0.0, bb.subtitle 1.1.0, bb.director 0.8.2, bb.materials.core 1.0.1 and
bb.assets.interior 1.0.1.

## Steps and expected observations
1. **Open** Blueberry > Settings > Packages & resources. *Installed packages* is empty on a fresh profile; the
   *Add packages from a folder* panel is present.
2. **Native pickers.** Choose folder… opens the Windows folder dialog (Cancel leaves the field unchanged). Choose file…
   opens the Windows Open dialog filtered to package manifests.
3. **Dependency refusal while planning.** Choose file… > `D:\blueberry-eng\engineering\media\packages\module.media\module.media-1.1.1.manifest.json` > **Check**.
   Expected: module.media shows *Missing dependency* (runtime.ffmpeg-min is neither installed nor beside it), and **Import** stays disabled.
4. **Import all nine.** Type or choose `D:\blueberry-eng\engineering` > **Check**. Expected: nine rows *Will import*,
   dependencies first, with total file and disk sizes. **Import (9)**: one *Import packages* job in the Job Center
   with progress and Cancel. Expected: *Imported and verified: 9*, and all nine rows appear under *Installed packages*
   **without restarting**. In a build with the provisioning service, these nine pinned identities run through the same
   pinned service as *Get packages*: a substitute file with the same id and version is refused.
5. **Features see the change in the same session.** Without restarting, open Director Studio, Subtitle Studio and Media.
   Each reports its packages as installed and opens as accepted. Media's state follows the registry revision once R04
   adopts it (#143).
6. **Remove needs confirmation.** Installed packages > **Remove** on bb.assets.interior 1.0.1. Expected: an inline
   question "Remove bb.assets.interior 1.0.1?" with **Remove** and **Keep**. **Keep**: nothing changes.
7. **Registry refuses a dependency.** **Remove** on runtime.ffmpeg-min 8.1.4-bb.4 > **Remove**. Expected: *Not changed:*
   with the registry's reason (module.media needs it). The row stays.
8. **Confirmed removal refreshes at once.** Remove bb.assets.interior, bb.materials.core, module.asr, module.media, then
   runtime.ffmpeg-min, confirming each. Each row disappears in the same session.
9. **Cancel.** **Check again** > **Import** > **Cancel** at once. Expected: *Cancelled. Imported before cancelling: N*.
   Exactly N of the five rows are back, and nothing is half installed.
10. **Retry.** **Check again** > **Import**. All nine rows are back.
11. **Restart** Blueberry. The same nine rows show; nothing loads at startup (*In use* badges are absent).

Record each observation as PASS/FAIL with a screenshot. CI runs the same steps on the installed build:
`prv-r02-packages` workflow, Windows job, `tests/ui/installed/prv_r02_installed_probe.ps1` (cases U01–U15).
