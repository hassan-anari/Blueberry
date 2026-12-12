"""Test helpers: real registration/login through the API, contract response validation, op builders."""
from __future__ import annotations

import dataclasses
import uuid

from sqlalchemy import text

from blueberry_server.contract import sha256_of, writer
from blueberry_server.identity import create_invite

def _now() -> str:
    import datetime as dt
    return (dt.datetime.now(dt.timezone.utc) - dt.timedelta(minutes=1)).strftime("%Y-%m-%dT%H:%M:%SZ")


NOW = _now()


def new_id() -> str:
    return str(uuid.uuid4())


def assert_schema(op_id: str, resp, status: int | None = None):
    status = status or resp.status_code
    v = writer().response_validator(op_id, status)
    errs = list(v.iter_errors(resp.json()))
    assert not errs, f"{op_id} {status} response violates contract: {[e.message for e in errs[:3]]}"
    return resp.json()


def assert_problem(resp, code: str, status: int | None = None):
    assert resp.headers["content-type"].startswith("application/problem+json"), resp.text
    body = resp.json()
    errs = list(writer().ref_validator("common.v1.json#/$defs/Problem").iter_errors(body))
    assert not errs, [e.message for e in errs]
    assert body["code"] == code, (body, code)
    if status:
        assert resp.status_code == status
    return body


@dataclasses.dataclass
class User:
    email: str
    password: str
    account_id: str
    tenant_id: str
    device_id: str
    session_id: str
    access: str
    refresh: str

    @property
    def h(self) -> dict:
        return {"Authorization": f"Bearer {self.access}"}

    def hk(self, key: str | None = None) -> dict:
        return {**self.h, "Idempotency-Key": key or f"k-{uuid.uuid4().hex}"}


class Api:
    def __init__(self, http, owner_engine):
        self.http = http
        self.owner = owner_engine

    # ---- mail capture (deterministic test delivery)
    def mail_code(self, email: str, purpose: str) -> str:
        with self.owner.begin() as c:
            row = c.execute(text("SELECT code FROM dev_mail_capture WHERE to_email=:e AND purpose=:p ORDER BY id DESC LIMIT 1"),
                            {"e": email.lower(), "p": purpose}).first()
        assert row, f"no captured {purpose} mail for {email}"
        return row[0]

    def register(self, email: str, password: str = "correct horse battery", display_name: str = "Tester",
                 verify: bool = True) -> str:
        code = create_invite(email)
        r = self.http.post("/auth/register", json={"invite_code": code, "email": email, "password": password,
                                                   "display_name": display_name, "locale": "fa"},
                           headers={"Idempotency-Key": f"reg-{uuid.uuid4().hex}"})
        assert r.status_code == 201, r.text
        assert_schema("register", r, 201)
        if verify:
            v = self.http.post("/auth/verify-email", json={"token": self.mail_code(email, "verify_email")})
            assert v.status_code == 204, v.text
        return r.json()["account_id"]

    def login(self, email: str, password: str = "correct horse battery", device_id: str | None = None) -> dict:
        r = self.http.post("/auth/login", json={"email": email, "password": password,
                                                "device": {"device_id": device_id or new_id(), "name": "Test PC",
                                                           "platform": "windows", "os_version": "10.0.26100",
                                                           "app_version": "0.3.0"}})
        assert r.status_code == 200, r.text
        return assert_schema("login", r, 200)

    def user(self, email: str | None = None, device_id: str | None = None) -> User:
        email = email or f"u{uuid.uuid4().hex[:10]}@example.test"
        aid = self.register(email)
        dev = device_id or new_id()
        pair = self.login(email, device_id=dev)
        me = self.http.get("/me", headers={"Authorization": f"Bearer {pair['access_token']}"}).json()
        return User(email, "correct horse battery", aid, me["tenants"][0]["id"], dev, pair["session_id"],
                    pair["access_token"], pair["refresh_token"])

    def session(self, user: User, device_id: str) -> User:
        pair = self.login(user.email, user.password, device_id)
        return dataclasses.replace(user, device_id=device_id, session_id=pair["session_id"], access=pair["access_token"],
                                   refresh=pair["refresh_token"])

    def add_member(self, tenant_id: str, user: User, role: str, brand_ids: list[str] | None = None) -> User:
        """Team roles are not exposed by the Phase 03 API (BB-ACC-004); tests add memberships as the owner role."""
        with self.owner.begin() as c:
            c.execute(text("""INSERT INTO memberships (tenant_id, account_id, role, brand_ids, created_at)
                              VALUES (:t, :a, :r, CAST(:b AS uuid[]), now())"""),
                      {"t": tenant_id, "a": user.account_id, "r": role, "b": brand_ids})
        return user

    # ---- domain helpers
    def link(self, user: User, ws: str | None = None, name: str = "Personal", tenant_id: str | None = None):
        ws = ws or new_id()
        data = {"name": name}
        r = self.http.put(f"/workspaces/{ws}/link", json={"tenant_id": tenant_id or user.tenant_id, "data": data,
                                                          "sha256": sha256_of(data)}, headers=user.hk())
        return ws, r

    def push(self, user: User, ws: str, brand: str | None, ops: list[dict], key: str | None = None, device: str | None = None):
        for i, op in enumerate(ops, 1):
            op.setdefault("seq", i)
        return self.http.post("/sync/push", json={"device_id": device or user.device_id, "workspace_id": ws,
                                                  "brand_id": brand, "ops": ops}, headers=user.hk(key))

    def setup_workspace(self, user: User, brands: int = 1):
        ws, r = self.link(user)
        assert r.status_code == 201, r.text
        bids = [new_id() for _ in range(brands)]
        ops = [op_create("workspace", ws, {"name": "Personal"})]
        ops += [op_create("brand", b, {"name": f"Brand {i}", "locale": "fa", "archived_at": None}) for i, b in enumerate(bids)]
        r = self.push(user, ws, None, ops)
        assert r.status_code == 200, r.text
        assert all(x["status"] == "accepted" for x in r.json()["results"]), r.json()
        return ws, bids


