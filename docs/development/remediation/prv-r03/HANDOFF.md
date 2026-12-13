# PRV-R03 HANDOFF

Branch remediation/prv-r03-functional-core, Draft PR #142 -> phase03/integration, base 90a37f58.
Pushes go through the GitHub REST git-data API (sandbox has no git credentials); remote SHAs are recorded in PR #142.

## Done
- Provisioning service (local + public anonymous), CLI, Packages card (EN/FA), setup --essentials/--download-essentials/provision.
- Pins file + compiled table + consistency check; eligibility register; publisher + anonymous verification.
- PRV-003: hash-pinned requirements, preflight, clean-venv CI checks; INSTALL.txt / unified installer text updated.
- Linux local: test_prov local 17/17 PASS, run_fetch 5/5 cases PASS (loopback HTTP through the real bbf_net path).

## Pending / next
- Record the first Windows run of prv-r03-provisioning (W1-W13) and the publisher run in PR #142.
- Public essential Media waits on D-R03-1; after approval add runtime.ffmpeg-min to the request file with the LGPL
  corresponding-source attachment (deps.lock upstream archives + build_ffmpeg.sh).
- GUI interaction probe of the card (UIA) on the installed build: owner retest or a follow-up UIA case.

## Commands
- `python3 tools/release/check_provisioning_set.py`
- `ctest -L provision` (Linux, Media engineering configuration)
- `blueberry --provision status|plan|install|download|check-media`
