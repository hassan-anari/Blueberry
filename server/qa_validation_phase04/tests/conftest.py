"""PH04-K-QA01 independent acceptance harness (Agent backend).

Reuses the author's real-service harness (server/tests/conftest.py: a fresh PostgreSQL database migrated by Alembic as
the BYPASSRLS owner role, the NOBYPASSRLS application role under FORCE RLS, Redis, the S3-compatible store over TLS and
a real uvicorn server), but in a SEPARATE database (default `blueberry_qa4`), so this suite never shares state with the
author's suite. Nothing in the reviewed implementation is modified. The independent tests use the public HTTP API, the
server's own job entry points (jobs.run_once / the orchestrator Worker) and, only for fixture setup the API does not
expose (team memberships, clock shifts, worker crashes), the database owner role.

`SERVER` can point at another tree (QA_SERVER_DIR): the same suite runs on the candidate and on the aligned Phase 03/04
tree."""
from __future__ import annotations

import importlib.util
import os
import pathlib
import sys

REPO = pathlib.Path(__file__).resolve().parents[3]   # VALIDATION COPY: one directory shallower (was parents[4])
SERVER = pathlib.Path(os.environ.get("QA_SERVER_DIR", REPO / "server")).resolve()
os.environ.setdefault("BB_TEST_DB", "blueberry_qa4")
for p in (str(SERVER), str(SERVER / "tests")):
    if p not in sys.path:
        sys.path.insert(0, p)

_spec = importlib.util.spec_from_file_location("bb_author_conftest", SERVER / "tests" / "conftest.py")
_author = importlib.util.module_from_spec(_spec)
sys.modules["bb_author_conftest"] = _author
_spec.loader.exec_module(_author)

database = _author.database
owner_engine = _author.owner_engine
s3 = _author.s3
clean = _author.clean
base_url = _author.base_url
http = _author.http
api = _author.api

# True when the tree under test contains the accepted Phase 03 remediation (aligned Phase 03/04 candidate).
ALIGNED = (SERVER / "migrations" / "versions" / "0006_qa_remediation.py").exists()


def pytest_configure(config):
    config.addinivalue_line("markers", "worker: spawns a real worker process")
    config.addinivalue_line("markers", "nodb: manages its own database")


# VALIDATION COPY (hygiene, no assertion involved): test_qa_k4.py::test_k4_budget_drops_old_history_before_approved_facts
# reads context_refs through an unclosed `owner_engine.connect()`. While that case was a strict xfail the failing frame
# was discarded at once; now that it passes, the pooled owner connection can stay idle in transaction (holding a lock
# on agent_runs) until garbage collection, and the next test's TRUNCATE in `clean` waits on it. Collect after every
# test so the leaked connection is finalised (rolled back) before the next setup.
import gc as _gc

import pytest as _pytest


@_pytest.fixture(autouse=True)
def _release_leaked_connections():
    yield
    _gc.collect()
