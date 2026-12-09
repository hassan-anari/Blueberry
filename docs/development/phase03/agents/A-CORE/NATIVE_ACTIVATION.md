# A-CORE — native package host integration (CR-D1, CR-D2, CR-D3; N-12 host side, N-13 recovery)

| Field | Value |
|---|---|
| Branch / PR | `phase03/native-activation` → Draft PR to `phase03/packages` |
| Base | package candidate `02a57d4c7b99f4c9095a9addc528a5bf830581e1` (PR #35 head) |
| Not touched | PR #36 / `phase03/core` |
| Status | IN PROGRESS (CP-01: plan) |

## Plan
1. CR-D1: public `bbf_pkg_diagnose_json` / `bbf_pkg_set_aside_registry`; cross-process exclusive lock; confirmation bound
   to the diagnosed state (fingerprint); startup report + read-only `--diagnose-packages`.
2. CR-D2: size-gated trust-gate extension; host verifies descriptor before `create()` and every capability table;
   signed native engine packages fail closed without the hooks.
3. CR-D3: `bbf_pkg_active_ex` (1/0/BUSY) and BUSY through the gate.
4. 1.4.0 preparation and PH03-CR-002 adoption notes; engine activation stays disabled.
