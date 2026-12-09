# PH03-INT02 — finite remediation after independent combined acceptance (PR #61)

| Field | Value |
|---|---|
| Branch | `phase03/integration-candidate` (continued; Draft PR #55) |
| Start HEAD | `d9d12f0e58016af39d41163994aaa6e20c5571d1` (tested candidate `7ab4fbf`) |
| Independent QA | PR #61, head `650bc2e13c870b4f98004c84a41c4544b598b77e`, Windows run 48399946718 (read only; not modified) |
| Inputs read | qa/phase03/combined-integration/{REVIEW,FINDINGS,HANDOFF,MATRIX_R1_R11,MATRIX_OWNER_DECISIONS}.md @650bc2e; integration/{HANDOFF,TEST_EVIDENCE,CONTRACT_1_4_ADOPTION,PHASE03_CLOSURE_CHECKLIST,OD2_F1_DELTA}.md |
| Status | **READY-FOR-TARGETED-COMBINED-DELTA-REVIEW** (final tested SHA and runs: HANDOFF.md) |

The accepted combined foundation is not rebuilt. Every change below is scoped to one finding or obligation.

## R1 — Storage output correctness (F-INT-01) + ownership (F-INT-03)

**Defect (preserved evidence).** QA OD1-05 (`qa_int_storage_boundary.c` on PR #61, Linux + Windows run 48399946718):
`bbf_sync_quarantine_retry` returned a failure with `*applied = 1` after its transaction rolled back, with the error text
"constraint: not an error". The same pattern, confirmed here by test before the fix
(`int02/evidence/R1_f_int_01_before_fix_linux.log`, 10 failing checks):

| Out | Before (COMMIT failure / rollback) | Cause |
|---|---|---|
| `bbf_sync_quarantine_retry *applied` | 1 (statement fault), 2 (COMMIT fault) | count published before `bb_stg_wend` |
| quarantine error text | `constraint: not an error` | `sqlite3_errmsg` read after `sqlite3_finalize` of the cursor reset it |
| `bbf_sync_push_result out_state` | `unknown` on COMMIT failure | state written inside the transaction, not cleared when COMMIT failed |
| `bbf_sync_reconcile_result out_state` | `unknown` on COMMIT failure (malformed path and main path) | same |
| `bbf_purge_tombstoned_payloads *purged` | 3 on COMMIT failure | count published before `bb_stg_wend` |

**Fix.** `src/storage/bb_stg_sync.c`: each count/state is published only after `bb_stg_wend` returned `BBF_OK`, and is
cleared otherwise (rollback and COMMIT failure); the quarantine error is mapped before the cursor is finalized, so the
real cause is reported. `src/storage/bbf_storage_sync.c`: the four public wrappers additionally clear their outs when
`rc != BBF_OK` (defence in depth for the header promise "outs cleared on every path"). No behaviour, schema or ABI change.

**Regression.** `tests/storage/test_storage_m0006.c::test_f_int_01` (origin: QA OD1-05): statement fault mid quarantine
retry (OD1-05 verbatim semantics + error text), and a forced COMMIT failure (deferred temp foreign key violated by a temp
trigger inside the transaction) for quarantine retry, push result, reconcile result and tombstone purge, each at the
public `bbf_` and internal `bb_` layers, each followed by a no-fault control. After the fix:
`int02/evidence/R1_f_int_01_after_fix_linux.log` (243/243).

**F-INT-03 (ownership, no code change).** The integration-era storage additions of `da03137`
(`bb_approval_grant_ref` / `bb_approval_check_ref` in `src/storage/bb_stg_content.c`, `bbf_storage_sync.c` and its stub)
and the R1 fix above are C-STORAGE-owned code written by integration. C-STORAGE ownership acknowledgement is recorded in
`docs/development/phase03/agents/C-STORAGE/HANDOFF.md` (§ Integration-authored storage code) as an obligation for the
C-STORAGE owner to confirm; E-QA coverage of `da03137` is OD4-01…14 on PR #61.

## R2 — Online product reachability (OD-10, F-INT-02)

One transport and one sync engine (INT3 `bb_online` + `bbf_api` + storage sync API) — nothing new. Startup stays
offline (`network access: none`); every network use is the user's click.

| Function | Path | UI (screen → control) | Contract |
|---|---|---|---|
| Server origin | user setting `api.origin` (+ empty build default) | AUTH-01 → *Blueberry server* (validated, signed-out only) | none (SERVER_ORIGIN_POLICY.md, ODR-INT02-02) |
| Create account | OD-8 `register_account` | AUTH-01 → *New account* → *Create account* | 1.4.0 (bound now) |
| E-mail verification | `bb_online_verify_email` (POST /auth/verify-email) | AUTH-01 → *Verification code* → *Verify email* | OD-10 proposal |
| Close workspace | OD-6 `close` | AUTH-03 → *Close workspace* (quiesce, scoped state cleared) | 1.4.0 (bound now) |
| Last selection | OD-6 `last_selection` | AUTH-03 (none open) → *Reopen last workspace* (offered, never implicit) | 1.4.0 (bound now) |
| Link workspace | `bb_online_link` | AUTH-03 → *Turn on sync for this workspace* | OD-10 proposal |
| Sync now | `bb_online_sync_now` | AUTH-03 → *Sync now* (Job Center entry) | OD-10 proposal |
| Live updates | `bb_online_stream_start/stop` | AUTH-03 → *Live updates* switch (on/off) + live mode line | OD-10 proposal |
| Account export | `bb_online_export_start` | AUTH-01 (signed in) → *Export my account data* + state/path | OD-10 proposal |
| Status | `status_json` (+ OD-8 `sync_json`) | connection line, sync line, live mode, export state, verification state | OD-10 proposal |
| Conflicts / errors | `sync_json.conflicts`, `status_json.account.last_error` | warning line + *Server answered: <code>* on AUTH-01/AUTH-03 | OD-10 proposal |

Isolation: commit `9bd31ec` = everything reachable without an ABI change; commit `1e19d69` = the OD-10 proposal alone
(header + wrappers + UI binding, size-gated). Exact proposal: `int02/OD10_CONTRACT_PROPOSAL.md` (ODR-INT02-01).
Copy: `acct.no_auto_upload` / `acct.local_body` are true with OD-10 (the per-workspace control exists); if OD-10 is
rejected they must change. EN/FA: 41 new keys, both catalogs (`test_ui_i18n` parity PASS); design system unchanged
(existing panels, status lines, buttons, switch, segmented control; icons from the approved Hugeicons map).

Evidence: `tests/e2e/test_e2e_ui.c` — the PRODUCT shell (headless CUI, real pointer/keyboard input, controls found by
accessible name) bound to the REAL composition exactly like `bbf_ui_new`, against the REAL backend: server origin
(invalid refused, saved without network), create account (operator invitation), verification code from the mail,
sign in, create/open, link, local edit + Sync now → exact ACK, live on → `live` / off, export → verified file, close →
reopen from the list, sign out, restart → last selection offered and reopened, no grant. Local Linux loopback: 11/11
(`int02/evidence/R2_e2e_ui_local_linux_loopback.log`); CI: phase03-e2e (Linux) and phase03-win-e2e (Windows/TLS).
`test_ui_workspace` (fixtures, B's suite) still PASS 137/137 after renaming the mode segment labels.

## R3 — Coordinated O-OD2 amendment (P03-D-15, OD2_F1_DELTA.md applied)

Applied as ONE coordinated candidate (`8e6a590` + `a2bd99a`):
1. **Wire policy** `contracts/v1/policy/state-machines.v1.json` outbox_op: `pending→failed` and `blocked→failed` on
   `obsoleted_by_resolution`, `since_phase: 3`, guard text exactly as OD2_F1_DELTA.md §1 (optional `terminal += failed`
   NOT taken: not needed, keeps the change minimal). State fixtures (`fixtures/state/sequences.json`) +5 sequences:
   obsolete from pending / from blocked (valid, phase 3), not in phase 2, uncertain op never obsoleted, obsolete final.
2. **Guarded pin** `CONTRACT_DELTA_P1_P2.sha256` re-pinned with `contract_delta.py --write` (2 new lines only); guard
   refusal before the re-pin and PASS after: `int02/evidence/R3_contract_delta_{before_repin_guard_refuses,after_repin}.log`.
3. **Reference model / validator parity** `tools/contracts/refmodel.py` (`outbox_obsolete(state, effect)`, proven
   effects `unsent`/`no_effect`) + `validate.py check_states` (policy edges == model edges; every state × effect
   agrees). Local: contract v1 3964/0 (13 checks).
4. **Storage m0007** (`src/storage/migrations/m0007_obsolete_failed.h`, schema 7, one BEGIN IMMEDIATE step, no table
   rebuild): drop the interim triggers, convert `blocked/obsolete` rows to `failed` (identity, payload, effect,
   resolution, reason byte-equal), create the `failed` forms + a new edge guard (`pending|blocked→failed` only as a
   proven obsolete op). `bb_conflict_resolve` uses `failed` on schema ≥ 7; schema 6 keeps the interim form unchanged.
5. **Backend**: no change (the server holds no client outbox; reconcile semantics unchanged). Composition: no change
   (obsolete ops no longer count as pending in `sync_json`, which is now truthful).

Tests: `test_storage_m0007` 118/118 — transition, uncertain refused (API and 4 raw-SQL forms), `earlier_op_unresolved`
proves `no_effect`, identity unchanged, unblock/reopen/un-obsolete refused, interim form refused on 7, m0006→m0007
upgrade with existing interim rows (pre-migration backup v6→v7, steps 1–6 checksums unchanged, FK clean),
interruption at `v7.mid` and `v7.before_commit` (schema stays 6, rows untouched, reopen completes), schema-6 interim
kept when pinned to 6. Mutation checks: no conversion → 4 failures; no edge guard → 3 failures
(`int02/evidence/R3_m0007_mutation_*.txt`). `test_storage_m0006` pinned to schema 6 (interim evidence) 243/243;
accepted suites adjusted only where they asserted the interim at latest schema or used 7 as the "future" version
(`test_storage_sync`, `test_storage_m0005`, `test_storage_contract` reset uses exact-ACK instead of a raw
`pending→failed`). E2E step 11 (uncertain op stays `unknown` until reconcile) unchanged and PASS.

## R4 — Records integrity (F-INT-04, F-INT-05)
- F-INT-04: second-use IDs P03-D-05…10 renumbered P03-D-18…23 with an identity note; text/dates unchanged;
  references updated (CONTRACT_1_4_ADOPTION.md, integration HANDOFF.md, PHASE03_CLOSURE_CHECKLIST.md, `bbf_contract.h`,
  `bbf_storage_sync.h`, `bbf_ui.h`, `bb_storage_sync.h` comments). No decision removed or merged.
- F-INT-05: header text, m0006 test comment and the adoption record now distinguish UNBOUND (pre-schema-6) approvals,
  which never pass `check_ref`, from counter grants on schema ≥ 6, bound to that revision's exact RevisionRef.
- Approval UI route: **owner decision requested** (ODR-INT02-03, proposed deferral to Phase 04) — not claimed approved.
- OD-5 deferral preserved (no deletion path anywhere).

## R5 — Windows product E2E (G-WIN-E2E / F-INT-06)

**Arrangement** (`.github/workflows/phase03-win-e2e.yml`, one disposable `windows-2025` runner, nothing deployed,
nothing reachable from outside the runner, no paid infrastructure, no owner profile):
- Backend: the same `server/` code and hash-pinned `server/requirements.lock` as phase03-e2e, run natively on loopback:
  preinstalled PostgreSQL 17 service (dev roles from `server/docker/postgres-init.sql`), SeaweedFS Windows build pinned
  by SHA-256, migrate + bucket + API + Celery worker (`--pool=solo`) + relay. Two Windows-only facts handled in the
  test arrangement only (server code and lock unchanged): (1) the Linux-compiled lock lacks the win32-only transitive
  `tzdata` (kombu) and `colorama` (pytest) → `tests/e2e/win-test-extra.lock`, hash-pinned; (2) no Redis on Windows →
  the Celery broker is the existing setting `BLUEBERRY_CELERY_BROKER_URL` on the same PostgreSQL (kombu SQLAlchemy
  transport); the relay's best-effort Redis wake publish fails and is retried (the API's SSE does not depend on it).
- TLS, test-only trust, validation kept: a throw-away CA (key deleted after signing) issues a `localhost` certificate
  with a CRL distribution point on loopback; the CA is imported into THIS runner's LocalMachine Root only; the API is
  the same ASGI app served by uvicorn with that certificate on `https://localhost:8443`. WinHTTP's chain, host-name and
  HARD-FAIL revocation checks (`bbf_net_winhttp.c`, F-30) are unchanged — the CRL was fetched
  (`crl.err: GET /ca.crl 200`). Negative control: the same backend behind an UNTRUSTED self-signed certificate on 8444
  is refused by the real transport (account state `error`, nothing signed in, no grant kept) and by curl/schannel
  (`SEC_E_UNTRUSTED_ROOT`).
- Client: the locked MinGW-UCRT toolchain, Debug + asserts + fault injection, the real WinHTTP backend:
  `test_e2e_backend` (all 17 composition steps) and `test_e2e_ui` (the product shell driven through the UI, 12 steps).

**Result** — probe run **48417271283** (probe commit `187feb2`, tree = candidate `5cb9e42`; the final candidate re-runs it, see HANDOFF): `test_e2e_backend`
**17/17 steps, 112/0**; `test_e2e_ui` **12/12 steps, 81/0** (server origin, TLS negative control, create account,
verification, sign in, link, Sync now → exact ACK, live updates → `live`, export → verified, close / reopen, sign out,
restart → last selection offered). Evidence: `int02/evidence/win_probe4_run48417271283/` and the run artifact.
Iterations (bounded, each one a precise environmental cause, no product change except the test harness quoting):
run 48411968999 / 48412500715 — lock lacks win32-only deps; 48413109188 — background processes end with their step on
Windows (cancelled); 48415022896 — backend + TLS + CRL up, steps 1–2 and the TLS negative control PASS, harness
`popen` line mangled by cmd.exe quote stripping (fixed in both E2E tests); 48417271283 — PASS.
Auxiliary branch `phase03/int02-win-e2e-probe` carried these probe runs (dispatch needs the default branch) so they
did not re-run every PR workflow; its tree equals the candidate at each probe. One non-fast-forward push happened on
that auxiliary branch (probe 2 replaced an empty probe commit `19e258c`; nothing else lost); later probes were pushed
fast-forward. No force-push on `phase03/integration-candidate`.

**Remaining manual acceptance (smallest procedure):** on the Windows engineering ZIP of the final run, a person opens
AUTH-01 → *Blueberry server*, enters the staging origin once it exists (ODR-INT02-02), and repeats steps 4–9 of
`test_e2e_ui` by hand (create account, verify, sign in, turn on sync, Sync now, live updates, export). The automated
run above is headless (software-rendered CUI); it is not a physical GUI test.
