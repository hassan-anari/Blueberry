#!/usr/bin/env python3
"""BB-SYNC-I01 real-server control for tests/e2e/test_e2e_sync_emit.c (test-only side channel).

Runs REAL Blueberry API servers (uvicorn, the same PostgreSQL/Redis as the phase03-e2e backend) from two source trees:
  current   = this branch's server/ (advertises blueberry.domain 1.2.0, accepts the S-W06-1 PlanData members)
  baseline  = the promoted baseline's server/ (3c5b00ea, advertises 1.1.0, PlanData additionalProperties:false)
so the desktop composition can be driven through a real server DOWNGRADE (stop current, start baseline on the SAME
origin), an UPGRADE back, an unreachable server (failed capability negotiation) and a SECOND origin (workspace on
another server). Both trees share the database: the baseline adds no migration that #119 lacks and vice versa.

Usage: sync_emit_servers.py <command> [args]   (one line of output; exit 0 on success)
  start <variant> <port>        variant current|baseline; waits for /healthz
  stop <port>                   stops the server this script started on <port> (no-op when none)
  caps <port>                   prints the advertised blueberry.domain of http://127.0.0.1:<port>
  plan-put <port> <email> <plan_id>   a second device PUTs the plan's server head WITH horizon_kind (S-W06-1) to <port>;
                                prints {"status": <http>} (negative control: the baseline refuses the member)
Env: BB_E2E_SERVER_DIR (current server/), BB_E2E_BASELINE_SERVER_DIR (baseline server/), BB_E2E_STATE_DIR (pid files),
     the BLUEBERRY_* variables of the backend."""
import hashlib
import json
import os
import pathlib
import signal
import subprocess
import sys
import time
import uuid

import httpx

STATE = pathlib.Path(os.environ.get("BB_E2E_STATE_DIR", "/tmp/bb-sync-emit-servers"))
PW = "correct horse battery staple"


def jcs(v):
    return json.dumps(v, ensure_ascii=False, separators=(",", ":"), sort_keys=True)


def origin(port):
    return f"http://127.0.0.1:{port}"


def start(variant, port):
    d = os.environ["BB_E2E_SERVER_DIR" if variant == "current" else "BB_E2E_BASELINE_SERVER_DIR"]
    STATE.mkdir(parents=True, exist_ok=True)
    stop(port, quiet=True)
    log = open(STATE / f"server-{port}-{variant}.log", "ab")
    p = subprocess.Popen([sys.executable, "-m", "uvicorn", "blueberry_server.main:app", "--host", "127.0.0.1", "--port", str(port)],
                         cwd=d, stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
    (STATE / f"{port}.pid").write_text(str(p.pid))
    for _ in range(120):
        try:
            if httpx.get(origin(port) + "/healthz", timeout=1).status_code == 200:
                break
        except httpx.HTTPError:
            pass
        if p.poll() is not None:
            raise SystemExit(f"server {variant} on {port} exited ({p.returncode})")
        time.sleep(0.5)
    else:
        raise SystemExit(f"server {variant} on {port} not healthy")
    print(json.dumps({"variant": variant, "port": port, "domain": caps(port)}))


def stop(port, quiet=False):
    f = STATE / f"{port}.pid"
    if f.exists():
        pid = int(f.read_text())
        try:
            os.killpg(pid, signal.SIGTERM)
        except ProcessLookupError:
            pass
        for _ in range(60):
            try:
                os.kill(pid, 0)
                time.sleep(0.2)
            except ProcessLookupError:
                break
        f.unlink()
    if not quiet:
        print("stopped")


def caps(port):
    r = httpx.get(origin(port) + "/api/v1/capabilities", timeout=5)
    r.raise_for_status()
    return r.json()["schemas"].get("blueberry.domain")


def plan_put(port, email, plan_id):
    api = origin(port) + "/api/v1"
    tok = httpx.post(api + "/auth/login", json={"email": email, "password": PW, "device": {
        "device_id": str(uuid.uuid4()), "name": "E2E second device", "platform": "windows", "app_version": "0.3.0"}}).json()["access_token"]
    h = httpx.get(f"{api}/entities/plan/{plan_id}", headers={"Authorization": "Bearer " + tok}).json()
    data = dict(h["data"])
    data["horizon_kind"] = "custom"
    r = httpx.put(f"{api}/entities/plan/{plan_id}", headers={"Authorization": "Bearer " + tok, "Idempotency-Key": "e2e-" + uuid.uuid4().hex,
                                                             "If-Match": f'"rev-{h["rev"]}"'},
                  json={"workspace_id": h["workspace_id"], "brand_id": h["brand_id"], "base_sha256": h["sha256"], "data": data,
                        "sha256": hashlib.sha256(jcs(data).encode()).hexdigest()})
    print(json.dumps({"status": r.status_code, "code": (r.json().get("code") if r.status_code >= 400 else None)}))


def main(argv):
    cmd = argv[0]
    if cmd == "start":
        start(argv[1], int(argv[2]))
    elif cmd == "stop":
        stop(int(argv[1]))
    elif cmd == "caps":
        print(caps(int(argv[1])))
    elif cmd == "plan-put":
        plan_put(int(argv[1]), argv[2], argv[3])
    else:
        raise SystemExit("unknown command " + cmd)


if __name__ == "__main__":
    main(sys.argv[1:])
