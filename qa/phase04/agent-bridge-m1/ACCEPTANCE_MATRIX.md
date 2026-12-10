# PH04-AB-M1-QA01 — QA acceptance matrix (M1-tagged cases, executable `4c78929`)

Result: PASS · FAIL · PARTIAL · NOT RUN · N/A. "CE" = commit-exact evidence (run built/tested exactly 4c78929);
"MT" = PR merge-tree evidence (merge commit 1904c59). Class per ACCEPTANCE_MATRIX.md (E1 engineering). Nothing is E2.
QA runs: 48504891209 (CP-02), 48507044041 (CP-03), 48511707711 (CP-04), 48514024409 (final, c7bda4e, all jobs success).

| Case | Check | Author evidence | QA independent evidence | Result |
|---|---|---|---|---|
| 01-01/01-08 | guidance EN/FA, determinism | test_bridge (CE) | help_catalogue_check ok (25 records, 11 screens); not re-run beyond that | PASS (author, E1) |
| 01-04 | navigation via router; NOT_IMPLEMENTED refused | Linux E2E step 15 (CE); Win step 16 (MT) | QA CB-03 (route unavailable at confirm), CB-06b; CR-06 injected routes; parity DP-06 | PASS (Linux CE) / Windows: see 05-13 row |
| 01-06 | offline / signed-out: nothing sent | test_bridge_ctl, E2E | CX-04 (no context signed out), CB-02 (confirm signed out refused) | PASS |
| 04-01 | engine ops never ready (gate closed) | test_bridge | CX-02 (every capability READY → engine ops `blocked engine_activation_gate`), CR-07 (asr.transcribe valid digest → op_not_ready) | PASS |
| 04-05 | unknown op | — | CR-08 (`shell.exec` → op_unknown, never runnable) | PASS |
| 04-07 | stale revision / catalogue | test_bridge (stale rev) | CR-05 catalogue_changed PASS; CR-05b after rebind not checked | PARTIAL (QA-M1-F05, Low) |
| 04-08 | workspace switch with pending action | — | CB-05 (confirm refused after switch; other ledger untouched) | PASS |
| 04-09 | revoked grant / account change | test_bridge_ctl | CB-01 (other account cannot confirm, nothing sent for A while B signed in) | PASS |
| 05-02 | cancel before dispatch / not after | test_bridge_ctl, E2E | CB-06c (cancel after success refused); LG-02 (user cancel never rewrites DISPATCHING) | PASS |
| 05-03 | interruption B0..B5, no auto rerun | test_bridge (child exits B0..B5) | BX-01..03: crash inside the atomic B3+B4 commit → neither revision nor terminal; reconcile without evidence → EFFECT_UNKNOWN, not re-run | PASS |
| 05-04 | re-delivery executes once | test_bridge_ctl, E2E | CR-04 (id reuse with another valid digest never replaces the record) | PASS |
| 05-05 | idempotent outcome; read-back before resend | test_bridge_ctl | CO-01 (2xx with another state ≠ accepted), CO-02/02b/02c (GET before resend, same key), CO-04 (409 kept), CO-05 keys; server QS-05 (same key other body refused), QS-10, QS-06 race | PASS desktop; server PARTIAL (QA-M1-F06, Low) |
| 05-06 | digest/scope/account/device mismatch refused | test_bridge, test_bridge_ctl, server | DP-06 (95 tampered/benign variants), CR-01/02/03, QS-02, QS-07, QS-09 | PASS |
| 05-07 | expiry / delivery_uncertain / late outcome | server test, E2E | CB-04 (expiry while awaiting), QS-03 (late ack), QS-04 | PASS (QA-M1-F09 Info) |
| 05-08 | approval digest bound to revision | E2E step 16 (CE Linux) | server test_revert (CE); QA did not add | PASS (Linux CE) |
| 05-11 | cross-account isolation | server, test_bridge_ctl | QS-09, CB-01 | PASS |
| R6 | proposal → exact-digest approval → revision → sync → revert → restored | Linux E2E step 16 (CE) PASS; Win (MT) PASS | Windows CE: 1 PASS, 2 FAIL at first sync after approval, 1 crash; MT 3/3 PASS | Linux PASS / **Windows CE unstable** (QA-M1-F01) |
| R6 UI | open changed item (PLAN-04) | truthfully refused | confirmed route_not_available both sides; no AVAILABLE content screen | NOT IMPLEMENTED (not passed) |
| R6 Undo control | OV-04 Undo | none (p.no_undo) | model + CP-K6 route only | NOT IMPLEMENTED (backend revert PASS) |
| G-WIN-E2E | Windows composition ↔ real backend over TLS | 48433863373 (**MT**) | CE: PASS ×1, FAIL ×2 (R6), crash ×1; MT PASS ×3 | **NOT RELIABLE at CE** (QA-M1-F01) |
| TLS | trust arrangement and negative controls | untrusted control (MT) | CE via product composition: trusted reached (credentials_invalid), untrusted / **revoked (CRL)** / **wrong host** refused, 0 requests served; WinHTTP revocation hard-fail unchanged | PASS |
| F-M1-02 | cross-language digest parity | golden vectors | independent RFC 8785 implementation = server = desktop on 20 013/20 015 docs (Linux) and 5 013/5 015 (Windows); golden 8/8 | PASS (QA-M1-F04 Low) |
| R5.4 | lifetime, navigation away, shutdown | E2E, idle probe | code review (tick every frame; wake unregistered before teardown; model freed before controller); **controller-before-model teardown UAF** | PARTIAL (QA-M1-F02, Medium) |
| F-M1-07 | card visuals / UIA | none | none exists; mapping reviewed in code only | NOT RUN (open) |
| E2 | release candidate, admitted provider, physical Windows | — | — | NOT RUN |
