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

## M1 implementation status (PH04-AB-M1, executable `4c78929`, see M1_EVIDENCE.md)

Evidence class reached: **E1** (CI on the exact executable SHA, real backend, deterministic MockProvider; Linux and
Windows-over-TLS for the composition; Windows fixture/headless for the Agent UI). Nothing below is E2.

| Case group | State | Evidence |
|---|---|---|
| 01-01/01-08 guidance EN/FA, determinism, Persian normalisation | met (engine + embedded index; shown on cards / signed-out / offline) | test_bridge, shell |
| 01-04 navigation via router; NOT_IMPLEMENTED refused with explanation | met: HOME-01 navigated by the real router; PLAN-04 `route_not_available` reported | phase03-e2e 48433854870 step 15, win 48433863373 step 16 |
| 01-06 offline / signed-out | met: no context / no send signed out; guidance from the index; transport refuses | e2e step 1-2, 19; test_bridge_ctl |
| 04-01 engine ops never ready (gate closed) | met | test_bridge, test_bridge_ctl |
| 04-07/04-08 stale / scope change | met: stale revision refused (test_bridge); scope/account/device mismatch never recorded | test_bridge, test_bridge_ctl |
| 04-09 revoked grant / sign-out | met: transport dropped → reports uncertain, read back later; never sent under another account | test_bridge_ctl; e2e account-switch step |
| 05-02 cancel (navigation: before dispatch) | met | test_bridge_ctl, e2e |
| 05-03 interruption B0..B5 + restart reconcile, no auto rerun | met (fixture job: real child exit; navigation: DISPATCHING → effect_unknown) | test_bridge, e2e |
| 05-04 re-delivery executes once | met | test_bridge_ctl, e2e |
| 05-05 idempotent outcome; read-back before resend | met (scripted transport); E2E covers idempotent same-key delivery | test_bridge_ctl |
| 05-06 digest / scope / account / device mismatch refused | met | test_bridge, test_bridge_ctl |
| 05-07 expiry before delivery → delivery_uncertain; late outcome attributed | met | e2e step 15 (TTL 45 s test config) |
| 05-08 approval digest bound to the revision | met (proposal round trip, wrong digest 409) | e2e step 16 |
| proposal → review → approval → revision → sync → navigation → undo | met for the supported portion; navigation truthfully refused; undo via approved route (no UI control) | e2e step 16 |
| local-action card visuals / accessibility | **open** (F-M1-07) — independent Agent UI acceptance | — |
| Windows real backend (G-WIN-E2E, M1 scope) | met at E1 on this branch; combined-head rerun required | 48433863373 |

## M1-R01 targeted remediation status (final executable `c1f6877`, run 48529053815, commit-exact)

| Item | State | Evidence |
|---|---|---|
| QA-M1-F02 controller / model teardown in any order | met (E1): ownership API + `bb_br_ledger_get` fix; ASan, UBSan, MALLOC_PERTURB_, Windows full page heap loops clean incl. QA probes | lifetime jobs, test_bridge_lifetime, test_bridge `ledger_numeric_fields` |
| QA-M1-F01 Windows real-backend E2E (G-WIN-E2E, M1 scope) | met (E1) at CE: 5/5 on `c1f6877` (+5/5 on `028ddf5`); 0 R6 failures, 0 crashes; BUSY cause confirmed | windows-e2e run1..5 artifacts |
| QA-M1-F04 number domain | met: refusal `unsafe_number` beyond ±(2^53−1) on server and desktop; 66 cross-language vectors | test_m1_number_domain, test_bridge |
| QA-M1-F05 catalogue binding after rebind / restart | met: durable per account+device; unknown → `catalogue_unverified` | test_bridge_ctl, QA CR-05b PASS |
| QA-M1-F06 contradicting outcomes | met: one transaction; loser kept as evidence with 409; QA QS-06 XPASS | test_m1_local_actions R5 tests |
| QA-M1-F03/F07–F11 records | met (documented) | M1_R01_REMEDIATION §R6, M1_EVIDENCE CE/MT labels, EXECUTION_PROTOCOL §12.7 |
| QA-M1-F09 `expired_unexecuted` vs schema | **open — owner decision** (no wire change made) | QS-04 XFAIL |
| F-M1-06 TLS refusal presentation | **open — release obligation** (Phase 03 / UI owner) | — |
| F-M1-07 card visuals / UIA | **open — independent Agent UI acceptance** | — |
| INT02 combined head | **open — mandatory gate** | HANDOFF.md |
| Foundation `bbf_app_online.c:687` | **open — Foundation owner** (reported, not modified) | FOUNDATION_REPORT_ONLINE_LINK_LIFETIME.md |
