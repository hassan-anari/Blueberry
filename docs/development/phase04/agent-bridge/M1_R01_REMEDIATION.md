# PH04-AB-M1-R01 — Targeted remediation record

Branch `phase04/agent-bridge-m1`, Draft PR #67 → `phase03/integration-candidate`. Input: independent QA PR #72
(`phase04/qa-agent-bridge-m1` @ `53b6037`, findings QA-M1-F01..F11). This pass continues M1; it does not restart it
and does not import PR #76. Dates are 2026-12-10 unless stated. Exact SHAs, runs and artifacts: M1_EVIDENCE.md.

## Commits of this pass (fast-forward on `1affa09`)

| SHA | Scope | CI |
|---|---|---|
| `65893fa` | R1 controller lifetime (`bb_agent_raw_owner` / `bb_agent_raw_release`, `bb_brc_attach`), `test_bridge_lifetime` | `[skip ci]` |
| `ef9c006` | R4 durable advertised catalogue binding; R2 `r6_sync` diagnosis in the E2E | `[skip ci]` |
| `028ddf5` | R3 number domain, R5 atomic outcome accounting, F07 README, workflow `phase04-m1-r01` | run 48523881301: lifetime jobs FAIL (found the ledger UAF), all else PASS |
| `defc817` | `[lifetime-only]` witness checkpoint: regression test **before** the fix, test_bridge in all loops, Windows gdb diagnosis | run 48527938254: expected FAIL (witness) |
| `c1f6877` | **final executable**: `bb_br_ledger_get` lifetime fix, header comments, records | run 48529053815: **success 12/12** (lifetime clean on Linux and Windows, 5/5 Windows TLS E2E, Linux E2E, server, release/debug/stubs) |
| (records) | docs only: evidence, handoff, matrix, implementation | no executable change |

## R1 — QA-M1-F02 controller / model lifetime

Ownership model (header `src/ui/agent/bb_agent.h`, "raw request owners"):
- The **model** owns every raw request and its response body until the transport is drained; it frees them itself.
- A **client** (the bridge controller) registers with `bb_agent_raw_owner(m, client, gone_fn)`. `bb_agent_raw_release(m,
  client, notify)` detaches the client: its requests lose their callback, **are not cancelled**, the remote effect is
  untouched (stop local observation ≠ cancel remote effect), the response is still drained and freed by the model.
- When the **model** is freed first, every registered client is told (`gone_fn`) and drops its model pointer.
- `bb_brc_free` releases its requests and its context provider; `bb_brc_attach(c, m)` (re)binds after a transport
  rebind, sign-out, workspace close or controller recreation. Unreported ledger rows stay durable for the next
  controller; nothing is re-executed.
- Shell (`bb_shell_agent.c`, one attach call; no visual change) and the E2E restart path use `bb_brc_attach`.
- Regression inputs: `test_bridge_lifetime` (controller first / model first / recreate / switch model / teardown in
  every order) and QA's probes `qa_ctl_teardown_asis` / `qa_ctl_teardown_defer`, **unchanged**, mounted read-only
  from `53b6037` by the workflow. Loops: ASan+UBSan ×20, MALLOC_PERTURB_=165 ×20, Windows full page heap ×20 each,
  test_bridge ×10 in each mode.

### Second lifetime defect found by the R1 loops — `bb_br_ledger_get` (M1-owned, fixed)

Run 48523881301 (exact `028ddf5`): Linux ASan `heap-use-after-free READ ... bj_int bbf_json.c:307 ← bb_br_ledger_get
bb_bridge.c:344 ← send_due ← bb_brc_tick` (freed at `bb_bridge.c:331` by the same function); Windows full page heap
`0xC0000005` 20/20 for test_bridge_ctl, test_bridge_lifetime and both QA probes. Cause: `bb_br_ledger_get` freed the
stored row text right after `bj_parse`, then decoded `attempt`, `ack_reported`, `reported`, `updated_ms`, `base_rev`,
`committed_rev` from the parser's raw spans into that text (numbers are read from `bj_val.raw`; only strings are
decoded into doc-owned memory). Present since `a1516c3`.

