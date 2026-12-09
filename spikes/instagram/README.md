# spikes/instagram — Phase 01B isolated official-API prototype

**Spike, not production.** Official Instagram API with Instagram Login only (`graph.instagram.com`, pinned v25.0). No password collection, no private API, no scraping.

```
python -m pip install -r requirements-dev.txt
python tools/capability_matrix.py --check   # matrix docs in sync
python -m pytest                            # deterministic: no network, no secrets
python live/live_check.py                   # prints NOT RUN unless BB_IG_LIVE=1 (owner only)
```

| Path | What |
|---|---|
| `bb_instagram/config.py` | env-only secret boundary, redaction, env-var names |
| `bb_instagram/oauth.py` / `tokens.py` | Business Login for Instagram flow, signed state, refresh policy, encrypted token store |
| `bb_instagram/client.py` / `transport.py` / `errors.py` | API client abstraction, transport boundary, Graph error taxonomy |
| `bb_instagram/webhooks.py` | handshake, X-Hub-Signature-256, normalisation, dedupe inbox, FastAPI receiver |
| `bb_instagram/upload.py` | resumable upload, signed media URLs |
| `bb_instagram/publishing.py` | publishing state machine, scheduler worker, reconciliation, recurrence |
| `bb_instagram/automation.py` / `executor.py` | Persian normalisation, matching, eligibility, idempotent execution |
| `bb_instagram/insights.py` | metric availability + normalised observations |
| `bb_instagram/mock_provider.py` | deterministic Graph API fake with fault injection (NOT evidence of platform behaviour) |
| `fixtures/` | synthetic webhook payloads |
| `live/live_check.py` | gated live validation (read-only default; publish/DM need explicit flags + allowlisted test ids) |
| `tools/capability_matrix.py` | source of truth for INSTAGRAM_CAPABILITY_MATRIX.{md,json} |

SQLite stands in for PostgreSQL; production stack is decided in Phase 02.