def op_create(kind: str, eid: str, data: dict, key: str | None = None) -> dict:
    return {"op_id": new_id(), "idempotency_key": key or f"{kind}.create:{kind}:{eid}:1", "entity": kind, "entity_id": eid,
            "entity_rev": 1, "op": "create", "base_rev": None, "base_sha256": None, "data": data,
            "sha256": sha256_of(data), "client_created_at": NOW}


def op_update(kind: str, eid: str, base_rev: int, base_sha: str, data: dict, key: str | None = None) -> dict:
    return {"op_id": new_id(), "idempotency_key": key or f"{kind}.update:{kind}:{eid}:{base_rev + 1}", "entity": kind,
            "entity_id": eid, "entity_rev": base_rev + 1, "op": "update", "base_rev": base_rev, "base_sha256": base_sha,
            "data": data, "sha256": sha256_of(data), "client_created_at": NOW}


def op_delete(kind: str, eid: str, base_rev: int, base_sha: str) -> dict:
    return {"op_id": new_id(), "idempotency_key": f"{kind}.delete:{kind}:{eid}:{base_rev + 1}", "entity": kind,
            "entity_id": eid, "entity_rev": base_rev + 1, "op": "delete", "base_rev": base_rev, "base_sha256": base_sha,
            "data": None, "sha256": None, "client_created_at": NOW}


def content(title: str = "ریل معرفی", stage: str = "draft") -> dict:
    return {"title": title, "stage": stage, "tags": []}


import contextlib  # noqa: E402


@contextlib.contextmanager
def legacy_writer():
    """PH03-W02-I02 test migration: write fixture history the way a pre-I02 server build could have (no stage gate, no
    brief uniqueness), to exercise data that exists. Only fixture setup uses it; the behaviour under test never does."""
    from blueberry_server import domain
    saved = domain._check_stage_policy
    domain._check_stage_policy = lambda *a, **k: None
    try:
        yield
    finally:
        domain._check_stage_policy = saved
