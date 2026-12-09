#!/usr/bin/env python3
"""PH06-GH01 Media->ASR end-to-end acceptance driver + checker (Windows CI; test-only).

    run_e2e.py --host gh_e2e.exe --media bb_media.dll --runtime RUNTIME_BIN --asr bb_asr.dll --packages PKG_ROOT
               --fx GH_FIXTURES --qafx QA_FIXTURES --out DIR [--contracts contracts/v1] [--quick]

Runs every case in its own process (fresh module load, runtime pinned once per process), then checks:
  * PCM identity: lossless fixtures through media@1 + adapter == the generator's reference WAV, sample for sample
    (silence where the timeline has gaps); 16 kHz ramps: every sample == its index oracle;
  * transcript identity: same PCM + same start_us -> identical words and times as the ASR reference run (clean WAV,
    no Media) shifted by the media offset; lossy codecs: WER vs the clean reference + timing offset (reported as
    codec/model effect, not an adapter defect);
  * canonical transcript validity (engine_result.v1 / transcript.v1, accepted schemas), Persian text hygiene;
  * error / cancellation semantics, active_work 0, unload, memory and timing.
Writes DIR/results.json, DIR/results.md and one JSON report per run in DIR/runs/.
"""
import argparse, array, difflib, glob, json, os, statistics, subprocess, sys, time, unicodedata

try:
    import jsonschema
    from referencing import Registry, Resource
except ImportError:
    sys.exit("pip install jsonschema referencing")

SR = 16000
M15, M16, MEF = "bb.asr.fa.shenava-rizeh-v1.5", "bb.asr.fa.shenava-rizeh-v1.6", "bb.asr.fa.tinyasr-en-fa"
ap = argparse.ArgumentParser()
for k in ("host", "media", "runtime", "asr", "packages", "fx", "qafx", "out"):
    ap.add_argument("--" + k, required=True)
ap.add_argument("--contracts", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "contracts", "v1"))
ap.add_argument("--quick", action="store_true")
A = ap.parse_args()
os.makedirs(os.path.join(A.out, "runs"), exist_ok=True)
os.makedirs(os.path.join(A.out, "pcm"), exist_ok=True)
FX = json.load(open(os.path.join(A.fx, "fixtures.json"), encoding="utf-8"))
results, runs = [], {}


def rec(cid, title, ok, details=""):
    st = "PASS" if ok else "FAIL"
    results.append({"id": cid, "title": title, "status": st, "details": details})
    print(f"{st} {cid:<4} {title} -- {details}", flush=True)


def fx(name):
    return os.path.join(A.fx, name)


def run(name, mode="transcribe", file=None, model=M15, timeout=1800, **kw):
    out = os.path.join(A.out, "runs", name + ".json")
    cmd = [A.host, mode, "--asr", A.asr, "--packages", A.packages, "--model", model, "--out", out,
           "--log", os.path.join(A.out, "runs", name + ".log")]
    if mode != "reference":
        cmd += ["--media", A.media, "--runtime", A.runtime]
    if file:
        cmd += ["--file", file]
    for k, v in kw.items():
        cmd += ["--" + k.replace("_", "-"), str(v)]
    t0 = time.time()
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
        rc = p.returncode
    except subprocess.TimeoutExpired:
        rc = "timeout"
    wall = time.time() - t0
    try:
        r = json.load(open(out, encoding="utf-8"))
    except Exception as e:  # noqa: BLE001
        r = {"error": f"no report: {e}", "exit": rc}
    r["_exit"], r["_wall_s"], r["_cmd"] = rc, round(wall, 3), " ".join(cmd)
    runs[name] = r
    print(f"  run {name}: exit {rc} in {wall:.1f} s", flush=True)
    return r


def job(r, k="job"):
    c = r.get("cycles") or [{}]
    return c[0].get(k) or {}


def cyc(r):
    return (r.get("cycles") or [{}])[0]


def result_of(r):
    if r.get("mode") == "reference":
        return r.get("result")
    return job(r).get("result")


def words(r):
    res = result_of(r)
    if not res or not res.get("output"):
        return None
    return [(w["text"], w["start_us"], w["end_us"]) for w in res["output"].get("words", [])]


def same_words(a, b, shift=0):
    if a is None or b is None or len(a) != len(b):
        return False
    return all(x[0] == y[0] and x[1] == y[1] + shift and x[2] == y[2] + shift for x, y in zip(a, b))


