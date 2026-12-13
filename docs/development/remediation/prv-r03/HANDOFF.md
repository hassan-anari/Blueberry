# PRV-R03 HANDOFF

Branch remediation/prv-r03-functional-core, Draft PR #142 -> phase03/integration, base 90a37f58.
Pushes go through the GitHub REST git-data API (sandbox has no git credentials); remote SHAs are recorded in PR #142.

## Done
- Provisioning service (local + public anonymous), CLI, Packages card (EN/FA), setup --essentials/--download-essentials/provision.
- Pins file + compiled table + consistency check; eligibility register; publisher + anonymous verification.
- PRV-003: hash-pinned requirements, preflight, clean-venv CI checks; INSTALL.txt / unified installer text updated.
- Linux local: test_prov local 17/17 PASS, run_fetch 5/5 cases PASS (loopback HTTP through the real bbf_net path).

## Verified
- Executable source e0b92df98af5215ac5f62eb1fb0b861caa21c090; prv-r03-provisioning run 49126240470 all jobs green (W1-W15, test_prov 17/17, fetch 5/5 on Linux and WinHTTP); installer artifact 16680614236 (setup ZIP sha256 90449aa40d8f5d43dae66e6e97846a8964a420848d0ae57d76b08aada78ccd6c); evidence 16680484662 / 16681495446.
- Publisher run 49125626073: 6 eligible identities public + index serial 1 (evidence 16680932978).

## Pending / next
- Public essential Media waits on D-R03-1; after approval add runtime.ffmpeg-min to the request file with the LGPL
  corresponding-source attachment (deps.lock upstream archives + build_ffmpeg.sh).
- GUI interaction probe of the card (UIA) on the installed build: owner retest or a follow-up UIA case.

## Commands
- `python3 tools/release/check_provisioning_set.py`
- `ctest -L provision` (Linux, Media engineering configuration)
- `blueberry --provision status|plan|install|download|check-media`

## PRV-R03-D01 (closure)
- Executable head 459fba064668e0a270ef0b235ff1ab9d09f02e37 (code identical to bb93b07b except the compliance workflow).
- prv-r03-provisioning run 49148908261 on 459fba06: Linux (test_prov 17, updater U1-U2, fetch 5, test_ui_provision 8/8, i18n), Windows W1-W17 + test_ui_provision 8/8 on Windows, boundary PASS.
- prv-r03-compliance run 49148908185 on 459fba06: 5 deterministic source kits; FFmpeg LGPL check C1-C6 PASS on the issued bytes; FriBidi relink from the kit alone, unmodified + marked change, for bb.subtitle 1.1.0 and 1.2.0-eng.1 (exports/imports, LoadLibrary + bbf_module_entry, marker only in the modified relink); boundary PASS.
- Index release bb-packages-index-v1 set to prerelease (it was GitHub's latest release).
- Dispositions + blockers B-1..B-3: LICENSING_DISPOSITIONS.md. Nothing newly published: every held identity still has an owner/legal condition.
