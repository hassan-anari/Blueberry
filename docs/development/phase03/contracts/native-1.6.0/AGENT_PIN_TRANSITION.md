# Agent 1.1.0 ↔ Native 1.6.0 pin transition (BB-PRODUCT-ADMISSION03)

Goal: both accepted contract deltas — Native 1.6.0 (+ the transcript files) on PR #115 and Agent 1.1.0 on PR #116
(`integration/ph04-agent-int02`, combined candidate `2cf695e0`) — reach `phase03/integration` with exact pins, and
neither can be lost silently, whichever lands first. Owner decision Issue #79 comment 7616874958, items 4 and 6.

## 1. The two guards and who changes what

| Guard | File | Native 1.6.0 (this PR) | Agent 1.1.0 (#116) |
|---|---|---|---|
| server-ci contract guard | `server/scripts/contract_delta.py` + `docs/development/phase03/agents/F-BACKEND/CONTRACT_DELTA_P1_P2.sha256` | entries in `CONTRACT_DELTA_P1_P2.sha256`; a comment only in the script, placed apart from #116's hunks | `CANDIDATE_PIN` = `docs/development/phase04/agent-bridge/contract/CONTRACT_DELTA_AGENT_1_1_0.sha256` (10 files) read by the script |
| independent QA guard | `server/qa_validation/tests/test_qa_contract_compat.py` | `NATIVE_1_6_0` (11), `TRANSCRIPT_1_0` (5), `NATIVE_OPERATIONS_1_6_0` (this PR) | `AGENT_1_1_0` (10) + `NEW_OPERATIONS` (5 HTTP ops, 64 total): **`qa_pin_agent_1_1_0_union.patch`** (this directory) |

The two contract deltas are disjoint by file (Native: native schemas/fixtures/headers, transcript files,
`domain.v1.json`; Agent: `agent.v1.json`, OpenAPI, `SPEC.md`, `compat.v1.json`, examples). Both guards fail closed:
a file of either delta that is not pinned, or differs from its pin, or a pinned file that disappears, fails the job.

## 2. Order (the only one; no intermediate state drops a delta)

1. **#115 merges first** (after its gates pass on the exact head and the transcript admission is recorded). The
   integration baseline then carries native + transcript files, both guards pinning them exactly, no Agent file.
2. **#116 forward-merges that baseline.** Verified here by a trial merge of this PR's executable head with `2cf695e0`:
   *textually clean* (no conflict in any file, `contract_delta.py` included). On the merged tree:
   - server-ci guard: passes (41 files = baseline + P-1/P-2 + native + transcript + Agent candidate pin).
   - QA guard without the union patch: **fails** (`test_delta_is_exactly_the_pinned_files`: the six new Agent files are
     unlisted) — so the Agent delta cannot enter unpinned.
   - QA guard with `qa_pin_agent_1_1_0_union.patch` applied (`git apply`, clean): **passes** — 36 paths pinned by exact
     SHA-256 (Agent's four amended name-pinned files `SPEC.md`, `examples/index.json`, OpenAPI, `compat.v1.json` become
     exact), HTTP operations = baseline + exactly {createAccountExportDownloadIntent, ackLocalAction, getLocalAction,
     reportLocalActionOutcome, revertProposal} (64), native operation table unchanged.
   - `validate.py` on the merged tree: 4501 assertions, 0 failed; transcript fixtures current.
   The union patch is applied in the same commit as the forward merge (an E-QA-reviewed pin edit, owner item 4).
3. If instead #116 must land first, it applies only the Agent half of the patch (the `AGENT_1_1_0` dict, the
   `NEW_OPERATIONS` set, 64 operations) to the QA test as it is on the baseline, and #115 then re-applies its native
   half on top. In both orders the final QA test carries the same four dicts and operation sets as the result of step 2.

Never: resolving a later conflict by taking one side's whole QA test (that drops the other delta's dict; the guard then
fails on the other delta's files, which is the intended fail-closed signal, not something to silence).

## 3. Values

Agent digests: `CONTRACT_DELTA_AGENT_1_1_0.sha256` at `2cf695e0`, re-computed from the merged tree (identical).
Native and transcript digests: `NATIVE_1_6_0_PINS.md`. Union patch SHA-256 and the verification run are recorded in
`HANDOFF.md` §4.
