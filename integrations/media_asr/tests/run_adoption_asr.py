#!/usr/bin/env python3
"""PH06-GH02 Stage 2: ASR adoption + Media->PCM->ASR over the PRODUCT host path (Windows CI; engineering test trust).

    run_adoption_asr.py --host ph_e2e.exe --pins pins.json --dist MEDIA_DIST --dist ASR_DIST [--accepted-asr DIR]
                        --fx GH_FIXTURES --out DIR

One package-manager root installed once by `ph_e2e install` (runtime.ffmpeg-min 8.1.4-bb.4, module.media 1.1.1,
module.asr 1.1.0 and the three UNCHANGED model packages), every case in its own process. asr@1 is called only through
bbf_host_engine_call (host request/result schema validation, signed-operation dispatch, quarantine), models are reached
only through the host asset services (exact PackagePin when the request carries model_pin). Expected values: the
PH06-GH01 fixtures and criteria (ASR-alone reference over the clean WAV, through the same host; identical words and
microsecond times on lossless paths, offsets exact, lossy WER <= 0.15 and timing within 40 ms).
  T00-T03  install / refusal of the pre-1.5 identity / binding / list_models / pinned model identity and its errors
  T04-T09  transcript identity (WAV, +12.345 s, gaps 3/15/300 s, overlap, subranges, lossy, alternative models)
  T10-T13  cancellation (job flag, per-reader), errors, concurrent jobs, lifecycle + model lease release, quarantine
  T03c     (PH06-GH-R03 B-1) stable model_pin: the pins are the ISSUED manifests recorded in pins.json (run 48585386164),
           not values read from this run; this run's model packages must reproduce them and every pinned run uses them
  T14      (N-2) model removal while the loaded asr@1 instance holds its lease: BBF_E_BUSY, version kept; after unload the
           removal succeeds and the same exact pin is refused (never substituted)
  T15      same-version conflicting bytes: a validly re-signed different manifest under module.media 1.1.1 / a model
           version is refused by the 1.5.0 package manager (BBF_E_CONFLICT) and by check_issued.py
  P01      20 min performance: product-host Media->ASR vs ASR alone over the same PCM (overhead), resources
"""
import argparse, array, difflib, hashlib, json, os, statistics, struct, subprocess, sys, time

SR = 16000
OK, CANCELLED, E_IO, E_FORMAT, E_NOT_FOUND, E_VERIFY, E_UNAVAILABLE = 0, 1, -2, -4, -3, -5, -24
M15, M16, MEF = "bb.asr.fa.shenava-rizeh-v1.5", "bb.asr.fa.shenava-rizeh-v1.6", "bb.asr.fa.tinyasr-en-fa"
VER = {M15: "1.5.0", M16: "1.6.0", MEF: "2026.12.5"}
ap = argparse.ArgumentParser()
for k in ("host", "pins", "fx", "out"):
    ap.add_argument("--" + k, required=True)
ap.add_argument("--dist", action="append", required=True)
ap.add_argument("--accepted-asr")
A = ap.parse_args()
os.makedirs(os.path.join(A.out, "runs"), exist_ok=True)
os.makedirs(os.path.join(A.out, "pcm"), exist_ok=True)
ROOT = os.path.join(A.out, "pkgroot")
FX = json.load(open(os.path.join(A.fx, "fixtures.json"), encoding="utf-8"))
PINS = json.load(open(A.pins, encoding="utf-8"))
ISSUED = {p["id"]: p for p in PINS["issued"]["packages"]}
results, runs = [], {}


def rec(cid, title, ok, details=""):
    st = "PASS" if ok else "FAIL"
    results.append({"id": cid, "title": title, "status": st, "details": details})
    print(f"{st} {cid:<4} {title} -- {details}", flush=True)


def fx(name):
    return os.path.join(A.fx, name)


def msha(pid):
    for d in A.dist:
        p = os.path.join(d, "packages", pid, f"{pid}-{VER[pid]}.manifest.json")
        if os.path.exists(p):
            return hashlib.sha256(open(p, "rb").read()).hexdigest()
    return None


def pin(pid):
    """exact PackagePin from the ISSUED identity in pins.json (a pin taken by an earlier workflow), never from this run"""
    assert ISSUED[pid]["version"] == VER[pid]
    return {"model": pid, "model_version": VER[pid], "model_sha": ISSUED[pid]["manifest_sha256"]}


