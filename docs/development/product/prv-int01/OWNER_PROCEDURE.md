# PRV-INT01 — Owner installation and physical retest procedure (engineering 0.3.0, TEST trust)

One procedure for the integrated product revision of Issue #136. It replaces, for this build, the install and package
steps of `bb-product-int06/OWNER_ACCEPTANCE_PROCEDURE.md` §1–§2, `prv-r02/OWNER_PROCEDURE.md` and the acquisition part of
`prv-r09/OWNER_PROCEDURE.md`. Engineering build, TEST trust: **not a release, not production signed**. Exact identities of
the installer, the executable and every CI run are in `HANDOFF.md` §4–§5.

The ordinary workflow needs **no Git, gh, PowerShell, Python, command line or package building**. Everything below is
done with the installer and the Blueberry window.

## 0. What you need
- Windows 10/11 x64; the two review devices RD-A and RD-B as #105 A1/A2 define them for §6.
- The engineering packages you already acquired and verified for INT06: the folder `D:\blueberry-eng\engineering` (the nine
  accepted identities) and, for the optional Semantic set, `D:\blueberry-semantic` (`bb.subtitle` 1.2.0-eng.1 +
  `runtime.semantic-ort` 1.32.0-bb.2). Keep them **outside** the install and data folders. Nothing is rebuilt or re-issued.
- For Semantic FP32 only: **Microsoft Visual C++ Redistributable (x64) 14.44 or newer**, installed by you from Microsoft's
  permalink `https://aka.ms/vc14/vc_redist.x64.exe` (administrator / UAC). Blueberry never installs system software or
  elevates; without it the Semantic row says *blocked* with that link and downloads nothing.
- Internet only where a step says so (anonymous public packages, model preparation from the original sources).

### Not available as public downloads (unchanged legal holds)
Essential media as a whole (its `runtime.ffmpeg-min` is held: B-1/B-2(i)); the Subtitle engine `bb.subtitle` — B-2(i);
speech recognition `module.asr` — B-3; the Semantic runtime/engine — B-2(ii)/B-3. Model weights are never redistributed. In the app these
show **not available for download yet**; that is the truthful state, not a defect. Install them from your own folder (§2).
The six accepted public releases (`bb.director` 0.8.2, `bb.materials.core` 1.0.1, `bb.assets.interior` 1.0.1,
`font.base` 1.0.0, `bb.tpl.core` 1.0.0, `module.media` 1.1.1) and the index stay as accepted. Native provisioning from your files unblocks review; it does
**not** close the public-acquisition requirement.

## 1. Install or upgrade (ordinary installer)
1. In the browser (signed in to GitHub), open https://github.com/hassan-anari/Blueberry/actions/runs/49190667752 →
   *Artifacts* → `blueberry-prv-int01-ENGINEERING-TEST-TRUST-win64-4ccc43b8ed23f5454efa18e7f926a1daf25a8391` (artifact
   16708774232, 3.8 MB, available until **2027-01-13 05:16 +0330**). Optional check: the installer inside has SHA-256
   `3cfb19e45e9adc239b1a425b194af31957e62b539dcd1d49ed1ba42f41921105`; after expiry, re-run the `prv-int01-installed`
   workflow on the promoted head.
2. Extract `Blueberry-0.3.0-windows-x64-eng-testtrust-setup.zip`, open the folder, double-click **blueberry-setup.exe**.
   - **Already have INT06 0.2.0:** the same double-click upgrades in place. Your workspaces, brands, content and the
     packages you installed under 0.2.0 are kept; 0.2.0 stays retained as the rollback version.
   - **Clean machine:** a per-user install under `%LOCALAPPDATA%\Programs\Blueberry`; data in `%LOCALAPPDATA%\Blueberry`.
3. Start Blueberry from the Start menu. Expected:
   - If the package registry cannot be used (for example a newer or foreign registry), the **Startup recovery** screen
     appears **before** any workspace, names the reason and offers *Check again*, *Set aside and start a fresh registry*
     (keeps the original files) where allowed, and *Exit* (PRV-001).
   - A first run asks for a **workspace name and an initial Brand name** (both required, the Brand is never named for
     you); later runs reopen the last valid workspace and Brand, or ask you to choose when it is gone (PRV-011).
   - Settings shows the engineering **TEST-trust** label; the installed version is **0.3.0**.
4. Repair / rollback (if ever needed): running the same `blueberry-setup.exe` again repairs a damaged installation; the
   installed setup's *rollback* returns to the retained version with your data intact (both CI-verified, `HANDOFF.md` §5).

## 2. Provision your packages in the app (one native path)
Settings → **Packages & resources** shows, top to bottom: **Get packages** (the one catalogue and download path) →
**Add packages from a folder** → **Installed packages** → workspace pins → **Models prepared on this device**.
1. *Add packages from a folder* → **Choose folder…** → `D:\blueberry-eng\engineering` → **Check**. Expected: nine rows
   *Will import*, dependencies first, with sizes. (*Get packages* → **Install from a folder** and the Overview's first-use
   offer bring you to this same section; there is no second folder form.)
2. **Import (9)** → one *Import packages* job in the Job Center with progress and **Cancel**. The nine accepted pinned
   identities go through the verified provisioning service (exact pins and signer; a substitute file with the same id and
   version is refused; a failure or cancel rolls back what that run added). Expected: *Imported and verified: 9*; the rows
   appear under *Installed packages* and *Get packages* shows Essential media **Ready** — **without restarting**.
