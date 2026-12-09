#!/usr/bin/env python3
"""PH06-G-QA01 driver: runs the independent QA host against the reviewed (unmodified) engine build.

    run_qa.py QA_EXE MODULE RUNTIME_DIR QA_FIXTURES BUNDLE_FIXTURES OUT_DIR [--quick]

Steps (each recorded in OUT_DIR/qa_summary.json):
  suite         qa_media suite (Q01-Q22), results.json + module_log.txt
  cancel        video cancellation in separate processes: sequential reads (BGRA, I420) and repeated accurate seeks into a
                GOP-60 file (I420, BGRA), cancel_all() after several delays; outcome ok / bad / hang (own 3 s watchdog,
                exit 3) / crash (any other exit code) / timeout (driver, 30 s)
  perf          decode throughput with BBF_MEDIA_HWDEC=auto / off / require (separate processes)
  reload        retention isolation: module+runtime reload, runtime pinned, bare runtime load/unload (N cycles)
  fuzz          deterministic mutants of small fixtures, one process each (crash / hang detection)
The process environment of every child has PATH = System32;Windows on Windows (clean-runtime rule of the author's CI).
"""
import json, os, random, subprocess, sys, time

QA, MOD, RT, QFX, BFX, OUT = sys.argv[1:7]
QUICK = "--quick" in sys.argv
os.makedirs(OUT, exist_ok=True)
WIN = os.name == "nt"
ENV = dict(os.environ)
if WIN:
    sr = os.environ.get("SystemRoot", r"C:\Windows")
    ENV["PATH"] = sr + r"\System32;" + sr
summary = {"steps": {}}


def child(args, timeout, env=None):
    t0 = time.time()
    try:
        p = subprocess.run([QA] + args, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=timeout, env=env or ENV)
        return p.returncode, p.stdout, p.stderr, time.time() - t0
    except subprocess.TimeoutExpired as e:
        return "timeout", (e.stdout or b"").decode("utf-8", "replace") if isinstance(e.stdout, bytes) else (e.stdout or ""), "", time.time() - t0


def last_json(s):
    for line in reversed((s or "").strip().splitlines()):
        line = line.strip()
        if line.startswith("{"):
            try:
                return json.loads(line)
            except Exception:
                pass
    return None


# ------------------------------------------------------------------ suite
rc, so, se, dt = child(["suite", MOD, RT, QFX, BFX, OUT], 1800)
open(os.path.join(OUT, "suite_stdout.txt"), "w", encoding="utf-8").write(so + "\n--- stderr ---\n" + se)
res = None
try:
    res = json.load(open(os.path.join(OUT, "results.json"), encoding="utf-8"))
except Exception as e:
    res = {"error": "results.json unreadable: %s" % e}
summary["steps"]["suite"] = {"exit": rc, "seconds": round(dt, 1), "summary": res.get("summary") if isinstance(res, dict) else None}
print("suite exit", rc, res.get("summary") if isinstance(res, dict) else res)

# ------------------------------------------------------------------ cancellation in separate processes
cancel = []
v1080 = os.path.join(BFX, "cfr_1080p_h264.mp4")
vlong = os.path.join(BFX, "long_video_h264.mp4")
delays = [0, 5, 15, 40, 120, 260, 530] if not QUICK else [120]   # QA02: 0-15 ms hit the threaded re-open (R4) window
for mode, f in (("cancel_read", v1080), ("cancel_seek", vlong)):
    if not os.path.exists(f):
        cancel.append({"mode": mode, "result": "not_run", "why": "fixture missing"})
        continue
    for fmt in (5, 1):           # I420 (zero-copy candidate), BGRA (conversion)
        for d in delays:
            rc, so, se, dt = child([mode, MOD, RT, f, str(fmt), str(d)], 30)
            j = last_json(so) or {}
            if rc == "timeout":
                outcome = "timeout"
            elif rc == 3:
                outcome = "hang"
            elif rc != 0:
                outcome = "crash"
            else:
                outcome = j.get("result", "no-output")
            e = {"mode": mode, "fmt": fmt, "delay_ms": d, "exit": rc if isinstance(rc, int) else str(rc), "outcome": outcome}
            e.update({k: v for k, v in j.items() if k in ("status", "latency_ms", "iters", "active_work", "active_work_after", "unload")})
            if se.strip():
                e["stderr"] = se.strip()[-200:]
            cancel.append(e)
            print("cancel", e)
summary["steps"]["cancel"] = {"runs": cancel,
                              "counts": {k: sum(1 for c in cancel if c.get("outcome") == k) for k in ("ok", "bad", "hang", "crash", "timeout")}}

# ------------------------------------------------------------------ QA02 delta checks (timeline, rational seek, shuffled seeks)
rc, so, se, dt = child(["delta", MOD, RT, QFX, BFX], 900)
delta = [json.loads(l) for l in so.splitlines() if l.strip().startswith("{")]
summary["steps"]["delta"] = {"exit": rc if isinstance(rc, int) else str(rc), "checks": delta, "stderr": se.strip()[-300:]}
for d in delta:
    print("delta", d["id"], d["result"], d["detail"][:300])

# ------------------------------------------------------------------ QA03 N1 targeted checks (overlap identity, seeks, 16 kHz, cancel)
rc, so, se, dt = child(["n1", MOD, RT, QFX], 1200)
n1 = [json.loads(l) for l in so.splitlines() if l.strip().startswith("{")]
summary["steps"]["n1"] = {"exit": rc if isinstance(rc, int) else str(rc), "checks": n1, "stderr": se.strip()[-300:]}
for d in n1:
    print("n1", d["id"], d["result"], d["detail"][:300])

