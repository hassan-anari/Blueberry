# PH04-AB01 — Owner decisions requested

Status: **DECIDED (owner, PH04-AB-M1 instruction, 2026-12-10).** OD-AB-01..16 are approved as recommended, **with
Amendments A, B and C** recorded in `DECISIONS_M1.md`. Where an amendment changes a recommendation, the amendment
governs. Contract items still pass the normal contract validation (Agent contract **1.1.0** is the approved direction).

| Id | Decision | Options | Recommendation | Why | Affects |
|---|---|---|---|---|---|
| OD-AB-01 | Local execution model | **A** Run emits a `local_action` request and completes; desktop executes and reports an outcome; continuation is a new turn. **B** Run suspends (`waiting_local`) until the desktop returns a tool result, then the model continues in the same run | **A** | Consistent with CP-K8 (runs never resume); no server-held run waiting for an absent device; offline/expiry/unknown handled by a ledger + reconcile like sync; no remote execution implied. B gives smoother multi-step chat but adds a distributed run state machine, timeouts on server workers and model context carrying local data | EXECUTION_PROTOCOL, C2 (contract) |
| OD-AB-02 | Automatic continuation after a local outcome | Auto-start a new run / one-tap "Continue" / user types | One-tap "Continue" (user action) | Keeps cloud runs independent of desktop outcomes; no hidden paid request | UX F3 |
| OD-AB-03 | Additive `SendMessage.context` members `surface`, `capabilities`, `device` | Approve / defer | Approve as `x-since` optional members | Needed for scoped grounding and truthful capability offers | C1 (contract) |
| OD-AB-04 | Default TTLs and grace | Compute 15 min, navigation 5 min, grace 24 h for late outcomes | As listed — **initial defaults, configurable (Amendment C)** | Bounded delivery; late local outcomes still close `unknown` | EXECUTION_PROTOCOL §3/§5 |
| OD-AB-05 | Plan representation | Reuse `tool_status` blocks / new `plan` block kind | Reuse `tool_status` (+ markdown) in V1 | No new block kind; existing renderer | UX §1 |
| OD-AB-06 | Concurrency limits per device | 1 compute + 1 preview Agent job; 5 actions per run | As listed — **initial defaults, configurable (Amendment C)** | Bounded work; predictable UI; module resources | EXECUTION_PROTOCOL §11 |
| OD-AB-07 | Where scene/subtitle changes to accepted revisions are proposed | Server proposal on synced entity / local draft revision + OV-04 | Local draft revision + OV-04 with RevisionRef-bound approval; server proposals remain for planning entities | Engine validation and preview are local; avoids sending scene/subtitle payloads through the model path | TOOL_MATRIX Director/Subtitle |
| OD-AB-08 | Offline "do it" without the model | Deterministic intent→op mapping in local help / manual button only | Manual button on the help card only in V1 | No hidden NLU; no invented intent parsing; still fully usable offline | PRODUCT_GUIDANCE §9 |
| OD-AB-09 | `transcript_to_agent` consent granularity | Per action / remembered per project | Per action in V1; revisit after user testing | Privacy default; transcripts are personal content | PERMISSIONS §5 |
| OD-AB-10 | Design review of new card states (local action, help card, walkthrough callout) | Compose from existing components / new layouts | Compose from existing components; design review of FA/EN states before M1 UI freeze | Preserve accepted design system | UX_FLOWS |
| OD-AB-11 | M1 product-visible local op | `ui.navigate` via full protocol (+ test-only fixture for jobs) / a real engine op | `ui.navigate` + test fixture | No engine can be activated before CR-002; navigation exercises binding, expiry, scope, device | IMPLEMENTATION_PLAN §2 |
| OD-AB-12 | Ledger storage | Additive migration in the existing workspace store (C-STORAGE) / separate file | Existing store | No second database (task constraint) | C3 |
| OD-AB-13 | Help keyboard shortcuts | Ctrl+F1 help search; Alt+←/→ walkthrough | **Amended (C):** checked against the shell registry (`bb_shell.c shortcuts()`): Alt+←/→ are router Back/Forward, so the walkthrough uses no global keys (Tab to its Next/Back/Exit buttons, Enter, Esc; PageDown/PageUp only while the callout has focus); help search = F1 (unbound) | Accessibility; avoid collisions | PRODUCT_GUIDANCE §8 |
| OD-AB-14 | How #42 and #48 reach the combined foundation | Integration branch merging both onto `d9d12f0` (no functional change) / rebase each PR | Integration branch, `--no-ff` merges in order backend → UI, as PH03-INT01 did | Preserves reviewed SHAs and provenance | M1.0 |
| OD-AB-15 | Contract versioning target | agent.v1 schema `x-since 1.1.0` (with CP-K set) / separate minor for bridge | Bundle C1/C2 with the CP-K review into one `1.1.0` agent contract review | One coordinated review instead of piecemeal | C1, C2, CP-K |
| OD-AB-16 | Help content authorship and FA review | Module owners author EN+FA; owner reviews FA per milestone | As listed | Same process as IR-L-06 | PRODUCT_GUIDANCE §6 |

## Confirmations requested (no change proposed)

- V1 excludes broad video editing (BB-FUT-009 stays V2) and autonomous external actions — confirmed by the owner
  direction; this package keeps both out.
- No Agent-owned trust system: engine ops wait for CR-002/N-12 acceptance.
- Mock/fixture evidence (E0) and engineering acceptance (E1) are reported separately from real product acceptance (E2).
