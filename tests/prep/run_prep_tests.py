#!/usr/bin/env python3
"""PRV-R09 fixture driver: builds the fixture world, serves it on 127.0.0.1 (HTTP/1.1, Range, a flaky path that drops
the first transfer of each file half way, a tampered path), writes the negative-control recipe variants and runs the C
acceptance binary. CI only; no real model, no weights, no external network.

    run_prep_tests.py TEST_EXE WORK_DIR
Exit code = the test binary's, or 1 when the server saw no resumed (206) transfer on the flaky path."""
import http.server, json, os, shutil, socket, socketserver, subprocess, sys, threading

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
STATS = {"range_206": 0, "flaky_drops": 0, "requests": 0}
FLAKY_SEEN = set()


class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    world = None

    def log_message(self, *a):
        pass

    def do_GET(self):
        STATS["requests"] += 1
        path = self.path.split("?")[0]
        mode = None
        for m in ("/flaky/", "/tampered/"):
            if path.startswith(m):
                mode, path = m.strip("/"), "/" + path[len(m):]
        fp = os.path.join(self.world, path.lstrip("/"))
        if not os.path.isfile(fp):
            self.send_response(404); self.send_header("Content-Length", "0"); self.end_headers(); return
        data = open(fp, "rb").read()
        if mode == "tampered":
            data = data[:-1] + bytes([data[-1] ^ 0xFF])
        start = 0
        rng = self.headers.get("Range")
        if rng and rng.startswith("bytes=") and rng.endswith("-"):
            start = int(rng[6:-1])
        body = data[start:]
        if start:
            STATS["range_206"] += 1
            self.send_response(206)
            self.send_header("Content-Range", f"bytes {start}-{len(data) - 1}/{len(data)}")
        else:
            self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Accept-Ranges", "bytes")
        self.end_headers()
        if mode == "flaky" and path not in FLAKY_SEEN and len(body) > 4096:
            FLAKY_SEEN.add(path)
            STATS["flaky_drops"] += 1
            self.wfile.write(body[: len(body) // 2])
            self.wfile.flush()
            self.connection.shutdown(socket.SHUT_RDWR)
            self.close_connection = True
            return
        try:
            self.wfile.write(body)
        except (ConnectionResetError, BrokenPipeError):   # the client cancelled mid-transfer (expected in P6)
            self.close_connection = True


class S(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    allow_reuse_address = True


def main():
    exe, work = sys.argv[1], os.path.abspath(sys.argv[2])
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    srv = S(("127.0.0.1", 0), H)
    port = srv.server_address[1]
    base = f"http://127.0.0.1:{port}"
    subprocess.run([sys.executable, os.path.join(ROOT, "tools", "prep", "gen_prep_recipes.py"), "--fixture", work, "--base-url", base], check=True)
    H.world = work
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    doc = json.load(open(os.path.join(work, "recipes.json")))

    def variant(name, fn):
        d = json.loads(json.dumps(doc))
        fn(d)
        json.dump(d, open(os.path.join(work, name), "w"), indent=1)

    asr = lambda d: [r for r in d["recipes"] if r["id"] == "bb.asr.test.prep-fixture"][0]  # noqa: E731
    conv = lambda d: [r for r in d["recipes"] if r["id"] == "bb.test.prep-convert-fixture"][0]  # noqa: E731
    variant("recipes-badsha.json", lambda d: asr(d)["downloads"][0].__setitem__("sha256", "0" * 64))
    variant("recipes-tampered.json", lambda d: asr(d)["downloads"][0].__setitem__("url", asr(d)["downloads"][0]["url"].replace(base + "/", base + "/tampered/")))
    variant("recipes-badident.json", lambda d: asr(d)["identity"].__setitem__("manifest_sha256", "1" * 64))
    variant("recipes-badpin.json", lambda d: conv(d)["identity"]["content_pins"].__setitem__("fixture.onnx", "2" * 64))
    variant("recipes-bigdisk.json", lambda d: asr(d).__setitem__("disk_peak_bytes", 1 << 60))
    variant("recipes-requires.json", lambda d: asr(d).__setitem__("requires", [{"id": "bb.test.absent", "version": ">=1.0.0"}]))
    dead = socket.socket(); dead.bind(("127.0.0.1", 0)); dead_port = dead.getsockname()[1]; dead.close()

    def offline(d):
        s = json.dumps(d).replace(base, f"http://127.0.0.1:{dead_port}")
        d.clear(); d.update(json.loads(s))
    variant("recipes-offline.json", offline)
    variant("recipes-badsource.json", lambda d: d["sources"]["tools/prep/prepare_asr_model.py"].__setitem__("sha256", "3" * 64))
    variant("recipes-redist.json", lambda d: [t.__setitem__("system_requirements", [{
        "kind": "msvc-redist-x64", "name": "Microsoft Visual C++ Redistributable (x64)", "min_version": "14.44",
        "dlls": ["msvcp140.dll", "vcruntime140_threads.dll"], "official_url": "https://aka.ms/vc14/vc_redist.x64.exe"}])
        for t in d["toolchains"].values()])
    variant("recipes-flaky.json", lambda d: [f.__setitem__("url", f["url"].replace(base + "/", base + "/flaky/")) for f in asr(d)["downloads"]])
    extra = []
    if os.environ.get("BBPREP_REAL_RUNTIME") == "1":   # Windows CI: the real pinned CPython embeddable runtime (https)
        real = json.load(open(os.path.join(ROOT, "packaging", "prep", "prep-recipes.v1.json")))["runtimes"]
        rt = list(real.values())[0]

        def realrt(d):
            d["runtimes"] = {rt["id"]: rt}
            for r in d["recipes"]:
                r["runtime"] = rt["id"]
            for t in d["toolchains"].values():
                t["runtime"] = rt["id"]
        variant("recipes-realrt.json", realrt)
        extra = ["real-runtime"]
    rc = subprocess.run([exe, work, sys.executable] + extra).returncode
    print(f"fixture server: {STATS}")
    if rc == 0 and (STATS["range_206"] < 1 or STATS["flaky_drops"] < 1):
        print("FAIL: no interrupted-and-resumed transfer was observed")
        rc = 1
    srv.shutdown()
    sys.exit(rc)


if __name__ == "__main__":
    main()
