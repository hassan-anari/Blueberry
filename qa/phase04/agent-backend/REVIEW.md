# PH04-K-QA01 — Independent acceptance of the Phase 04 Agent backend (PR #42)

Reviewer role: independent QA (E). Date: 2026-12-09. Not for merge. QA-owned paths only (`qa/phase04/agent-backend/`,
`.github/workflows/qa-phase04-agent-backend.yml`). Implementation, contracts and the Phase 03 branches were not modified.
Mock providers and a local fake HTTP endpoint only: no live OpenRouter call, no key, no paid resource.

| | |
|---|---|
| Implementation PR | #42 `phase04/agent-backend` → `phase03/backend` (Draft) |
| Initial review candidate | `3e1e5642115a73a4929323969d69cdfd3c776ffb` (docs-only over the executable) |
| Tested executable | `e50d14776ade47e8a77a4b08c020c38267543d40` |
| Accepted Phase 03 backend | `0bf324da4e08bc46f314657f756604db1c107cfb` (PR #40 FINAL-DELTA-VERDICT GO) |
| Alignment state | Was **not aligned** when the review started (merge-base with `0bf324d` = `5b9668c`; `test_f1_bootstrap.py` conflicted; two Alembic heads). During the review PR #42 advanced to the **aligned candidate `34e3f80bf52168dab1adc17e3d230dfc68ea4938`** (PH04-K02: `970e9f5` merges `3e1e564` and `0bf324d`; `ag01.down_revision = "0006"`; head assertion `ag05`; new `test_k02_migration_chain.py`). Both commits are `[skip ci]`: **no author CI exists on the aligned SHA.** |
| QA branch / PR | `phase04/qa-agent-backend` / Draft PR #45 → `phase04/agent-backend` |

## 1. Evidence

| Evidence | Kind | Result |
|---|---|---|
| Author server-ci **48250523332** on exact `e50d147` (workflow_dispatch, x86_64, PostgreSQL 17.12) | author, verified via API + job log | **success**: 235 passed, 2 skipped. Route matrix: 60 operations (38 P03 + 20 P04 + 2 P04 partial, 0 future, 0 problems). Compose job success. |
| Author suite, local real services (PostgreSQL 17, Redis, SeaweedFS 4.57 TLS, aarch64) at `e50d147` | reuse | 235 passed, 2 skipped |
| Independent suite `qa/phase04/agent-backend/tests`, 45 cases, candidate `e50d147` | **independent** | 41 passed + 4 xfail(strict) = QA-K-F1, QA-K-F3, QA-K-F4 ×2 |
| QA-local alignment probe (candidate + `0bf324d` + the two MIGRATIONS.md edits; never pushed) | independent probe | single head `ag05`; author suite 253/2 skipped; validation copy 50; independent suite 40 + 5 xfail. Server code is identical to the aligned candidate apart from a docstring (`git diff` of the probe vs `34e3f80`: ag01 comment, test comment, the K02 test, docs). |
| **Aligned candidate `34e3f80`**, local real services (aarch64) | independent + reuse | Alembic single head `ag05`, chain `0001…0006 → ag01…ag05`. Author suite **255 passed, 2 skipped** (includes the K02 populated-schema chain test). Phase 03 validation copy **50 passed**. Independent suite **40 passed + 5 xfail(strict)** = QA-K-F1, F2, F3, F4 ×2. |
| QA workflow `qa-phase04-agent-backend` (x86_64) | **independent CI** | 48255227783 (`b6065d1`) and 48255864639 (`3b2dbb9`, with F4): candidate + aligned-probe jobs success. Final run **48256765628** (`a0f89e0`): candidate `e50d147` 41 passed + 4 xfail, author 235/2; aligned `34e3f80` single head `ag05`, 40 passed + 5 xfail, author 255/2, validation copy 50. |
| `scripts/coverage_matrix.py --check` re-run by QA | independent re-execution | identical to ROUTE_COVERAGE.md (timestamps aside) |
| `scripts/agent_eval.py --mode checker` / `plumbing` / `smoke` | re-execution | checker and plumbing run (mock only). Smoke refuses with "no request was sent". **No live or Persian evaluation exists or is claimed.** |
| Operator CLI `agent-provider status` with a sentinel key in the environment | independent | the key is never printed (0 matches) |

The independent cases use the public HTTP API, the server's own job entry points (`jobs.run_once`, orchestrator
`Worker`) and, for fixture setup only, the database owner role (team memberships, lease expiry, simulated crashes).
A worker crash is simulated by a `BaseException` escaping `Worker.execute` and `jobs.run_once`. Both catch only
`Exception`, so the crash leaves the job leased and the run in exactly the state a killed process leaves.

