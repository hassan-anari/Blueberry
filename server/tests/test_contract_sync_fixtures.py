"""Acceptance: every accepted contract sync fixture (contracts/v1/fixtures/sync/*.json) replayed against the real
server over HTTP with real accounts, sessions, PostgreSQL state and RLS.

Mapping from the reference model to the implementation:
  * fixture actors -> registered, verified accounts; each (actor, device_id) pair logs in once (device binding);
  * fixture tenants -> the owning actor's real personal tenant; other members are added as team memberships by the
    owner role (team roles are not exposed by the Phase 03 API);
  * fixture links -> PUT /workspaces/{id}/link by the tenant's owner;
  * cursor "cN" -> the server's signed cursor positioned after server_seq N; retention_floor F -> the workspace's
    purge floor (cursors before F are outside the retained change log -> 409 snapshot_required);
  * expire_idempotency / purge_payloads / purge_entity / begin -> the server's own retention primitives, or an
    in-progress idempotency record, applied in PostgreSQL."""
import datetime as dt
import json
import pathlib

import pytest
from sqlalchemy import text

from blueberry_server import db, domain
from blueberry_server.config import settings
from helpers import assert_schema

FIXTURES = sorted((settings().contract_dir / "fixtures" / "sync").glob("*.json"))


class Harness:
    def __init__(self, api, sc):
        self.api, self.sc = api, sc
        self.users = {}
        self.sessions = {}
        self.tenant_map = {}
        owners = {}
        for name, a in sc["actors"].items():
            for m in a["memberships"]:
                if m["role"] == "owner" and m["tenant_id"] not in owners:
                    owners[m["tenant_id"]] = name
        for name in sc["actors"]:
            self.users[name] = api.user()
        for ft, name in owners.items():
            self.tenant_map[ft] = self.users[name].tenant_id
        for name, a in sc["actors"].items():
            for m in a["memberships"]:
                if owners.get(m["tenant_id"]) == name:
                    continue
                real = self.tenant_map.get(m["tenant_id"])
                if real is None:
                    continue
                api.add_member(real, self.users[name], m["role"], m["brand_ids"])
        self.ws_owner = {}
        for ws, ft in sc["links"].items():
            owner = owners[ft]
            _, r = api.link(self.users[owner], ws=ws, tenant_id=self.tenant_map[ft])
            assert r.status_code == 201, r.text
            self.ws_owner[ws] = owner
            if sc.get("retention_floor"):
                with api.owner.begin() as c:
                    c.execute(text("UPDATE workspace_links SET purge_floor_seq=:f WHERE workspace_id=:w"),
                              {"f": sc["retention_floor"], "w": ws})

    def as_(self, actor: str, device: str | None = None):
        u = self.users[actor]
        if device is None:
            return u
        key = (actor, device)
        if key not in self.sessions:
            self.sessions[key] = self.api.session(u, device)
        return self.sessions[key]


def _cmp(got, want, tag):
    for k, v in want.items():
        if k == "problem_code":
            assert (got.get("problem") or {}).get("code") == v, f"{tag}: problem {got.get('problem')} != {v}"
        elif k == "merge_possible":
            assert (got.get("merge") or {}).get("possible") == v, f"{tag}: merge {got.get('merge')}"
        elif isinstance(v, dict) and isinstance(got.get(k), dict):
            for kk, vv in v.items():
                assert got[k].get(kk) == vv, f"{tag}: {k}.{kk}={got[k].get(kk)!r} expected {vv!r}"
        else:
            assert got.get(k) == v, f"{tag}: {k}={got.get(k)!r} expected {v!r}"


