# PH05-DS-INT02 final combined candidate acceptance (records only)

Verdict: **READY-FOR-DIRECTOR-AND-NATIVE-1.6.0-PROMOTION** for exact head `33e4480d28ec2c863d084ceda3706179da4304ee`
on promoted baseline `phase03/integration` = `d64b27b4919062ade047cfb8a4f85ea6c2b34fd3`.
Order hold: Planning + Brand (PR #122) promote first. If that advances the baseline, forward-integrate it and re-run
every gate below on the new exact head before promotion. This needs reuse mode only; 0.8.2 is never produced again.

## Candidate chain
`66431dfd` (producer source) → `bb2ac7dc` (CANON_*) → `e5ae2167` (#115 records 9703abf2) → `0134980e` (d64b27b4 +
QA02-C1 union, unchanged since) → `89030b19` (merge of the Agent lifetime fix `6432b12a`) → `33e4480d`
(ds-int02/ISSUANCE_DEVIATION_RECORD.md).

## Agent lifetime fix (shared; consumed, not reimplemented)
`6432b12aaf87a88bf819801d1f5ee76f2fefb62a` on `fix/agent-lifetime-lsan`, a single commit on `d64b27b4`:
- ev_run_status frees the owned run_json() result.
- bb_shell_agent_free calls bb_ag_block_free(&save_block).
- Adds test_agent_lifetime.

No contract change. Published to PR #122 (comment 7620936068).
- Original code + regression (`47af7119`, demo only): phase03-cr002-linux 48781399541 FAILURE. test_agent_lifetime
  aborts with LeakSanitizer reports from run_json/ev_run_status and bb_ag_block_copy/save_dialog_open.
- Fix alone: phase03-cr002-linux 48781464993 SUCCESS. test_agent_lifetime 25/0. DLL-13 is the only failure, classified
  SANITIZER-DIAGNOSTIC.

## Gates on 33e4480d (all success)
phase05-director-studio 48781724945 (reuse mode: build and package skipped, designated bytes verified; all 5 jobs) ·
phase03-cr002-linux 48781772800 · contracts-v1 48781731672 · phase03-build 48781738289 · phase03-e2e 48781745109 ·
phase03-win-e2e 48781752148 · server-ci 48781759039 · qa-phase03-backend-validation 48781766332 ·
phase04-agent-ui 48781780312 · phase04-win-agent-e2e 48781787413 · qa-phase04-agent-backend-validation 48781795140

## Preserved
- 0.8.2 bytes: zip e2aec990…4a9485, manifest 53c2c2dd…30db, sig 60ae5997…e670 (run 48769611455). These bytes are not
  produced again.
- 0.8.1 and GPU runtime 0.7.0 are unchanged.
- The QA02-C1 union file is unchanged since 0134980e.
- The engine files and the producer patch are unchanged.
- The sequencing deviation is recorded in ds-int02/ISSUANCE_DEVIATION_RECORD.md and still stands.

No baseline advance, merge, production signing or activation.
