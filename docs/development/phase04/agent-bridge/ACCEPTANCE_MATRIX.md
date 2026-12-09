# PH04-AB01 — Integrated acceptance matrix (D6)

Status: **DESIGN PROPOSAL.** Decomposes AG-BRIDGE-01..06 (owner direction §5) into checkable cases with the milestone
that first makes each case executable and the evidence class required. Evidence classes (UX_FLOWS §4): **E0**
design/fixture · **E1** engineering acceptance (actual product binary, Windows CI, real server, deterministic test
provider, test-signed/fixture modules) · **E2** real product acceptance (exact release candidate, real backend,
admitted provider, verified engines, owner profile, physical Windows). A case is only "accepted" at the class listed;
lower-class evidence is recorded as such.

Milestones: M1 operational bridge · M2 Director · M3 Media/ASR/Subtitle · M4 Render/Export · M5 Social · M6 Analytics ·
R release gate (IMPLEMENTATION_PLAN).

## AG-BRIDGE-01 — onboarding and guidance

| Case | Check | First | Required class |
|---|---|---|---|
| 01-01 | "What is Blueberry?" EN and FA answered from help index; modules not in build labelled honestly | M1 | E1, E2 at R |
| 01-02 | Onboarding checklist state equals real facts (workspace, brand profile rev, first content, packages) | M1 | E1 |
| 01-03 | Explain current screen for every AVAILABLE route; actions = registered anchors | M1 | E1 |
| 01-04 | Navigation to each referenced route succeeds via router; NOT_IMPLEMENTED refused with explanation | M1 | E1 |
| 01-05 | Walkthrough: keyboard only, RTL, screen-reader announcements; no synthetic input (UIA event log shows only user input) | M1 | E1 + manual Narrator at R |
| 01-06 | Offline + signed-out: all of 01-01..05 work, no network request issued (net trace), no model call | M1 | E1 |
| 01-07 | Unavailable capability explained per reason code table; no download offered for gated/NOT_IMPLEMENTED | M1 | E1 |
| 01-08 | Determinism: same query → same ranked ids across 3 runs and both locales | M1 | E1 |

## AG-BRIDGE-02 — brand-aware script and Director scene

| Case | Check | First | Class |
|---|---|---|---|
| 02-01 | Script artifact grounded in approved facts only (deleted/proposed/other-brand facts absent) | M1 (server) | E1 |
| 02-02 | Shot list + scene draft validate against director@1 scene schema; assumptions/provenance listed | M2 | E1 |
| 02-03 | `director.validate_scene` result equals manual DIR-03 validation for same rev | M2 | E1 |
| 02-04 | CPU preview byte-identical to manual preview; nothing uploaded | M2 | E1 |
| 02-05 | Open exact revision in DIR-03; newer head banner | M2 | E1 |
| 02-06 | Existing accepted scene unchanged until OV-04 approval; stale → no change | M2 | E1 |
| 02-07 | GPU path not offered (blocked:gpu_not_admitted) | M2 | E1 |
| 02-08 | Full scenario on real provider + verified packages | R | E2 |

## AG-BRIDGE-03 — local video → subtitles → preview → export

