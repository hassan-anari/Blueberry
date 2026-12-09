# PH04-AB-M1 — HANDOFF (implementation continuation)

Status: **EXPLICIT PARTIAL HANDOFF** — not READY-FOR-INDEPENDENT-M1-REVIEW. R1–R4 are complete with evidence; R5 is
started (model parsing + truthful card), R6 and the deterministic-provider run E2E of R7 are not done. The acceptance
blocker is scope, not a defect: the product shell has no bridge controller yet (R5), so no local action can be
confirmed, executed through the router, acknowledged or reported from blueberry.exe.

The design-phase handoff (PH04-AB01, READY-FOR-OWNER-ARCHITECTURE-REVIEW) is superseded by this file; the design is
unchanged and preserved at PR #63 `0f62d45` (design branch head `af81579`, identical tree).

## Identity

| Item | Value |
|---|---|
| Branch / PR | `phase04/agent-bridge-m1`, Draft PR #67 (no replacement branch or PR) |
| Start of this continuation | `0954cfe92302250d29a4fa7aebaa2fb6d67594a3` |
| Code checkpoints | `a1516c3` (R1–R3), `2594400` (R4) — CI below ran on `2594400` |
| Final head | recorded in the PR description (a commit cannot contain its own SHA) |
| Decisions | DECISIONS_M1.md (OD-AB-01..16 + Amendments A/B/C) — binding, not reopened |

## Completed (with evidence) — preserve

| Item | Where | Evidence |
|---|---|---|
| R1 checkpoint review; ledger hardening on `workspace_setting` (no migration needed) | M1_IMPLEMENTATION.md §R1; `bb_bridge.c` | test_bridge |
| R2 bridge unit + storage tests; server golden vectors | `tests/ui/agent/test_bridge.c`, `tests/fixtures/agent_bridge/`, `tools/agent/bridge_golden.py`, `server/tests/test_m1_bridge_golden.py` | local 484/0 (real store), 341/0 (stubs); server-ci 48419578816 |
| R3 Job Center fixture job; B0..B5 + `storage.tx.before_commit` by real child exit; recovery | test_bridge | same |
| R4 transport binding through the online composition; UI wake; device identity; offline-first | `src/ui/agent/bb_agent_host.*`, `src/app/bbf_app_online.c`, `src/app/bbf_app.c`, `src/ui/bb_shell_agent.c` | phase03-e2e 48419590539 step 18 (real backend, Linux) |
| F-M1-01 JSON reader depth leak | `src/net/bbf_json.c` | test_bridge regression check |
| R5 (part) `local_action` block kind parsed by the model; request kept verbatim for the bridge; truthful "cannot run in this build" card | `bb_agent.h`, `bb_agent_model.c`, `bb_shell_agent.c` | test_bridge (block parse/copy/digest) |

Contracts: **no change** to `contracts/v1` or `include/bbf` since `0954cfe`; the 1.1.0 candidate pin
(`contract/CONTRACT_DELTA_AGENT_1_1_0.sha256`) verifies 10/10; contracts-v1 48419584437 success.

## Remaining obligations (exact)

1. **R5 bridge controller in the shell** (`bb_shell_agent.c` + a portable controller beside `bb_bridge.c`):
   - send `context` with surface (current AVAILABLE route), CapabilitySnapshot (`bb_br_catalogue_build` from the router
     and `bbf_cap_state`, engine gate closed) and `device.device_id` (`bb_shell_agent_device_id`) on every SendMessage —
     needs a `bb_agent` hook to add context to its send body (today it sends `content`/`planning_period` only);
   - on a `BB_AGK_LOCAL_ACTION` block: `bb_br_request_parse` (digest) → `bb_br_ledger_receive` in the open workspace
     store (`bb_br_store_workspace`) → POST `/agent/local-actions/{id}/ack` (idempotency key per action) → card;
   - card states from the ledger: awaiting confirmation / refused(reason, guidance via `bb_guide_reason`) /
     expired / executing / succeeded / failed / cancelled / effect_unknown; Confirm → `bb_br_confirm` →
     `bb_br_execute` with an effect whose commit calls `bb_router_navigate_id`; Cancel → `bb_br_cancel`;
   - outcome POST from `bb_br_record_outcome_body`, `bb_br_ledger_mark(reported)` only on acceptance; startup
     reconciliation + unreported reports (procedure as `recover()` in test_bridge);
   - Agent-owned requests for ack/outcome must go through `bb_agent` (it drains the transport; ids it does not know are
     dropped) — add a small "raw request with callback" entry in `bb_agent.c`;
   - offline / signed-out guidance from the help index (records `ts.offline`, `ts.not_signed_in` exist).
2. **R6** proposal → review → approval → revision → sync → navigation → undo in the product using an AVAILABLE route
   (PLAN-04 is NOT_IMPLEMENTED in `bb_router.c` k_available → refuse navigation truthfully, gate reason
   `route_not_available`, already tested); server half exists (`test_revert_route_cp_k6_round_trip`).
3. **R7** deterministic-provider run E2E that yields a real `local_action` (provider config emitting the `ui.navigate`
   tool call) through the composition transport, ack + outcome to the real server; then final CI on the final head:
   server-ci, contracts-v1, phase03-build release/debug/stubs, phase04-agent-ui, phase03-e2e.
4. Golden value `212dccf2…` (F-M1-02): the owner should confirm which vector it denotes; the committed golden file
   (server-generated) replaces it until then.

## Gates that stay open (not claimed)
- **G-WIN-E2E**: no Windows desktop against a real backend with valid TLS and isolated test trust was run. phase03-e2e
  is Linux; phase04-agent-ui / phase03-build are Windows fixture/headless evidence and are not real-backend acceptance.
- Independent Agent UI acceptance (PR #48 line) and combined-head alignment with INT02.

## Findings
| Id | Severity | State |
|---|---|---|
| F-M1-01 | medium | `bbf_json` empty container leaked nesting depth (help index refused). Fixed `a1516c3`; A-CORE to review the one-line change. |
| F-M1-02 | low | Golden `212dccf2…` not reproducible from committed material; replaced by server-generated vectors. |
| F-M1-03 | info | `bb_online_pump` had no product driver (only E2E called it); the Agent host's pump now drives it from the shell tick while the Agent view ticks. Phase 03 owners should confirm this is the intended product pump. |
| F-M1-04 | info | Local ctest under parallel load showed `qa_registry_real` RR-15 (race timing) and `qa_e03_n12_validation` failures that pass when re-run alone; unrelated to M1 (packages), recorded, not waived for CI. |

## Method notes
- Pushes through the GitHub Git Data API (`ghpush.py`, fast-forward only, tree verified per commit, ref read before
  every write). No force-push, no merge, no other branch or PR touched. git-over-HTTPS was not attempted.
- Local builds: zig cc (clang 22) on Linux aarch64, stubs / real-deps / native-headless configurations.
