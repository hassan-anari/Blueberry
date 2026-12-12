# PH04-AG-DRAFT-PERSIST — durable Agent draft and recovery closure

Status: **READY-FOR-AGENT-DRAFT-PERSISTENCE-ACCEPTANCE** (see §8 for the exact identities and CI).

Nothing was merged, promoted, admitted, activated or deployed. `phase03/integration` was not advanced.

## 1. Identity

| Item | Value |
|---|---|
| Base (promoted `phase03/integration`, verified) | `3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb` |
| Branch / PR | `phase04/agent-draft-persistence`, Draft PR #129 into `phase03/integration` |
| Executable candidate (every CI run in §8 is on exactly this SHA) | **`5448cd34442f46f7bb40d7e4a77a6bc63d4cbb06`** |
| Earlier executable (superseded, D-6) | `091e32ab1e3f60473ffde8630dd1de5455812ae3` |
| Records commit | the commit carrying this file (docs only, `[skip ci]`) |
| Obligation | INT02 §5.1 / INT03 §5, R03 §6 (closing conditions 1–5) |

## 2. What was in memory only, and what is durable now

| State (R02/R03) | Before | Now |
|---|---|---|
| Drafts per account + workspace + brand + conversation, new-chat drafts | memory | durable, exact identity |
| Scope-less draft of an account | memory | durable (`ws = brand = conv = ""`) |
| Not sent (R02 state 2) with origin | memory | durable |
| Not confirmed (R02 state 3) with origin and client id | memory | durable, reconciled only by the server's own messages |
| Uncertain-create identity (`conv_keys`, per account + workspace + brand) | memory | durable, bounded (16 per process, unchanged) |
| A send or edit whose POST is submitted | lost on exit | written as Not confirmed **before** the POST (write-ahead) |
| A send not yet posted (create / upload in flight) | lost on exit | its text ahead of its origin draft (as R02 `echo_restore` would) |

Nothing else is persisted: no transcript, run, proposal, attachment, consent, capability or notice; no credential, token
or secret (the state has exactly the members `schema`, `account_id`, `drafts`, `records`, `create_keys`; asserted).

## 3. Design

### 3.1 Model (`src/ui/agent/bb_agent.c/.h`) — additive

- `bb_agent_recovery_export(a, account)` / `bb_agent_recovery_import(a, account, json)`:
  JSON `blueberry.agent.recovery.v1` of one account. The model still does no I/O.
- Import restores **only into the current account** (`BBF_E_FORBIDDEN` otherwise, and when the state names another
  account). Every entry is validated (ids `[A-Za-z0-9._:-]{1,36}`, a workspace always with its brand, a conversation
  only inside a scope, text non-empty valid UTF-8 ≤ `BB_AG_TEXT_MAX`, no embedded NUL, known record state); an invalid
  entry is skipped and counted, never repaired. An identity this process already holds keeps its in-memory value.
- Drafts go through the **existing** `BB_AG_DRAFTS` (16, shared) eviction policy (`draft_for` refactored into
  `draft_at`, identical behaviour). No capacity change is proposed.
- `bb_agent_set_durable_fn(a, fn, user)`: called synchronously **before** a send, edit or conversation create is
  submitted, and whenever a retained record or create identity changes. No hook set → no behaviour change (all
  existing suites unchanged, §6).
- Edits: the pending edit's text / client id are now recorded before the POST instead of after it (and cleared if the
  submit is refused locally), so the write-ahead sees them. Same observable behaviour.
- Crash points (existing `bbf_crash_point`): `agent.send.after_persist`, `agent.create.after_persist`.

### 3.2 Store (`src/ui/agent/bb_agent_recovery.c/.h`) — device-local, composition-internal

- One file per account `<user root>/agent-recovery/<first 32 hex of SHA-256(account)>.agrec`; the account id is not in
  the name or the envelope in clear.
- Canonical local mechanisms only: `bbf_write_file_atomic` (temp + flush + rename), `bbf_file_lock_acquire`
  (cross-process, never waits), `bbf_path_is_link` (never follows a link), `bbf_crash_point`.
- Protection: Windows DPAPI (`CryptProtectData`, current user, `CRYPTPROTECT_UI_FORBIDDEN`) with
  `blueberry.agent.recovery.v1|<account>` as entropy: another Windows user, or a file moved to another account's name,
  cannot be opened. Other hosts have no protector: the store refuses to open and the Agent stays memory-only there, as
  the session credential store does (`bbf_api_cred.c`). Tests use a **labelled** test protector (no confidentiality).
- Integrity: envelope `rev`, account hash, protector name, SHA-256 of the plaintext. A file that does not verify is set
  aside (`.set-aside-<ms>`, never deleted) and the account starts with nothing restored; a verified payload the model
  refuses is set aside the same way. A newer `vN` is left byte-identical and saves are refused for that account.