def wer(ref, hyp):
    r, h = [w[0] for w in ref], [w[0] for w in hyp]
    d = list(range(len(h) + 1))
    for i in range(1, len(r) + 1):
        prev, d[0] = d[0], i
        for j in range(1, len(h) + 1):
            cur = min(d[j] + 1, d[j - 1] + 1, prev + (r[i - 1] != h[j - 1]))
            prev, d[j] = d[j], cur
    return d[len(h)] / max(1, len(r))


def timing_shift(ref, hyp):
    """median start-time difference over words aligned by text (difflib equal blocks)"""
    sm = difflib.SequenceMatcher(a=[w[0] for w in ref], b=[w[0] for w in hyp], autojunk=False)
    ds = []
    for a0, b0, n in sm.get_matching_blocks():
        for k in range(n):
            ds.append(hyp[b0 + k][1] - ref[a0 + k][1])
    return (statistics.median(ds) if ds else None), len(ds)


def idle_ok(r):
    c = cyc(r)
    aw = c.get("active_work_after") or {}
    return aw.get("media") == 0 and aw.get("asr") == 0 and c.get("rc_unload_asr") == 0 and c.get("rc_unload_media") == 0 and \
        c.get("media_still_mapped") == 0 and c.get("asr_still_mapped") == 0 and job(r).get("adapter", {}).get("buffers_live", 0) == 0


# ------------------------------------------------------------------ schema + text checks
reg = Registry()
base = os.path.join(A.contracts, "schemas")
for p in glob.glob(os.path.join(base, "**", "*.json"), recursive=True):
    reg = reg.with_resource("file:///" + os.path.relpath(p, base).replace(os.sep, "/"),
                            Resource.from_contents(json.load(open(p, encoding="utf-8"))))
V_RES = jsonschema.Draft202012Validator({"$ref": "file:///native/engine.v1.json#/$defs/EngineResult"}, registry=reg)
fxd = os.path.join(A.contracts, "fixtures", "native")
V_SANE = V_RES.is_valid(json.load(open(os.path.join(fxd, "op-asr-transcribe-result.json"), encoding="utf-8"))) and \
    not V_RES.is_valid(json.load(open(os.path.join(fxd, "op-asr-transcribe-result-invalid.json"), encoding="utf-8")))


def text_issues(t):
    bad = []
    if unicodedata.normalize("NFC", t) != t:
        bad.append("not NFC")
    for c in t:
        o = ord(c)
        if (o < 0x20 and c not in "\n") or 0x7F <= o < 0xA0 or 0x202A <= o <= 0x202E or 0x2066 <= o <= 0x2069:
            bad.append("control U+%04X" % o)
        if c in "\u064a\u0643":
            bad.append("Arabic yeh/kaf")
    return bad


def transcript_ok(res, lo_us=None, hi_us=None):
    """engine_result.v1 validity + structure + text + times inside [lo, hi]"""
    if not res:
        return False, "no result"
    errs = list(V_RES.iter_errors(res))
    if errs:
        return False, "schema: " + errs[0].message[:160]
    o = res.get("output") or {}
    ws, segs = o.get("words", []), o.get("segments", [])
    ids = [w["id"] for w in ws]
    if len(set(ids)) != len(ids):
        return False, "duplicate word ids"
    last = -1
    for w in ws:
        if w["start_us"] > w["end_us"] or w["start_us"] < last:
            return False, "non-monotonic word times at " + w["id"]
        last = w["start_us"]
        if lo_us is not None and (w["start_us"] < lo_us or w["end_us"] > hi_us):
            return False, "word %s at %d..%d outside [%d, %d]" % (w["id"], w["start_us"], w["end_us"], lo_us, hi_us)
        ti = text_issues(w["text"])
        if ti:
            return False, "text %s: %s" % (w["id"], ti[0])
    segids = {s["id"] for s in segs}
    if any(w["segment_id"] not in segids for w in ws):
        return False, "word outside segments"
    return True, "%d words, %d segments" % (len(ws), len(segs))


def f32(path):
    a = array.array("f")
    with open(path, "rb") as f:
        a.frombytes(f.read())
    if sys.byteorder != "little":
        a.byteswap()
    return a


