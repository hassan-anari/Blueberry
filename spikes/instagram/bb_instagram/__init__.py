"""Blueberry Phase 01B — isolated Instagram official-API feasibility prototype.

This package is a SPIKE, not production code. It exists to prove integration
contracts, state machines and failure handling against a deterministic mock of
the official Instagram Platform API. It never collects Instagram passwords,
never calls private APIs and never scrapes.

Ordinary tests use only ``bb_instagram.mock_provider``. Live calls happen only
through ``live/live_check.py`` when explicitly gated by environment variables.
"""

__all__ = ["API_VERSION_PIN"]

# Pinned Graph API version for the Instagram API with Instagram Login.
# See docs/phase01/agent-b/FEASIBILITY_REPORT.md section "Version pin".
API_VERSION_PIN = "v25.0"  # available until 2028-07-29 per Graph API changelog (retrieved 2026-12-04)