3. Already upgraded from INT06 with the packages installed there: step 1 shows them *Already installed*; nothing is needed.
4. Negative checks (record each): a folder with `module.media` but without `runtime.ffmpeg-min` → *Missing dependency*,
   Import disabled; **Cancel** during an import → *Cancelled. Imported before cancelling: N*, nothing half installed;
   **Check again** → **Import** completes (retry); **Verify** on a row re-checks every file.
5. Optional, internet: *Get packages* → Director group → **Download**: the published public packages download anonymously
   and verify; a held group (e.g. Speech recognition) says *not available for download yet* and changes nothing.

## 3. Previously blocked functionality — continue here
In the **same session** after §2 (no restart), each feature must report its packages as installed; installed ≠ active ≠
loaded: nothing loads until you use it.
- **Media (PRV-006):** Media → **Import** a local video/audio file (native Browse, consent, progress, cancel). Probe and
  preview work **without** speech recognition installed (*Import and preview ready · transcription needs optional speech
  recognition*). A broken file is refused with its reason.
- **ASR models (PRV-002, R09):** Media → *Transcribe* → the model list: a model not on this device shows **Prepare**, which
  opens Packages at *Models prepared on this device* (it never starts anything by itself). There:
  `bb.asr.fa.shenava-rizeh-v1.5` 1.5.0 → **Download and prepare** → confirm (≈ 48 MB, ≈ 205 MB free while preparing).
  Expected stages in the Job Center; final *Model installed*; the manifest is the issued `17bfef4a…`. Then transcribe a
  short Persian clip with that model chosen explicitly. Optional: 2026.12.5 (`760bd60d…`), 1.6.0 (`7d9cd9fe…`). If a row
  says *install first: module.asr*, the row offers **Get module.asr** (refused while held) and **Add from a folder**.
  Negative: cancel → *Paused, can resume* → Resume; network off → failure, nothing installed.
- **Subtitle (PRV-006, PRV-022):** the Media-to-Subtitle handoff of an imported clip, and Subtitle Studio
  → **Import video** (the same Media import, attached to the content item) (enabled with the reason shown when not). **SRT/JSON import** works with no Media or ASR package:
  Browse an `.srt` and a transcript `.json` (also a path pasted with quotes); each refusal names its reason (missing file,
  not a transcript, too large …). Rules compose/export as accepted.
- **Semantic FP32 (optional; Rules stays the default):** Subtitle Studio → **Optional** → **Prepare the model on this
  device** opens *Models prepared on this device* → `bb.semantic.shenavasanj-fp32` 1.0.0-bb.1 → **Download and prepare**
  (≈ 875 MB download, ≈ 4.2 GB free while preparing; VC++ prerequisite above). The job refuses unless ONNX `189cd1a5…` and
  vocab `8d960672…` match; a refusal is a real finding, record it. Then the same Optional card → folder
  `D:\blueberry-semantic` → **Check folder** → **Install** (engine + runtime by exact digest) → tick the opt-in → choose
  FP32 explicitly on a document; INT06 §3 observations 1–6 apply unchanged.
- **Director (PRV-019/020/021):** Director opens on the installed packages; the session starts only when opened and
  releases its resources when closed (watch Task Manager). Object insertion/removal and material editing stay deferred.

## 4. Content, Brand, Overview, Calendar (continuity)
Brand: section tabs never lock; leaving a changed section asks *Save / Discard / Stay* (PRV-009). Dates entered as
Jalali or Gregorian per your preference, Persian or Latin digits, leap Esfand (PRV-010). Content: rename a title, move
stages and read meaningful Activity entries (PRV-012/013); Archive is reachable; an approved item hands off to the
Composer (PRV-014/015). **Permanent delete stays disabled** — the action says why and Archive remains (PRV-017). The
Overview shows real counts of the open Brand and never shows online metrics as 0 (PRV-016). Apply a plan: its slots
appear in the Calendar on their dates, once, as planned items (PRV-018). Restart: everything above is still there.

## 5. Record
Record each observation PASS/FAIL with a screenshot on #136 (product findings) and #105 (physical). Note the Windows
build, display scaling and hardware (still missing from the original review).

## 6. Physical and Persian acceptance — unchanged and still pending
#105 **A1–A10** on RD-A and RD-B exactly as the physical procedure defines (A3 cold load, A4/A5 measured peaks — A5
replaces the calculated M4 — A7 install peak, A8 uninstall, A9 offline with the network disabled, A10 every call site
passes admission), then **B1** Persian human-quality review (#58). These are owner-run and **pending**; nothing in CI
substitutes for them. Historical **QA4 stays FAIL**; M4 stays calculated until A5 is measured.

## 7. What this build does not do
Permanent content deletion (PRV-017, deferred); Director object insertion/removal and material editing (PRV-019/020);
Price Emphasis renderer and Subject-Aware Depth (PRV-007A/B); unsupported Subtitle templates; product onboarding and the
operational AI Agent (PRV-023/024); external publishing, scheduling and analytics; production trust and signing; public
distribution of the held packages. V2 *AI Production Studio* exists as documentation only.