Effect on product behaviour (before the fix): the values were normally still intact (no allocation between the free
and the reads), which is why every functional suite passed; on a reused block they could be wrong — e.g. `reported`
or `ack_reported` misread (a resend of an idempotent report, or a missed one until the next restart), or the bounded
index evicting a row it should keep (`index_add` decides on `terminal && reported`). Page heap / ASan turn it into an
access violation, which also explains why QA's *deferred* probe never crashed on a normal heap (0/30) but crashes 20/20
under page heap.

Fix: the row text is released only after the last decoded read (`bb_bridge.c`, `bb_br_ledger_get`). Audit of every
`bj_parse` → free pattern in `src/**`: no other M1 site reads a span after the free (`bb_guide` keeps its buffer for its
lifetime); the one Foundation site is reported, not changed (FOUNDATION_REPORT_ONLINE_LINK_LIFETIME.md).

Targeted regression: `test_bridge` `test_ledger_numeric_fields` — every numeric member with sentinel values read 200×,
plus a child process with glibc's thread cache off and `MALLOC_PERTURB_=165` so the read-after-free is deterministic
without a sanitizer. Witness: it **fails** on the pre-fix source (`defc817`, run 48527938254: `test_bridge 558 checks,
1 failed`; locally the same) and passes after the fix. Windows (independently diagnosed, not assumed): run 48527938254 on the pre-fix source, full page heap, all five
executables `0xC0000005` (test_bridge_ctl, test_bridge_lifetime, both QA probes 20/20; test_bridge 10/10); gdb under the
same page heap stops every one of them at the **same frame**: `bj_int (bbf_json.c:307) ← bb_br_ledger_get
(bb_bridge.c:344) ← send_due (bb_bridge_ctl.c:339) / bb_br_ledger_receive (bb_bridge.c:415)` — the same defect as the
Linux ASan report, no second root cause at the first fault. The post-fix page-heap loops are the regression (final CI).

## R2 — QA-M1-F01 Windows sync after proposal approval

Hypothesis (from `bbf_app_online.c` ~1195): the server's approval emits `sync.changed`; the composition's stream
starts a pull round itself; an explicit `bb_online_sync_now` issued while that round runs returns `BBF_E_BUSY`
("a sync round is already running"). The 4c78929 test wrote
`CHECK(bb_online_sync_now(g_on, &e) == BBF_OK && idle(60000))` — on BUSY the `&&` skipped `idle()`, so the very
next line read the item before the running round applied it: exactly QA's pair `:846` + `:848` (QA run 48511707711,
commit-exact log). On Linux the stream round is usually finished before the test's call (faster loopback), hence no
failure there.

Evidence (run 48523881301, exact `028ddf5`, five independently initialised windows-2025 runners, real backend over
TLS; R6-DIAG lines printed by the new `r6_sync` helper before each explicit sync):

| Run | approve: before → sync_now#1 | revert: before → sync_now#1 | Result |
|---|---|---|---|
| 1 | idle → OK | idle → OK | PASS 21/0 |
| 2 | **running=1 → BUSY**, waited idle 0.02 s → #2 OK, item present | idle → OK | PASS 21/0 |
| 3 | idle → OK | **running=1 → BUSY**, waited idle 0.02 s → #2 OK, item present | PASS 21/0 |
| 4 | idle → OK | idle → OK | PASS 21/0 |
| 5 | idle → OK | idle → OK | PASS 21/0 |

Final executable `c1f6877`, run 48529053815, five more independent runners: run 1 revert **running=1 (`"state":"syncing"`)
→ BUSY → waited idle 0.03 s → OK**; the other nine explicit syncs idle → OK; 5/5 PASS 21/0, no crash. Total on M1-R01
sources: 20 explicit syncs, 3 BUSY (each with the stream round verifiably running), 10/10 Windows runs PASS.