# ================================================================== references (ASR alone over clean WAVs; no Media)
rec("V00", "transcript validator accepts the accepted valid fixture and refuses the invalid one", V_SANE, "contracts/v1/fixtures/native")
ref = {}
for nm, f, st in (("ref_sp", "sp_ref.wav", 0), ("ref_sp_off", "sp_ref.wav", 12345000), ("ref_gap3", "sp_gap3_ref.wav", 0),
                  ("ref_gap15", "sp_gap15_ref.wav", 0), ("ref_gap300", "sp_gap300_ref.wav", 0), ("ref_ovl", "sp_ovl_ref.wav", 0),
                  ("ref_slice", "sp_slice_ref_20500000_55250000.wav", 20500000),
                  ("ref_slice_off", "sp_slice_off_15000000_40000000.wav", 15000000)):
    ref[nm] = run(nm, "reference", fx(f), start_us=st)
for nm, m in (("ref_sp_v16", M16), ("ref_sp_enfa", MEF)):
    ref[nm] = run(nm, "reference", fx("sp_ref.wav"), model=m)
rec("R01", "ASR references over clean WAVs (no Media): all transcribed", all(r.get("rc_transcribe") == 0 for r in ref.values()),
    ", ".join(f"{k}:{r.get('rc_transcribe')}" for k, r in ref.items()))
N_SP = FX["fixtures"]["sp_ref.wav"]["frames"]

