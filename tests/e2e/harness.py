#!/usr/bin/env python3
"""PH03-INT01 desktop-to-backend E2E harness (test-only side channel; owner: A-CORE).

The native test (test_e2e_backend) drives the REAL composition (bbf_app + bbf_api + storage) against the REAL backend
(server/ FastAPI + PostgreSQL/RLS + Redis + Celery worker + relay + S3). This script only does what a person or a second
device would do outside the desktop app: issue an invitation (operator CLI), read the captured verification mail and
verify it (the user clicking the link), act as a SECOND DEVICE through the public API, revoke sessions, and age the
change log (server retention) so snapshot_required is reachable. It never touches the native client's files.

Usage: harness.py <command> [args...]   (prints one line of output; exit 0 on success)
Env: BB_E2E_ORIGIN (http://127.0.0.1:8000), BLUEBERRY_MIGRATION_DATABASE_URL (owner role)."""
import hashlib
import json
import os
import subprocess
import sys
import uuid

import httpx
import psycopg

ORIGIN = os.environ.get("BB_E2E_ORIGIN", "http://127.0.0.1:8000")
API = ORIGIN + "/api/v1"
DB = os.environ["BLUEBERRY_MIGRATION_DATABASE_URL"].replace("postgresql+psycopg://", "postgresql://")
PW = "correct horse battery staple"


def jcs(v):
    return json.dumps(v, ensure_ascii=False, separators=(",", ":"), sort_keys=True)


def sha(v):
    return hashlib.sha256(jcs(v).encode()).hexdigest()


def sql(q, *a):
    with psycopg.connect(DB, autocommit=True) as c:
        cur = c.execute(q, a)
        return cur.fetchall() if cur.description else None


def login(email, device=None):
    r = httpx.post(API + "/auth/login", json={"email": email, "password": PW, "device": {
        "device_id": device or str(uuid.uuid4()), "name": "E2E second device", "platform": "windows", "app_version": "0.3.0"}})
    r.raise_for_status()
    return r.json()


def H(tok, key=True):
    h = {"Authorization": "Bearer " + tok}
    if key:
        h["Idempotency-Key"] = "e2e-" + uuid.uuid4().hex
    return h


def main(argv):
    cmd = argv[0]
    if cmd == "invite":                       # operator CLI: single-use, email-bound invitation
        out = subprocess.run([sys.executable, "-m", "blueberry_server.cli", "invite", argv[1]], capture_output=True, text=True,
                             cwd=os.environ.get("BB_E2E_SERVER_DIR", "server"), check=True).stdout.strip().split()[-1]
        print(out)
    elif cmd == "verify":                     # the user opens the verification mail
        code = sql("SELECT code FROM dev_mail_capture WHERE to_email=%s AND purpose='verify_email' ORDER BY id DESC LIMIT 1",
                   argv[1].lower())[0][0]
        r = httpx.post(API + "/auth/verify-email", json={"token": code})
        assert r.status_code == 204, r.text
        print("verified")
    elif cmd == "mail-code":                  # PH03-INT02: the user reads the code in the verification mail (UI types it)
        print(sql("SELECT code FROM dev_mail_capture WHERE to_email=%s AND purpose='verify_email' ORDER BY id DESC LIMIT 1",
                  argv[1].lower())[0][0])
    elif cmd == "remote-update":              # second device: new revision of an entity (base = server head)
        email, kind, eid, field, value = argv[1:6]
        tok = login(email)["access_token"]
        head = httpx.get(f"{API}/entities/{kind}/{eid}", headers=H(tok, False))
        head.raise_for_status()
        h = head.json()
        data = dict(h["data"])
        data[field] = value
        r = httpx.put(f"{API}/entities/{kind}/{eid}", headers={**H(tok), "If-Match": f'"rev-{h["rev"]}"'},
                      json={"workspace_id": h["workspace_id"], "brand_id": h["brand_id"],
                            "base_sha256": h["sha256"], "data": data, "sha256": sha(data)})
        assert r.status_code in (200, 201), r.text
        print(json.dumps({"rev": r.json()["rev"], "sha256": r.json()["sha256"]}))
    elif cmd == "server-head":                # second device: read the server head
        email, kind, eid = argv[1:4]
        tok = login(email)["access_token"]
        r = httpx.get(f"{API}/entities/{kind}/{eid}", headers=H(tok, False))
        print(json.dumps({"status": r.status_code, "rev": r.json().get("rev") if r.status_code == 200 else None,
                          "sha256": r.json().get("sha256") if r.status_code == 200 else None,
                          "code": r.json().get("code") if r.status_code != 200 else None}))
    elif cmd == "purge-floor":                # server retention: cursors older than the floor need a snapshot
        sql("UPDATE workspace_links SET purge_floor_seq = last_seq + 1 WHERE workspace_id=%s", argv[1])
        print("ok")
    elif cmd == "revoke-sessions":            # the account's sessions are revoked server-side (stolen device / admin)
        sql("UPDATE sessions SET revoked_at=now(), revoke_reason='remote_revoke' WHERE account_id=(SELECT id FROM accounts WHERE email=%s) AND revoked_at IS NULL",
            argv[1].lower())
        print("ok")
    else:
        raise SystemExit("unknown command " + cmd)


if __name__ == "__main__":
    main(sys.argv[1:])