@pytest.mark.parametrize("path", FIXTURES, ids=[p.stem for p in FIXTURES])
def test_sync_fixture(api, http, owner_engine, path: pathlib.Path):
    sc = json.loads(path.read_text(encoding="utf-8"))
    h = Harness(api, sc)
    for i, step in enumerate(sc["steps"]):
        tag = f"{path.name} step {i} ({step['do']})"
        do = step["do"]
        if do == "push":
            req = step["request"]
            u = h.as_(step["actor"], req["device_id"])
            r = http.post("/sync/push", json=req, headers=u.hk())
            assert r.status_code == 200, f"{tag}: {r.status_code} {r.text}"
            out = assert_schema("syncPush", r, 200)
            assert len(out["results"]) == len(req["ops"]), tag
            for want, got, op in zip(step["expect"], out["results"], req["ops"]):
                _cmp(got, want, f"{tag} op {op['seq']}")
                if got["status"] == "accepted":
                    assert got["acked_rev"] == op["entity_rev"] and got["acked_sha256"] == op["sha256"], f"{tag}: ACK not exact"
        elif do == "changes":
            u = h.as_(step["actor"])
            params = {"workspace_id": step["workspace_id"]}
            if step.get("brand_id"):
                params["brand_id"] = step["brand_id"]
            if step.get("cursor"):
                params["cursor"] = domain.sync_cursor_for(step["workspace_id"], step.get("brand_id"), int(step["cursor"][1:]))
            r = http.get("/sync/changes", params=params, headers=u.h)
            assert r.status_code == step["expect"]["status"], f"{tag}: {r.status_code} {r.text}"
            if r.status_code == 200:
                body = assert_schema("syncChanges", r, 200)
                got = [[e["kind"], e["id"], e["rev"], e["deleted_at"] is not None] for e in body["changes"]]
                assert got == step["expect"]["changes"], f"{tag}: {got}"
            else:
                assert r.json()["code"] == step["expect"]["code"], tag
        elif do == "reconcile":
            rq = step["request"]
            u = h.as_(step["actor"], rq["device_id"])
            r = http.post("/sync/reconcile", json=rq, headers=u.h)
            assert r.status_code == 200, f"{tag}: {r.text}"
            out = assert_schema("syncReconcile", r, 200)
            states = [x["state"] for x in out["results"]]
            assert states == step["expect"], f"{tag}: {states}"
            for want, got in zip(step.get("expect_detail", []), out["results"]):
                _cmp(got, want, tag)
            for q, got in zip(rq["ops"], out["results"]):
                if got["state"] == "applied":
                    assert got["acked_rev"] == q["entity_rev"] and got["acked_sha256"] == q["sha256"], tag
        elif do == "link":
            u = h.as_(step["actor"])
            real_tenant = h.tenant_map.get(step["tenant_id"], step["tenant_id"])
            _, r = api.link(u, ws=step["workspace_id"], tenant_id=real_tenant)
            assert [r.status_code, r.json().get("code")] == step["expect"], f"{tag}: {r.text}"
        elif do == "expire_idempotency":
            u = h.users[step["actor"]]
            with owner_engine.begin() as c:
                q = "DELETE FROM idempotency_records WHERE account_id=:a AND scope=:s"
                params = {"a": u.account_id, "s": f"sync:{step['device_id']}"}
                if step.get("keys"):
                    q += " AND key = ANY(:k)"
                    params["k"] = step["keys"]
                c.execute(text(q), params)
        elif do in ("purge_payloads", "purge_entity"):
            owner = h.users[next(iter(h.ws_owner.values()))]
            with db.scoped(owner.account_id) as conn:
                getattr(domain, do)(conn, step["entity"], step["entity_id"])
        elif do == "begin":
            u = h.users[step["actor"]]
            with owner_engine.begin() as c:
                c.execute(text("""INSERT INTO idempotency_records (account_id, scope, key, fingerprint, state, lease_until,
                                      created_at, expires_at) VALUES (:a, :s, :k, 'x', 'in_progress', :l, now(), :e)"""),
                          {"a": u.account_id, "s": f"sync:{step['device_id']}", "k": step["key"],
                           "l": dt.datetime.now(dt.timezone.utc) + dt.timedelta(minutes=5),
                           "e": dt.datetime.now(dt.timezone.utc) + dt.timedelta(days=30)})
        else:
            raise AssertionError(f"unknown fixture step {do}")