## 2. Findings (material)

| Id | Sev | Area | Finding | Reproduction (independent test) |
|---|---|---|---|---|
| **QA-K-F1** | Medium | K2 restart recovery | `orchestrator._attempt` numbers attempts from a per-process counter (`self.attempts`, starting at 0). Scenario: a dispatch dies after its attempt row `agent_provider_attempts(run_id, attempt_no=1)` committed and before any visible output (the worker died, or the job lease expired during a silent provider wait). The next dispatch correctly decides "nothing visible, restart provider work". It then inserts `attempt_no=1` again, hits `UNIQUE (run_id, attempt_no)` (IntegrityError), and the run ends `failed`/`internal_error` without retrying the provider. The documented recovery path (IMPLEMENTATION.md "nothing visible → provider work restarts") is therefore never reached after the most likely crash point. It fails safe: the run is terminal and retryable. The author test abandons the run before any attempt, so it does not cover this. | `test_qa_k1_k2.py::test_k2_restart_after_crash_while_waiting_for_provider_completes` (xfail strict, both trees) |
| **QA-K-F2** | **High** (aligned tree) | K2 × Phase 03 R3 | On the aligned tree the accepted Phase 03 rule bounds takeovers: `bb_claim_job` stops at `max_attempts=3` and `jobs.reap_exhausted` finalises the job. Nothing finalises the Agent run, though, and its crash-loop guard (`MAX_DISPATCHES=3`, tripped on the 4th dispatch) can no longer fire. A run whose worker dies three times stays `running` for good, with job `failed`, lease token set and no further dispatch. Its branch stays blocked by `agent_runs_one_generating`. A later `cancel` only moves it to `cancel_requested`, which nothing processes, and `retry` is refused. On the unaligned candidate the 4th takeover trips `MAX_DISPATCHES`, so this appears only after alignment. | `test_k2_repeated_worker_crash_ends_run_terminal` (passes on `e50d147`; xfail strict on the aligned candidate `34e3f80` and the probe: `('running', 3, {'state': 'failed', 'attempt': 3, 'max_attempts': 3})`) |
| **QA-K-F3** | Medium | K4 context budget | `context.build` counts all recent history before fitting the priority parts, so the brand profile (priority 1) and approved facts (priority 2) are dropped first. History (priority 3) is trimmed only afterwards, and only while the total still exceeds the budget. With a 700-token budget, 5 history messages and one short approved fact, `dropped = ['APPROVED_FACTS', 'HISTORY_MESSAGE'×3]` and the model receives no facts while it still receives history. This contradicts the documented order and AGENT_SESSIONS_AND_MEMORY ("drop low-priority external/old context first"). | `test_qa_k4.py::test_k4_budget_drops_old_history_before_approved_facts` (xfail strict) |
| **QA-K-F4** | **High** | K2 × Phase 03 Job Center | The run's account-level `agent.run` job appears in `GET /jobs` and is cancellable through `POST /jobs/{id}/cancel` (the Phase 03 Job Center path, OV-03). When the job is **queued**, the job becomes `cancelled` and the run stays `queued` with no dispatch. When it is **running**, the next job heartbeat raises `jobs.Cancelled`. `Worker.execute` swallows it ("job lease lost"), `run_once` then records the job `succeeded`, and the run stays `running` with its lease token. Either way the run never ends and blocks its branch. A later run cancel leaves it `cancel_requested` for good. | `test_k2_job_center_cancel_does_not_strand_the_run[queued]`, `[running]` (xfail strict, both trees) |

No finding concerns tenant/owner isolation, spend control, approval binding, deletion or data leakage. Those all
passed (section 3).

## 3. Acceptance by area