def run(name, mode="transcribe", file=None, root=ROOT, timeout=3600, **kw):
    out = os.path.join(A.out, "runs", name + ".json")
    cmd = [A.host, mode, "--root", root, "--pins", A.pins, "--out", out]
    if file:
        cmd += ["--file", file]
    for k, v in kw.items():
        for x in (v if isinstance(v, (list, tuple)) else [v]):
            cmd += ["--" + k.replace("_", "-"), str(x)]
    t0 = time.time()
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
        rc, tail = p.returncode, (p.stdout + p.stderr)[-2000:]
    except subprocess.TimeoutExpired:
        rc, tail = "timeout", ""
    wall = time.time() - t0
    try:
        r = json.load(open(out, encoding="utf-8"))
    except Exception as e:  # noqa: BLE001
        r = {"error": f"no report: {e}", "exit": rc, "tail": tail}
    r["_exit"], r["_wall_s"], r["_cmd"] = rc, round(wall, 3), " ".join(cmd)
    runs[name] = r
    print(f"  run {name}: exit {rc} in {wall:.1f} s", flush=True)
    return r


def cyc(r, i=0):
    c = r.get("cycles") or []
    return c[i] if len(c) > i else {}


def job(r, k="job", i=0):
    return cyc(r, i).get(k) or {}


def result_of(r, k="job"):
    if r.get("mode") in ("reference", "list"):
        return r.get("result")
    return job(r, k).get("result")


def words(r, k="job"):
    res = result_of(r, k)
    if not res or not res.get("output"):
        return None
    return [(w["text"], w["start_us"], w["end_us"]) for w in res["output"].get("words", [])]


def same_words(a, b, shift=0):
    if a is None or b is None or len(a) != len(b) or not a:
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
    sm = difflib.SequenceMatcher(a=[w[0] for w in ref], b=[w[0] for w in hyp], autojunk=False)
    ds = [hyp[b0 + k][1] - ref[a0 + k][1] for a0, b0, n in sm.get_matching_blocks() for k in range(n)]
    return (statistics.median(ds) if ds else None), len(ds)


def in_range(r, lo, hi, k="job"):
    w = words(r, k) or []
    return all(lo <= s <= e <= hi for _, s, e in w)


def idle_ok(r, i=0):
    """both modules drained and unloaded through the host, ASR's model lease released by destroy(), DLLs unmapped,
    process-pinned runtime kept"""
    c = cyc(r, i)
    u, m = c.get("unload_check", {}), c.get("mapping_after_unload", {})
    return (u.get("jobs_active") == 0 and u.get("module_work") == 0 and c.get("rc_unload_media") in ("BBF_OK", "already_unloaded")
            and c.get("rc_unload_asr") == "BBF_OK" and c.get("model_leases_after_unload") == 0 and c.get("asr_module_mapped") == 0
            and m.get("media_module_mapped") == 0 and m.get("runtime_from_store") == 1)


def final_rc(j):
    for k in ("rc_engine", "rc_adapter", "rc_open_reader"):
        if j.get(k) not in (None, -1000):
            return j.get(k)
    return None


def write_wav_f32(path, f32bytes):
    with open(path, "wb") as f:
        n = len(f32bytes)
        f.write(b"RIFF" + struct.pack("<I", 36 + n) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 3, 1, SR, SR * 4, 4, 32))
        f.write(b"data" + struct.pack("<I", n) + f32bytes)


# ================================================================== T00-T03 install, binding, list, pins
r = run("t00_install", "install", dist=A.dist, **({"accepted_asr": A.accepted_asr} if A.accepted_asr else {}))
imp = {f"{x['id']}@{x['version']}": x["rc"] for x in r.get("imports", [])}
want = ["runtime.ffmpeg-min@8.1.4-bb.4", "module.media@1.1.1", "module.asr@1.1.0", f"{M15}@1.5.0", f"{MEF}@2026.12.5", f"{M16}@1.6.0"]
acc = r.get("accepted_module_asr_1_0_1", {})
rec("T00", "module.asr 1.1.0 and the unchanged model packages install through the 1.5.0 package manager (optional packages, "
    "local import only); accepted pre-1.5 module.asr 1.0.1 refused",
    all(imp.get(k) == "BBF_OK" for k in want) and (not A.accepted_asr or acc.get("rc") not in (None, "BBF_OK")),
    f"{imp}; 1.0.1 -> {acc.get('rc')} ({(acc.get('message') or '')[:140]})")
