# spikes/intelligence — Phase 01C feasibility spike (NOT production)

Agent C prototype for Blueberry's AI agent, Director planning, adaptive strategy, Discovery fallback contracts and cost model. Mock domain services only; no network in tests; live adapters disabled unless `BLUEBERRY_LIVE_EVAL=1` (never set in CI).

```bash
cd spikes/intelligence
python -m pip install -r requirements.lock
python -m pytest -q                 # 55 deterministic tests
python evals/persian_eval.py        # validates Persian checkers (not model quality)
python scripts/measure_context.py   # measured fixture prompt sizes (heuristic tokens)
python scripts/demo_outputs.py      # director + analytics demo evidence
python scripts/cost_model.py        # 100/1k/10k x low/medium/high cost table
```

| Path | Content |
|---|---|
| `blueberry_intel/` | models (contracts), store (memory/approvals/audit/isolation), context, providers (adapter, mock, router, OpenAI-compatible live adapter), tools, orchestrator, director, analytics, discovery, persian |
| `fixtures/` | synthetic brands (CC0), mock model outputs (human-authored), synthetic insights (seeded), Persian eval cases, 3 CC0 location images + ground truth |
| `evals/` | Persian evaluation harness (checker mode in CI; live mode NOT RUN) |
| `evidence/` | committed deterministic evidence; CI fails if regeneration drifts |
| `tests/` | contract, safety, isolation, director, analytics, discovery, cost tests |

Reports: `docs/phase01/agent-c/`.
