# PH04-AG-DRAFT-PERSIST — durable Agent draft and recovery closure

Status: **READY-FOR-AGENT-DRAFT-PERSISTENCE-ACCEPTANCE** (see §8 for the exact identities and CI).

Nothing was merged, promoted, admitted, activated or deployed. `phase03/integration` was not advanced.

## 1. Identity

| Item | Value |
|---|---|
| Base (promoted `phase03/integration`, verified) | `3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb` |
| Branch / PR | `phase04/agent-draft-persistence`, Draft PR #129 into `phase03/integration` |
| Executable candidate | `__EXEC__` |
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
`src/ui/bb_shell_agent.c`, `src/ui/bb_shell_priv.h` (test hook declaration), `src/ui/CMakeLists.txt` (source, crypt32),
`src/app/bbf_app.c` (directory), `tests/ui/agent/test_agent_recovery.c`, `tests/ui/agent/test_ui_agent_recovery.c`,
`tests/ui/agent/CMakeLists.txt`, `.github/workflows/phase04-m1-r01.yml` and `phase04-agent-ui.yml` (the new suites added
to the existing gates; no job removed or relaxed).

## 8. CI on the exact executable candidate

__CI__

## 9. Remaining (finite; none introduced by this change)

- Wire `bb_agrec_purge` when an account-removal event exists (today sign-out keeps local data by SPEC §4.7).
- UX: no notice is shown when a recovery file was set aside (diagnostic status is kept by the view); a visible notice
  belongs to BB-UX02 with the existing Dismiss / Not confirmed refinements.
- Pre-existing, unchanged: a send whose answer was unknown while the user stayed in the view is replaced by the next send
  (R02 behaviour); after a restart it is now recoverable as Not confirmed until that next send.
- Other INT02 §5 obligations unchanged (F09 §12.1, PLAN-04 admission, Agent Undo, physical accessibility, providers,
  BB-UX02, QA05-O4).