b = r.get("asr_binding") or {}
prov = (b.get("provides") or [{}])[0] if isinstance(b, dict) else {}
rec("T01", "signed asr binding: asr@1 operations transcribe + list_models, feature pinned_model, consumes asr-model",
    prov.get("id") == "asr@1" and "pinned_model" in (prov.get("features") or []) and "asr-model" in (b.get("consumes") or []),
    json.dumps(b)[:300])
r = run("t01_list", "list")
ms = {m["package_id"]: m["package_version"] for m in ((r.get("result") or {}).get("output") or {}).get("models", [])}
rec("T02", "list_models through the host asset services: exactly the three installed packs at their active versions",
    r.get("rc") == OK and ms == VER and r.get("model_leases_after_unload") in (0, -1), f"rc {r.get('rc')} models {ms}")

ref = {}
for nm, f, st in (("ref_sp", "sp_ref.wav", 0), ("ref_sp_off", "sp_ref.wav", 12345000), ("ref_gap3", "sp_gap3_ref.wav", 0),
                  ("ref_gap15", "sp_gap15_ref.wav", 0), ("ref_gap300", "sp_gap300_ref.wav", 0), ("ref_ovl", "sp_ovl_ref.wav", 0),
                  ("ref_slice", "sp_slice_ref_20500000_55250000.wav", 20500000),
                  ("ref_slice_off", "sp_slice_off_15000000_40000000.wav", 15000000)):
    ref[nm] = run(nm, "reference", fx(f), start_us=st, **pin(M15))
for nm, m in (("ref_sp_v16", M16), ("ref_sp_enfa", MEF)):
    ref[nm] = run(nm, "reference", fx("sp_ref.wav"), **pin(m))
rec("T03", "ASR-alone references through the host (clean WAVs, exact model pins): all transcribed; model lease held while "
    "loaded and released at unload", all(x.get("rc") == OK and words(x) for x in ref.values()) and
    all(x.get("model_leases_loaded", 0) >= 1 and x.get("model_leases_after_unload") == 0 for x in ref.values()),
    ", ".join(f"{k}:{x.get('rc')}/{len(words(x) or [])}w" for k, x in ref.items()))
bad = []
x = run("t03_badsha", "reference", fx("sp_ref.wav"), model=M15, model_version="1.5.0", model_sha="0" * 64)
if x.get("rc") not in (E_VERIFY, E_NOT_FOUND) or x.get("result", {}) and (x.get("result") or {}).get("output"):
    bad.append(f"wrong manifest sha -> {x.get('rc')}")
x = run("t03_badver", "reference", fx("sp_ref.wav"), model=M15, model_version="1.4.0", model_sha=msha(M15))
if x.get("rc") != E_NOT_FOUND:
    bad.append(f"version not installed -> {x.get('rc')}")
x = run("t03_unknown", "reference", fx("sp_ref.wav"), model="bb.asr.fa.not-installed")
if x.get("rc") not in (E_UNAVAILABLE, E_NOT_FOUND, -15):
    bad.append(f"unknown model -> {x.get('rc')}")
x = run("t03_active", "reference", fx("sp_ref.wav"), model=M15)
if not (x.get("rc") == OK and same_words(words(x), words(ref["ref_sp"]))):
    bad.append(f"active (unpinned) -> {x.get('rc')} identical={same_words(words(x), words(ref['ref_sp']))}")
rec("T03b", "pinned model identity: wrong manifest SHA-256 -> VERIFY/NOT_FOUND, missing version -> NOT_FOUND, unknown package -> "
    "UNAVAILABLE/NOT_FOUND (never substituted); unpinned uses the active version with identical output", not bad, "; ".join(bad) or "4 controls")

sbad = []
for m in (M15, M16, MEF):
    if msha(m) != ISSUED[m]["manifest_sha256"]:
        sbad.append(f"{m}: this run {msha(m)} != issued {ISSUED[m]['manifest_sha256']}")