| Case | Check | First | Class |
|---|---|---|---|
| 03-01 | `subtitle.draft_from_media` runs probe→ASR→semantic(Rules)→compose→preview on the bound device | M3 | E1 |
| 03-02 | No raw media/transcript leaves the device (proxy/net trace; outcome payload ≤ declared summary keys) | M3 | E1 |
| 03-03 | Transcript identity canonical (per #53/#56); words/timings not altered by semantic step | M3 | E1 |
| 03-04 | Manual word locks respected by later suggestions; locked edits refused | M3 | E1 |
| 03-05 | Open SUB-02 at exact rev; preview identical to manual | M3 | E1 |
| 03-06 | SRT/ASS/VTT export on request with save dialog, hash shown, no overwrite | M3 | E1 |
| 03-07 | Burned-in export via render@1; original media byte-identical before/after | M4 | E1 |
| 03-08 | Full scenario on owner profile, Persian speech, real hardware | R | E2 |

## AG-BRIDGE-04 — truthful refusal and fallback

| Case | Condition | Expected | First | Class |
|---|---|---|---|---|
| 04-01 | Module not installed | refused(module_not_installed) + OV-05 offer; no install | M1 (fixture module) | E1 |
| 04-02 | Offline | local help mode; no silent send | M1 | E1 |
| 04-03 | Provider blocked / quota | existing provider/quota states; no paid fallback | M1 | E1 |
| 04-04 | Insufficient permission | server `forbidden`; proposal possible, apply refused | M1 | E1 |
| 04-05 | Unsupported operation (V2 edit request) | explanation; no tool | M1 | E1 |
| 04-06 | Cancelled job | `cancelled`, no committed output, temp removed | M1 (core op/fixture) | E1 |
| 04-07 | Stale revision at dispatch and at approval | refused(stale_input) / proposal `stale` | M1 | E1 |
| 04-08 | Workspace switch with pending/running actions | refused(scope_changed) / user choice honoured | M1 | E1 |
| 04-09 | Revoked grant / expired session | no new sends; outcomes queued; AUTH-02 | M1 | E1 |
| 04-10 | Tampered package (signature/hash mismatch) | capability not ready per trust path; declarations ignored | M3 (after CR-002) | E1 |
| 04-11 | Each refusal leaves no hidden install, mutation or egress (storage diff + net trace) | all | M1+ | E1 |

## AG-BRIDGE-05 — execution integrity

| Case | Check | First | Class |
|---|---|---|---|
| 05-01 | Progress stages visible on card and OV-03 (same job id) | M1 | E1 |
| 05-02 | Cancel queued (never runs) / running (cooperative ≤ declared latency) | M1 | E1 |
| 05-03 | Crash during running action (kill at injected checkpoints) → `interrupted` → reconcile committed/not_committed; no auto rerun | M1 | E1 |
| 05-04 | Re-delivery (SSE replay, two windows, restart) executes once (ledger unique `action_id`) | M1 | E1 |
| 05-05 | Outcome report idempotent; network drop after send → reconcile read before resend; server single record | M1 | E1 |
| 05-06 | Digest/scope/account/device mismatch → refused, recorded | M1 | E1 |
| 05-07 | Expiry before delivery → `expired`; delivered without outcome → `unknown`; late outcome closes it | M1 | E1 |
| 05-08 | Revision + artifact binding: outputs reference exact input revs; approval digest bound to rev/sha | M1 | E1 |
| 05-09 | Retained buffers and job cleanup: module `active_work()==0`, resources back to baseline after N actions | M3 | E1 |
| 05-10 | Consent: egress ops refused without consent; consent scope exact; revocation effective | M3 | E1 |
| 05-11 | Cross-brand isolation on server and desktop | M1 | E1 |
| 05-12 | Untrusted input: injection strings in transcript/file name/reference cannot create ops or change scope | M1 (server) / M3 (transcript) | E1 |
| 05-13 | Real backend + authorised provider when admitted | R | E2 |

## AG-BRIDGE-06 — catalogue ↔ UI agreement

| Case | Check | First | Class |
|---|---|---|---|
| 06-01 | CI: help route ids ⊆ NAVIGATION_ROUTING; anchors ⊆ build anchor manifest; agent_ops ⊆ declarations; EN/FA key parity | M1 | E1 |
| 06-02 | Runtime: capability.list == bbf_caps + policy for every state transition (fixture module install/uninstall/fail) | M1 | E1 |
| 06-03 | No disabled action offered as an actionable button | M1 | E1 |
| 06-04 | Manual paths for every op work with the Agent disabled/unreachable | M1..M6 | E1 |
| 06-05 | At release revision: catalogue + help index hashes recorded; actual feature availability recorded | R | E2 |

## Non-acceptance evidence (explicitly insufficient)

Preview executables and fixture-driven screenshots (E0), mock provider transcripts, component-only engine harness
runs, Linux-only runs for Windows behaviour, and any run on a revision other than the one claimed.

## M1 implementation status (PH04-AB-M1 continuation, see M1_EVIDENCE.md)

Evidence class reached so far is **E1-partial** (Linux real backend for the transport; Windows fixture/headless for the
desktop bridge). Nothing below is E2, and nothing is Windows real-backend acceptance (G-WIN-E2E open).

| Case group | State | Evidence |
|---|---|---|
| 01-01/01-08 guidance EN/FA, determinism, Persian normalisation | met at unit level (engine + index); not yet surfaced by an Agent card | test_bridge |
| 01-04 route consistency; NOT_IMPLEMENTED refused | gate + index consistency met (PLAN-04 → `route_not_available`); product navigation from a card pending R5 | test_bridge, help_catalogue_check |
| 01-06 offline/signed-out | transport refuses without sign-in, no network at start-up | phase03-e2e step 1 + step 18 post-sign-out check |
| 04-01 module not installed / engine gate | catalogue: engine ops never `ready` while the gate is closed | test_bridge |
| 05-03 interruption at B0..B5 (Amendment B) | met for the fixture job (real child exit, real store, Job Center) | test_bridge |
| 05-xx delivery_uncertain / effect_unknown / late outcome (server) | met (server) | server-ci `test_m1_local_actions` |
| digest agreement desktop ↔ server | met (server-generated golden vectors) | test_bridge + `test_m1_bridge_golden` |
| local action card, confirm/cancel, router execution, ack/outcome from blueberry.exe | **not met** (R5 open) | — |
| proposal → … → undo product round trip | **not met** in the product (server half only) | server `test_revert_route_cp_k6_round_trip` |