| Area | Result | Independent evidence (all on real PostgreSQL/Redis/S3) |
|---|---|---|
| **K1** conversations and persistence | **PASS** | An admin of the same tenant and brand gets 404 on conversation, messages, run, SSE, cancel, retry and send, and an empty list. RLS returns 0 rows across 5 tables. A forged child row is refused (RLS WITH CHECK / composite FK). A brand restriction hides one's own conversation. Complete blocks and run events cannot be updated or deleted by the app role. Edit forks share the prefix, nothing is copied, and the old branch is intact and ordered. |
| **K2** durable execution | **PARTIAL** (F1, F2, F4) | Two live workers on one run produce one terminal event, gap-free seq, and stored text equal to the reassembled deltas. SSE replay from any Last-Event-ID returns exactly the suffix; beyond the head → 409 `snapshot_required`; malformed → 400. 9 000 multi-byte characters reassemble byte-exactly. Cancel while streaming gives `cancelled`, keeps the partial text and is idempotent; retry is a linked run on a new branch. Restart recovery fails after a provider-attempt crash (F1). With bounded takeovers the run stays generating (F2). The Job Center cancel strands the run (F4). |
| **K3** provider gateway and cost | **PASS** | Zero-spend admission fails closed on missing, null, tiny, NaN, text, negative, extra-priced or unlisted pricing. User content never reaches the OpenRouter candidates, even with live calls allowed, a key and eval admission. Run quota of 3 holds under 8 concurrent sends (exactly 3 accepted). Unknown usage keeps the reservation `held_unknown` and cost `null`, never 0. Priced usage is reported as measured 1500 µ$. The kill switch (operator CLI) refuses before any attempt and stops the next turn when thrown mid-run (1 attempt). The fake endpoint shows a pinned model, no fallback list/plugins/transforms, `allow_fallbacks:false`, `require_parameters:true`, zero `max_price`; missing usage → unknown; redirects are not followed; live metadata missing a dimension → not admitted. |
| **K4** context, memory, approvals | **PARTIAL** (F3) | Only the approved same-brand fact reaches the model (proposed, disabled, deleted and other-brand facts are excluded). Delete redacts the fact and every revision. Untrusted attachment text stays in the system wrapper; a forged closing tag and heading stay inside it; the source is flagged; the user turn carries metadata only. Tool constraints: unknown, external, nested scope injection, invalid JSON and over-limit calls are all refused and recorded. Proposals: no change before approval; a wrong digest → 409; another account → 404; applied once, second approval 409. Internal undo restores the data through a new digest-bound proposal. A stale target → 409 and `stale` persisted. An expired proposal is refused and `expired` persisted. A cross-brand target is refused as absent and no proposal is created. |
| **K5** artifacts and attachments | **PASS** | Markdown/JSON/CSV downloads match the advertised size and SHA-256 and equal an independent re-export (deterministic). Hostile titles are sanitised. Revision rows are immutable. Another member gets 404. Tampered bytes → 410, no intent. Attachments from another brand or another member → 404 (no oracle); one's own consent-bound text file is analysed. Discovery reports `unavailable` (G01). A citation of a URL the user did not supply is refused. |
| **K6** operations | **PASS** (component) | Kill switch as above. Route matrix reproduced. The eval harness is plumbing only (smoke refuses). The CLI redacts the key. Deletion interplay passes on both trees: workspace deletion removes every Agent row and byte of that workspace only (the other workspace is intact) and a late wake-up is harmless; account purge succeeds with append-only history and a queued run; deleting a conversation mid-stream fences the worker, expires pending proposals (approval refused, nothing created), redacts model-proposed facts and removes artifact bytes. |

Traceability (author TRACEABILITY.md) is accepted with these corrections. BB-AGT-005 and BB-AGT-014 are **PARTIAL**
until F1, F2 and F4 close (durable cancel and restart behaviour). BB-AGT-002 is **PARTIAL** until F3 closes.
BB-AGT-006, 012, 013 and 015 stay PARTIAL as declared. BB-AGT-010 is out of scope (Phase 08).

## 4. Observations (non-blocking)

