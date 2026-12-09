"""F5 acceptance sweeps over the whole contract surface (real HTTP against the live app).

* Every future-phase operation answers 503 capability_unavailable as a contract Problem once authenticated (and 401
  before), never a fabricated success or a framework 404/405. Phase 04 left none: the 22 former placeholders are
  implemented and swept by test_every_phase04_operation_is_implemented.
* Every implemented operation is routed: an unauthenticated call is answered by the API itself (contract Problem,
  401 for protected operations), never a missing route or a 5xx."""
import re

import pytest

from blueberry_server.contract import writer
from blueberry_server.routes.future import FUTURE_OPERATIONS, PHASE04_OPERATIONS
from helpers import assert_problem, new_id

PUBLIC = {"getCapabilities", "register", "verifyEmail", "login", "refresh", "startRecovery", "completeRecovery"}


def _fill(path):
    return re.sub(r"\{([a-z_]+)\}", lambda m: "content_item" if m.group(1) == "kind" else ("1" if m.group(1) == "rev" else new_id()), path)


@pytest.mark.parametrize("method,path,op", FUTURE_OPERATIONS, ids=[o for _, _, o in FUTURE_OPERATIONS])
def test_every_future_operation_is_explicitly_unavailable(api, http, method, path, op):
    u = api.user()
    url = _fill(path)
    kw = {"json": {}} if method in ("POST", "PUT", "PATCH") else {}
    body = assert_problem(http.request(method, url, headers=u.hk(), **kw), "capability_unavailable", 503)
    assert body["retryable"] is False
    assert http.request(method, url, **kw).status_code == 401


def test_no_operation_is_left_as_future_placeholder():
    assert FUTURE_OPERATIONS == [] and len(PHASE04_OPERATIONS) == 26   # 22 + PH04-AB-M1 1.1.0 candidate (revert, local actions x3)


@pytest.mark.parametrize("method,path,op", PHASE04_OPERATIONS, ids=[o for _, _, o in PHASE04_OPERATIONS])
def test_every_phase04_operation_is_implemented(api, http, method, path, op):
    """The 22 former placeholders now reach real behaviour: 401 unauthenticated, and once authenticated a contract
    Problem from validation or scope (random ids are absent -> 404, never 503 and never a fabricated success)."""
    u = api.user()
    url = _fill(path)
    kw = {"json": {}} if method in ("POST", "PUT", "PATCH") else {}
    assert http.request(method, url, **kw).status_code == 401
    hdr = {**u.hk(), "If-Match": '"rev-1"'}
    r = http.request(method, url, headers=hdr, **kw)
    if op == "getAgentCapabilities":
        assert r.status_code == 200
        return
    assert r.status_code in (400, 404, 422), (op, r.status_code, r.text)
    assert r.headers["content-type"].startswith("application/problem+json")


IMPLEMENTED = [(p, m, o["operationId"]) for p, m, o in writer().operations()
               if (m.upper(), p) not in {(fm, fp) for fm, fp, _ in FUTURE_OPERATIONS}]


@pytest.mark.parametrize("path,method,op", IMPLEMENTED, ids=[o for _, _, o in IMPLEMENTED])
def test_every_implemented_operation_is_routed(http, path, method, op):
    r = http.request(method.upper(), _fill(path), json={} if method in ("post", "put", "patch") else None)
    assert r.status_code < 500, (op, r.status_code, r.text)
    if op == "getCapabilities":
        assert r.status_code == 200
        return
    assert r.headers["content-type"].startswith("application/problem+json"), (op, r.status_code)
    if op not in PUBLIC:
        assert r.status_code == 401, (op, r.status_code, r.text)
