# PH04-AG-DRAFT-PERSIST — handoff

## I03 (current): final B-3 correction (verdict #129 7652556812, QA02)

Status: **AGENT-PERSISTENCE-FINAL-CORRECTION-COMPLETE**. Record: `PERSIST.md` §I03. Executable
**`8dc8bd9305b5890b8fa6630882530cbb3cae956c`**; records: the commit carrying this file (`[skip ci]`). Runnable ZIP
`blueberry-ph04-m1r01-win64-8dc8bd9305b5`, artifact 16620987096 (`sha256:7acecdb8…`).

Checkpoint: `8dc8bd93` B-3: `bb_agrs_retry` never imports a replaced file into an account the session already restored
(supported file set aside then owner's state written; newer file untouched; failure stays unavailable); R1/R2/NEWER/
hand-over regressions; 15th mutant `B3-retry-reimports-changed-file`. Delta limited to `bb_agent_recsess.c`,
`test_agent_recovery.c`, `recovery_negctl.py`.

Local: `test_agent_recovery` 597/0 plain and ASan; `test_ui_agent_recovery` 44/0; negctl 15/15, restored 597/0.
CI on `8dc8bd93` (attempt 1, all success): m1-r01 48982008215 (12/12, negctl 15/15, Windows DPAPI page heap 588/0),
agent-ui 48982011040, win-agent-e2e 48982013805, cr002 48982016656 (DLL-13 G-4 diagnostic as before), phase03-build
48982019974; PR workflows 489820063xx–4xx.

Next action: forward integration per QA02 recommendation (owner action); no further acceptance cycle.

## I02 (superseded by I03): final recovery safety closure — B-1, B-2, R-1 (verdict #129 7650374279)

Status: **READY-FOR-AGENT-PERSISTENCE-FINAL-DELTA-ACCEPTANCE**. Record: `PERSIST.md` §I02. Executable **`4b9d0a03b53e940ddc8dc9f2864e36bbc7141b86`**; records: the commit carrying this file (`[skip ci]`). Runnable ZIP `blueberry-ph04-m1r01-win64-4b9d0a03b53e`, artifact 16617773044.

Checkpoints (all remote-verified):
- `6cabdf88` forward-integrate promoted `phase03/integration` `3e6a2517` (clean merge).
- `69df5c16` single-writer ownership, recovery session, write-ahead status gating, EN/FA banner, InitOnce DPAPI.
- `a078b228` permanent negative controls `tools/agent/recovery_negctl.py` (14 mutants) gated in phase04-m1-r01.
- `1e30fc78` first I02 candidate: all gates green except phase04-m1-r01 Linux connected Agent UI E2E (run 48970917371): on Linux (no protector by design) the shell showed recovery unavailable and blocked every send.
- this commit: D-7 (recovery offered only where the platform has protected storage by design; Windows DPAPI failing at run time still blocks) — executable candidate.

Local (Linux aarch64, gcc 14.2, Debug, asserts, fault injection, -Werror): `test_agent_recovery` 481/0 plain and
ASan+UBSan+LSan; `test_ui_agent_recovery` 44/0 plain and ASan; Agent suites unchanged counts; negctl 14/14 detected,
restored 481/0. mingw `-Werror` compile of store, session, model and test OK.

Commands:
- `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON -DBB_FAULT_INJECTION=ON`
- `cmake --build build --target test_agent_recovery test_ui_agent_recovery && build/tests/ui/agent/test_agent_recovery`
- `python3 tools/agent/recovery_negctl.py --build build --out negctl-out`

CI on `4b9d0a03` (attempt 1, all success): m1-r01 48975455136 (12/12, negctl 14/14), agent-ui 48975457811, win-agent-e2e
48975460521, cr002 48975463266 (DLL-13 G-4 diagnostic as before), phase03-build 48975465948; PR workflows 4897545xxxx.

Next action: independent focused re-acceptance of B-1, B-2 and R-1 only (PERSIST.md §I02.2–§I02.5).

## I01 (superseded by I02)

**Status: READY-FOR-AGENT-DRAFT-PERSISTENCE-ACCEPTANCE.** Record: `PERSIST.md`.

- Branch `phase04/agent-draft-persistence`, Draft PR #129 into `phase03/integration` (not merged).
- Base (promoted, verified): `3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb`.
- Executable candidate: **`5448cd34442f46f7bb40d7e4a77a6bc63d4cbb06`** (all CI in PERSIST.md §8 on exactly this SHA).
- Records commit: the commit carrying this file (docs only, `[skip ci]`).
- Runnable ZIP: `blueberry-ph04-m1r01-win64-5448cd34442f`, artifact 16609536358.

Commands (local Linux):
- `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON -DBB_FAULT_INJECTION=ON`
- `cmake --build build --target test_agent_recovery test_ui_agent_recovery && build/tests/ui/agent/test_agent_recovery`
- Negative controls: `python3 evidence/negctl.py` (paths at its top; a worktree of the candidate + a build dir).

CI dispatch (workflow files on `main` take `ref`): phase04-m1-r01, phase04-agent-ui, phase04-win-agent-e2e,
phase03-cr002-linux, phase03-build.

Next action: independent focused acceptance of the recovery delta (PERSIST.md §4–§5); owner decision on D-6 (keep the
System32 dynamic resolution, or allowlist `CRYPT32`); then integration with the next baseline.

Known: one intermittent shared-sync E2E step (m1-r01 TLS run 2, attempt 1) recorded in PERSIST.md §8 for its owner.
