# PH03-INT01 — test evidence

Vocabulary: PASS / FAIL / PARTIAL / BLOCKED / NOT RUN. A Linux run is never a Windows PASS.

## Windows CI on the candidate (exact heads)

| Head | Workflow | Run | Result |
|---|---|---|---|
| `b617f09` (assembly only) | contracts-v1 (push / PR) | 48359626783 / 48359672424 | PASS |
| `b617f09` | server-ci | 48359672179 | PASS |
| `b617f09` | qa-phase03-backend-validation | 48359672119 | PASS |
| `b617f09` | phase03-build (PR) | 48359672349 | NOT RUN (cancelled: superseded by `33d235a`) |
| `33d235a` (assembly + 1.4.0) | contracts-v1 (push / PR) | 48361200696 / 48361221608 | PASS |
| `33d235a` | server-ci | 48361222291 | PASS |
| `33d235a` | qa-phase03-backend-validation | 48361221854 | PASS |
| `33d235a` | phase03-n13-script (PS 5.1 / 7) | 48361267151 | PASS |
| `33d235a` | phase03-build dispatch (release / debug-asserts / stubs) | 48361259172 | PASS — 122/122, 122/122, 59/59; heavy job NOT RUN (not scheduled by the dispatch; heavy is a historical benchmark, not required here) |
| `33d235a` | phase03-native-a04 (candidate + combined + negative control, reps 6) | 48361246322 | PASS — all 6 jobs success; combined_tree `1f5dd8c` = candidate tree (storage already integrated); original suites NOT reproduced, no QA-FAIL; negative control evidence-only |
| `33d235a` | phase03-native-remediation (A03 R1–R6 gates) | 48361253311 | PASS — release + debug-asserts; 10 markers NOT reproduced, no QA-FAIL; exe parity checked |
| `6d9425b` (+INT4) | phase03-build (PR #55) | 48362577015 | **PASS** — release 123/123, debug-asserts 123/123, stubs 60/60 (8 skipped by config); `test_app_recovery` 62/62 (real), 28/28 (stubs); smoke `contract=1.4.0 core_api=1 module_abi=1` |
| `6d9425b` | contracts-v1 / server-ci / qa-phase03-backend-validation | 48362576418 / 48362576485 / 48362576451 | PASS |


## Final candidate `7ab4fbf50d3330ecbf3b73c0e64e23a33882d4a9` (owner decisions OD-1/3/4/6/8/9, INT3, INT4 UI)

| Workflow | Run | Result |
|---|---|---|
| phase03-build dispatch on the exact SHA (smoke `source=7ab4fbf…`) | 48387759356 | **PASS** — Windows release 124/124, debug-asserts 124/124, stubs 61/61 (8 skipped by config); `contract=1.4.0 core_api=1 module_abi=1 platform=windows-x64`; `app_recovery=checked`; `test_ui_live_services` 73/0, `test_storage_m0006` 203/0 (incl. OD-1/OD-4 public suite), `test_storage_seed` 72/0 (stubs, every new function NOT_IMPLEMENTED with outs cleared); `test_e2e_backend` prints `e2e=skipped` on Windows (no backend there) |
| phase03-build (PR #55 merge ref) | 48383683734 | PASS — same counts |
| phase03-e2e dispatch on the exact SHA | 48387766300 | **PASS** — `e2e_backend=checked steps=17 failures=0`, `PASS test_e2e_backend: 112 passed, 0 failed` (Linux runner, real backend; NOT Windows evidence) |
| phase03-e2e (PR merge ref) | 48383683758 | PASS — same |
| phase03-native-a04 (candidate + combined + negative control, reps 6) | 48383692134 | PASS — 6/6 jobs; combined_tree `b01c67e`; "NOT reproduced" markers; no `QA-FAIL` result line (only the gate's own grep text) |
| phase03-native-remediation (A03 R1–R6 gates) | 48383699844 | PASS — release + debug-asserts |
| phase03-n13-script (PS 5.1 / 7) | 48383707256 | PASS |
| contracts-v1 (PR) | 48383683769 | PASS (native_abi_test now asserts the OD-1/6/8/9 struct headers and the appended context members); local `validate.py` 3892/0 |
| server-ci (incl. contract delta guard with the OD-3 re-pin) | 48383683658 | PASS |
| qa-phase03-backend-validation | 48383683753 | PASS |

Intermediate heads: `da03137` (OD-1/OD-4) phase03-build 48372757662 PASS, contracts-v1/server-ci/backend QA PASS;
`22eb96f` (INT3/INT4) phase03-e2e 48382408622 PASS, contracts-v1/server-ci/backend QA PASS, phase03-build superseded.

### Desktop-to-backend E2E (phase03-e2e) — what the 17 steps prove
1 offline compose startup: no grant, signed out, local workspace + content (no outbox op), `local_only` · 2 sign-in to
an unreachable server → ERROR `offline`, local data intact, grant released · 3 register ×2 through `account_ops`
(operator invitations, verification mail) — no grant left · 4 wrong password → `credentials_invalid` · 5 sign in A ·
6 workspace + 2 brands through `workspace_ops`; brand isolation locally; nothing uploads before link · 7 explicit link →
one round: every op exactly ACKed (local `synced_rev/sha256` == server head for both brands); B cannot read A's entity
(404) · 8 second-device revision pulled (fast-forward) · 9 RevisionRef approval: granted on the displayed head,
stale (`BBF_E_CONFLICT`) after a pulled revision; an older ref is refused · 10 concurrent edit → conflict, local data
untouched, server head fetched, explicit `keep_local` → rev 5 on the server · 11 Job Center cancel of an in-flight push
→ op `unknown` (not retried, not obsolete; failed/blocked unchanged; `pending_ops` ≠ 0), job DONE with `BBF_CANCELLED`
and stage "cancelled…"; next round reconciles to the exact server head · 12 purge floor → 409 `snapshot_required` →
snapshot with Blueberry-Sync-Seq → data converges · 13 SSE scope stream: fresh subscribe → snapshot → live; a
second-device change arrives as `sync.changed` and is pulled without `sync_now` · 14 account export: job → intent →
download verified by size + SHA-256, placed without replacing, belongs to the account · 15 server-side session
revocation → stream ends / 401 → EXPIRED · 16 sign-out: grant released, A's online workspace closed (server cache
purged, outbox kept) · 17 account B: A's workspace opens locally but `sync_now`/`link` → `BBF_E_FORBIDDEN`,
`paused`/`another_account`; server isolation 404.

## Local (Linux aarch64, gcc 14, NOT a Windows result)
| Tree | Configuration | Result |
|---|---|---|
| `b617f09` | stubs (no deps) | 60/60 PASS (8 skipped by configuration) |
| `33d235a` | real deps (`BB_FETCH_DEPS=ON`, Debug, asserts) | 121/121 PASS |
| INT4 | real deps | `test_app_recovery` 62/62 PASS (`app_recovery=checked`) |
| INT4 | stubs | `test_app_recovery` 28/28 PASS (truthful NOT_IMPLEMENTED) |
| `33d235a` | `tools/contracts/validate.py --native-abi` | 3919 assertions, 0 failed (native 162/0, qa-regression 47/0) |

## Validation map (INT5)
| Area | Evidence | Status |
|---|---|---|
| Phase 02 regressions | phase03-build ctest (all Phase 02 suites + E acceptance suites incl. qa_cr003 AB-01 at 1.4.0) | Windows PASS (`6d9425b`) |
| Storage upgrades / populated data | `test_storage_m0005`, `test_storage_m0006`, `test_storage_migrate` in phase03-build; storage subtree identical to QA #43 tree | Windows PASS; QA #43 reused |
| Backend migrations / transactions | server-ci + qa-phase03-backend-validation on candidate | PASS |
| Desktop/backend integration | `test_api_transport` (WinHTTP vs loopback server, Windows) + `test_e2e_backend` (real composition vs real backend, Linux) | Windows PASS (transport); E2E PASS on Linux (`7ab4fbf`) |
| Workspace & brand isolation | storage scope tests, `test_ui_live_services` (OD-6 binding), E2E 6/7/17 | Windows PASS; E2E PASS (Linux) |
| Offline startup | phase03-build smoke (`--version`, startup report) | Windows PASS |
| Core grants / transport invariants | `test_net_grants`, PH03 markers (N-7, N-11) | Windows PASS |
| Native package trust restrictions | `test_pkg_native`, `test_pkg_host_cr`, `test_pkg_lifecycle` (R3) | Windows PASS |
| N-12/N-13 originals + A04 targeted | phase03-native-a04 + phase03-native-remediation on `33d235a` | PASS (`33d235a`) |
| Recovery behaviour | `test_app_n13`, `test_pkg_setaside_crash`, `test_app_recovery` (INT4) | Windows PASS (`6d9425b`) |
| End-to-end sync / reconciliation | E2E 7–13 on the real backend; `test_storage_sync`, `test_api_reconcile` | E2E PASS (Linux); components Windows PASS |

Not rerun by instruction: broad component benchmarks, historical feasibility investigations.
