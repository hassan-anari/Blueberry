# PH04-K01 / PH04-K02 / PH04-K03 — Agent backend: handoff

| | |
|---|---|
| Task | PH04-K01 Phase 04 Agent backend implementation; **PH04-K02** baseline alignment with accepted Phase 03 backend |
| Branch / PR | `phase04/agent-backend`, Draft PR #42 → `phase03/backend` (https://github.com/hassan-anari/Blueberry/pull/42) |
| Development baseline | `5b9668c46cdb13935c9c813c7f00756b69c5d97f` (K01); **integrated** accepted Phase 03 backend `0bf324da4e08bc46f314657f756604db1c107cfb` (K02, merge `970e9f5`) |
| Final executable revision | K01: `e50d147`; **K02 integrated candidate: see §PH04-K02** (later commits docs-only `[skip ci]`) |
| Contract | `contracts/v1` unchanged (accepted 1.0.0 + P-1/P-2; server-ci delta guard OK) |
| Feasibility reuse | PR #3 @ `520adf1ca572467162771cf1572ddae4f2112378` — interfaces/ideas ported, branch not merged |
| Authorisation | PR #40 @ `7d4520e` FINAL-DELTA-VERDICT: `0bf324d` GO for integration; Phase 04 development GO |
| Status | **READY-FOR-DELTA-REVIEW** after PH04-K03 (RK-1…RK-5 of PH04-K-QA01; see §PH04-K03). Integrated backend only; Phase 04 is NOT complete — see TRACEABILITY.md |

## PH04-K03 — independent QA remediation RK-1…RK-5

Input: PR #45 REVIEW §6 @ `cf2881f` (reviewed `34e3f80`); start `dc3a24f` (executable `3c76809`). Details, per item:
REMEDIATION_K03.md. K02 work (`970e9f5`, `83ce4c9`) kept as is; RK-2 required no change.

