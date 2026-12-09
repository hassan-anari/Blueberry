# PH04-K01 — Agent backend: handoff

| | |
|---|---|
| Task | PH04-K01 Phase 04 Agent backend implementation |
| Branch / PR | `phase04/agent-backend`, Draft PR #42 → `phase03/backend` (https://github.com/hassan-anari/Blueberry/pull/42) |
| Development baseline | `5b9668c46cdb13935c9c813c7f00756b69c5d97f` (Phase 03 backend candidate, PR #32) |
| Final executable revision | `e50d14776ade47e8a77a4b08c020c38267543d40` (later commits, if any, are docs-only `[skip ci]`) |
| Contract | `contracts/v1` unchanged (accepted 1.0.0 + P-1/P-2; server-ci delta guard OK) |
| Feasibility reuse | PR #3 @ `520adf1ca572467162771cf1572ddae4f2112378` — interfaces/ideas ported, branch not merged |
| Authorisation | PR #40 (PH03-E02) verdict 2: Phase 04 development GO; integration blocked until R1–R5 independently close |
| Status | **READY-FOR-INDEPENDENT-REVIEW** (backend only; Phase 04 is NOT complete — see TRACEABILITY.md) |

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
1. Independent Phase 04 backend QA of PR #42 at the final executable revision.
2. After R1–R5 are independently closed: apply MIGRATIONS.md alignment, rebase/merge onto `phase03/backend`, run
   server-ci on the merged tree.
3. Owner decisions: CP-K1…CP-K8; attachment parser decisions; G10 live smoke (`agent_eval.py --mode smoke` with an
   owner-held dev key, synthetic data only) and Persian evaluation; production provider.
4. Native chat UI workstream consumes the obligations in INTEGRATION.md.