rec("T03c", "stable model_pin across independent CI executions: the three model packages of this run reproduce the issued "
    "manifests (run 48585386164); every pinned run of this acceptance uses the pins recorded in pins.json", not sbad and
    all(x.get("rc") == OK for x in ref.values()),
    "; ".join(sbad) or ", ".join(f"{m.split('.')[-1]} {ISSUED[m]['manifest_sha256'][:12]}" for m in (M15, M16, MEF)))

# ================================================================== T04-T09 Media -> PCM -> ASR transcript identity
N_SP = FX["fixtures"]["sp_ref.wav"]["frames"]
r = run("t04_wav", file=fx("sp_ref.wav"), compare_wav=fx("sp_ref.wav"), compare_at=0, duration_us=N_SP * 1000000 // SR, **pin(M15))
j = job(r)
rec("T04", "WAV through host media@1 -> adapter -> host asr@1 (pinned v1.5): PCM identical, transcript identical to the reference",
    j.get("rc_engine") == OK and j["compare"]["mismatches"] == 0 and j["adapter"]["delivered"] == N_SP and
    same_words(words(r), words(ref["ref_sp"])) and idle_ok(r),
    f"rc {j.get('rc_engine')} words {len(words(r) or [])} identical={same_words(words(r), words(ref['ref_sp']))} idle={idle_ok(r)} {j.get('err', '')[:120]}")
r = run("t05_offset", file=fx("sp_off.mkv"), compare_wav=fx("sp_ref.wav"), compare_at=0, **pin(M15))
j = job(r)
rec("T05", "+12.345 s media start: start_us 12345000, every word time = reference + 12 345 000 us",
    j.get("rc_engine") == OK and j["start_us"] == 12345000 and same_words(words(r), words(ref["ref_sp"]), 12345000) and
    same_words(words(r), words(ref["ref_sp_off"])) and idle_ok(r), f"start_us {j.get('start_us')} words {len(words(r) or [])}")
gbad = []
for cid, f, rf, rk in (("t06_gap3", "sp_gap3.mkv", "sp_gap3_ref.wav", "ref_gap3"), ("t06_gap15", "sp_gap15.mkv", "sp_gap15_ref.wav", "ref_gap15"),
                       ("t06_gap300", "sp_gap300.mkv", "sp_gap300_ref.wav", "ref_gap300"), ("t06_ovl", "sp_ovl.mkv", "sp_ovl_ref.wav", "ref_ovl")):
    r = run(cid, file=fx(f), compare_wav=fx(rf), compare_at=0, **pin(M15))
    j = job(r)
    if not (j.get("rc_engine") == OK and j["compare"]["mismatches"] == 0 and same_words(words(r), words(ref[rk])) and idle_ok(r)):
        gbad.append(f"{f}: rc {j.get('rc_engine')} mism {j.get('compare', {}).get('mismatches')} same {same_words(words(r), words(ref[rk]))}")
rec("T06", "gaps 3/15/300 s and overlap: transcript identical to the reference over the expected continuous timeline", not gbad,
    "; ".join(gbad) or "4 runs identical")
sbad = []
for cid, f, rng, rk in (("t07_slice", "sp_ref.wav", (20500000, 55250000), "ref_slice"), ("t07_slice_off", "sp_off.mkv", (15000000, 40000000), "ref_slice_off")):
    r = run(cid, file=fx(f), range=f"{rng[0]}:{rng[1]}", duration_us=200000000, **pin(M15))
    j = job(r)
    if not (j.get("rc_engine") == OK and j["start_us"] == rng[0] and same_words(words(r), words(ref[rk])) and in_range(r, rng[0], rng[1]) and idle_ok(r)):
        sbad.append(f"{f}: rc {j.get('rc_engine')} start {j.get('start_us')} same {same_words(words(r), words(ref[rk]))}")
rec("T07", "seeked subranges: media-time words identical to the slice references, inside the range", not sbad, "; ".join(sbad) or "2 runs identical")
lbad = []
for f, exp_start in (("sp_aac.mp4", 600000), ("sp_opus.webm", 0)):
    r = run("t08_" + f.split(".")[0], file=fx(f), **pin(M15))
    j, w = job(r), words(r)
    sh, n = timing_shift(words(ref["ref_sp"]), w) if w else (None, 0)
    e = wer(words(ref["ref_sp"]), w) if w else 1.0
    lbad.append(f"{f}: WER {e:.3f} shift {sh} us/{n}w")
    if not (j.get("rc_engine") == OK and e <= 0.15 and sh is not None and abs(sh - exp_start) <= 40000 and idle_ok(r)):
        lbad.append("FAIL")
rec("T08", "lossy AAC (audio +0.6 s) / Opus: WER vs clean-PCM transcript <= 0.15 (codec effect), timing offset preserved within 40 ms",
    "FAIL" not in lbad, "; ".join(lbad))
abad = []
for m, rk in ((M16, "ref_sp_v16"), (MEF, "ref_sp_enfa")):
    r = run("t09_" + m.split(".")[-1], file=fx("sp_ref.wav"), **pin(m))
    if not (job(r).get("rc_engine") == OK and same_words(words(r), words(ref[rk])) and idle_ok(r)):
        abad.append(f"{m}: rc {job(r).get('rc_engine')}")
rec("T09", "installed package selection: pinned v1.6 and tinyasr-en-fa each give the transcript of their own reference", not abad,
    "; ".join(abad) or "2 models identical")

# ================================================================== T10-T13 cancellation, errors, concurrency, lifecycle
r = run("t10_flag", file=fx("sp_long.mkv"), cancel_after_frames=30 * SR, **pin(M15))
j = job(r)
ok1 = j.get("rc_engine") == CANCELLED and not (j.get("result") or {}).get("output") and idle_ok(r)
r2 = run("t10_reader", file=fx("sp_long_aac.mp4"), pull=48000, reader_cancel_after_frames=30 * SR, **pin(M15))
j2 = job(r2)
ok2 = j2.get("cancel", {}).get("per_reader_rc") == OK and j2.get("rc_engine") == CANCELLED and \
    0 <= j2.get("cancel", {}).get("ms_cancel_to_end", 1e9) <= 1000 and idle_ok(r2)
rec("T10", "cancellation during transcription: job flag (adapter + progress->cancel) and per-reader media@1 cancel -> BBF_CANCELLED, "
    "no transcript, both modules drain and unload, model lease released", ok1 and ok2,
    f"flag {j.get('rc_engine')}; per-reader gate {j2.get('cancel', {}).get('per_reader_rc')} rc {j2.get('rc_engine')} "
    f"cancel->end {j2.get('cancel', {}).get('ms_cancel_to_end')} ms")
ebad = []
r = run("t11_noaudio", file=fx("video_only.mp4"), **pin(M15))
if job(r).get("rc_adapter") != E_UNAVAILABLE:
    ebad.append(f"no audio -> adapter {job(r).get('rc_adapter')}")
for f in ("sp_aac_trunc.mp4", "sp_aac_nomoov.mp4", "sp_off_corrupt.mkv"):
    r = run("t11_" + f.split(".")[0], file=fx(f), **pin(M15))
    if r.get("_exit") != 0 or final_rc(job(r)) not in (OK, E_FORMAT, E_IO, E_UNAVAILABLE):
        ebad.append(f"{f} -> {final_rc(job(r))} exit {r.get('_exit')}")
r = run("t11_ioerr", file=fx("sp_ref.wav"), fail_after_calls=5, pull=4800, **pin(M15))
if job(r).get("rc_engine") != E_IO or not idle_ok(r):
    ebad.append(f"injected IO -> {job(r).get('rc_engine')}")
rec("T11", "errors: no audio -> UNAVAILABLE; truncated/unopenable/corrupt -> partial/FORMAT, no crash; injected media BBF_E_IO "
    "propagated by asr@1 (validated error result)", not ebad, "; ".join(ebad) or "5 controls")
r = run("t12_concurrent", file=fx("sp_long_aac.mp4"), file_b=fx("sp_ref.wav"), pull=48000, reader_cancel_after_frames=30 * SR, **pin(M15))
ja, jb = job(r), job(r, "job_b")
rec("T12", "two concurrent transcription jobs on one host: A cancelled per reader, B's transcript identical to the reference",
    final_rc(ja) == CANCELLED and jb.get("rc_engine") == OK and same_words(words(r, "job_b"), words(ref["ref_sp"])) and idle_ok(r),
    f"A {final_rc(ja)}, B {jb.get('rc_engine')} identical={same_words(words(r, 'job_b'), words(ref['ref_sp']))}")
r = run("t13_cycles", file=fx("sp_ref.wav"), cycles=3, **pin(M15))
cs = r.get("cycles") or []
okc = len(cs) == 3 and all((c.get("job") or {}).get("rc_engine") == OK for c in cs) and all(idle_ok(r, i) for i in range(3)) and \
    all(same_words([(w["text"], w["start_us"], w["end_us"]) for w in (((c.get("job") or {}).get("result") or {}).get("output") or {}).get("words", [])],
                   words(ref["ref_sp"])) for c in cs)
rec("T13", "3 x (require media+asr -> transcribe -> unload both): identical transcripts, model lease held while loaded and 0 after, "
    "both DLLs unmapped, runtime process-pinned", okc,
    f"leases {[c.get('model_leases_loaded') for c in cs]}->{[c.get('model_leases_after_unload') for c in cs]}, "
    f"asr {[c.get('rc_unload_asr') for c in cs]}, quarantined {[(c.get('asr') or {}).get('quarantined') for c in cs]}")
rec("T13b", "no quarantine: every asr@1 result of this run passed the host's schema/echo validation",
    all((cyc(x, i).get(k) or {}).get("quarantined", 0) == 0 for x in runs.values() for i in range(len(x.get("cycles") or []))
        for k in ("asr", "asr_after_unload"))
    and all((x.get("asr") or {}).get("quarantined", 0) == 0 for x in runs.values()), "quarantine counters 0 across all runs")

# ================================================================== T14-T15 (PH06-GH-R03 targeted regressions)
import shutil  # noqa: E402
N2 = os.path.join(A.out, "pkgroot_n2")
shutil.rmtree(N2, ignore_errors=True)
shutil.copytree(ROOT, N2)
r = run("t14_lease_remove", "leaseremove", fx("sp_ref.wav"), root=N2, **pin(M16))
w, a2, pr = r.get("remove_while_leased") or {}, r.get("remove_after_unload") or {}, r.get("pinned_after_removal") or {}
rec("T14", "model removal while leased: BBF_E_BUSY with the version kept and the lease held; after unload (lease 0) the removal "
    "succeeds and the same exact pin is refused, never substituted",
    r.get("rc_transcribe") == OK and r.get("model_leases_loaded", 0) >= 1 and w.get("rc") == "BBF_E_BUSY" and
    w.get("active_after") == VER[M16] and r.get("model_leases_after_unload") == 0 and a2.get("rc") == "BBF_OK" and
    pr.get("rc") in (E_NOT_FOUND, E_UNAVAILABLE, E_VERIFY) and not pr.get("has_output"),
    f"leased {r.get('model_leases_loaded')} remove -> {w.get('rc')} (active {w.get('active_after')}); after unload leases "
    f"{r.get('model_leases_after_unload')} remove -> {a2.get('rc')}; pinned after removal -> {pr.get('rc')}")

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "engines", "asr", "packaging"))
import ed25519_ref  # noqa: E402
SEEDS = {"test-g-media-native": b"blueberry.test-fixture.g-media.native.v1 (public seed, test signing only)",
         "test-h-asr-model": b"blueberry.test-fixture.h-asr.model.v1 (public seed, test signing only)"}