| Id | Sev | Observation |
|---|---|---|
| QA-K-O1 | Low | `admit` treats `max_tokens` and `stream` as always supported (`… | {"max_tokens","stream"}`), so a model whose metadata does not list `max_tokens` is still admitted and the output bound is not proven enforceable for it. Fail closed instead when the live metadata omits a parameter the request relies on. |
| QA-K-O2 | Low | Artifact bytes are written before the fenced commit. Bytes from a fenced or rolled-back attempt have no row and are removed only by workspace or account purge, so in an active workspace they are retained indefinitely. This needs a sweep or retention decision before real data. |
| QA-K-O3 | Low | Recovery marks the run `unknown` for **any** tool left `started`, including read-only tools (`side_effect none`). IMPLEMENTATION.md says only an external effect is uncertain. `retry` of `unknown` is refused and no reconcile operation exists (CP-K7), so the user can only edit or regenerate. (`test_k2_crash_during_side_effect_free_tool_is_reported_unknown` records the actual behaviour.) |
| QA-K-O4 | Low | Reservations of interrupted attempts stay `reserved`, and unknown usage stays `held_unknown`, until the period ends. Nothing reconciles them (unknown is never zero, which is correct, but no operator path exists). |
| QA-K-O5 | Low | A `quota_exceeded` decided by the locked in-transaction check is stored by the idempotency layer without `retry_after_s`, so it carries no `Retry-After` (5 of 5 concurrent refusals in the run). INTEGRATION.md tells the desktop to expect it. The contract marks quota_exceeded non-retryable, so either drop it from INTEGRATION.md or carry it. |
| QA-K-O6 | Low | `discovery.add_reference` accepts any URL that is a **substring** of the user's text (a prefix of a supplied URL is accepted). Use exact token or URL matching. |
| QA-K-O7 | Info | A nonzero measured cost under a zero-spend profile is recorded but trips no kill switch or alert. It is a production monitoring gate. |
| QA-K-O8 | Info | The job-lease heartbeat runs only when stream events or cancellation polls happen. A provider that is silent for longer than the job lease (no SSE keep-alives) lets another worker take over. With F1 open, the run then fails. |
| QA-K-O9 | Info | `AgentSettings.provider_profile` defaults to `mock`, and the MockProvider obeys `#mock:` directives in user text, including tool calls. A production deployment must set the profile explicitly. Failing closed when the profile is unset outside CI would be safer. |

## 5. Contract proposals CP-K1…CP-K8 (assessed, not modified, not approved)

| Id | Classification | Note |
|---|---|---|
| CP-K1 route_mode | Product activation requirement / owner decision | The desktop can ship Auto only. The composer mode selector needs this, otherwise the UX must hide it. |
| CP-K2 export of own chats | Product activation requirement (BB-AGT-013) | The exporters exist. No operation exists, so history export cannot be claimed. |
| CP-K3 memory revisions read | Product activation requirement (BB-BRAND-012) | Data is stored and redacted; there is no read path. |
| CP-K4 artifact versions / DELETE | Desktop integration requirement **or** owner decision to amend AGENT_OUTPUT_CONTRACT | The desktop artifact view must not offer versions or delete until it is decided. |
| CP-K5 Run.provider_error | Deferred capability | `error.code` + `detail` suffice for V1 UI states. |
| CP-K6 revert endpoint | Deferred capability / owner decision | Undo exists through the model tool `proposal.revert`. |
| CP-K7 reconcile `unknown` runs | Product activation requirement (operator plane) | Linked to QA-K-O3/O4 and the Phase 03 D-O5 runbook. Needed before real users. |
| CP-K8 waiting_approval clarification | Desktop integration requirement (text only) | The UI must not wait for a run to resume after approval. |

None is a component-acceptance requirement: the implementation stays inside contracts/v1 1.0.0 + P-1/P-2 (the server-ci
contract delta guard is green).

## 6. Remediation (finite; each closes when the named independent test passes without its xfail marker)

1. **RK-1 (F1)**: allocate `attempt_no` from durable state (for example the run's `provider_attempts` counter under the
   run row lock, or `max(attempt_no)+1`), so a restarted dispatch records a new attempt and the provider work restarts.
   Settle the interrupted attempt's reservation as unknown (held). Test:
   `test_k2_restart_after_crash_while_waiting_for_provider_completes`.
2. **RK-2 (F2)**: when an `agent.run` job reaches a terminal state without the worker finishing the run, end the run in
   the same transaction: `failed` with the partial output kept, or `cancelled` if a cancel was requested. Options are a
   job-exhaustion hook, or a run reaper for runs whose job is terminal. Keep `MAX_DISPATCHES` consistent with
   `max_attempts`. Test: `test_k2_repeated_worker_crash_ends_run_terminal` **on the aligned tree**.
3. **RK-3 (F4)**: cancelling an `agent.run` job must cancel its run. Either `jobs.cancel` delegates to `runs.cancel`, or
   the Worker maps `jobs.Cancelled` to a run cancel and a queued job cancel finishes the run. Otherwise refuse Job
   Center cancel for `agent.run` with a pointer to the run cancel. Test:
   `test_k2_job_center_cancel_does_not_strand_the_run[queued|running]`.
