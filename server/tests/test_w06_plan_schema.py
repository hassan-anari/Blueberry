"""PH03-W06-I03 (S-W06-1, AC-1/AC-3/AC-4): the four PLAN-03 PlanData members (domain.v1 1.2.0, x-since 1.2.0) at the
one server writer. The writer schema accepts them (push and direct REST), keeps them verbatim, and refuses what the
schema bounds (unique publishing_days, <= 64 blocked ranges, blocked kind = the six-value enum for writers); the
structural rules the schema cannot express (domain.plan_structural_errors) refuse a reversed blocked range and one
longer than 366 days. /capabilities advertises blueberry.domain 1.2.0, which is what the native emission gate reads."""
import copy

from blueberry_server import domain
from blueberry_server.contract import reader, sha256_of, writer
from helpers import assert_schema, new_id, op_create, op_update

BASE = {"title": "Plan", "status": "draft", "horizon": {"start_date": "2026-12-12", "end_date": "2026-12-18",
        "time_zone": "Asia/Tehran"}, "cadence": {"posts_per_week": 3}, "items": []}
PLAN03 = dict(copy.deepcopy(BASE), horizon_kind="week", publishing_days=["mon", "wed", "sat"], item_format="reel",
              blocked_dates=[{"start_date": "2026-12-16", "end_date": "2026-12-17", "kind": "holiday", "note": "Yalda"}])


def _setup(api):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    return u, ws, b


def _push(api, u, ws, b, data, eid=None):
    return api.push(u, ws, b, [op_create("plan", eid or new_id(), data)]).json()["results"][0]


def _with(**kw):
    d = copy.deepcopy(PLAN03)
    d.update(kw)
    return d


def _codes(res):
    return [(e["pointer"], e["code"]) for e in res["problem"].get("errors", [])]


def test_capabilities_advertise_domain_1_2(http):
    cap = assert_schema("getCapabilities", http.get("/capabilities"), 200)
    assert cap["schemas"]["blueberry.domain"] == "1.2.0"


def test_plan03_members_accepted_and_kept_verbatim(api, http):
    u, ws, b = _setup(api)
    pid = new_id()
    r = _push(api, u, ws, b, PLAN03, pid)
    assert r["status"] == "accepted", r
    g = assert_schema("getEntity", http.get(f"/entities/plan/{pid}", headers=u.h))
    assert g["data"] == PLAN03 and g["sha256"] == sha256_of(PLAN03)
    # an update on the exact base that changes only the PLAN-03 members
    d2 = _with(publishing_days=["tue"], blocked_dates=[])
    r2 = api.push(u, ws, b, [op_update("plan", pid, 1, sha256_of(PLAN03), d2)]).json()["results"][0]
    assert r2["status"] == "accepted" and r2["acked_rev"] == 2
    # a 1.1 plan (no PLAN-03 members) is still accepted unchanged
    assert _push(api, u, ws, b, BASE)["status"] == "accepted"


def test_plan03_members_through_direct_rest(api, http):
    u, ws, b = _setup(api)
    pid = new_id()
    body = {"workspace_id": ws, "brand_id": b, "data": PLAN03, "base_sha256": None, "sha256": sha256_of(PLAN03)}
    assert_schema("putEntity", http.put(f"/entities/plan/{pid}", json=body, headers={**u.hk(), "If-None-Match": "*"}), 201)
    bad = _with(blocked_dates=[{"start_date": "2026-12-17", "end_date": "2026-12-16", "kind": "day_off"}])
    body = {"workspace_id": ws, "brand_id": b, "data": bad, "base_sha256": None, "sha256": sha256_of(bad)}
    r = http.put(f"/entities/plan/{new_id()}", json=body, headers={**u.hk(), "If-None-Match": "*"})
    assert r.status_code == 422 and r.json()["code"] == "validation_failed"
    assert {"pointer": "/data/blocked_dates/0/end_date", "code": "blocked_range_reversed"} in r.json()["errors"]