# ------------------------------------------------------------------ QA02 memory over repeated decode passes, per hw mode
mem = []
for f in ("cfr_1080p_h264.mp4",):
    p = os.path.join(BFX, f)
    if not os.path.exists(p):
        continue
    for mode in ("auto", "off"):
        env = dict(ENV)
        env["BBF_MEDIA_HWDEC"] = mode
        rc, so, se, dt = child(["memprobe", MOD, RT, p, "6" if QUICK else "200"], 1800, env)
        j = last_json(so) or {"exit": rc, "stderr": se[-200:]}
        j.update({"file": f, "mode": mode})
        mem.append(j)
        print("memprobe", {k: j.get(k) for k in ("mode", "base_ws_kib", "during_max_ws_kib", "peak_ws_kib", "private_slope_kib_per_pass", "ws_kib")})
summary["steps"]["memprobe"] = mem

# ------------------------------------------------------------------ perf (hardware decode modes)
perf = []
for f in ("cfr_1080p_h264.mp4", "long_video_h264.mp4"):
    p = os.path.join(BFX, f)
    if not os.path.exists(p):
        continue
    for mode in ("auto", "off", "require"):
        env = dict(ENV)
        env["BBF_MEDIA_HWDEC"] = mode
        best = None
        for _ in range(1 if QUICK else 3):
            rc, so, se, dt = child(["perf", MOD, RT, p], 300, env)
            j = last_json(so) or {"exit": rc}
            if best is None or j.get("fps", 0) > best.get("fps", 0):
                best = j
        best.update({"file": f, "mode": mode})
        perf.append(best)
        print("perf", best)
summary["steps"]["perf"] = perf

# ------------------------------------------------------------------ reload / retention isolation
reload = []
fx = os.path.join(QFX, "av_offset.mp4")
n = "40" if QUICK else "120"
for mode in ("full", "pinned", "bare"):
    rc, so, se, dt = child(["reload", MOD, RT, mode, n, fx], 1200)
    j = last_json(so) or {"exit": rc, "stderr": se[-200:]}
    j.setdefault("mode", mode)
    reload.append(j)
    print("reload", mode, {k: j.get(k) for k in ("first_kib", "last_kib", "slope_kib_per_cycle", "error")})
summary["steps"]["reload"] = reload

# ------------------------------------------------------------------ fuzz (deterministic mutants)
fdir = os.path.join(OUT, "fuzz")
os.makedirs(fdir, exist_ok=True)
seeds = [s for s in ("luma_cfr25.mp4", "av_offset.mp4", "vfr_luma.mkv", "odd321x181_vp9.webm", "ramp48k_s16.wav", "luma_hevc.mp4") if os.path.exists(os.path.join(QFX, s))]
per = 6 if QUICK else 30
rnd = random.Random(0xB1EB)
fuzz = []
for s in seeds:
    data = open(os.path.join(QFX, s), "rb").read()
    if s.endswith(".wav"):
        data = data[:200000]
    for i in range(per):
        b = bytearray(data)
        kind = i % 5
        if kind == 0:      # random byte flips
            for _ in range(rnd.randint(1, 40)):
                b[rnd.randrange(len(b))] ^= 1 << rnd.randrange(8)
        elif kind == 1:    # random truncation
            b = b[: rnd.randrange(16, len(b))]
        elif kind == 2:    # block overwrite
            o = rnd.randrange(len(b))
            for k in range(o, min(len(b), o + rnd.randint(16, 4096))):
                b[k] = rnd.randrange(256)
        elif kind == 3:    # header-region flips (first 2 KiB: box/EBML/RIFF sizes)
            for _ in range(rnd.randint(1, 8)):
                k = rnd.randrange(min(2048, len(b)))
                b[k] = rnd.randrange(256)
        else:              # 32-bit size fields set to extremes
            for _ in range(4):
                k = rnd.randrange(max(1, len(b) - 4))
                b[k:k + 4] = rnd.choice([b"\xff\xff\xff\xff", b"\x00\x00\x00\x00", b"\x7f\xff\xff\xff", b"\x00\x00\x00\x08"])
        name = "%s.m%02d%s" % (os.path.splitext(s)[0], i, os.path.splitext(s)[1])
        p = os.path.join(fdir, name)
        open(p, "wb").write(bytes(b))
        rc, so, se, dt = child(["fuzz1", MOD, RT, p], 60)
        j = last_json(so)
        outcome = "timeout" if rc == "timeout" else ("crash" if rc != 0 or j is None else "ok")
        e = {"file": name, "outcome": outcome, "exit": rc if isinstance(rc, int) else str(rc), "seconds": round(dt, 2)}
        if j:
            e.update(j)
        if outcome != "ok" and se.strip():
            e["stderr"] = se.strip()[-200:]
        fuzz.append(e)
        if outcome != "ok":
            print("fuzz", e)
        else:
            os.remove(p)   # keep only failing mutants as evidence
summary["steps"]["fuzz"] = {"mutants": len(fuzz), "counts": {k: sum(1 for f in fuzz if f["outcome"] == k) for k in ("ok", "crash", "timeout")},
                            "max_seconds": max([f["seconds"] for f in fuzz] or [0]),
                            "non_ok": [f for f in fuzz if f["outcome"] != "ok"], "all": fuzz}
print("fuzz", summary["steps"]["fuzz"]["counts"], "max s", summary["steps"]["fuzz"]["max_seconds"])
json.dump(summary, open(os.path.join(OUT, "qa_summary.json"), "w", encoding="utf-8"), indent=1)
print("written", os.path.join(OUT, "qa_summary.json"))