**Corrected candidate (executable):** the commit that adds this section (a commit cannot contain its own SHA; the SHA and
CI run IDs are recorded in the PR #42 description and the evidence commit that follows it).

| Change | Files |
|---|---|
| RK-1 durable attempt numbers, per-run attempt budget, interrupted attempts held as unknown usage | `agent/orchestrator.py` |
| RK-3 Job Center cancel → run cancel (optional `on_cancel` job hook; handler stops swallowing the cancel) | `jobs.py` (additive hook only), `agent/orchestrator.py` |
| RK-4 priority-ordered context fitting | `agent/context.py` |
| Author regressions | `tests/test_k03_remediation.py` (7) |
| RK-5 validation copy + provenance + workflow | `server/qa_validation_phase04/`, `.github/workflows/qa-phase04-agent-backend-validation.yml` |

### Local evidence on the candidate tree (aarch64, PostgreSQL 17, Redis, SeaweedFS 4.57 S3 over TLS, mock providers)
| Check | Result |
|---|---|
| `server/tests` | **266 passed, 2 skipped** (259 + 7 K03; same two pre-existing skips) |
| `server/qa_validation_phase04/tests` (`xfail_strict=true`) | **45 passed**, 0 xfail / xpass / skipped (QA reference on `34e3f80`: 40 + 5 xfail) |
| `server/qa_validation/tests` (Phase 03) | **50 passed** |
| `qa_validation_phase04/provenance.py` | 7/7 files reverse to the `cf2881f` source SHA-256; 4 markers (5 instances) removed |
| Stability | the 4 crash/cancel cases ×5 consecutive runs: all pass |
| Migration chain | single head `ag05`; populated 0005/0006 → ag05 (`test_k02_migration_chain`) in the suite above |

### Corrected candidate and CI (exact SHA, head verified via API; all success)
**Candidate: `009847685aaf7fbdeceaa71fce916d7d0062a7cc`.** Server code identical to `57e9210`; `009847685` only adds the
validation-copy hygiene fixture (README "Changes"). Commits: `3d8e025` (RK-1/3/4 + copy, WIP), `bee3e01` (regressions),
`57e9210` (docs + workflow), `0098476` (copy hygiene). No force-push; base `phase03/backend` @ `0bf324d` unchanged.

| Workflow | Run | Result |
|---|---|---|
| server-ci | 48317608579 (pull_request) | test **266 passed, 2 skipped** (x86_64, PostgreSQL 17.12 / Redis 7.4 / SeaweedFS 4.57 TLS); contract delta guard OK (no contract change); route matrix **60 ops = 38 P03 + 20 P04 + 2 P04 partial, 0 future, 0 problems**; populated-migration chain tests included; compose build + smoke **success** |
| qa-phase04-agent-backend-validation | 48317608185 | **45 passed**, 0 xfail/xpass/skipped; provenance check OK |
| qa-phase03-backend-validation | 48317608319 | **50 passed** |
| contracts-v1 | 48317608143 (pull_request), 48317594886 (push) | success |

Earlier run of the same server code (`57e9210`): server-ci 48312476574 (266/2, compose OK), qa-phase03 48312476717 (50),
contracts-v1 48312476572 — success; qa-phase04 validation 48312476732 **hung at test 32 and was cancelled** (the leaked
QA test connection described in `server/qa_validation_phase04/README.md`; fixed in `0098476`, not a server change).

The original QA workflow on PR #45 pins `e50d147`/`34e3f80` and was not modified or re-pointed (QA branch preserved).
Running the unmodified source suite against this candidate would report the five cases as strict XPASS (= failure by
design); the validation copy is the documented substitute.

### Remaining gates and obligations (unchanged by K03)
G01 Discovery OPEN; G10 provider eligibility OPEN (no live call, smoke refused, Persian live eval NOT RUN); G02–G05
Phase 07; BB-AGT-010 Phase 08; CP-K1…CP-K8 not applied; attachment parser / malware / EXIF decisions open; QA-K-O1…O9
open (REMEDIATION_K03.md), including operator reconciliation of `unknown` runs and `held_unknown` reservations (CP-K7),
artifact orphan-byte retention, explicit production provider profile. Native UI, Windows, visual evidence: NOT RUN.

**Stop state: READY-FOR-DELTA-REVIEW. Do not merge. Phase 04 is not complete.**

## PH04-K02 — baseline alignment with the accepted Phase 03 backend

**Integrated candidate (executable):** the commit that adds this section (SHA and CI run IDs in the PR #42 description and the evidence follow-up below; a commit cannot contain its own SHA) on `phase04/agent-backend` (PR #42).

| Step | Commit | What |
|---|---|---|
| start | `3e1e564` | K01 head (last executable `e50d147`) |
| merge | `970e9f5` | `git merge --no-ff 0bf324d` (parents `3e1e564`, `0bf324d`); no rebase, no force-push, `phase03/backend` untouched. Auto-merged `jobs.py` (`_ensure_handlers`); one conflict, `test_f1_bootstrap.py` head assertion → `ag05`; `ag01.down_revision = "0006"` |
| evidence | `34e3f80` | `tests/test_k02_migration_chain.py` (populated 0005 / 0006 → ag05) |
| fix | `83ce4c9` | integration regression below + `tests/test_k02_integration.py` |
| candidate | (this commit) | this documentation; executable tree identical to `83ce4c9` |

### Integration regression found and fixed (one)
R3 (bounded takeovers) changed what happens when an `agent.run` job's **last allowed attempt** (`max_attempts = 3`)
loses its lease: the exhaustion reaper finalises the *job* (`failed`) and no dispatch ever reaches the orchestrator's
restart recovery again. The *run* stayed `running` forever (reproduced on `34e3f80`: 2 of the new tests fail with
`'running' == 'failed'`), keeping the branch's single generating-run slot occupied.
Fix (smallest compatible): `jobs.handler(kind, on_exhausted=fn)` — an optional per-kind hook the reaper calls in the
**same transaction** that finalises the job. No Phase 03 kind registers one, so R3 behaviour (job outcome `failed` /
`unknown` / `cancelled`, `job.updated` event, version+1) is unchanged for every kind, including `agent.run` (its job still
ends `failed`; `agent.run` is not in `UNCERTAIN_EFFECTS`). The Agent hook (`orchestrator.on_job_exhausted`) takes the run
fence (new `lease_token`, so a zombie dispatch can no longer write) and applies the documented restart-recovery outcome,
never continuing generation: started tool execution → run `unknown` (tool `unknown`, `worker_lost`); cancel requested →
`cancelled`; otherwise `failed` with partial output preserved. Tests: `test_k02_integration.py` (4).
No assertion was weakened; no other test changed except the planned head assertion.

### Evidence on the candidate
Local, aarch64, PostgreSQL 17.12 / Redis / SeaweedFS 4.57 S3 over TLS, executable tree of `83ce4c9` (= candidate):
| Check | Result |
|---|---|
| `server/tests` (Phase 03 + R1–R5 remediation + Agent K1–K6 + K02) | **259 passed, 2 skipped** (skips: `reset-no-loop` empty parameter set; persisted `stream.reset` has no Phase 03 trigger — both pre-existing) |
| `server/qa_validation/tests` (`xfail_strict=true`) | **50 passed**, 0 xfail/xpass |
| Phase 04 Agent tests (`test_k1`…`test_k6`, `test_k02_*`) | included above, all pass |
| Migration chain (`test_f1_bootstrap`, `test_k02_migration_chain[0005|0006]`) | fresh → `ag05`; populated 0005 → `ag05` and 0006 → `ag05` pass (MIGRATIONS.md) |
| Contract delta guard | baseline `001b5419ecad` + approved P-1/P-2 delta (10 files) — no contract change |
| `tools/contracts/validate.py` | 3892 assertions, 0 failed (native ABI step runs in CI) |
| Route coverage `coverage_matrix.py --check` | 60 ops = 38 P03 + 20 P04 implemented + 2 P04 partial, 0 future, 0 problems |
| Regression proof | `test_k02_integration.py` on `34e3f80` (pre-fix): 2 failed (`run.state == 'running'`); on the candidate: 4 passed |

Local note: the first runs on the network workspace filesystem were I/O-bound (39 % iowait) and three subprocess-worker
tests timed out waiting for a worker that was still importing; the same tree on local disk passes all of them. CI on
the exact candidate is the authority (PR description).

### CI on the exact candidate `3c7680929b49023392cbe66b60d0636b7ab5f105` (all success, head SHA verified via API)
| Workflow | Runs | Result |
|---|---|---|
| server-ci | 48264192748 (workflow_dispatch, branch head), 48264182482 (pull_request) | test **259 passed, 2 skipped** (x86_64, PostgreSQL 17 / Redis 7.4 / SeaweedFS 4.57 TLS); contract delta guard: baseline `001b5419ecad` + approved P-1/P-2 (10 files); route matrix 60 ops = 38 P03 + 20 P04 + 2 P04 partial, 0 future, 0 problems; compose build + smoke success |
| qa-phase03-backend-validation | 48264202681 (dispatch), 48264182458 (pull_request) | **50 passed**, `xfail_strict=true`, no xfail/xpass |
| contracts-v1 | 48264197761 (dispatch), 48264182476 (pull_request), 48264171140 (push) | 3919 assertions passed, 0 failed, 13 checks (incl. native ABI) |

PR #42 now gets `pull_request` runs again (the K01 textual conflict with `phase03/backend` is resolved by the merge).
Commits after the candidate are documentation-only and `[skip ci]`.

### Remaining obligations (unchanged unless stated)
* Independent Phase 04 backend acceptance of PR #42 at the candidate, incl. the `on_exhausted` hook in `jobs.py`
  (a Phase 03 file; additive, no Phase 03 kind uses it).
* A database migrated by the *pre-integration* branch (`0005 → ag05` without `0006`) is not an upgrade source
  (MIGRATIONS.md); dev/test data only.
* Phase 03 owner items carried over from PR #40: QA-O6 (CODEOWNERS / required checks), D-O2 sizing for the 30 s / 45 s
  limits (also bound Agent transactions), D-O5 reconciliation runbook for `unknown` jobs **and runs**, PostgreSQL ≥ 17.
* G10 provider gates, CP-K1…CP-K8, attachment parser decisions, desktop/native obligations (INTEGRATION.md) — open,
  not applied. No live provider call, credential, paid resource, deployment or merge in K02.

## Frozen inputs read
AGENTS.md; docs/freeze (README, FEATURE_INVENTORY BB-AGT-001..017); docs/backend-v1 (ARCHITECTURE,
IMPLEMENTATION_ROADMAP, DECISION_REGISTER, AGENT_SESSIONS_AND_MEMORY, AGENT_OUTPUT_CONTRACT, AGENT_CHAT_UX,
PROVIDER_OPERATIONS, OPENROUTER_EVALUATION, ACCEPTANCE_AND_HANDOFF); contracts/v1 SPEC, `agent`/`events`/`common`/
`domain` schemas, OpenAPI (22 Phase 04 operations), state machines, limits, roles, errors; Phase 03 F-BACKEND handoff,
P-1/P-2; `qa/phase03/backend/REVIEW.md` (PR #40); PR #3 prototype (models, providers, router, tools registry,
orchestrator, context, persian, evals).

## Milestones (all pushed and verified on GitHub)
| Milestone | Scope | Remote checkpoint |
|---|---|---|
| plan | handoff + Draft PR | `9cc9f67` |
| K1 | conversations, branches, messages, typed blocks, owner-only RLS (`ag01`) | `8df7320` |
| K2 | durable runs, fenced orchestrator, run SSE + replay, cancel/retry/regenerate, restart recovery (`ag02`) | `6b8e15d` |
| K3 | MockProvider, OpenRouter adapter, config modes, zero-spend admission, kill switch, quotas/usage (`ag03`) | `e509942` |
| K4 | context, brand memory, summaries, typed tools, digest-bound proposals + undo (`ag04`) | `df58a02` |
| K5 | artifacts + exporters, attachments, capability boundaries (`ag05`) | `59e193c` |
| K6 | ops CLI, eval harness, route coverage, security regressions, docs | `18b4808`, `e50d147` |

## Evidence
| Evidence | Result |
|---|---|
| server-ci (workflow_dispatch) on `18b4808`: https://github.com/hassan-anari/Blueberry/actions/runs/48249703342 | **success** — test: 234 passed, 2 skipped (real PostgreSQL 17, Redis 7.4, SeaweedFS 4.57 TLS, x86_64); route matrix 60 ops: 38 P03 + 20 P04 implemented + 2 P04 partial, 0 future, 0 problems; compose build + smoke |
| **server-ci on final `e50d147`**: https://github.com/hassan-anari/Blueberry/actions/runs/48250523332 | **success** — test: **235 passed, 2 skipped** (x86_64, real services); route matrix 60 ops: 38 P03 + 20 P04 + 2 P04 partial, 0 future, 0 problems; compose build + smoke success |
| contracts-v1 on `e50d147`: https://github.com/hassan-anari/Blueberry/actions/runs/48250527952 (dispatch), https://github.com/hassan-anari/Blueberry/actions/runs/48250513833 (push) | **success** both |
| Local (aarch64, same pinned services): `server/tests` | 235 passed, 2 skipped (incl. Agent K1–K6: 66 tests) |
| Local pre-integration probe with remediation `0bf324d` (MIGRATIONS.md) | 252 passed / 2 skipped + QA validation copy 50 passed — **probe only, not integration acceptance** |
| `scripts/agent_eval.py --mode checker / plumbing` | PASS (checker valid; mock stream contract) — not model quality |
| OpenRouter live smoke / Persian live evaluation | **NOT RUN** (no authenticated live provider call in this task; harness refuses without gates) |
| Windows/native | NOT RUN (backend task) |

Why workflow_dispatch: PR #42's base `phase03/backend` moved to the remediation (`0bf324d`); the PR has a textual
conflict in `server/tests/test_f1_bootstrap.py` (migration head), so GitHub does not create `pull_request` runs. CI was
run on the branch itself (baseline + Agent work), which is the revision under review. The conflict resolution is the
integration step in MIGRATIONS.md and is intentionally not done here.

## Exact commands
```
# services (local): PostgreSQL 17, Redis, SeaweedFS 4.57 S3 over TLS as in .github/workflows/server-ci.yml
python3 -m venv .venv && .venv/bin/pip install --require-hashes --only-binary=:all: -r server/requirements.lock
cd server
BB_TEST_PG_HOST=127.0.0.1 BB_TEST_PG_ADMIN_URL=postgresql+psycopg://postgres:postgres@127.0.0.1:5432/postgres \
BB_TEST_REQUIRE_S3=1 BLUEBERRY_S3_ENDPOINT=https://127.0.0.1:18333 BLUEBERRY_S3_PUBLIC_ORIGIN=https://127.0.0.1:18333 \
BLUEBERRY_S3_CA_BUNDLE=/tmp/weed/tls/cert.pem BLUEBERRY_REDIS_URL=redis://127.0.0.1:6379/0 \
  ../.venv/bin/python -m pytest -q -p no:cacheprovider
../.venv/bin/python scripts/coverage_matrix.py --check --out ../docs/development/phase04/agents/K-AGENT-BACKEND/ROUTE_COVERAGE.md
../.venv/bin/python scripts/agent_eval.py --mode checker      # and --mode plumbing; --mode smoke refuses without gates
python -m blueberry_server.cli agent-provider status|disable|enable <target> [reason]   # operator kill switch
```

## Deliverables (this directory)
* `IMPLEMENTATION.md` — modules, run lifecycle, fencing/recovery, provider operations, context/memory, attachments
  policy and open parser decisions, discovery/analytics boundaries.
* `ROUTE_COVERAGE.md` — generated matrix (22 former placeholders: 20 implemented, 2 partial; none unavailable).
* `TRACEABILITY.md` — frozen BB-AGT-001..015 matrix (backend / native UI / live eval / future phase).
* `MIGRATIONS.md` — `ag01`…`ag05` line and the exact final chain alignment with remediation `0006`.
* `CONTRACT_PROPOSALS.md` — CP-K1…CP-K8 additive proposals (not applied).
* `INTEGRATION.md` — integration obligations, desktop obligations, open gates.

## Boundaries kept
No contract, native UI, native storage, shared header or Phase 03 remediation change; no live provider call, provider
credential, paid resource, deployment or merge. No new dependency. All provider tests use the deterministic
MockProvider or a local fake HTTP endpoint with synthetic data.

## Remaining work / next action
1. Independent Phase 04 backend acceptance of PR #42 at the K02 integrated candidate.
2. ~~Apply MIGRATIONS.md alignment and merge the accepted Phase 03 backend~~ — done in PH04-K02.
3. Owner decisions: CP-K1…CP-K8; attachment parser decisions; G10 live smoke (`agent_eval.py --mode smoke` with an
   owner-held dev key, synthetic data only) and Persian evaluation; production provider.
4. Native chat UI workstream consumes the obligations in INTEGRATION.md.