4. **RK-4 (F3)**: fit the context by priority with history and summary inside the same ordering (drop priority 5 → 4 →
   3 before 2 → 1). Test: `test_k4_budget_drops_old_history_before_approved_facts`.
5. **Combined candidate evidence (integration requirement)**: the aligned chain in `34e3f80` is accepted. The final
   aligned SHA with RK-1…4 needs author CI that actually runs (not `[skip ci]`): server-ci, contracts-v1 and
   qa-phase03-backend-validation (50). It also needs this QA workflow with the expected findings set to 0 on that exact
   SHA. Any later commit needs a delta review.

## 7. Final verdict

See HANDOFF.md, FINAL-QA-VERDICT.

---

# PH04-K-QA02 — Final delta acceptance of PH04-K03 (RK-1…RK-5), 2026-12-09

Sections 1–7 above are the original PH04-K-QA01 report (verdict NO-GO), kept unchanged. This section is a finite delta
review of RK-1…RK-5 and their regression impact only. Phase 03 findings that were already accepted are not reopened.

## D1. Reviewed objects and alignment

| | SHA |
|---|---|
| Corrected executable (reviewed) | `009847685aaf7fbdeceaa71fce916d7d0062a7cc` |
| PR #42 head | `10b923187588d2fb2f83e3db24bdaf9d96291f58`. Docs only over `009847685`: `K-AGENT-BACKEND/HANDOFF.md` +28, `[skip ci]` |
| PH04-K02 integration (accepted in QA01 as aligned chain) | `3c76809` (contained) |
| Accepted Phase 03 backend / PR #42 base | `0bf324da4e08bc46f314657f756604db1c107cfb` (contained; `phase03/backend` unchanged) |
| Original QA head | `cf2881f27d2ae35780341e1f3e2e54220991f96f` |

* **Server delta `3c76809..009847685`:** `agent/context.py` (RK-4), `agent/orchestrator.py` (RK-1, RK-3) and `jobs.py`
  (RK-3 hook). There are no migration and no `contracts/` changes.
* **Migration chain:** a single head `ag05`: `0001…0006 → ag01…ag05`, the same chain accepted in QA01 at `34e3f80`.
* **Phase 03 code vs `0bf324d`:** only `jobs.py` changed (+23/−2), and the change is additive: an optional
  `on_exhausted` hook (K02) and an optional `on_cancel` hook (K03). With no hook registered, `cancel()` and the
  `run_once` claim of a `cancel_requested` job behave exactly as before. The Phase 03 validation copy passes 50/50 (CI
  below), so Phase 03 job behaviour is unchanged.

## D2. CI on the exact corrected executable (verified by QA through the GitHub API, run and job logs read)

Every pull-request run checked out `a967a2f`, the merge of `009847685` into `0bf324d` (GitHub `pull/42/merge`), on
x86_64 `ubuntu-24.04`.

| Run | Workflow | Result read from log |
|---|---|---|
| 48317608579 | server-ci (test + compose) | 266 passed, 2 skipped. Route coverage check ran; compose smoke `capabilities` ok |
| 48317608185 | qa-phase04-agent-backend-validation | provenance 7/7 `OK` against `cf2881f`, "xfail markers removed: 4"; **45 passed**; no XFAIL, XPASS or SKIPPED |
| 48317608319 | qa-phase03-backend-validation | **50 passed** |
| 48317608143 / 48317594886 | contracts-v1 (PR / push) | success; every contracts check PASS (schemas 625, openapi 727, compat 1008, …) |

All five runs show `conclusion: success`, `run_attempt: 1` and `head_sha 009847685…`.

## D3. Validation copy (RK-5) and the gc fixture

* **Provenance:** `provenance.py` passes (rc 0, 7/7 hashes) on `git archive 0098476 server/qa_validation_phase04`.
  QA also re-ran it independently. A diff against `cf2881f:qa/phase04/agent-backend/tests` shows only the documented
  changes:
  * the `conftest.py` path depth (`parents[4]` → `parents[3]`)
  * the autouse `_release_leaked_connections` (`gc.collect()`) fixture
  * four strict-xfail decorators replaced by comments (F1, F2, F4 parametrised ×2, F3), covering five instances
  
  No test body or assertion changed.