- Stale revisions: a save writes `rev + 1` only when the file is still at the revision this store last read or wrote;
  otherwise `BBF_E_CONFLICT` and the owner merges (load + import + export) before saving again.
- `bb_agrec_purge(account)` removes an account's file (set-aside copies kept). The product has no account-removal event
  today (sign-out keeps local data, SPEC §4.7, `bb_online_sign_out`), so purge is available and tested, not wired;
  sign-out deliberately keeps the account's recovery file, exactly as R03 keeps its in-memory drafts for its return.

### 3.3 Wiring

- `bb_agent_host` (composition-internal, not public ABI) gains `recovery_dir`; `bbf_app.c` sets it to
  `<user root>/agent-recovery`.
- `bb_shell_agent.c`: opens the store when the host publishes a directory; restores the account on bind; on every
  account change (bind, switch, sign-out) writes the old account's final state **after** R03's settlement under the old
  account and then restores the new one; writes at each durability hook; checks for typed-draft changes once about a
  second after activity (export compared by SHA-256; no wake-ups while idle); writes the final state at shutdown before
  the model is freed. The view's own held text (consent / edit) still goes back through `account_leave` first (R03).

### 3.4 Decisions recorded

- **D-1 Store choice.** The existing device-local workspace setting table (`bbf_ws_setting_*`, used by the bridge ledger)
  was not used: values are capped at 64 KiB (a single draft may be 32 KiB, an account's state up to 8 MiB), scope-less
  drafts have no workspace, rows are plaintext, and the workspace database travels with backup / export / restore to
  other devices and accounts. A per-user DPAPI file under the user root is device-local by construction.
- **D-2 No migration, no public API.** No SQLite table, no migration number, no header under `include/bbf`, no contract
  change. Nothing is submitted to the PR #128 admission inventory because nothing requires admission.
- **D-3 Outside the sync outbox.** Nothing here calls `bbf_outbox_*`, `bbf_sync_*` or the shared emission code of PR
  #119; no replay queue exists. Recovery only shows text again.
- **D-4 No replay.** A restored Not-confirmed record is shown only in its origin conversation and is resolved only when
  the server's messages carry its client id (R02 `unsent_sync`), or when the user copies / dismisses it. Its text is
  not put back into the composer, so Send cannot repeat it by accident. A restored create identity is used only by the
  user's next send from that workspace + brand's new chat; the server deduplicates it (`client_request_id`, unique per
  account). Nothing is POSTed because the application started.
- **D-6 DPAPI without a new static import.** The Windows builds gate the product's static imports to a fixed set of
  system DLLs; `CRYPT32.dll` is not in it (first CI attempt on `091e32ab`: every test green, gate failed on the new
  import — agent-ui 48953834324, phase03-build PR 48953816574). `CryptProtectData` / `CryptUnprotectData` are therefore
  resolved at first use with `LoadLibraryExW(L"crypt32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32)` (System32 only,
  never the application directory or PATH); if they cannot be resolved there is no platform protector and the Agent
  stays memory-only. Owner option instead: add `CRYPT32` to the import allowlists and link it statically (one line in
  `src/ui/CMakeLists.txt`); not done here because those gates are shared.
- **D-5 Truthful unknowns.** A send whose POST may have left is Not confirmed after a restart, whether or not the server
  applied it, until the server's own messages decide it.

## 4. Requirements → evidence

| Requirement | Evidence (`test_agent_recovery` unless noted) |
|---|---|
| Restart after normal shutdown | `t_restart_drafts`: new-chat, conversation, scope-less and brand-2 drafts restored exactly; file has no plaintext |
| Process termination | `t_process_death`: real child processes — `agent.send.after_persist` (exit 77 before the POST), `agent.create.after_persist`, SIGKILL / `TerminateProcess` while a send is in flight, `agent.recovery.after_write` |
| Duplicate submission prevention | sends / creates counted at the fixture: 0 POSTs caused by any restart; replayed create deduplicated (`convs_created` unchanged) |
| Uncertain remote outcomes | `t_send_applied_then_death` (applied → reconciled by server message, durable); death before POST → Not confirmed, never re-sent |
| Stale revisions | `t_stale_revision`: two writers, stale raw save refused, merge keeps both |
| Account switching | `t_restart_drafts`, `t_corrupt` (c) foreign file; `test_ui_agent_recovery` through the shell's account path |
| Workspace / brand switching | `t_restart_drafts` (other brand, other workspace see nothing) |
| Corrupted recovery records | `t_corrupt`: truncated, flipped byte, foreign, newer (untouched), refused payload, 9 invalid entries skipped, double import idempotent |
| Authority changes | `t_authority`: Agent blocked after restart (record kept, nothing sent), conversation deleted (record kept in origin, dismissal durable), restored create refused 403 (identity forgotten durably, text kept) |
| Capacity policy | `t_capacity_secrets_purge`: 20 imported → 16 kept, oldest evicted, as in memory |
| No secrets | exact member set; no token / secret / password / Bearer |
| Windows protection | Windows CI: DPAPI round trip, wrong-account entropy refused, product store end to end with no plaintext on disk |
| Shell wiring | `test_ui_agent_recovery`: real typing, periodic write within ~1 s without shutdown, shutdown write, restart, account switch |

## 5. Negative controls (each mutant removes one mechanism; `evidence/N*.log`, script `evidence/negctl.py`)

| Mutant | Failures of `test_agent_recovery` |
|---|---|
| N1 no write-ahead before the send POST | 11 (death before POST and SIGKILL lose the record; applied send not reconciled) |
| N2 import ignores the account named in the state | 2 (another account's state accepted) |
| N3 store ignores revisions | 3 (stale writer clobbers writer 2) |
| N4 records restored as drafts (naive recovery) | 12 (Not confirmed lost, text in composer, duplicates on re-import) |
| N5 export of every account's drafts | 2 (A's drafts reach B after restart) |
| N6 create identity not restored | 5 (a second conversation is created: duplicate submission) |
| N7 corrupt file deleted instead of set aside | 1 |

Unmutated: 186/0.

## 6. Local verification (Linux aarch64, gcc 14.2, Debug, asserts, fault injection, `-Werror`)

| Suite | Plain | ASan+UBSan+LSan (`detect_leaks=1`, `MALLOC_PERTURB_=165`) |
|---|---|---|
| `test_agent_recovery` | 186/0 | 186/0 |
| `test_ui_agent_recovery` | 23/0 | 23/0 |
| `test_agent_core` | 363/0 (unchanged count) | 363/0 |
| `test_bridge` / `test_bridge_ctl` / `test_bridge_lifetime` | 682/0, 101/0, 20/0 | same |
| `test_ui_agent` / `test_ui_agent_l02` / `test_ui_local_action` / `test_ui_agent_bidi` / `test_agent_lifetime` | 123/0, 181/0, 85/0, 97/0, 25/0 | `test_ui_agent` 123/0, `test_agent_lifetime` 25/0 |

The accepted lifetime correction (PH05-DS-INT02, `test_agent_lifetime`) and the operation contracts are unchanged:
no request body, path, header or idempotency rule changed; `bb_bridge*`, the ledger and the controller are untouched.

## 7. Files

`src/ui/agent/bb_agent.c/.h`, `src/ui/agent/bb_agent_recovery.c/.h` (new), `src/ui/agent/bb_agent_host.h`,
`src/ui/bb_shell_agent.c`, `src/ui/bb_shell_priv.h` (test hook declaration), `src/ui/CMakeLists.txt` (one source added),
`src/app/bbf_app.c` (directory), `tests/ui/agent/test_agent_recovery.c`, `tests/ui/agent/test_ui_agent_recovery.c`,
`tests/ui/agent/CMakeLists.txt`, `.github/workflows/phase04-m1-r01.yml` and `phase04-agent-ui.yml` (the new suites added
to the existing gates; no job removed or relaxed).

## 8. CI on the exact executable candidate

All runs on `5448cd34442f46f7bb40d7e4a77a6bc63d4cbb06` (dispatched with `ref` = the branch at this SHA, or `pull_request` for PR #129).

| Gate | Run | Result |
|---|---|---|
| phase04-m1-r01 (dispatch) | 48956054778 | **12/12 success** (attempt 2, see below). Linux lifetime ASan+UBSan: `test_agent_core` 363/0, `test_agent_recovery` 186/0, ASan+UBSan+**LSan** `test_agent_recovery` 186/0, bridge 682/101/20, loops 20/20 and 10/10 nonzero=0, QA probes pass. Windows lifetime (full page heap): `test_agent_core` 363/0, `test_agent_recovery` **193/0** (incl. DPAPI), page heap `test_agent_recovery` 20 runs nonzero=0, `test_bridge` 681/0, QA 45/0. Windows TLS runs 1–5: `test_e2e_backend` 175/0 (21 steps) + `test_e2e_agent_ui` 136/0 (14 steps, 27 shots). Linux E2E, server, release / debug-asserts / stubs: success |
| phase04-agent-ui (dispatch) | 48956057239 | success: CTest `ui` 51/51; `test_agent_core` 363/0, `test_agent_recovery` 193/0, `test_ui_agent` 123/0, `test_ui_agent_l02` 181/0, `test_ui_local_action` 85/0, `test_ui_agent_bidi` 97/0, `test_agent_lifetime` 25/0, `test_ui_agent_recovery` 23/0; UIA AGENT-01 PASS; imports gate PASS |
| phase04-win-agent-e2e (dispatch) | 48956059850 | success (`test_e2e_backend` 175/0, 21 steps) |
| phase03-cr002-linux (dispatch) | 48956062220 | success. gcc native 171/171. ASan+UBSan 170/171: the one is `qa_dll` DLL-13 classified `SANITIZER-DIAGNOSTIC` (pre-existing G-4, as on PR #119; strict native and Windows controls PASS). `test_agent_recovery` 186/0, `test_ui_agent_recovery` 23/0 under ASan+UBSan |
| phase03-build (dispatch) | 48956064808 | success: release 178/178, debug-asserts 178/178, stubs 76/76 (`test_agent_recovery` 193/0 in each Windows configuration, stubs included), DLL imports gate PASS |
| phase03-build, phase03-win-e2e, phase03-e2e, server-ci, contracts-v1, qa-phase03-backend-validation (PR #129) | 48956030297, 48956030300, 48956030347, 48956030289, 48956030378, 48956030314 | all success |

phase04-m1-r01 attempt 1: Windows TLS run 2 of 5 failed in `test_e2e_backend` step "a push cancelled in flight is
`unknown` ... /sync/reconcile settles it exactly" (`test_e2e_backend.c:679/681/685/695/728`: the shared sync outbox
reconcile after a cancelled push), evidence artifact 16610521917. That step is shared sync / outbox code this change does
not touch (no file under `src/storage`, `src/net`, `src/app/bbf_app_online.c` or `tests/e2e` changed); runs 1, 3, 4, 5 and
`phase04-win-agent-e2e` passed the same step on the same SHA. Only that job was re-run (attempt 2): `test_e2e_backend`
175/0, `test_e2e_agent_ui` 136/0 (evidence 16611423483). Recorded as an intermittent shared-sync observation for its owner,
not as an Agent result.

The first candidate `091e32ab` passed every test on Windows but failed the system-DLL import gate (agent-ui 48953834324,
phase03-build PR 48953816574) because of the static `CRYPT32` import; fixed by D-6 in `5448cd34` (only
`bb_agent_recovery.c` and one CMake line changed). Its remaining dispatched runs were cancelled as superseded.

### Artifacts (GitHub digests; deliverable and evidence separate)

Deliverable (runnable engineering build, unsigned, not a release):
- **`blueberry-ph04-m1r01-win64-5448cd34442f`**: artifact **16609536358**, `sha256:66602944cbfb3f827a2e953731fb4949d89868f228d51d66257b3f825e63179e`
- `blueberry-ph03-win64-5448cd34442f` (shared Windows build): artifact 16610002928, `sha256:2f76ac1706796a80654c53e0cbc7c3ac9569ec03e4649a634e58ac91d3e11f6d`
- Owner review build `blueberry-ph04-agent-ui-review-win64-5448cd34442f`: artifact 16610271132, `sha256:24e64f107f20b6b77229e31bbfb79f95c33ea0e4e7913dc8353e630c04f39cc3`

Evidence:
- m1-r01 Linux lifetime 16609535029 `sha256:b5c0a1be2657d77b6d067cbf83191089224390ff53ff631615f79930b76edbd3`; Windows lifetime 16608534402 `sha256:31f1e415fb67939fcc7c54896cba3f102bf5b29eecb6f577f9cb5bbe2afb5d26`
- m1-r01 Windows TLS E2E runs 1–5: 16609789046, 16611423483 (run 2, attempt 2), 16610865183, 16610486033, 16610615197; Linux E2E 16609460803; server 16610025761; Windows builds release 16609791072, debug-asserts 16609899097, stubs 16609179679
- cr002 sanitizers 16610323736 `sha256:e78d0a46f88dae3446d2c6d132bc4e331db223709d3d52b543e9b22edfb490f0`; native 16609976023
- phase03-build evidence release 16609323937, debug-asserts 16610222725, stubs 16609795220; win-agent-e2e 16609331310
- In-tree: `evidence/` (negative-control logs N1–N7 + `negctl.py`, local Linux plain and ASan+UBSan+LSan summaries)

## 9. Remaining (finite; none introduced by this change)

- Wire `bb_agrec_purge` when an account-removal event exists (today sign-out keeps local data by SPEC §4.7).
- UX: no notice is shown when a recovery file was set aside (diagnostic status is kept by the view); a visible notice
  belongs to BB-UX02 with the existing Dismiss / Not confirmed refinements.
- Pre-existing, unchanged: a send whose answer was unknown while the user stayed in the view is replaced by the next send
  (R02 behaviour); after a restart it is now recoverable as Not confirmed until that next send.
- Other INT02 §5 obligations unchanged (F09 §12.1, PLAN-04 admission, Agent Undo, physical accessibility, providers,
  BB-UX02, QA05-O4).
