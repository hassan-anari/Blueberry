# PH04-AG-DRAFT-PERSIST — durable Agent draft and recovery closure

Status: **AGENT-PERSISTENCE-FINAL-CORRECTION-COMPLETE** (I03, final B-3 correction; see §I03.5 for the exact identities and CI).

Nothing was merged, promoted, admitted, activated or deployed. `phase03/integration` was not advanced.

This record adds the I03 head on top of the I02 record (kept below as history; I03 is authoritative where they differ).
The independent final-delta verdict (PR #129 comment 7652556812, PH04-AG-PERSIST-QA02) accepted B-1, B-2, R-1, D-6 and
D-7 and found one narrow blocker, B-3. Per QA02's recommendation this bounded correction proceeds directly to
integration once its CI is green; no third independent acceptance cycle.

## I03.1 Identity

| Item | Value |
|---|---|
| Reviewed I02 executable / records | `4b9d0a03b53e940ddc8dc9f2864e36bbc7141b86` / `cde0cc60b3e450a890c8682bb73f503cbe0ec03b` |
| **I03 executable** (every CI run in §I03.5 is on exactly this SHA) | **`8dc8bd9305b5890b8fa6630882530cbb3cae956c`** (parent `cde0cc60`) |
| Executable delta vs `4b9d0a03` | `src/ui/agent/bb_agent_recsess.c` (+21/−12), `tests/ui/agent/test_agent_recovery.c` (+115/−1), `tools/agent/recovery_negctl.py` (+4); nothing else outside docs |
| Records commit | the commit carrying this file (docs only, `[skip ci]`) |

## I03.2 B-3 correction (`bb_agrs_retry`)

The session now remembers, per account, whether it has already restored that account's state into the model (`init`).

- **Owner already initialized** (R1/R2 path: CHANGED after an out-of-protocol replacement; NEWER while owned, later
  replaced by a supported copy). Retry only *inspects* the file; its content is discarded and never imported:
  - newer format still present → stays unavailable (NEWER); the file is not written, renamed or touched (byte-identical);
  - supported file (any revision) → set aside beside itself (`<h>.set-aside-*`, never deleted), then the owner's state is
    written; dismissed records stay dismissed, consumed drafts stay consumed, nothing is replayed;
  - corrupt file → set aside by the read (unchanged), then the owner's state is written;
  - set-aside or write fails → stays unavailable (the store refuses to write while any file other than the owner's
    revision is present), so send, edit and create stay blocked (B-2 gate, 0 POSTs).
- **Account never restored by this session** (first read, a newer file present at first read and later replaced, or
  ownership hand-over from another window): unchanged legitimate initial load, additive import.
- The shell's Retry button and its automatic retry (every 2 s on activity while unavailable) both call `bb_agrs_retry`,
  so both get the protection; the periodic `bb_agrs_check` neither imports nor writes over a replaced file.
- §I02.2 item 2 ("read once, never read again in that process") now holds on every path, including Retry.

## I03.3 Permanent regressions (`t_retry_replaced_file`) and the 15th mutant

| QA02 reproduction | Regression asserts |
|---|---|
| R1: dismiss, older copy put back, CHANGED, Retry | blocked before Retry; after Retry 0 records in memory, the replaced file set aside (+1), owner's state written; 0 records after restart; run twice (direct Retry, and after a periodic check that must leave it CHANGED) |
| R2: send, older copy put back, Retry | composer of the sent conversation empty after Retry and after restart; POST count stays at 1; server holds the text once |
| NEWER while owned, then older supported copy | blocked; Retry while newer present → unavailable and file byte-identical; after replacement Retry → OK, dismissed record not imported, copy set aside, 0 after restart |
| Hand-over | a second window that never loaded the account still receives the owner's record after the owner ends |

Mutant **B3-retry-reimports-changed-file** (Retry takes the old re-import path): DETECTED, 11 failed checks (first:
`bb_agent_unsent_count(p.a) == 0`). Full set **15/15 detected**; tree restored; restored suite 597/0.

## I03.4 Local verification (Linux aarch64, gcc 14.2, Debug, asserts, fault injection, `-Werror`)

`test_agent_recovery` 597/0 plain and ASan+UBSan+LSan (`MALLOC_PERTURB_=165`); `test_ui_agent_recovery` 44/0 plain and
ASan; `test_agent_core` 363/0; negctl 15/15, restored 597/0; mingw `-Werror` syntax check of `bb_agent_recsess.c` OK.

## I03.5 CI on the exact executable `8dc8bd9305b5890b8fa6630882530cbb3cae956c` (attempt 1, all success)

- **phase04-m1-r01 48982008215**, 12/12: Linux lifetime `test_agent_recovery` 597/0 (plain and ASan+UBSan+LSan),
  negctl **15/15 DETECTED** (B3: 11 failed checks), restored 597/0; Windows lifetime (full page heap, DPAPI)
  `test_agent_recovery` 588/0; Windows TLS runs 1–5 `test_e2e_backend` 175/0 and `test_e2e_agent_ui` 136/0 each;
  Linux E2E `test_e2e_backend` 172/0, `test_e2e_agent_ui` 136/0; Windows builds release/debug-asserts/stubs.
- **phase04-agent-ui 48982011040**: CTest 51/51; `test_agent_recovery` 539/0 (release, DPAPI); `test_ui_agent_recovery`
  44/0; UIA AGENT-01 en-dark and fa-light PASS; imports gate PASS.
- **phase04-win-agent-e2e 48982013805**: success.
- **phase03-cr002-linux 48982016656**: native 171/171; ASan+UBSan 170/171, sole failure `qa_dll` DLL-13
  `SANITIZER-DIAGNOSTIC` (pre-existing G-4: inconclusive, not a pass; strict native control PASS);
  `test_agent_recovery` 597/0 and `test_ui_agent_recovery` 44/0 under ASan.
- **phase03-build 48982019974**: release 178/178, debug-asserts 178/178 (`test_agent_recovery` 588/0), stubs 76/76; import gate unchanged.
- PR-triggered: phase03-build 48982006350, phase03-win-e2e 48982006409, phase03-e2e 48982006388, server-ci 48982006278,
  contracts-v1 48982006536, qa-phase03-backend-validation 48982006408; push contracts-v1 48981999823; all success.

Artifacts (GitHub digests; deliverable and evidence separate):
- Deliverable (runnable, unsigned engineering build, not a release): `blueberry-ph04-m1r01-win64-8dc8bd9305b5`,
  artifact **16620987096**, `sha256:7acecdb8f64ec15d8a6feb1b4c7b385039ff0c36bdf4cf88f27d76d4e288a90a`.
  Also `blueberry-ph03-win64-8dc8bd9305b5` 16620968500 (`sha256:c282f392…`); owner review
  `blueberry-ph04-agent-ui-review-win64-8dc8bd9305b5` 16619719704 (`sha256:6c9375d6…`).
- Evidence: m1-r01 Linux lifetime + negctl 16620362605 (`sha256:bcaf3aa6…`); Windows lifetime 16620372294
  (`sha256:aa387cad…`); Linux E2E 16620024814; Windows TLS 16621356613, 16621107311, 16621865615, 16620984441,
  16621336732; server 16619842582; Windows builds release 16621350004, debug-asserts 16621370598, stubs 16619718078;
  cr002 sanitizers 16620668410 (`sha256:06cac6b2…`), native 16621295188; win-agent-e2e 16620772187; phase03-build
  evidence release 16621516214, debug-asserts 16621651727, stubs 16620187624.

## I03.6 Residuals (finite)

- **New, accepted (QA02 observation, documented, not redesigned):** on ownership hand-over, a draft the second window
  typed for a conversation identity while it was memory-only takes precedence over the previous owner's saved draft
  for the same identity; the previous owner's text for that identity is dropped at the next write. No resurrection, no
  submission.
- R-2 purge unwired · R-3 sign-out keeps the file (SPEC §4.7) · R-4 set-aside notice (BB-UX02) · R-5 pre-existing R02 ·
  second window memory-only while another owns the account (B-1) · G-4 DLL-13 sanitizer diagnostic · FA recovery
  strings pending owner review. D-6 and D-7 accepted as decided.
- No migration, public API, contract, Sync, provider or allowlist change.

---

# I02 record (history)

## I02.1 Identity

| Item | Value |
|---|---|
| Promoted baseline (forward-integrated, clean merge `6cabdf88`) | `phase03/integration` `3e6a251760f2e2cc28b5b74516d53533f934c375` |
| Reviewed I01 executable / records | `5448cd34442f46f7bb40d7e4a77a6bc63d4cbb06` / `1eb092ea123c3315ffdcec88bc7dee4cf0c3603c` |
| **I02 executable candidate** (every CI run in §I02.8 is on exactly this SHA) | **`4b9d0a03b53e940ddc8dc9f2864e36bbc7141b86`** |
| I02 checkpoints | `6cabdf88` merge · `69df5c16` B-1/B-2/R-1 · `a078b228` negative controls · `1e30fc78` first candidate (superseded, §I02.8) · `4b9d0a03` D-7 |
| Records commit | the commit carrying this file (docs only, `[skip ci]`) |

## I02.2 The persistence guarantees, as they now are

1. **One writer per account.** An account's recovery file is read and written only by the process that owns it.
   Ownership is an exclusive, non-waiting OS file lock on `<dir>/<h>.lock` (`bbf_file_lock_acquire`), taken before the
   file is first read and held until the window shuts down (`bb_agrs_free`) or the process ends (the OS releases it on
   any death). There is no merge, no tombstone and no revision cache.
2. **Read once.** The owner reads the file exactly once per process, when it first acquires the account, and restores it
   into the model. It is never read again in that process, so nothing the user removed afterwards (a dismissed record,
   a draft consumed by a send, a settled create identity) can come back from the file. A process keeps every account it
   has owned until it ends (no eviction, any number of accounts; the 16-draft `BB_AG_DRAFTS` policy is unchanged).
3. **A second window gets nothing.** If another process owns the account, this process does not read the file, cannot
   write it, and shows "recovery unavailable" (reason: another window). Local editing continues in memory. External
   submission is refused (guarantee 5). After the owner ends, Retry (or the next user activity, at most every 2 s)
   acquires the account and restores the file additively: the file never held what this window created in memory, and
   this window never held what the file kept, so nothing is resurrected.
4. **Write-ahead or nothing.** Before a send, an edit or a conversation create is submitted, the account's state
   (with that operation as Not confirmed, or the create identity) is written atomically. The model submits only when
   the write returned success.
5. **When it cannot be written, nothing is sent.** If recovery is unavailable or the write fails, the request is not
   POSTed: the send's text goes back into its draft, an edit keeps its text in the editor, a create's text goes back into
   the new-chat draft; the call returns `BBF_E_UNAVAILABLE` and the notice "Not sent: this message could not be saved on
   this device first…" (EN/FA) is shown. There is no override and no plaintext fallback.
6. **The reason is visible.** While recovery is unavailable for the current account a persistent EN/FA banner with a
   Retry button sits in the transcript, naming the reason: another window owns the account; the recovery folder cannot
   be written; protected storage (DPAPI) is not available; the data was saved by a newer version (left unchanged); the
   last save failed; the file was changed outside this window (not overwritten).
7. **Unchanged from I01 (verified by QA01):** exact account / workspace / brand / conversation identity; no automatic
   replay; Not-confirmed records reconciled only by the server's own messages and never put back into the composer;
   uncertain-create deduplication by `client_request_id`; corrupt or foreign files set aside, never deleted; newer
   formats left byte-identical; no credential, token or secret in the state; DPAPI current-user protection with the
   account in the entropy; System32-only DPAPI loading; recovery outside the sync outbox; sign-out keeps the account's
   recovery file.

What is **not** guaranteed (stated, not hidden): typed drafts reach the disk within about a second of activity, so a
crash inside that second loses the last keystrokes (the write-ahead points are synchronous); a dismissal whose write
failed is durable only once a later write succeeds (the window keeps it and retries; it is never undone by a re-read);
when recovery is unavailable nothing typed in that window is durable until it becomes available.

## I02.3 Design changes

- **Store** (`bb_agent_recovery.c/.h`): `bb_agrec_acquire(account)` / `bb_agrec_owns`; load, save, set-aside and purge
  return `BBF_E_BUSY` unless this store owns the account; a save before the first read is refused (`BBF_E_STATE`); the
  per-operation lock and the 16-entry revision cache are gone (owned entries are a growing array, released only by
  `bb_agrec_close`). The revision check remains as defence in depth: a file changed outside the ownership protocol is
  refused (`BBF_E_CONFLICT`), never merged or overwritten.
- **Session** (`bb_agent_recsess.c/.h`, new, composition-internal): the only code that connects the model and the store.
  Both the shell and the recovery tests use it, so the tests exercise the product path rather than a copy of the
  glue. It owns activation (open, acquire, read once, import), the durability hook (returns the write's status), the
  reasons, account changes (the old account's final write; kept for retry if it fails), the periodic check and Retry.
- **Model** (`bb_agent.c/.h`): the durability hook returns `int`; `do_send`, the conversation create in
  `send_after_uploads` and `bb_agent_edit` stop before the POST when it is not `BBF_OK`; new notice
  `BB_AGN_RECOVERY_UNAVAILABLE` (appended to the enum). No request body, path, header or idempotency rule changed.
- **Shell** (`bb_shell_agent.c`, `bb_shell_agent_strings.h`): uses the session; persistent banner (`recovery_row`) with
  Retry; nine EN/FA strings (the Agent's own catalog; FA pending owner review like the rest of it). If the session
  cannot be created at all, a hook that refuses is installed (fail closed).
- **D-7 Where recovery is offered.** The shell creates a recovery session only where the platform has protected
  storage by design (`bb_agrec_platform_supported()`: Windows). On Windows, DPAPI failing to load or to protect at run
  time is "recovery unavailable" (NO_PROTECTION) and blocks submission, as B-2 requires. A host with no protector at
  all (Linux / macOS engineering builds) offers no recovery and claims none: memory only, unchanged from I01 (the
  accepted I01 property "no protector → memory-only, no plaintext fallback"). The first I02 candidate `1e30fc78`
  blocked every send on Linux, which the Linux connected Agent UI E2E caught (§I02.8). The session itself stays fail
  closed for a missing protector (`t_write_ahead_failure`, NO_PROTECTION).
- **DPAPI R-1**: `dpapi_resolve` uses `InitOnceExecuteOnce`; both entry points are published together after both
  resolved, or neither. System32-only `LoadLibraryExW` unchanged; import allowlists unchanged.

## I02.4 The verdict's probes → permanent regressions (`test_agent_recovery`)

| Probe | Before (QA01 on `5448cd34`) | Now | Regression |
|---|---|---|---|
| P1 dismissal by the owner, stale writer saves | file has R again | second writer: BUSY, reads 0 records, save refused, file byte-identical; restart: 0 records | `t_single_writer` P1 |
| P2 dismissal undone by the stale writer's own merge | in-memory 1, file 1 | in-memory 0, file 0 | `t_single_writer` P2 |
| P3 sent text restored into the composer | composer "send me once" | composer empty after send and after hand-over; 1 POST, 1 server copy | `t_single_writer` P3 + hand-over |
| >16 accounts (revision-cache eviction) | conflict + merge path | 21 accounts owned in one process, no conflict, dismissal stays dismissed | `t_single_writer` many accounts |
| release / reacquire / switch with failed writes | — | a dismissal whose writes failed across two account switches is not undone | `t_write_ahead_failure` (fault builds) |
| P4 unwritable at send time, then death | 1 POST, 0 records, no notice | 0 POSTs, text in draft, notice, WRITE_FAILED; after death 0 records and nothing on the server | `t_write_ahead_failure` P4 (fault injection) and portable P4 (directory cannot be created: UNWRITABLE) |
| P5 newer-format file | 1 POST, no indication | 0 POSTs for send, edit and create; file byte-identical; NEWER; after the user removes it, Retry → available → 1 POST | `t_write_ahead_failure` P5 |
| ownership elsewhere | — | 0 POSTs (send, edit, create) until the other window ends; Retry → 1 POST | `t_write_ahead_failure`, `test_ui_agent_recovery` §4 |
| changed outside the protocol | — | save refused, file not overwritten, 0 POSTs, Retry re-reads | `t_write_ahead_failure` |
| no protector (Linux) | memory-only, silent | 0 POSTs, NO_PROTECTION, no file written | `t_write_ahead_failure` |

The submission counters are the fixture server's own (`sends`, which counts message and edit POSTs, and `conv_posts`).
`test_ui_agent_recovery` §4 drives the real shell: the EN banner and reason, the FA banner, the "Not sent" notice,
zero POSTs, the text kept in the composer, Retry while still owned (stays unavailable), Retry after release (available,
one POST).

## I02.5 Permanent negative controls (`tools/agent/recovery_negctl.py`, gated in phase04-m1-r01)

Each mutant removes one mechanism from the tree; `test_agent_recovery` must fail; the tree is restored byte for byte
(the CI step also runs `git diff --exit-code -- src tests`) and the unmutated suite must pass.

| Mutant | Mechanism removed | Local result (failed checks) |
|---|---|---|
| N1 | write-ahead before the send POST | 76 |
| N2 | import checks the account named in the state | 2 |
| N3 | refusal of a file changed outside the protocol | 21 |
| N4 | records restored as records (naive: as drafts) | 17 |
| N5 | export limited to the account | 3 |
| N6 | create identity restored | 5 |
| N7 | corrupt file set aside (deleted instead) | 1 |
| P1P3-no-ownership-lock | exclusive ownership (shared lock instead) | 38 |
| P1P3-merge-on-reactivation | read-once (file merged again on every activation) | 3 |
| P-many-accounts-evicted | unbounded ownership (16-entry cache instead) | 3 |
| P4P5-hook-status-ignored | the write-ahead status | 73 |
| P4P5-edit-not-gated | edit gate | 22 |
| P4P5-create-not-gated | create gate | 26 |
| P4P5-session-silent-success | truthful "unavailable" from the session | 64 |

Restored: 481/0. CI results in §I02.8.

## I02.6 Local verification (Linux aarch64, gcc 14.2, Debug, asserts, fault injection, `-Werror`)

| Suite | Plain | ASan+UBSan+LSan (`detect_leaks=1`, `MALLOC_PERTURB_=165`) |
|---|---|---|
| `test_agent_recovery` | 481/0 | 481/0 |
| `test_ui_agent_recovery` | 44/0 | 44/0 |
| `test_agent_core` | 363/0 | 363/0 |
| `test_bridge` / `test_bridge_ctl` / `test_bridge_lifetime` | 682/0, 101/0, 20/0 | — |
| `test_ui_agent` / `test_ui_agent_l02` / `test_ui_local_action` / `test_ui_agent_bidi` / `test_agent_lifetime` | 123/0, 181/0, 85/0, 97/0, 25/0 | — |

mingw-w64 `-Werror` compile of `bb_agent_recovery.c`, `bb_agent_recsess.c`, `bb_agent.c`, `test_agent_recovery.c`: OK.
Existing suite counts are unchanged, as are the accepted lifetime correction and the operation contracts.

## I02.7 Scope kept

No migration, no public API (no header under `include/bbf`), no sync outbox, no provider, no shared emission (PR #119),
no import-allowlist change, nothing to the PR #128 inventory. `BB_AG_DRAFTS` stays 16. Sign-out keeps the account's
recovery file. Accepted I01 evidence is preserved (I01 record below, unchanged).

## I02.8 CI on the exact executable candidate `4b9d0a03b53e940ddc8dc9f2864e36bbc7141b86`

All runs attempt 1, no re-runs. Dispatched with `ref` = the branch at this SHA, or `pull_request` for PR #129.

| Gate | Run | Result |
|---|---|---|
| phase04-m1-r01 (dispatch) | 48975455136 | **12/12 success.** Linux lifetime: `test_agent_recovery` 481/0 plain and ASan+UBSan+**LSan** 481/0, `test_agent_core` 363/0, bridge 682/101/20, loops nonzero=0, QA 45/0; **permanent negative controls: 14/14 mutants detected, tree restored, restored suite 481/0** (`git diff --exit-code` clean). Windows lifetime (full page heap): `test_agent_recovery` **472/0** (DPAPI + fault injection), page heap 20 runs nonzero=0, `test_agent_core` 363/0, `test_bridge` 681/0, QA 45/0. Windows TLS runs 1–5: `test_e2e_backend` 175/0 + `test_e2e_agent_ui` 136/0 each. Linux E2E: `test_e2e_backend` 172/0 (plain and ASan), `test_e2e_agent_ui` 136/0. Server, Windows release / debug-asserts / stubs: success |
| phase04-agent-ui (dispatch) | 48975457811 | success: CTest `ui` 51/51; `test_agent_recovery` 423/0 (release: no fault injection, P4 fault branch reports INFO and the portable P4 runs), `test_ui_agent_recovery` 44/0, `test_ui_agent` 123/0, `test_ui_agent_l02` 181/0, `test_ui_local_action` 85/0, `test_ui_agent_bidi` 97/0, `test_agent_lifetime` 25/0; UIA AGENT-01 PASS (en-dark, fa-light and states); imports gate PASS |
| phase04-win-agent-e2e (dispatch) | 48975460521 | success |
| phase03-cr002-linux (dispatch) | 48975463266 | success. gcc native 171/171. ASan+UBSan 170/171: the one is `qa_dll` DLL-13 classified `SANITIZER-DIAGNOSTIC` (pre-existing G-4, unchanged since I01 and PR #119). `test_agent_recovery` 481/0 and `test_ui_agent_recovery` 44/0 in both |
| phase03-build (dispatch) | 48975465948 | success: release 178/178, debug-asserts 178/178 (`test_agent_recovery` 472/0), stubs 76/76; single import gate (WF-11) PASS, no allowlist change |
| phase03-build, phase03-win-e2e, phase03-e2e, server-ci, contracts-v1, qa-phase03-backend-validation (PR #129) | 48975458201, 48975458188, 48975458215, 48975458176, 48975458250, 48975458207 | all success |

`test_agent_recovery` counts differ by configuration by design: Linux 481 (includes the no-protector case), Windows
with fault injection 472 (DPAPI cases, no no-protector case), Windows release / stubs 423 (no fault injection).

First I02 candidate `1e30fc78` (superseded): every gate green (agent-ui 48970920005, win-agent-e2e 48970922499, cr002
48970925190, phase03-build 48970928187, the six PR workflows, and 11/12 jobs of m1-r01 48970917371 including the
negative controls) except the m1-r01 Linux connected Agent UI E2E: on Linux, where no protector exists, the shell showed
"recovery unavailable" and refused every send (`test_e2e_agent_ui` 81 passed, 55 failed; the step was cancelled at the
job time limit). Fixed by D-7 in `4b9d0a03` (only `bb_shell_agent.c` and `bb_agent_recovery.c/.h` changed). The I01
intermittent shared-sync step did not recur (TLS runs 1–5 all 175/0).

### Artifacts (GitHub digests; deliverable and evidence separate)

Deliverable (runnable engineering build, unsigned, not a release):
- **`blueberry-ph04-m1r01-win64-4b9d0a03b53e`**: artifact **16617773044**, `sha256:8c398eaec34711db4ed47e04fd7825ac1899ac0069fc8dad09a1be5b9e60fc39`
- `blueberry-ph03-win64-4b9d0a03b53e` (shared Windows build): artifact 16619035156, `sha256:3bca9cfc0fad21aafbbcac119727d94173b981a43ac7632da29be076e92b7e21`
- Owner review build `blueberry-ph04-agent-ui-review-win64-4b9d0a03b53e`: artifact 16618295576, `sha256:535418fb66ec7c98b86132a638744f782ad3822c51aad042c2f2b4a4917a0153`

Evidence:
- m1-r01 Linux lifetime + negative controls 16617501367 `sha256:434f58ed27599f489d839c5534b858f89596276463d46626c0bbf8b278ffbabd`; Windows lifetime 16617646727 `sha256:00ce5c20725ab61496e027591eca6e04ac7c24ad325b8bb517035de8d8c38e80`
- m1-r01 Windows TLS E2E runs 1–5: 16618356055, 16618229119, 16618350214, 16618023572, 16617564918; Linux E2E 16617157147 `sha256:5717d0d46241fdc9a1bf523995038c62ca9edc19fd86dabbdea1c6cb82099981`; server 16617912300; Windows builds release 16618265463, debug-asserts 16618058217, stubs 16616854152
- cr002 sanitizers 16619306323 `sha256:9eb7410fdfec97acf1dec2615f8a4b88a544859e7e9a63c29d5f201045686107`; native 16618122619
- phase03-build evidence release 16617819995, debug-asserts 16618860871, stubs 16617574692; win-agent-e2e 16617258065
- In-tree: `evidence/i02-negctl/` (the local negative-control logs and summary)


## I02.9 Residuals (finite)

- R-2 `bb_agrec_purge` implemented and tested, not wired (no account-removal event; owner-only now).
- R-3 sign-out keeps the account's recovery file (SPEC §4.7), isolated per account.
- R-4 set-aside notice remains a BB-UX02 presentation item (persistent inability to write is now visible, B-2).
- R-5 pre-existing R02: an unknown send while staying in the view is replaced by the next send.
- Two windows on one account: the second is memory-only for that account until the first ends (by design, B-1 (b)).
- D-6 owner decision unchanged (System32 dynamic DPAPI kept; allowlists untouched).

---

# I01 record (history, unchanged)


I01 status at the time: READY-FOR-AGENT-DRAFT-PERSISTENCE-ACCEPTANCE; NOT ACCEPTED by QA01 (B-1, B-2), superseded by I02 above.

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
