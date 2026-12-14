"""PH03-E02 independent acceptance harness.

Reuses the author's real-service harness (server/tests/conftest.py: fresh PostgreSQL database migrated by Alembic as the
BYPASSRLS owner role, the NOBYPASSRLS application role under FORCE RLS, Redis, the S3-compatible store over TLS and a
real uvicorn server) but in a SEPARATE database (default `blueberry_qa`), so the independent suite never shares state
with the author's suite. Nothing in the reviewed implementation is modified; the independent tests only call the public
HTTP API, the server's own worker entry points, and (for fixture setup the Phase 03 API does not expose, such as team
memberships, clock shifts or synthetic events) the database owner role."""
from __future__ import annotations

import importlib.util
import os
import pathlib
import sys

REPO = pathlib.Path(__file__).resolve().parents[3]   # validation copy: server/qa_validation/tests (original: parents[4])
SERVER = REPO / "server"
os.environ.setdefault("BB_TEST_DB", "blueberry_qa")
for p in (str(SERVER), str(SERVER / "tests")):
    if p not in sys.path:
        sys.path.insert(0, p)

_spec = importlib.util.spec_from_file_location("bb_author_conftest", SERVER / "tests" / "conftest.py")
_author = importlib.util.module_from_spec(_spec)
sys.modules["bb_author_conftest"] = _author
_spec.loader.exec_module(_author)

# re-export the author's fixtures (pytest collects fixtures from this module's namespace)
database = _author.database
owner_engine = _author.owner_engine
s3 = _author.s3
clean = _author.clean
base_url = _author.base_url
http = _author.http
api = _author.api
TABLES = _author.TABLES


def pytest_configure(config):
    config.addinivalue_line("markers", "nodb: test manages its own database (skips the shared TRUNCATE fixture)")
