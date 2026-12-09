#!/usr/bin/env python3
"""PH06-GH-QA01 Gate B focused independent checks (QA-owned). Uses PR #53's unmodified engineering host gh_e2e.exe and
the exact pinned packages; adds what the GH01 suite does not cover for ASR 1.0.1:

  B-NL1  media whose audio starts 2 s + its duration before 2^53-1 us (Matroska timestamps): accepted end to end, start_us
         exact, every word time = clean reference + start_us exactly, no time above the maximum;
  B-NL2  media whose audio crosses 2^53-1 us mid-stream: ASR BBF_E_ARG error result (output null), no transcript, pulling
         stopped at the crossing read, both modules idle and unloaded (or Media/adapter refuses earlier - recorded);
  B-NL3  media starting above 2^53-1 us: refused before any transcript (adapter/Media or ASR request validation);
  B-ID   every e2e transcript of this run vs the same case of the accepted PR #53 run 48349148746 (ASR 1.0.0): identical
         words and times (ASR 1.0.1 changed only out-of-range behaviour), listed per case;
  B-OFF  one end-to-end job with the host process firewalled outbound (Windows) - done by the workflow, read here.

    python qa_gb_focus.py --host gh_e2e.exe --media DLL --runtime DIR --asr DLL --packages ROOT --ffmpeg FFMPEG
                          --fx GH_FIXTURES --e2e E2E_OUT --prev PREV_RUNS_DIR --contracts contracts/v1 --out DIR
"""
import argparse, glob, json, os, subprocess, sys

MAXUS = 2**53 - 1
SR = 16000
M15 = "bb.asr.fa.shenava-rizeh-v1.5"
ap = argparse.ArgumentParser()
for k in ("host", "media", "runtime", "asr", "packages", "ffmpeg", "fx", "e2e", "prev", "contracts", "out"):
    ap.add_argument("--" + k, required=True)
A = ap.parse_args()
os.makedirs(A.out, exist_ok=True)
results = []


def rec(cid, st, title, details=""):
    st = st if isinstance(st, str) else ("PASS" if st else "FAIL")
    results.append({"id": cid, "status": st, "title": title, "details": details})
    print(f"{st:4} {cid:<6} {title} -- {details}", flush=True)


def run(name, mode="transcribe", **kw):
    out = os.path.join(A.out, name + ".json")
    cmd = [A.host, mode, "--asr", A.asr, "--packages", A.packages, "--model", M15, "--out", out, "--log", os.path.join(A.out, name + ".log")]
    if mode != "reference":
        cmd += ["--media", A.media, "--runtime", A.runtime]
    for k, v in kw.items():
        cmd += ["--" + k.replace("_", "-"), str(v)]
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=1800)
    try:
        r = json.load(open(out, encoding="utf-8"))
    except Exception as e:  # noqa: BLE001
        r = {"error": str(e)}
    r["_exit"] = p.returncode
    return r


def cyc(r):
    return (r.get("cycles") or [{}])[0]


def job(r):
    return cyc(r).get("job") or {}


def res(r):
    return r.get("result") if r.get("mode") == "reference" else job(r).get("result")


def words(r):
    x = res(r)
    return None if not x or not x.get("output") else [(w["text"], w["start_us"], w["end_us"]) for w in x["output"].get("words", [])]


def times(o):
    t = []
    def walk(x):
        if isinstance(x, dict):
            for k, v in x.items():
                if k.endswith("_us") and isinstance(v, int):
                    t.append(v)
                walk(v)
        elif isinstance(x, list):
            for v in x:
                walk(v)
    walk(o)
    return t


def idle(r):
    c = cyc(r)
    aw = c.get("active_work_after") or {}
    return aw.get("media") == 0 and aw.get("asr") == 0 and c.get("rc_unload_asr") == 0 and c.get("rc_unload_media") == 0 and \
        c.get("media_still_mapped") == 0 and c.get("asr_still_mapped") == 0 and job(r).get("adapter", {}).get("buffers_live", 0) == 0


def idle_closed(r):
    """Idle after the adapter is closed, for a job the engine refused before its first read. gh_e2e.c (efc9c0a, line 315)
    snapshots the adapter stats BEFORE bb_mpcm_close, and bb_mpcm_open pre-reads the first media buffer to derive
    start_us, so a refusal before any engine read legitimately shows buffers_live 1 in that snapshot. Release is proven
    instead by media@1 active_work() == 0 after the job (it counts retained buffers, bbf_interop_v1.h) and a clean
    unload with the image unmapped. (Correction of the first B-NL3 check, which failed on that pre-close snapshot in
    run 48369778246; that failed evidence is preserved.)"""
    c = cyc(r)
    aw = c.get("active_work_after") or {}
    j = job(r)
    return aw.get("media") == 0 and aw.get("asr") == 0 and c.get("rc_unload_asr") == 0 and c.get("rc_unload_media") == 0 and \
        c.get("media_still_mapped") == 0 and c.get("asr_still_mapped") == 0 and (j.get("engine_reads") or {}).get("reads", -1) == 0 and \
        j.get("adapter", {}).get("delivered", -1) == 0


