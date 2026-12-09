# L-AGENT-UI — traceability

Columns: requirement (task brief / frozen source) → implementation → evidence (tests run on Linux headless and on
Windows x64 CI; see TEST_EVIDENCE.md for run IDs). "Not exposed" rows are deliberate.

| Req | Source | Implementation | Evidence |
|---|---|---|---|
| L1 surface inventory | SCREEN_SPECIFICATIONS AGENT-01, OV-01/03/04/06/07/09; NAVIGATION_ROUTING | HANDOFF scope table; `bb_view_agent`, `bb_agent_dock_body`, `bb_agent_overlays`; router AGENT-01 AVAILABLE | test_ui_router (12 available, AGENT-01); test_ui_agent §1–§14; Win32 selftest manifest |
| L1 shell + Overview header preserved | AGENTS.md design rules | only AGENT-01 header adds "New chat"; HOME-01 actions untouched; dock frame unchanged | test_ui_shell, test_ui_header unchanged and passing |
| L1 FA/EN, RTL/LTR, dark/light, min size | B-UI design system | `bb_rtl`, `bb_c` roles, direction-pinned LTR runs (ids, hashes, URLs, code); rail/context collapse below 1360 / 1500 px | screenshots EN/FA × dark/light × 1600×1000 / 1280×720 (headless + Win32) |
| L2 conversation list / selection / search / archived | OpenAPI listConversations (q, archived, brand_id) | `bb_agent_refresh/select/set_search/set_show_archived`; scope filter on rows | test_agent_core stream_rich (3 rows, other brand absent); test_ui_agent §2, §13 |
| L2 history, branches, edit, regenerate, retry | AGENT_SESSIONS_AND_MEMORY; OpenAPI edit/regenerate/retry | `bb_agent_edit/regenerate/retry`, known-branch versions | test_agent_core scope_drafts_branches (versions 2 → 3), cancel_terminal (retry of failed) |
| L2 composer, Enter / Shift+Enter, stop | AGENT_CHAT_UX | CUI composer (Enter sends, Shift+Enter newline, busy → Stop) | test_ui_agent §3 (keyboard send), §9 (Stop) |
| L2 loading / empty / offline / unavailable | AGENT_CHAT_UX, OV-07 | skeletons, empty state, `avail_panel`, `notice_row` | test_ui_agent §1, §2, §8; test_agent_core problems (offline) |
| L2 scope-aware context, draft + scope isolation | AGENT_SESSIONS_AND_MEMORY; AGENTS.md | generation counter, per-(ws, brand, conv) drafts, consent cleared on scope change, context panel | test_agent_core scope_drafts_branches, consent; test_ui_agent §11 (dock shares draft), §13 |
| L2 keyboard + a11y | AGENT_CHAT_UX, B-UI a11y rules | named controls (rail, header, composer field/send/attach, block actions, dialogs), live status for run state | test_ui_agent unnamed-control checks; Win32 UIA walks (preview); residual R-L-02 |
| L2 no unsupported actions | CP-K1..K8 unapplied | no export, no route modes, no undo/revert/history, no reconcile, no provider picker | INTERFACE_REQUIREMENTS IR-L-07; code review |
| L3 queued / running / incremental | events.v1 run.*, message.delta | `apply_frame`, run row | test_agent_core stream_rich (streaming state mid-run); test_ui_agent §3 |
| L3 cancellation, stopping ≠ stopped | SPEC §5.2 cancel; AGENT_CHAT_UX | `bb_agent_cancel`, `cancel_requested` row | test_agent_core cancel_terminal; test_ui_agent §9 |
| L3 completed / failed / cancelled / unknown; partial kept | Run state machine | run row + `partial` badge; unknown has no Retry | test_agent_core cancel_terminal; test_ui_agent §8 |
| L3 snapshot → Last-Event-ID → byte offsets | SPEC §5.3 run streams; K INTEGRATION | `snapshot_run` → `load_messages` → `subscribe(run.last_event_seq)` | test_agent_core (subscribes_with_lei; overlap) |
| L3 gap / invalid offset → snapshot | SPEC §5.3 step 4 | `recover()` | test_agent_core recovery: gap, malformed, bad offset, offset inside a Persian character, block hash |
| L3 terminal reset without reusing the cursor | SPEC §5.4, QA-K-O3 | reset → `GET run` position | test_agent_core reset (last Last-Event-ID ≤ run snapshot seq) |
| L3 duplicates, replay, 409 snapshot_required, must_understand | SPEC §5.3/§5.5 | transport tracker + model guards, replay, degraded polling | test_agent_core duplicate, early close + replay, replay outside window, must_understand |
| L3 never auto-retry unknown | K HANDOFF; CP-K7 | `bb_agent_retry` refuses; no automatic paths | test_agent_core (retries unchanged after 120 s) |
| L3 run vs job (O11) | QA-K-O11 | conversation uses the run only; `bb_ag_run_job_label` | test_agent_core o11; IR-L-05 |
| L4 eight block kinds | AGENT_OUTPUT_CONTRACT; agent.v1 Block | `block_render` per kind | contract fixture agent-message-completed.json; fixture RICH script; screenshots |
| L4 untrusted Markdown | AGENT_OUTPUT_CONTRACT | CUI native renderer (no HTML, images as links, no fetch), read-only task boxes, link confirmation, https only | screenshot (raw `<b>` shown as text); citation `javascript:` dropped (test_agent_core blocks) |
| L4 unknown optional / required | AGENT_OUTPUT_CONTRACT | `bb_ag_block_disposition` 1 / 2 | test_agent_core blocks + unknown_blocks; test_ui_agent §8 |
| L5 digest-bound approval; stale/expired/resolved | SPEC §6 proposals; CP-K8 unapplied | local JCS digest, block digest match, decision quotes digest, 409/410 re-read | test_agent_core jcs + proposals; test_ui_agent §4, §5 |
| L5 approval does not resume a run | K HANDOFF | no run action on decision | test_agent_core proposals, test_ui_agent §4 |
| L5 download intent + size/SHA-256 | SPEC §7 download intents | `bb_agent_download` → `bb_ag_verify_publish` | test_agent_core downloads (ok, transport-caught tamper, uncaught tamper, intent mismatch); test_ui_agent §6 |
| L5 explicit attachment consent; PDF/audio/video reference-only | SPEC §7 UploadConsent; K HANDOFF | OV-06; consent bound to SHA-256; reference-only never uploaded | test_agent_core consent; test_ui_agent §7 (1 upload of 2 files) |
| L6 capability_unavailable / blocked / quota / rate_limited / unknown; Retry-After | PROVIDER_OPERATIONS; errors | `set_notice_problem`, `retry_at` gating | test_agent_core problems; test_ui_agent §8, §14 |
| L6 MockProvider + local fixtures only | task brief | labelled fixture backend | no network in tests; fixture label visible |
| L7 explicit adapters, no second transport | PH03-CR-001; N-11 | `bb_agent_transport` = bbf_api shape; product unbound | IR-L-01..03; code |
| L8 Windows builds, stubs, contract validation, UI tests, screenshots, UIA | task brief | phase03-build matrix + phase04-agent-ui workflow; preview harness asserts every captured state | TEST_EVIDENCE.md (runs 48367018686, 48367027366 at a44523e) |