# ================================================================== GH1/GH2 PCM + transcript identity
r = run("e01_wav", file=fx("sp_ref.wav"), compare_wav=fx("sp_ref.wav"), compare_at=0, duration_us=N_SP * 1000000 // SR)
j = job(r)
okt, dt = transcript_ok(result_of(r), 0, N_SP * 1000000 // SR)
rec("E01", "WAV through media@1 + adapter: PCM identical to the file, transcript identical to the clean reference",
    j.get("rc_transcribe") == 0 and j["compare"]["mismatches"] == 0 and j["compare"]["ref_used"] == N_SP and
    j["adapter"]["delivered"] == N_SP and j["start_us"] == 0 and same_words(words(r), words(ref["ref_sp"])) and okt and idle_ok(r),
    f"delivered {j.get('adapter', {}).get('delivered')} / {N_SP}, PCM mismatches {j.get('compare', {}).get('mismatches')}, "
    f"words {len(words(r) or [])} identical={same_words(words(r), words(ref['ref_sp']))}; {dt}")
pull_ok, pull_d = True, []
for pull in (160, 997, 4800, 480000):
    rp = run(f"e02_pull{pull}", file=fx("sp_ref.wav"), pull=pull, compare_wav=fx("sp_ref.wav"), compare_at=0)
    jp = job(rp)
    ok = jp.get("rc_transcribe") == 0 and jp["compare"]["mismatches"] == 0 and same_words(words(rp), words(ref["ref_sp"])) and \
        jp["adapter"]["max_media_request"] <= pull and idle_ok(rp)
    pull_ok &= ok
    pull_d.append(f"{pull}: {jp.get('adapter', {}).get('media_calls')} media calls, max request {jp.get('adapter', {}).get('max_media_request')}, ok={ok}")
rec("E02", "media pull sizes 160 / 997 / 4800 / 480000: identical PCM and transcript", pull_ok, "; ".join(pull_d))

r = run("e03_offset", file=fx("sp_off.mkv"), compare_wav=fx("sp_ref.wav"), compare_at=0)
j = job(r)
rec("E03", "nonzero media start (+12.345 s): start_us 12345000, PCM identical, every word time = reference + 12 345 000 us",
    j.get("rc_transcribe") == 0 and j["start_us"] == 12345000 and j["compare"]["mismatches"] == 0 and
    same_words(words(r), words(ref["ref_sp"]), 12345000) and same_words(words(r), words(ref["ref_sp_off"])) and idle_ok(r) and
    transcript_ok(result_of(r), 12345000, 12345000 + N_SP * 62)[0] if words(r) is not None else False,
    f"start_us {j.get('start_us')}, PCM mismatches {j.get('compare', {}).get('mismatches')}, words {len(words(r) or [])}")

for cid, f, exp_start, title in (("E04", "sp_aac.mp4", 600000, "AAC 48 kHz stereo in MP4 (H.264 video), audio 0.600 s after video"),
                                 ("E05", "sp_opus.webm", 0, "Opus 48 kHz in WebM")):
    if f not in FX["fixtures"]:
        rec(cid, title, False, "fixture not generated (encoder missing)")
        continue
    r = run(cid.lower() + "_lossy", file=fx(f))
    j = job(r)
    w = words(r)
    sh, n = timing_shift(words(ref["ref_sp"]), w) if w else (None, 0)
    e = wer(words(ref["ref_sp"]), w) if w else 1.0
    st = j.get("start_us", -1)
    rec(cid, title + ": start_us from the first buffer, words vs clean reference (codec effect), timing offset preserved",
        j.get("rc_transcribe") == 0 and abs(st - exp_start) <= 25000 and e <= 0.15 and sh is not None and abs(sh - exp_start) <= 40000 and
        transcript_ok(result_of(r))[0] and idle_ok(r),
        f"start_us {st} (expect ~{exp_start}), WER vs clean-PCM transcript {e:.3f}, median word shift {sh} us over {n} aligned words")

for cid, f, rf, title, exp_gaps, exp_sil in (
        ("E06", "sp_gap3.mkv", "sp_gap3_ref.wav", "3 s timestamp gap (filled by media@1)", 0, 0),
        ("E07", "sp_gap15.mkv", "sp_gap15_ref.wav", "15 s timestamp gap (> 10 s: media@1 jumps, adapter fills lazily)", 1, 15 * SR),
        ("E07b", "sp_gap300.mkv", "sp_gap300_ref.wav", "300 s timestamp gap (long discontinuity; silence generated per pull, no gap-sized buffer)", 1, 300 * SR),
        ("E08", "sp_ovl.mkv", "sp_ovl_ref.wav", "0.2 s overlapping timestamps (removed by media@1; adapter drop branch idle)", 0, 0)):
    r = run(cid.lower(), file=fx(f), compare_wav=fx(rf), compare_at=0)
    j = job(r)
    rk = {"E06": "ref_gap3", "E07": "ref_gap15", "E07b": "ref_gap300", "E08": "ref_ovl"}[cid]
    rec(cid, title + ": PCM == expected continuous timeline, transcript == reference",
        j.get("rc_transcribe") == 0 and j["compare"]["mismatches"] == 0 and j["compare"]["ref_used"] == j["compare"]["ref_frames"] and
        j["adapter"]["delivered"] == j["compare"]["ref_frames"] and j["adapter"]["gaps"] == exp_gaps and
        j["adapter"]["silence_frames"] == exp_sil and same_words(words(r), words(ref[rk])) and idle_ok(r) and
        j["adapter"]["max_held_frames"] <= 480000,
        f"delivered {j.get('adapter', {}).get('delivered')} (ref {j.get('compare', {}).get('ref_frames')}), adapter gaps "
        f"{j.get('adapter', {}).get('gaps')} silence {j.get('adapter', {}).get('silence_frames')} dropped "
        f"{j.get('adapter', {}).get('dropped_frames')}, PCM mismatches {j.get('compare', {}).get('mismatches')}")

for cid, f, rng, rk, rf in (("E09", "sp_ref.wav", (20500000, 55250000), "ref_slice", "sp_slice_ref_20500000_55250000.wav"),
                            ("E10", "sp_off.mkv", (15000000, 40000000), "ref_slice_off", "sp_slice_off_15000000_40000000.wav")):
    r = run(cid.lower() + "_range", file=fx(f), range=f"{rng[0]}:{rng[1]}", compare_wav=fx(rf), compare_at=0, duration_us=200000000)
    j = job(r)
    exp = (rng[1] - rng[0]) * SR // 1000000
    okt, dt = transcript_ok(result_of(r), rng[0], rng[1])
    rec(cid, f"requested media subrange [{rng[0]}, {rng[1]}) us of {f}: exact samples, hint, media-time words",
        j.get("rc_transcribe") == 0 and j["start_us"] == rng[0] and j["adapter"]["delivered"] == exp and j["total_frames_hint"] == exp and
        j["compare"]["mismatches"] == 0 and j["adapter"]["eos"] == 2 and same_words(words(r), words(ref[rk])) and okt and idle_ok(r),
        f"start_us {j.get('start_us')}, delivered {j.get('adapter', {}).get('delivered')} (expect {exp}), hint {j.get('total_frames_hint')}, {dt}")

# 16 kHz ramps: exact index identity (synthetic: transcript validity only, never a recognition benchmark)
ramp_bad = []
for f in ("r16_ref.wav", "r16_off.mkv", "r16_gap5.mkv", "r16_gap12.mkv", "r16_ovl.mkv"):
    m = FX["fixtures"][f]
    gl = m.get("gap_us")
    exp_sil = (gl[1] - gl[0]) * SR // 1000000 if gl else 0
    for pull in (0, 7, 4800):
        r = run(f"e11_{f.split('.')[0]}_p{pull}", file=fx(f), ramp16=1, ramp_offset=m["ramp_offset"], pull=pull)
        j = job(r)
        ok = j.get("rc_transcribe") == 0 and j["ramp16"]["mismatches"] == 0 and j["ramp16"]["silence"] == exp_sil and \
            j["adapter"]["delivered"] == m["frames"] and j["start_us"] == m["start_us"] and transcript_ok(result_of(r))[0] and idle_ok(r)
        if not ok:
            ramp_bad.append(f"{f}/p{pull}: rc {j.get('rc_transcribe')} start {j.get('start_us')} delivered {j.get('adapter', {}).get('delivered')} "
                            f"mismatch {j.get('ramp16', {}).get('mismatches')} silence {j.get('ramp16', {}).get('silence')}/{exp_sil}")
rec("E11", "16 kHz index ramps (offset 3.5 s, 5 s gap, 12 s gap, 0.2 s overlap) x pulls 0/7/4800: every sample == oracle, "
    "gaps exact silence, transcript valid", not ramp_bad, "; ".join(ramp_bad[:4]) or "15 runs exact")

# Media QA DA4 / DB1 fixtures (unmodified QA02/QA03 generator), 48 kHz stereo ramps -> 16 kHz mono
r = run("e12_clean10", file=os.path.join(A.fx, "qa_ramp10_clean.wav"), dump_pcm=os.path.join(A.out, "pcm", "clean10.f32"))
r = run("e12_clean20", file=os.path.join(A.fx, "qa_ramp20_clean.wav"), dump_pcm=os.path.join(A.out, "pcm", "clean20.f32"))
c10, c20 = f32(os.path.join(A.out, "pcm", "clean10.f32")), f32(os.path.join(A.out, "pcm", "clean20.f32"))
QA = [("overlap_ramp.mkv", c10, [2.8, 3.0], None), ("ovpart_ramp.mkv", c10, [2.995, 3.0], None),
      ("ovmulti_ramp.mkv", c10, [2.8, 3.0, 5.995, 6.0, 7.5, 8.0], None), ("ovodd_ramp.mkv", c10, [2.998, 3.0], None),
      ("ovgap_ramp.mkv", c20, [2.9, 3.0, 5.0, 17.0], (5.0, 17.0))]
db_bad, db_d = [], []
for f, clean, pts, gap in QA:
    p = os.path.join(A.qafx, f)
    if not os.path.exists(p):
        db_bad.append(f + " missing")
        continue
    for pull in ((1, 7, 333, 4800, 480000) if f == "overlap_ramp.mkv" else (7, 333, 4800, 480000)):
        nm = f"e12_{f.split('.')[0]}_p{pull}"
        r = run(nm, file=p, pull=pull, dump_pcm=os.path.join(A.out, "pcm", nm + ".f32"))
        j = job(r)
        got = f32(os.path.join(A.out, "pcm", nm + ".f32"))
        exp = array.array("f", clean)
        if gap:
            for k in range(int(gap[0] * SR), int(gap[1] * SR)):
                exp[k] = 0.0
        excl = set()
        for t in pts:
            c = int(round(t * SR))
            excl.update(range(max(0, c - 64), c + 64))
        n = min(len(got), len(exp))
        diff = [k for k in range(n) if k not in excl and got[k] != exp[k]]
        maxd = max((abs(got[k] - exp[k]) for k in diff), default=0.0)
        ok = j.get("rc_transcribe") == 0 and len(got) == len(exp) and not diff and j["start_us"] == 0 and \
            transcript_ok(result_of(r), 0, len(exp) * 62.5 + 1)[0] and idle_ok(r)
        if pull == 4800 or not ok:
            db_d.append(f"{f} p{pull}: {len(got)}/{len(exp)} frames, {len(diff)} samples differ outside +-4 ms of {pts} (max {maxd:.2e}), "
                        f"adapter gaps {j.get('adapter', {}).get('gaps')} dropped {j.get('adapter', {}).get('dropped_frames')}")
        if not ok:
            db_bad.append(nm)
rec("E12", "Media QA DA4 + DB1 overlap fixtures through adapter + ASR, every pull: 16 kHz PCM == clean-ramp reference outside "
    "+-4 ms of overlap points, no duplicated/omitted time, valid transcript", not db_bad, "; ".join(db_d[:8]) + (f"; FAILED {db_bad}" if db_bad else ""))

# ================================================================== errors: missing audio, truncated, corrupt
r = run("e13_noaudio", file=fx("video_only.mp4"))
j = job(r)
rec("E13", "video without audio: adapter open -> BBF_E_UNAVAILABLE, no transcription, idle",
    j.get("rc_open_reader") == 0 and j.get("rc_adapter") == -24 and j.get("rc_transcribe") == -1000 and idle_ok(r),
    f"reader {j.get('rc_open_reader')}, adapter {j.get('rc_adapter')} {j.get('adapter_err')}")
r = run("e14_trunc", file=fx("sp_aac_trunc.mp4"))
j = job(r)
w = words(r)
rec("E14", "truncated MP4 (faststart, 55 %): no crash; partial transcript or clean error; idle",
    r["_exit"] == 0 and (j.get("rc_transcribe") in (0, -2, -4) or j.get("rc_adapter") in (-2, -4)) and idle_ok(r) and
    (j.get("rc_transcribe") != 0 or transcript_ok(result_of(r))[0]),
    f"reader {j.get('rc_open_reader')} adapter {j.get('rc_adapter')} transcribe {j.get('rc_transcribe')} {j.get('err')}, delivered "
    f"{j.get('adapter', {}).get('delivered')} of {N_SP}, words {len(w or [])}")
r = run("e15_nomoov", file=fx("sp_aac_nomoov.mp4"))
j = job(r)
rec("E15", "truncated MP4 without moov: open refused with a status, no transcription, idle",
    r["_exit"] == 0 and j.get("rc_open_reader", 0) != 0 and idle_ok(r), f"reader {j.get('rc_open_reader')} {j.get('reader_err')}")
r = run("e16_corrupt", file=fx("sp_off_corrupt.mkv"))
j = job(r)
w = words(r)
rec("E16", "64 KiB of garbage inside an MKV: no crash; transcript or clean error; timeline still media-relative; idle",
    r["_exit"] == 0 and idle_ok(r) and (j.get("rc_transcribe") != 0 or (transcript_ok(result_of(r))[0] and j["start_us"] == 12345000)),
    f"transcribe {j.get('rc_transcribe')} {j.get('err')}, delivered {j.get('adapter', {}).get('delivered')}, gaps "
    f"{j.get('adapter', {}).get('gaps')} silence {j.get('adapter', {}).get('silence_frames')} dropped {j.get('adapter', {}).get('dropped_frames')}, "
    f"words {len(w or [])}")

# ================================================================== GH3 cancellation, failure, lifecycle
LONG = fx("sp_long.mkv")
r = run("e17_cancel_ms", file=LONG, cancel_after_ms=1500)
j = job(r)
lat = j.get("ms", {}).get("total", 0) - 1500
rec("E17", "job cancel flag after 1.5 s (progress->cancel + adapter flag): BBF_CANCELLED, no result, buffers released, idle",
    j.get("rc_transcribe") == 1 and result_of(r) is None and idle_ok(r) and lat < 1000,
    f"rc {j.get('rc_transcribe')}, job ended {lat:.0f} ms after cancel, delivered {j.get('adapter', {}).get('delivered')}")
r = run("e18_cancel_frames", file=LONG, cancel_after_frames=960000)
j = job(r)
rec("E18", "job cancel at 60 s of delivered PCM (shared flag): engine stops at its next between-pull check -> BBF_CANCELLED, no result",
    j.get("rc_transcribe") == 1 and j["engine_reads"]["frames"] == 960000 and j["engine_reads"]["last_rc"] in (0, 1) and
    result_of(r) is None and idle_ok(r),
    f"delivered {j.get('engine_reads', {}).get('frames')}, reads {j.get('engine_reads', {}).get('reads')}, last read rc "
    f"{j.get('engine_reads', {}).get('last_rc')} (0: the engine saw progress->cancel before pulling again)")
r = run("e18b_adapter_cancel", file=LONG, cancel_after_frames=960000, adapter_cancel_only=1)
j = job(r)
rec("E18b", "cancel seen only by the adapter (flag not shared with progress->cancel): next read -> BBF_CANCELLED got 0, held "
    "buffer released, engine returns BBF_CANCELLED", j.get("rc_transcribe") == 1 and j["engine_reads"]["last_rc"] == 1 and
    j["adapter"]["status"] == 1 and j["engine_reads"]["frames"] == 960000 and j["adapter"]["buffers_live"] == 0 and idle_ok(r),
    f"delivered {j.get('engine_reads', {}).get('frames')}, last read rc {j.get('engine_reads', {}).get('last_rc')}, adapter status "
    f"{j.get('adapter', {}).get('status')}, engine err {j.get('err')}")
r = run("e19_cancel_all", file=LONG, media_cancel_all_after_frames=960000)
j = job(r)
rec("E19", "media cancel_all() (process-wide) during a job: reader BBF_CANCELLED propagated by the adapter -> ASR BBF_CANCELLED",
    cyc(r).get("media_cancel_all_called") == 1 and j.get("rc_transcribe") == 1 and j["adapter"]["status"] == 1 and idle_ok(r),
    f"rc {j.get('rc_transcribe')}, adapter status {j.get('adapter', {}).get('status')}")
r = run("e20_source_error", file=LONG, fail_after_calls=6)
j = job(r)
rec("E20", "media@1 source error (BBF_E_IO injected at read_audio call 7): propagated, ASR returns BBF_E_IO with a valid error result (output null), idle",
    j.get("rc_transcribe") == -2 and (result_of(r) or {}).get("status") == "BBF_E_IO" and (result_of(r) or {}).get("output", 1) is None
    and V_RES.is_valid(result_of(r)) and j["adapter"]["status"] == -2 and idle_ok(r),
    f"rc {j.get('rc_transcribe')}, error result {(result_of(r) or {}).get('status')} output null, delivered before error "
    f"{j.get('adapter', {}).get('delivered')}")
r = run("e21_concurrent", "concurrent", file=LONG, file_b=fx("sp_ref.wav"), cancel_after_ms=800)
ja, jb = job(r), job(r, "job_b")
rec("E21", "two jobs, two readers, one Media + one ASR instance: job A cancelled by its own flag, job B unaffected (no cancel_all)",
    ja.get("rc_transcribe") == 1 and jb.get("rc_transcribe") == 0 and same_words(words({"cycles": [{"job": jb}]}), words(ref["ref_sp"])) and
    idle_ok(r), f"A rc {ja.get('rc_transcribe')}, B rc {jb.get('rc_transcribe')} identical={same_words(words({'cycles': [{'job': jb}]}), words(ref['ref_sp']))}")
r = run("e22_cycles", "cycles", file=fx("sp_ref.wav"), cycles=5)
cs = r.get("cycles", [])
okc = len(cs) == 5 and all(c.get("job", {}).get("rc_transcribe") == 0 and c["active_work_after"] == {"media": 0, "asr": 0} and
                           c["rc_unload_media"] == 0 and c["rc_unload_asr"] == 0 and c["media_still_mapped"] == 0 and
                           c["asr_still_mapped"] == 0 and c["runtime_still_mapped"] == 1 and
                           same_words(words({"cycles": [c]}), words(ref["ref_sp"])) for c in cs)
pv = [round(c["mem_after_jobs"]["private"] / 2**20, 1) for c in cs] if cs else []
rec("E22", "5 x (load Media + ASR, transcribe, unload) in one process: identical transcripts, active_work 0, modules unmapped, "
    "runtime.ffmpeg-min stays pinned", okc and r.get("runtime_dlls_pinned", 0) >= 5,
    f"{len(cs)} cycles, runtime DLLs pinned {r.get('runtime_dlls_pinned')}, private MB after each job {pv}")
for cid, m, rk in (("E23a", M16, "ref_sp_v16"), ("E23b", MEF, "ref_sp_enfa")):
    r = run(cid.lower(), file=fx("sp_ref.wav"), model=m)
    j = job(r)
    eng = (result_of(r) or {}).get("output", {}).get("engine", {})
    rec(cid, f"pinned model {m} through the adapter: transcript identical to its clean reference",
        j.get("rc_transcribe") == 0 and eng.get("package_id") == m and same_words(words(r), words(ref[rk])) and idle_ok(r),
        f"package {eng.get('package_id')} {eng.get('package_version')}, words {len(words(r) or [])}")

# ================================================================== GH6 performance (separate from component benchmarks)
perf = {}
if not A.quick:
    for nm, f in (("p_long_pcm", LONG), ("p_long_aac", fx("sp_long_aac.mp4"))):
        r = run(nm, file=f, duration_us=1200000000)
        j = job(r)
        c = cyc(r)
        perf[nm] = {"rc": j.get("rc_transcribe"), "audio_s": (j.get("adapter", {}).get("delivered", 0)) / SR,
                    "load_media_ms": c.get("ms_load_media"), "load_asr_ms": c.get("ms_load_asr"), "pin_ms": r.get("ms_runtime_pin"),
                    "open_reader_ms": j.get("ms", {}).get("open_reader"), "adapter_open_ms": j.get("ms", {}).get("adapter_open"),
                    "media_decode_ms": j.get("ms", {}).get("media_decode"), "transcribe_ms": j.get("ms", {}).get("transcribe"),
                    "first_progress_ms": j.get("ms", {}).get("first_progress"),
                    "peak_ws_mb": round(c.get("mem_after_jobs", {}).get("peak_working_set", 0) / 2**20, 1),
                    "peak_private_mb": round(c.get("mem_after_jobs", {}).get("peak_private", 0) / 2**20, 1),
                    "max_held_frames": j.get("adapter", {}).get("max_held_frames"), "words": len(words(r) or [])}
        a = perf[nm]
        if a["audio_s"]:
            a["rtf_total"] = round(j.get("ms", {}).get("total", 0) / 1000 / a["audio_s"], 5)
            a["rtf_media"] = round((a["media_decode_ms"] or 0) / 1000 / a["audio_s"], 5)
            a["rtf_asr"] = round(((a["transcribe_ms"] or 0) - (a["media_decode_ms"] or 0)) / 1000 / a["audio_s"], 5)
    rb = run("p_long_asr_only", "reference", fx("sp_long_ref.wav"))
    perf["p_long_asr_only"] = {"rc": rb.get("rc_transcribe"), "audio_s": (rb.get("frames") or 0) / SR, "transcribe_ms": rb.get("ms_transcribe"),
                               "load_asr_ms": rb.get("ms_load_asr"), "load_media_ms": None, "open_reader_ms": None, "first_progress_ms": None,
                               "peak_ws_mb": None, "peak_private_mb": None, "max_held_frames": 0, "words": len(words(rb) or []),
                               "rtf_total": round((rb.get("ms_transcribe") or 0) / 1000 / 1200, 5)}
    okp = all(v["rc"] == 0 and v["audio_s"] >= 1199 and (v["max_held_frames"] or 0) <= 480000 for v in perf.values())
    base = perf["p_long_asr_only"]["rtf_total"] or 1
    same_long = same_words(words(runs["p_long_pcm"]), words(rb))
    rec("P02", "integration overhead vs ASR alone on the same 20 min PCM (clean WAV, no Media): ratio and identical transcript",
        same_long and perf["p_long_pcm"].get("rtf_total", 9) / base <= 1.15,
        f"e2e PCM-MKV RTF {perf['p_long_pcm'].get('rtf_total')} / ASR-only {base} = {perf['p_long_pcm'].get('rtf_total', 0) / base:.3f}; "
        f"AAC-MP4 {perf['p_long_aac'].get('rtf_total', 0) / base:.3f}; transcript identical={same_long} ({perf['p_long_pcm']['words']} words)")
    rec("P01", "20 min PCM-MKV and AAC-MP4 end to end: complete, bounded (<= one 30 s media buffer held), timing per stage",
        okp, "; ".join(f"{k}: RTF {v.get('rtf_total')} (media {v.get('rtf_media')}, asr {v.get('rtf_asr')}), peak WS {v['peak_ws_mb']} MB"
                       for k, v in perf.items() if k != "p_long_asr_only"))

json.dump({"results": results, "perf": perf, "fixtures": FX.get("generator")}, open(os.path.join(A.out, "results.json"), "w",
          encoding="utf-8"), indent=1, ensure_ascii=False)
with open(os.path.join(A.out, "results.md"), "w", encoding="utf-8") as f:
    f.write("| Case | Result | Title | Details |\n|---|---|---|---|\n")
    for x in results:
        f.write(f"| {x['id']} | {x['status']} | {x['title']} | {x['details'].replace('|', '/')} |\n")
    if perf:
        f.write("\n| Run | audio s | RTF total | RTF media | RTF asr | load media ms | load asr ms | open ms | first progress ms | peak WS MB | peak private MB |\n"
                "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|\n")
        for k, v in perf.items():
            f.write(f"| {k} | {v['audio_s']:.1f} | {v.get('rtf_total')} | {v.get('rtf_media')} | {v.get('rtf_asr')} | {v.get('load_media_ms')} | "
                    f"{v['load_asr_ms']} | {v['open_reader_ms']} | {v['first_progress_ms']} | {v['peak_ws_mb']} | {v['peak_private_mb']} |\n")
n_fail = sum(1 for x in results if x["status"] != "PASS")
print(f"e2e: {len(results) - n_fail} PASS, {n_fail} FAIL")
sys.exit(1 if n_fail else 0)
