# BB-PRODUCT-INT06 — Consolidated owner acceptance procedure (engineering, TEST trust)

Product: unified engineering installer of gated executable `b01b984e215a0c86b82fa2c51c7c98aad4f5038d` (build_id
`bd49b7f222c2c3fdd`, release 0.2.0, contract 1.7.0, trust engineering-test-trust). Not a release, not production signed.
Physical detail and budgets: `docs/development/phase06/agents/J-MODEL/act01/PHYSICAL_AND_PERSIAN_ACCEPTANCE_PROCEDURE.md`.

## 0. Preconditions
- RD-A and RD-B as #105 A1/A2 define them (Windows 11 x64, 8 GB, 4-core, iGPU). Python 3.12, GitHub CLI logged in as
  the owner (push access: the restricted drafts are invisible to anyone else), a checkout of `b01b984e` (or the promoted
  phase03/integration) **outside** the folders below.
- Folders: install `%LOCALAPPDATA%\Programs\Blueberry`, data `%LOCALAPPDATA%\Blueberry`, optional packages
  `D:\blueberry-eng`, Semantic `D:\blueberry-semantic`, model work dir `D:\semwork` (all outside any git tree).

## 1. Install the core (installer stays core-only)
```powershell
gh run download 49054636995 -R hassan-anari/Blueberry -n blueberry-ph09-unified-ENGINEERING-TEST-TRUST-win64-b01b984e215a0c86b82fa2c51c7c98aad4f5038d -D D:\bb-installer
Get-FileHash D:\bb-installer\Blueberry-0.2.0-windows-x64-eng-testtrust-setup.zip   # dfb87f56a54eb2129b4d48d691e4375f997eb528bff422b3864804a3ec21ada2
Expand-Archive D:\bb-installer\Blueberry-0.2.0-windows-x64-eng-testtrust-setup.zip D:\bb-installer\x
D:\bb-installer\x\Blueberry-0.2.0-windows-x64\blueberry-setup.exe install
```
Artifact 16651401583 expires **2026-12-27 05:44 +0330**; after that, re-run `phase09-release` (workflow_dispatch,
`unified_matrix=true`) on the promoted head. Check: Blueberry starts; Settings/About shows the engineering TEST-trust
label; Rules subtitles work with no optional package.

## 2. Accepted optional modules (Director, Media, ASR, Subtitle 1.1.0)
```powershell
$env:GH_TOKEN = gh auth token
python tools\release\acquire_installer_packages.py --dest D:\blueberry-eng
D:\blueberry-eng\start-blueberry-engineering.cmd
```
**PRV-R02 update:** install all nine identities in one step in Settings → **Packages & resources** → *Add packages from a
folder* → `D:\blueberry-eng\engineering` → **Check** → **Import (9)**. The rows appear under *Installed packages* without a
restart. The full steps (pickers, dependency refusal, remove confirmation, cancel, restart) are in
`docs/development/product/prv-r02/OWNER_PROCEDURE.md`. The Director/Subtitle *Install engineering packages* actions still
work and refresh the same list. Check each module opens and works as accepted (Director view, Media import/ASR transcript,
Subtitle Studio Rules compose/export).

## 3. Optional Semantic FP32 (user-initiated; Rules stays the default)
```powershell
$env:GH_TOKEN = gh auth token
python tools\release\acquire_semantic_optional.py --dest D:\blueberry-semantic          # engine 1.2.0-eng.1 + runtime 1.32.0-bb.2
# install the pinned conversion toolchain the builder checks (it installs nothing itself):
#   torch 2.15.0+cpu, transformers 5.26.0, tokenizers 0.23.3, onnx 1.23.2, onnxruntime 1.32.0
python engines\semantic\packaging\build_local_model_package.py --work D:\semwork --out D:\blueberry-semantic
```
The builder downloads the pinned upstream snapshot, converts with the unchanged `reference.py` and refuses unless the
FP32 ONNX equals `189cd1a5…` and vocab `8d960672…`; it writes `bb.semantic.shenavasanj-fp32` 1.0.0-bb.1 (TEST key).
Then in Blueberry: Subtitle Studio → Optional → folder `D:\blueberry-semantic` → **Check folder** (sizes shown) →
**Install** (one Job Center job; cancellable) → tick the opt-in → choose FP32 explicitly on a document.

Expected (each a recorded observation):
1. Before opt-in an FP32 choice is refused before any admission; Rules composes normally.
2. Restart Blueberry and restore the workspace: nothing heavy loads, no reservation (Task Manager memory flat).
3. Installed / opted-in / loaded are independent: removing the opt-in keeps the packages; installing does not load.
4. Explicit FP32 request: one Job Center row; on RD-A/RD-B it either completes with an FP32 result (provenance names the
   model) or is refused truthfully as *Insufficient resources*; never a silent Rules result.
5. Cancel from the Job Center row during load/analysis: state returns truthfully; nothing stays reserved.
6. Remove from the Optional card: `bb.subtitle` 1.1.0 is active again; if the runtime library is still mapped the card
   says it finishes after a restart — restart and confirm.

## 4. Physical and Persian acceptance (owner-run; not done in cloud CI)
#105 **A1–A10** on RD-A and RD-B exactly as the physical procedure defines (A3 cold load, A4/A5 measured peaks — A5
replaces the calculated M4 1 752.0 MiB — A7 install peak, A8 uninstall, A9 offline with network disabled, A10 every
call site passes admission), then **B1** Persian human-quality review (#58). Record results on #105; do not re-run to
improve a figure. Historical QA4 stays FAIL; M4 stays calculated until A5 is measured.

## 5. Status separation
1. **Engineering functionality completed (this wave):** integrated RA01/RA02 shared admission, Semantic ACT01–ACT03
   activation controller and Studio route, unified core-only installer with lifecycle, issued FP32 engineering engine
   `bb.subtitle` 1.2.0-eng.1, product install/removal path for engine + runtime + locally built model, owner
   acquisition tooling; all gates in `INT06_FINAL_INTEGRATION.md` §E green.
2. **Owner-run physical/quality acceptance:** sections 3–4 above (A1–A10, B1, real-weight FP32 inference on RD-A/RD-B,
   L2 two-device real-weight reproduction per `act03/L2_TWO_DEVICE_REPRODUCTION_PROCEDURE.md`).
3. **Deferred final-release obligations:** D-TRUST-FINAL / E1–E2 / D-SIGN (offline keys, signer scope incl. package-id
   scope, rotation/revocation, successor identities, TEST-module migration), E3 production `bb.subtitle` 1.2.0, E4
   activation, E5 release, Windows Authenticode, licensing C1–C3 incl. FriBidi RS-5 and D-SRC/D-ASR-GPL/D-CRT/D-LIC/D-PAT,
   production model package (#105 D4/D5/D6), model weight redistribution (G11, stays forbidden).
4. **Future feature backlog (outside this wave):** public `semantic@1` capability, idle-timeout retention policy,
   additional providers/models, GPU Semantic, any new UI beyond the Optional card.