* **The fixture fixes test hygiene and does not hide a backend defect (established independently):**
  * The unmodified `cf2881f` suite was run against `009847685` with real services and no fixture. It hung on the
    TRUNCATE after QA-K4-b, reproducing the hang of the earlier CI run 48312476732.
  * `pg_stat_activity` at the hang showed one owner-role session (`blueberry_owner`), idle in transaction on
    `SELECT context_refs FROM agent_runs WHERE id=$1`, blocking the owner TRUNCATE. Every application-role
    (`blueberry_app`) session was idle. That SELECT is QA-K4-b's own fixture read (`owner_engine.connect().execute(…)`,
    never closed), so the leak was in the QA harness.
  * **Fix in the QA-owned source (preferred over gc):** QA-K4-b now reads through `with owner_engine.connect() as cn:`,
    with the assertion unchanged. With that change, and no gc fixture, the full QA suite runs in 22.5 s with no hang.
* **The five strict-xfail instances now pass on `009847685`:**
  * **Unmodified `cf2881f` suite:** exactly five `XPASS(strict)`: F1, F2, F4 queued, F4 running and F3.
  * **QA suite with the markers removed (`f3a9842`):** all five pass as ordinary assertions.
    * QA-K2-f: queued and running both end with the job `cancelled`.
    * QA-K4-b: only `HISTORY_MESSAGE` items are dropped.

## D4. Remediation review

| RK | Finding | Review | Independent evidence on `009847685` | Status |
|---|---|---|---|---|
| RK-1 | QA-K-F1 | See note RK-1 below | QA-K2-b passes; author RK-1 ×3; **QA02-RK1-a** | **Closed** |
| RK-2 | QA-K-F2 | See note RK-2 below | QA-K2-c passes; **QA02-RK2-a**, **QA02-RK2-b** | **Closed** |
| RK-3 | QA-K-F4 | See note RK-3 below | QA-K2-f[queued, running] pass; author RK-3 ×3; **QA02-RK3-a**, **-b[attempts left / exhausted]**, **-c** | **Closed** (O11 below) |
| RK-4 | QA-K-F3 | See note RK-4 below | QA-K4-b passes; QA-K4-a/c (approved-only, isolation, untrusted wrapping) pass; **QA02-RK4-a** | **Closed** (O10 below) |
| RK-5 | combined evidence | exact-SHA CI ran (D2); provenance verified (D3); this QA workflow re-pointed to `009847685` with 0 expected findings | QA workflow run on QA head `a2f8787` (D5) | **Closed** |

**RK-1.** `attempt_no = max(attempt_no)+1` under the run row lock taken by `_fence`. The budget is
`provider_attempts_per_run` and spans dispatches. On takeover, `started` attempts become `interrupted` with
`cost_state=unknown` and their reservation `held_unknown`. Usage is never zeroed. Fencing and admission happen before
every attempt, and the kill switch is re-checked per candidate.

**RK-2.** No new code. K02 `on_exhausted` → `finalize_exhausted` locks the run, rotates the fence and keeps partial
output. A `cancel_requested` run ends `cancelled`; a `started` tool ends `unknown`; otherwise the run ends `failed`.
After visible output, a takeover never re-runs the provider; it fails the run and keeps the partial output.

**RK-3.** The hook is additive. The lock order is job → run in both entry points. A queued run is closed at once. A
worker-held run gets `cancel_requested`. A cancelled job with an active run is finished with partial output and a fence
rotation. `handle()` no longer swallows `Cancelled` and heartbeats at the end.

**RK-4.** Parts are admitted strictly by priority: 0 mandatory, then 1 brand profile or content, 2 facts, 3 history
(newest first, contiguous), 4 summary, 5 attachments. Admitted sections are costed as sent. If the mandatory part alone
is over budget, the build fails with `context_too_large`. `context_refs` records only the history that was kept.

**Focused delta cases** (`tests/test_qa_k03_delta.py`, 8 cases; added only where the remediation adds regression risk).
They passed locally 3 times in a row:

* **QA02-RK1-a:** the attempt is left `started` and its reservation `reserved` (accounting never ran), then the
  operator kill switch is thrown before the takeover. Result:
  * the provider is not called again
  * attempt 1 becomes `interrupted` / `unknown`, with a NULL cost and the reservation `held_unknown`, amount > 0
  * no attempt 2 is created
  * the run is `failed` with `capability_unavailable`