CONF = os.path.join(A.out, "conflict")
shutil.rmtree(CONF, ignore_errors=True)
cbad, cdet = [], []
for pid, ver in (("module.media", "1.1.1"), (M15, VER[M15])):
    src = None
    for d in A.dist:
        q = os.path.join(d, "packages", pid, f"{pid}-{ver}.manifest.json")
        if os.path.exists(q):
            src = os.path.dirname(q)
    if not src:
        cbad.append(f"{pid} not in dist")
        continue
    m = json.load(open(os.path.join(src, f"{pid}-{ver}.manifest.json"), encoding="utf-8"))
    m["description"] = m.get("description", "") + " [R03 same-version conflict probe]"
    mb = (json.dumps(m, indent=1, ensure_ascii=False) + "\n").encode("utf-8")
    kid = json.load(open(os.path.join(src, f"{pid}-{ver}.manifest.json.sig")))["key_id"]
    seed = hashlib.sha256(SEEDS[kid]).digest()
    sig = (json.dumps({"alg": "ed25519", "key_id": kid, "sig": ed25519_ref.sign(seed, b"blueberry.package-manifest.v1\n" + mb).hex()}) + "\n").encode()
    od = os.path.join(CONF, "packages", pid)
    os.makedirs(od, exist_ok=True)
    open(os.path.join(od, f"{pid}-{ver}.manifest.json"), "wb").write(mb)
    open(os.path.join(od, f"{pid}-{ver}.manifest.json.sig"), "wb").write(sig)
    shutil.copyfile(os.path.join(src, f"{pid}-{ver}.zip"), os.path.join(od, f"{pid}-{ver}.zip"))
    r = run("t15_conflict_" + pid.split(".")[-1], "conflict", root=N2 if pid == "module.media" else ROOT, dist=CONF, pkg=pid, pkg_version=ver)
    imp = r.get("import") or {}
    cdet.append(f"{pid}@{ver} -> {imp.get('rc')} (active {r.get('active_after')})")
    if imp.get("rc") != "BBF_E_CONFLICT" or r.get("active_after") != ver:
        cbad.append(cdet[-1])
