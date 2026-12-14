#!/usr/bin/env python3
"""PRV-R03: anonymous fetch tests through the real bbf_net path against a loopback HTTP fixture server.
usage: run_fetch.py TEST_PROV_EXE   (cases: ok, tampered, unpublished, offline, cancel)"""
import http.server, json, os, shutil, socket, subprocess, sys, tempfile, threading

exe = sys.argv[1]
fail = 0
work = tempfile.mkdtemp(prefix="prov-fetch-")


class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a):
        pass


def serve(root):
    h = lambda *a, **k: Quiet(*a, directory=root, **k)   # noqa: E731
    s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), h)
    threading.Thread(target=s.serve_forever, daemon=True).start()
    return s


def run(case, root, port):
    global fail
    r = subprocess.run([exe, "fetch", root, f"http://127.0.0.1:{port}/index.json", case], capture_output=True, text=True, timeout=240)
    print(r.stdout, end="")
    if r.returncode or "FAIL" in r.stdout or "CASE" not in r.stdout:
        fail += 1
        print(r.stderr[-2000:])


for case in ("ok", "tampered", "unpublished", "offline", "cancel"):
    root = os.path.join(work, case)
    os.makedirs(root)
    s = serve(root)
    port = s.server_address[1]
    env = dict(os.environ, BB_PROV_BASE=f"http://127.0.0.1:{port}/")
    subprocess.run([exe, "publish", root], check=True, env=env, capture_output=True)
    if case == "tampered":
        with open(os.path.join(root, "pub", "fx.font-1.0.0.zip"), "r+b") as f:
            f.seek(10); b = f.read(1); f.seek(10); f.write(bytes([b[0] ^ 0xFF]))
    if case == "unpublished":
        idx = json.load(open(os.path.join(root, "index.json")))
        idx["packages"] = [p for p in idx["packages"] if not (p["id"] == "fx.font" and p["version"] == "1.0.0")]
        json.dump(idx, open(os.path.join(root, "index.json"), "w"))
    if case == "offline":
        s.shutdown(); s.server_close()
    run(case, root, port)
    if case != "offline":
        s.shutdown(); s.server_close()
shutil.rmtree(work, ignore_errors=True)
print(f"SUMMARY run_fetch fail={fail}")
sys.exit(1 if fail else 0)