* **QA02-RK2-a:** dispatch 1 dies after visible output, and every later dispatch dies in its claim, until the job's
  attempts are exhausted. Result:
  * run `failed` and job `failed`
  * the partial output is kept byte-for-byte
  * the provider is not re-executed
  * the zombie dispatch's `_flush` raises `Fenced` and publishes nothing
  * the branch accepts a new message (`agent_runs_one_generating` released)
* **QA02-RK2-b** (records the recovery policy): after visible output, the next dispatch fails the run
  (`service_unavailable`, "partial output preserved") without re-running the provider. The job is `succeeded` because
  the handler finished the run; the run is the source of truth.
* **QA02-RK3-a:** the run is `running` with visible output, and its job is `queued` again with no lease. A Job Center
  cancel returns `cancelled` immediately, and the run is `cancelled` with partial output. Exactly one `run.cancelled`
  event is emitted, with no completed or failed event. The zombie dispatch is fenced and the branch is free.
* **QA02-RK3-b[attempts left / exhausted]:** the worker dies and its lease expires; the Job Center cancel gives
  `cancel_requested` for both the job and the run. Then the takeover claim (attempts left) or the exhaustion reaper
  finishes both as `cancelled`. The partial output is kept, the provider is not restarted, the zombie is fenced and the
  branch is free.
* **QA02-RK3-c:** a cancel that lands after the run completed but before the job's success commit leaves the run
  `completed` with the full answer and the job `cancelled`. See O11.
* **QA02-RK4-a:** the budget is 900, with 5 long history turns, 1 approved fact and 3 attachments, all flagged as
  injection attempts. Result:
  * the fact and brand profile are kept
  * 3 history turns and 2 attachment texts are dropped
  * the transmitted context measures 956 estimated tokens (+56, 6.2%)
  * the overshoot is entirely framing the admission loop does not cost (see O10); every admitted section is inside the
    budget

## D5. Delta observations (non-blocking, added to O1…O9)

* **QA-K-O10 (Low): the context budget is not strictly hard.** The admission loop costs each admitted section. It does
  not cost the framing added afterwards:
  * the `### POLICY (…)` heading
  * the injection `WARNING` line, which grows by about 13 tokens for each flagged attachment, including attachments
    whose text was dropped
  * the `### ATTACHMENTS` heading
  * per-message rounding
  
  Measured overshoot: +56 on 900. The author's own RK-4 test tolerates +16. The model's real context window is far
  larger and the estimator is a heuristic, so priority order (F3) is unaffected. Recommendation: cost this framing in
  `mandatory`, or reserve a fixed margin, before relying on `context_budget_tokens` as a hard cap.
* **QA-K-O11 (Low): job and run can disagree in one narrow window.** A Job Center cancel that lands between run
  completion and the job's success commit records the job `cancelled` while the run is `completed`. This comes from the
  new end-of-handler `ctx.heartbeat()`. No output is lost or altered, and the run (the API truth) is correct. Only the
  Job Center label differs. Recommendation: skip the final heartbeat when the run is already terminal, or map it to
  `succeeded`.
* **No regression found** in fencing, admission, kill switch, quota (concurrency, unknown usage held), isolation,
  approved-only memory, approvals, artifacts or privacy. All 45 original cases pass on `009847685`.

## D6. Evidence summary (PH04-K-QA02)

All local runs used aarch64 with PG 17.12, Redis 8.0.2, SeaweedFS 4.57 over TLS and MockProvider only. Local results
are non-authoritative; CI on x86_64 is the authority.

| Run | Tree | Result |
|---|---|---|
| Local | QA suite at `cf2881f` (unmodified) on `009847685` | 5 XPASS(strict), exactly F1, F2, F4×2 and F3; hang at the TRUNCATE after K4-b, caused by the harness-leaked owner session |
| Local | QA suite at `a2f8787` on `009847685` | **53 passed** (45 original + 8 delta); 0 XFAIL, XPASS or SKIPPED; 22.5 s |
| **CI 48322554848 (x86_64)** | qa-phase04-agent-backend on QA head `a2f8787`, exact tree `009847685` | **53 passed**, 0 XFAIL/XPASS/SKIPPED; author 266 passed, 2 skipped; Phase 03 copy 50; single head `ag05` |

Not run or not claimed: live OpenRouter or any live provider, Persian or model-quality evaluation (G10), discovery
(G01), Windows or native UI, deployment.

## D7. Final delta verdict

See HANDOFF.md, FINAL-DELTA-VERDICT.