ci = subprocess.run([sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "packaging", "check_issued.py"),
                     "--pins", A.pins, "--dist", CONF], capture_output=True, text=True)
cdet.append(f"check_issued exit {ci.returncode}")
if ci.returncode == 0:
    cbad.append("check_issued accepted the conflicting copies")
rec("T15", "same-version conflicting bytes (validly re-signed, different manifest) are refused: package manager BBF_E_CONFLICT "
    "with the issued version kept, and check_issued.py refuses them", not cbad, "; ".join(cdet))

# ================================================================== P01 performance (20 min)
p = run("p01_pcm", "pcm", fx("sp_long.mkv"), dump_pcm=os.path.join(A.out, "pcm", "long.f32"))
pw = os.path.join(A.out, "pcm", "long_ref.wav")
if os.path.exists(os.path.join(A.out, "pcm", "long.f32")):
    write_wav_f32(pw, open(os.path.join(A.out, "pcm", "long.f32"), "rb").read())
ra = run("p01_ref", "reference", pw, **pin(M15))
rm = run("p01_media", file=fx("sp_long.mkv"), **pin(M15))
jm = job(rm)
dur = job(p).get("adapter", {}).get("delivered", 0) / SR
rtf_a = (ra.get("ms") or 0) / 1000 / dur if dur else None
rtf_m = (jm.get("ms", {}).get("engine") or 0) / 1000 / dur if dur else None
ovh = rtf_m / rtf_a if rtf_a and rtf_m else None
rec("P01", "20 min: product-host Media->ASR transcript identical to ASR alone over the same PCM; overhead <= 1.10x (GH01: 1.003x)",
    ra.get("rc") == OK and jm.get("rc_engine") == OK and same_words(words(rm), words(ra)) and ovh is not None and ovh <= 1.10 and idle_ok(rm),
    f"{dur:.0f} s audio, RTF alone {rtf_a and round(rtf_a, 5)}, via Media {rtf_m and round(rtf_m, 5)}, overhead {ovh and round(ovh, 4)}x, "
    f"peak WS {round(rm.get('mem_end', {}).get('peak_working_set', 0) / 1048576)} MiB")

json.dump({"results": results, "runs": runs}, open(os.path.join(A.out, "results.json"), "w"), indent=1)
with open(os.path.join(A.out, "results.md"), "w", encoding="utf-8") as f:
    npass = sum(x["status"] == "PASS" for x in results)
    f.write(f"# PH06-GH02 ASR adoption + Media->PCM->ASR (product host) - {npass}/{len(results)} PASS\n\n| Case | Status | Title | Details |\n|---|---|---|---|\n")
    for x in results:
        f.write(f"| {x['id']} | {x['status']} | {x['title']} | {x['details'].replace('|', '/')[:400]} |\n")
print(f"RESULT {sum(x['status'] == 'PASS' for x in results)}/{len(results)} PASS")
sys.exit(0 if all(x["status"] == "PASS" for x in results) else 1)