2 of 10 explicit syncs met a stream-started round — each a deterministic failure under the old assertion, each correct
under `r6_sync`. Linux E2E (same run): both syncs idle → OK. **BUSY explanation: confirmed** as the cause of the R6
pair at 846/848. It is a test-sequencing defect, not an INT02 storage/sync defect: the product refused a concurrent
round truthfully and the stream round applied the revision. `r6_sync` stays strict: BUSY is accepted only while a round
is verifiably running, and the item must be present afterwards. No storage or sync code was changed.

Not explained by BUSY: QA's one **crash** in a commit-exact Windows E2E (step 16). Candidates in M1 code, both now
fixed: the controller lifetime UAF (F02) and the `bb_br_ledger_get` UAF above (step 16 is the first step that drives
the controller's ledger). The final ≥5-run acceptance (run 48529053815) is on the fixed source.

INT02: the combined-head gate stays mandatory (INT02 alters `bbf_app_online.c` / `bb_stg_sync.c` around the same round).

## R3 — QA-M1-F04 canonical number domain

Explicit domain, no contract change: on the Agent paths that bind a digest to model-supplied values — local-action
`args` and `inputs`, proposal op `data` — JSON integers are admitted only within |v| ≤ 2^53−1; fractions and exponents
keep RFC 8785 semantics on both sides (they already agree); non-finite numbers were already refused.
- Server: `server/blueberry_server/agent/numbers.py` (`unsafe_number`); refusal `unsafe_number` in `ui.navigate`
  (before any lookup), `content.propose_changes` (before schema validation and any digest) and
  `local_actions.create` / `proposals.create` (defence in depth). The shared `contract.canonical` is unchanged (it also
  serves the sync domain).
- Desktop: `bb_ag_jcs_sha256_agent` (strict) and `bb_ag_proposal_digest` return −2 for an unsafe integer;
  `bb_br_request_parse` refuses with `unsafe_number` (reported as the local reason `unsafe_number`, not
  `digest_mismatch`). `bb_ag_jcs` (general RFC 8785) is unchanged.
- Valid vectors preserved: `local_action_golden.json` unchanged and re-checked (`bridge_golden.py --check`,
  `test_m1_bridge_golden`, QA DP-04/05).
- Cross-language boundary tests: `tests/fixtures/agent_bridge/number_domain.json` (66 vectors: 0, ±1, ±(2^53−1),
  10^15, ±2^53, 2^53+1, 10^16, 10^20, 10^21, 2^64, fractions, exponents, `9007199254740993.0`; in args, inputs and
  nested op data) checked against the live server modules (`server/tests/test_m1_number_domain.py`) and the desktop
  (`test_bridge` `test_number_domain`); HTTP cases for 2^53 (refused) and 2^53−1 (admitted) through the real tool path.
- QA DP-03 still reports the general canonicalisers differ beyond ±2^53 — by design: those values never reach a digest
  on an Agent path now. Public contract text: **no amendment needed** (the contract does not promise integers beyond
  2^53; `unsafe_number` is a tool error code / local reason string, not a new wire state or schema member).

## R4 — QA-M1-F05 catalogue binding after rebind

The advertised catalogue digest is kept per account + device: memory, plus the workspace setting
`agent.la.adv/<account>/<device>` (restored after restart / reopen; never inherited by another account or device).
When unknown, the gate refuses `catalogue_unverified` — never skips the comparison. Capability, account, workspace,
device binding and confirmation are unchanged. Tests: `test_bridge_ctl` `test_catalogue_binding` (restart, rebind,
stale catalogue, account switch, valid recovery after a fresh send); QA CR-05b now PASS.

## R5 — QA-M1-F06 conflicting outcomes (Amendment B)

`local_actions.outcome()`: the decision, the evidence append and the stored idempotent answer are one transaction on
the locked record. First terminal report wins; a contradicting report (before or after the winner, including the
interleaving where it passed the open-record check before the winner committed) gets 409 `outcome_conflict`, is
appended as evidence in the same commit, and its key replays the same 409. An identical repeat replays the original
answer. Tests (`test_m1_local_actions.py`): interleaved loser, concurrent contradicting reports, identical idempotent
repeats, uncertain delivery then late report, account isolation. QA QS-06 (strict xfail) now XPASSes — the expected
sign of the fix. No established outcome is changed.

## R6 — records

- **F03 provenance (historical runs reclassified):** the three PR-triggered runs cited as final for `4c78929` ran on the
  **merge tree `1904c59`** (= `4c78929` into `ae1ebf1`), not the commit: server-ci 48433863537, contracts-v1 48433863396,
  phase04-win-agent-e2e 48433863373. Commit-exact for `4c78929`: contracts-v1 push 48433855401, phase03-e2e dispatch
  48433854870, phase04-agent-ui 48435698262, phase03-build 48435703839. QA's commit-exact Windows E2E: 1 PASS, 2 R6 FAIL,
  1 crash; merge tree 3/3 PASS. M1_EVIDENCE.md now labels every run CE (commit-exact) or MT (merge tree). The R01
  workflow checks `HEAD == github.sha` on push in every job.
- **F07:** the agent-ui review ZIP README no longer says "desktop binding pending". The R01 product ZIP carries its own
  README and no evidence.
- **F08 ledger capacity (documented, unchanged behaviour):** `BB_BR_LEDGER_MAX` = 64 indexed rows. When full, only the
  oldest row that is terminal **and** reported leaves the index (its row stays as history); pending, dispatching,
  `effect_unknown` or unreported rows are never evicted, so a ledger of 64 unresolved rows refuses new actions with
  `ledger_full` — no fabricated outcome. A row that cannot be parsed is dropped from the index but its stored text is
  kept. Safe future recovery (not implemented, needs a decision): reconcile unresolved rows against the server record
  (`GET /agent/local-actions/{id}`) and only then release them; never time-evict.
- **F09 expiry terminology:** an action the desktop refuses because it expired before execution is reported as
  `timed_out` with error `expired` — admitted by the outcome schema. `expired_unexecuted` remains a defined *server*
  state in Amendment B's table, but the outcome schema refuses it (QA QS-04, 422) and M1 never sends it. No new wire
  state; aligning the schema with Amendment B (or the table with the schema) needs owner approval. EXECUTION_PROTOCOL
  §12.7 records the mapping.
- **F10 naming:** wire `device_id` = protocol "device binding"; EXECUTION_PROTOCOL §12.2's B0..B5 (received,
  dispatching, temp, verified, revision commit, reported) vs `bb_bridge.h` B0..B5 (received, temp written, final
  verified, revision commit, terminal state, reported) — mapping table in §12.7; the code names are the crash-point
  labels (`bridge.B0..B5`).
- **F11 simulated vs real interruption:** the E2E "restart" case writes `DISPATCHING` directly into the ledger and then
  runs a fresh controller — a simulated restart. Real process interruption is in `test_bridge` (child process exits at
  `bridge.B0..B5`) and QA BX-01..03 (crash inside the atomic B3+B4 commit). Stated in the E2E comment and §12.7.
- **F-M1-06** (TLS refusal shown as `offline`): tracked **release obligation** for the Phase 03 / UI owner (a distinct,
  truthful TLS error presentation before E2). Not changed here.
- **F-M1-07** (card visuals / UIA walk): out of scope for this pass; independent Agent UI acceptance.

## Scope kept
No change to Agent visual layout, scrolling, composer, dock, version controls or Action Card presentation (one
`bb_brc_attach` call in `bb_shell_agent.c`); PR #76 not imported; no PLAN-04, Undo control, M1b, engine adapters, live
providers, new wire states or schema changes; shared-interface additions are M1-owned headers only
(`bb_agent.h`, `bb_bridge.h`, `bb_bridge_ctl.h`). Foundation files untouched (the defect found there is reported).