src = os.path.join(A.fx, "sp_ref.wav")
fxj = json.load(open(os.path.join(A.fx, "fixtures.json"), encoding="utf-8"))
n = fxj["fixtures"]["sp_ref.wav"]["frames"]
dur = -(-n * 1_000_000 // SR)
ref = run("b_ref", "reference", file=src)
rw = words(ref)
rec("B-REF", ref.get("rc_transcribe") == 0 and rw, "clean reference (no Media), start 0", f"{len(rw or [])} words, {n} frames")


def mkv(name, offset_ms):
    p = os.path.join(A.out, name)
    cmd = [A.ffmpeg, "-y", "-v", "error", "-i", src, "-c:a", "pcm_s16le", "-output_ts_offset", f"{offset_ms // 1000}.{offset_ms % 1000:03d}", p]
    q = subprocess.run(cmd, capture_output=True, text=True)
    return p if q.returncode == 0 and os.path.exists(p) else None, q.stderr[-300:]


cases = {
    "B-NL1": ((MAXUS - dur - 2_000_000) // 1000, "audio ends 2 s before 2^53-1 us"),
    "B-NL2": ((MAXUS - dur // 2) // 1000, "audio crosses 2^53-1 us mid-stream"),
    "B-NL3": ((MAXUS + 1_000_000) // 1000, "audio starts above 2^53-1 us"),
}
for cid, (off_ms, why) in cases.items():
    f, e = mkv(cid.lower().replace("-", "_") + ".mkv", off_ms)
    if not f:
        rec(cid, "INFO", f"{why}: fixture could not be written by the reference FFmpeg", e)
        continue
    r = run(cid.lower().replace("-", "_"), file=f, duration_us=dur)
    j = job(r)
    o = res(r)
    mx = max(times((o or {}).get("output") or {}) or [0])
    st = j.get("start_us")
    detail = (f"offset {off_ms} ms -> start_us {st} (MKV ms resolution), rc_open_reader {j.get('rc_open_reader')}, rc_adapter {j.get('rc_adapter')}, "
              f"rc_transcribe {j.get('rc_transcribe')}, delivered {j.get('adapter', {}).get('delivered')}, result status "
              f"{(o or {}).get('status')}, max time {mx}, idle {idle(r)}, msg {((o or {}).get('message') or j.get('err') or j.get('adapter_err') or j.get('reader_err') or '')[:140]}")
    if cid == "B-NL1":
        ok = j.get("rc_transcribe") == 0 and st == off_ms * 1000 and words(r) is not None and \
            [(t, a + st, b + st) for t, a, b in rw] == words(r) and mx <= MAXUS and idle(r)
        rec(cid, ok, f"{why}: accepted, every time = reference + start_us exactly, nothing above the maximum", detail)
    elif cid == "B-NL2":
        if j.get("rc_transcribe") is None or j.get("rc_adapter", 0) != 0 or j.get("rc_open_reader", 0) != 0:
            rec(cid, "INFO" if not words(r) else False, f"{why}: refused before ASR (Media/adapter) - no transcript", detail)
        else:
            lim = (MAXUS - st) * SR // 1_000_000
            ok = j.get("rc_transcribe") == -1 and o is not None and o.get("output") is None and o.get("status") == "BBF_E_ARG" and \
                j.get("adapter", {}).get("delivered", 0) - 480000 <= lim and idle(r)
            rec(cid, ok, f"{why}: ASR BBF_E_ARG error result, no transcript, stopped at the crossing pull, idle", detail + f", limit at frame {lim}")
    else:
        refused = not words(r) and (j.get("rc_transcribe") in (-1, None) or j.get("rc_adapter", 0) != 0 or j.get("rc_open_reader", 0) != 0)
        if j.get("rc_transcribe") == -1:   # ASR request validation: must be an error result before any read
            refused = refused and o is not None and o.get("output") is None and o.get("status") == "BBF_E_ARG"
        rec(cid, refused and idle_closed(r),
            f"{why}: refused, no transcript, no engine read, both modules idle and unloaded after close",
            detail + f", engine reads {(j.get('engine_reads') or {}).get('reads')}, adapter snapshot before close: buffers_live "
                     f"{j.get('adapter', {}).get('buffers_live')}")

# B-ID: identity with the accepted ASR 1.0.0 integration run
same, diff, missing = [], [], []
for p in sorted(glob.glob(os.path.join(A.e2e, "runs", "*.json"))):
    name = os.path.basename(p)
    q = os.path.join(A.prev, name)
    if not os.path.exists(q):
        missing.append(name)
        continue
    a, b = json.load(open(p, encoding="utf-8")), json.load(open(q, encoding="utf-8"))
    wa, wb = words(a), words(b)
    if wa is None and wb is None:
        ra, rb = res(a), res(b)
        (same if (ra or {}).get("status") == (rb or {}).get("status") else diff).append(name + f" (no transcript, status {(ra or {}).get('status')})")
    elif wa == wb:
        same.append(name)
    else:
        diff.append(name + f" ({len(wa or [])} vs {len(wb or [])} words)")
rec("B-ID", not diff and len(same) >= 25,
    "every end-to-end transcript identical to the accepted ASR 1.0.0 integration run (words and times)",
    f"{len(same)} identical, {len(diff)} different {diff[:6]}, {len(missing)} only in this run {missing[:6]}")

json.dump({"results": results}, open(os.path.join(A.out, "focus.json"), "w", encoding="utf-8"), indent=1, ensure_ascii=False)
nf = sum(r["status"] == "FAIL" for r in results)
print(f"qa_gb_focus: {sum(r['status'] == 'PASS' for r in results)} PASS, {nf} FAIL, {sum(r['status'] == 'INFO' for r in results)} INFO")
sys.exit(1 if nf else 0)
