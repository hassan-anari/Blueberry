import os
import sqlite3
import sys

import pytest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from bb_instagram.client import InstagramClient  # noqa: E402
from bb_instagram.clock import FakeClock  # noqa: E402
from bb_instagram.mock_provider import MockGraph  # noqa: E402

FIXTURES = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "fixtures")


@pytest.fixture(autouse=True)
def _no_live_env(monkeypatch):
    # Ordinary tests must never see live credentials.
    for k in list(os.environ):
        if k.startswith("BB_IG_") or k in ("BB_TOKEN_ENCRYPTION_KEY",):
            monkeypatch.delenv(k, raising=False)


@pytest.fixture
def clock():
    return FakeClock()


@pytest.fixture
def graph(clock):
    return MockGraph(clock=clock)


@pytest.fixture
def client(graph):
    return InstagramClient(graph, "TEST_TOKEN")


@pytest.fixture
def db():
    c = sqlite3.connect(":memory:")
    yield c
    c.close()
