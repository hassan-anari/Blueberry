# Phase 02.5 — final independent delta review C1–C6 (QA, E)

| Item | Value |
|---|---|
| Reviewed SHA | `80a892a18562c982403033d09fee195e1ebf945f` (PR #22 head, Draft, not merged) |
| Base | `6eaf7681153a06555e82420142e739307f532372` |
| Candidate CI | `contracts-v1` 48220796417 (pull_request) success: 3849 assertions, 0 failed, 13 checks |
| Local reproduction | 3849 / 0, 13 checks (gcc 14.2 Linux x64 compiled and executed; mingw-w64 14 Windows x64 cross-compiled only) |
| QA delta | `delta_80a892a.py`: 66 / 66; `win_min_sizes.c`: Windows x64 compile-time pins 64/40/32, PCM source 40 bytes |
| Scope | Specification validation only. No production service, client or engine exists or was exercised. |

## Verdict: **GO** (contract acceptance for Phase 02.5; not a merge instruction)

## Closure matrix

| Item | Status | Independent evidence |
|---|---|---|
| C1 reader profile | Closed | Reader relaxes only unknown members and enums listed extensible in `compat.v1.json` (checked across every invalid example). Still rejects `paid_fallback:true`, uppercase UUID, retyped `rev`, bad digest, unknown `EntityKind`, missing required members, `schema_version` 2, malformed event tokens, and an `accepted` result without `acked_rev` (oneOf→anyOf is safe). Unprocessable reconcile result → `indeterminate`. Role/OpKind/EntityKind are classified closed. |
| C2 reconcile | Closed | After expiry: own delete → `applied`; head two revisions past own op → `applied` with exact ACK; identical digest from another device → `superseded`/`same_effect`; evidence gap → `indeterminate`; purged entity → `indeterminate`; tombstone + payload purge → evidence survives, `applied`; create that never arrived → `not_applied`; bare key → `indeterminate`; out-of-scope id answered byte-identically to a never-existing id. |
| C3 scope SSE | Closed | Changes land on both brands between subscribe, snapshot and buffered apply, and the client still converges with no loss. Per-identity seq is gap-free. Replay works inside the window, and an expired window recovers through the watermark. A reset is applied once and never redelivered. Unknown events are ignored. An overflow storm makes 3 bounded attempts, then degrades with no automatic reconnect. `must_understand` degrades without looping. `Blueberry-Event-Seq` is declared. |
| C4 native | Closed | 12 operations in `x-operations`, each with valid and invalid request and result fixtures. An undeclared pair is rejected, non-16 kHz PCM is rejected, and an OK/null or non-OK/output result mismatch is rejected. Manifest minimums equal the exported ones (64/40/32). Windows x64 pins compile. ASR does not require `media@1`. |
| C5 CI | Closed | With GitHub filter semantics, every PR runs contracts-v1 regardless of base or path (25 base/path combinations checked), and so do pushes to main, `integration/**`, `phase*/**`, `contracts/**` and `qa/**`. |
| C6 text | Closed | Retention 14/30/7/35 in `limits.v1.json` with explicit-deletion, derived-data, export and multi-user statements. 50 paths and 59 operations; Phase 05 / Phase 06; owners A–F; Windows evidence stated as cross-compilation only. |

## Original probes Q1, Q3, Q5 (adversarial.py kept unchanged)
- **Q1: obsolete probe.** It validates with writer schemas, which are intentionally strict. The corrected expectation is that the reader accepts and the writer rejects, and that an unknown SSE type is `ok` and ignored. Verified.
- **Q3: obsolete probe.** Its status is unconditionally `CONFIRMED`, so it cannot pass by construction. Its scenario passes on the corrected contract.
- **Q5: QA probe defect.** The `**` translation is corrupted by the following `*` replacement, and absent filters default to a pattern that cannot cross `/`. Re-evaluated with correct semantics: all cases fire.

## Material blockers
None in the contract.

Condition before Phase 03 merges (owner repository setting, not a contract change): `main` currently has no branch protection or ruleset, so contracts-v1 runs on every PR but is not enforced as a required check, as HANDOFF states it is.