def test_schema_bounds(api):
    u, ws, b = _setup(api)
    dup = _push(api, u, ws, b, _with(publishing_days=["mon", "mon"]))
    assert dup["status"] == "rejected" and dup["problem"]["code"] == "validation_failed"
    many = [{"start_date": "2026-12-01", "end_date": "2026-12-01", "kind": "other"}] * 65
    r = _push(api, u, ws, b, _with(blocked_dates=many))
    assert r["status"] == "rejected" and r["problem"]["code"] == "validation_failed"
    r = _push(api, u, ws, b, _with(blocked_dates=many[:64]))
    assert r["status"] == "accepted", r   # exactly 64 ranges
    for kind in ("festival_week", "x.y", "Bad Kind!"):   # writers emit only the six kinds (readers accept tokens)
        r = _push(api, u, ws, b, _with(blocked_dates=[{"start_date": "2026-12-01", "end_date": "2026-12-01", "kind": kind}]))
        assert r["status"] == "rejected" and r["problem"]["code"] == "validation_failed", kind
    for k in ("holiday", "day_off", "crew_unavailable", "equipment_unavailable", "travel", "other"):
        r = _push(api, u, ws, b, _with(blocked_dates=[{"start_date": "2026-12-01", "end_date": "2026-12-01", "kind": k}]))
        assert r["status"] == "accepted", (k, r)
    for bad in (_with(horizon_kind="fortnight"), _with(item_format="story"), _with(publishing_days=["monday"]),
                _with(blocked_dates=[{"start_date": "2026-12-01", "end_date": "2026-12-01", "kind": "other", "note": "n" * 201}]),
                _with(blocked_dates=[{"start_date": "2026-12-01", "kind": "other"}])):
        r = _push(api, u, ws, b, bad)
        assert r["status"] == "rejected" and r["problem"]["code"] == "validation_failed", bad


def test_structural_rules_blocked_ranges(api, owner_engine):
    u, ws, b = _setup(api)
    rev = _push(api, u, ws, b, _with(blocked_dates=[
        {"start_date": "2026-12-01", "end_date": "2026-12-01", "kind": "other"},
        {"start_date": "2026-12-17", "end_date": "2026-12-16", "kind": "day_off"}]))
    assert rev["status"] == "rejected" and ("/data/blocked_dates/1/end_date", "blocked_range_reversed") in _codes(rev)
    # 366 days inclusive is the bound (2028 is a leap year: 2028-01-01..2028-12-31 = 366 days)
    ok = _push(api, u, ws, b, _with(blocked_dates=[{"start_date": "2028-01-01", "end_date": "2028-12-31", "kind": "travel"}]))
    assert ok["status"] == "accepted", ok
    long_ = _push(api, u, ws, b, _with(blocked_dates=[{"start_date": "2026-01-01", "end_date": "2027-01-02", "kind": "travel"}]))
    assert long_["status"] == "rejected" and ("/data/blocked_dates/0/end_date", "blocked_range_too_long") in _codes(long_)
    # nothing of a refused op is stored
    with owner_engine.connect() as c:
        from sqlalchemy import text
        n = c.execute(text("SELECT count(*) FROM entity_heads WHERE kind='plan' AND workspace_id=:w"), {"w": ws}).scalar()
    assert n == 1


def test_structural_rule_unit():
    f = domain.plan_structural_errors
    assert f(PLAN03) == [] and f(BASE) == []
    assert f({"blocked_dates": [{"start_date": "2026-12-02", "end_date": "2026-12-01", "kind": "other"}]}, "/data") == \
        [{"pointer": "/data/blocked_dates/0/end_date", "code": "blocked_range_reversed"}]
    assert f({"blocked_dates": [{"start_date": "2026-01-01", "end_date": "2027-01-01", "kind": "other"}]}) == []   # 366 days
    assert f({"blocked_dates": [{"start_date": "2026-01-01", "end_date": "2027-01-02", "kind": "other"}]})[0]["code"] == "blocked_range_too_long"


def test_reader_profile_keeps_unknown_blocked_kind():
    """AC-3: the kind is an extensible enum (fallback other): readers accept any token of the reader token_pattern,
    including '.', and refuse a non-token; the writer accepts only the six."""
    ref = "domain.v1.json#/$defs/PlanData"
    for kind, rd, wr in (("festival.week", True, False), ("festival_week", True, False), ("holiday", True, True),
                         ("Bad Kind!", False, False), ("9x", False, False)):
        d = _with(blocked_dates=[{"start_date": "2026-12-01", "end_date": "2026-12-01", "kind": kind}])
        assert (not list(reader().ref_validator(ref).iter_errors(d))) == rd, kind
        assert (not list(writer().ref_validator(ref).iter_errors(d))) == wr, kind
