#!/usr/bin/env python3
"""PH06-GH02 Media adoption acceptance over the PRODUCT host path (Windows CI; engineering test trust only).

    run_adoption.py --host ph_e2e.exe --pins pins.json --dist DIST --accepted ACCEPTED_ART --fx GH_FIXTURES
                    --qafx QA_FIXTURES --out DIR [--stage media]

Every case runs in its own process against one package-manager root installed once by `ph_e2e install` (real
D-PACKAGES test-trust build, real trust gate, real host; nothing loaded by path). Case ids:
  A00-A02  install of the new immutable identities, refusal of the pre-1.5 identities, signed binding, load-time runtime
           leased and mapped from the verified store BEFORE the module, generation/state facts
  M01-M12  PCM identity through the host-loaded media@1 + bb_mpcm (fixtures and expected values of PH06-GH01, unchanged:
           WAV, +12.345 s start, gaps 3/15/300 s, overlap, subranges (seek), 16 kHz ramps x pulls, Media QA DA4/DB1)
  M13-M16  missing audio / truncated / unopenable / corrupt / injected I/O error
  C01-C06  cancellation: job flag, per-reader cancel inside a 30 s pull (host-gated media@1.cancel), flag-only control,
           concurrent readers (one cancelled per reader, the other byte-identical), process-wide stop, sticky cancel;
           C06 (PH06-GH-R03 N-1, F-GH02-1 on Windows): process-wide stop landing while media@1.open() is held inside the
           engine's FFmpeg file open (exclusive oplock on the source) -> BBF_CANCELLED; control without cancel -> BBF_OK
  L01-L04  lifecycle: 5 load/use/unload cycles (module unmapped, process-pinned runtime kept, flat memory), unload during
           a running job (cancelled, drained, unmapped), host teardown, runtime removal refused while leased, tampered
           runtime library refused at lease (BBF_E_VERIFY) with nothing of the module mapped
Writes DIR/results.json, DIR/results.md and one JSON report per run in DIR/runs/. Exit 1 if any case fails.
"""
import argparse, array, json, os, subprocess, sys, time

SR = 16000
OK, CANCELLED, E_IO, E_FORMAT, E_VERIFY, E_BUSY, E_UNAVAILABLE = 0, 1, -2, -4, -5, -10, -24
ap = argparse.ArgumentParser()
for k in ("host", "pins", "dist", "accepted", "fx", "qafx", "out"):
    ap.add_argument("--" + k, required=True)
ap.add_argument("--stage", default="media")
A = ap.parse_args()
os.makedirs(os.path.join(A.out, "runs"), exist_ok=True)
os.makedirs(os.path.join(A.out, "pcm"), exist_ok=True)
ROOT = os.path.join(A.out, "pkgroot")
FX = json.load(open(os.path.join(A.fx, "fixtures.json"), encoding="utf-8"))
results, runs = [], {}


def rec(cid, title, ok, details=""):
    st = "PASS" if ok else "FAIL"
    results.append({"id": cid, "title": title, "status": st, "details": details})
    print(f"{st} {cid:<4} {title} -- {details}", flush=True)


def fx(name):
    return os.path.join(A.fx, name)


def run(name, mode="pcm", file=None, root=ROOT, timeout=1800, **kw):
    out = os.path.join(A.out, "runs", name + ".json")
    cmd = [A.host, mode, "--root", root, "--pins", A.pins, "--out", out]
    if file:
        cmd += ["--file", file]
    for k, v in kw.items():
        if isinstance(v, (list, tuple)):
            for x in v:
                cmd += ["--" + k.replace("_", "-"), str(x)]
        else:
            cmd += ["--" + k.replace("_", "-"), str(v)]
    t0 = time.time()
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
        rc = p.returncode
        tail = (p.stdout + p.stderr)[-2000:]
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


def idle_ok(r, i=0):
    """accounts drained, module unloaded through the host and unmapped, process-pinned runtime still mapped from the store"""
    c = cyc(r, i)
    u = c.get("unload_check", {})
    m = c.get("mapping_after_unload", {})
    return (u.get("jobs_active") == 0 and u.get("module_work") == 0 and c.get("rc_unload_media") in ("BBF_OK", "already_unloaded")
            and m.get("media_module_mapped") == 0 and m.get("runtime_all_mapped") == 1 and m.get("runtime_from_store") == 1)


def eng(j):
    return j.get("rc_engine")


def final_rc(j):
    """the job's outcome: engine status, else the adapter's, else the reader's (a job cancelled before it decoded)"""
    for k in ("rc_engine", "rc_adapter", "rc_open_reader"):
        if j.get(k) not in (None, -1000):
            return j.get(k)
    return None


def f32(path):
    a = array.array("f")
    if not os.path.exists(path):
        return a
    with open(path, "rb") as f:
        a.frombytes(f.read())
    if sys.byteorder != "little":
        a.byteswap()
    return a


# ================================================================== A: installation and the load path
r = run("a00_install", "install", dist=A.dist, accepted=A.accepted)
imp = {f"{x['id']}@{x['version']}": x for x in r.get("imports", [])}
b = r.get("media_binding") or {}
prov = (b.get("provides") or [{}])[0] if isinstance(b, dict) else {}
rec("A00", "new immutable identities install through the 1.5.0 package manager; accepted pre-1.5 identities are refused",
    imp.get("runtime.ffmpeg-min@8.1.4-bb.4", {}).get("rc") == "BBF_OK" and imp.get("module.media@1.1.1", {}).get("rc") == "BBF_OK"
    and r.get("active", {}).get("module.media") == "1.1.1" and r.get("active", {}).get("runtime.ffmpeg-min") == "8.1.4-bb.4"
    and r.get("accepted_runtime_8_1_4_bb_3", {}).get("rc") not in (None, "BBF_OK")
    and r.get("accepted_module_media_1_0_2", {}).get("rc") not in (None, "BBF_OK"),
    f"imports {[(k, v['rc']) for k, v in imp.items()]}; 8.1.4-bb.3 -> {r.get('accepted_runtime_8_1_4_bb_3', {}).get('rc')} "
    f"({r.get('accepted_runtime_8_1_4_bb_3', {}).get('message', '')[:120]}); 1.0.2 -> {r.get('accepted_module_media_1_0_2', {}).get('rc')}")
rec("A01", "signed binding: media@1 table_min_size 72 with feature reader_cancel",
    prov.get("id") == "media@1" and prov.get("table_min_size") == 72 and "reader_cancel" in (prov.get("features") or []),
    json.dumps(prov)[:300])
N_SP = FX["fixtures"]["sp_ref.wav"]["frames"]
r = run("m01_wav", file=fx("sp_ref.wav"), compare_wav=fx("sp_ref.wav"), compare_at=0, duration_us=N_SP * 1000000 // SR)
c, j = cyc(r), job(r)
ml = c.get("mapping_loaded", {})
rec("A02", "load path: nothing mapped before; host leases runtime.ffmpeg-min 8.1.4-bb.4 and maps all six libraries from the "
    "verified store before bb_media.dll (also from the store); table is media@1 minor 1",
    r.get("before_load", {}).get("avutil_mapped") == 0 and r.get("before_load", {}).get("media_mapped") == 0 and
    c.get("rc_require_media") == "BBF_OK" and ml.get("runtime_version") == "8.1.4-bb.4" and ml.get("runtime_all_mapped") == 1 and
    ml.get("runtime_from_store") == 1 and ml.get("media_module_mapped") == 1 and ml.get("media_module_from_store") == 1 and
    (ml.get("runtime_leases") or 0) >= 1 and c.get("media_table", {}).get("size") == 72 and c.get("media_table", {}).get("minor1") == 1
    and c.get("media", {}).get("version") == "1.1.1",
    f"before {r.get('before_load')}, mapping {json.dumps(ml)[:400]}, table {c.get('media_table')}, media {c.get('media')}")

# ================================================================== M: PCM identity (PH06-GH01 fixtures and expectations)
rec("M01", "WAV through host-loaded media@1 + adapter: PCM identical to the file",
    eng(j) == OK and j["compare"]["mismatches"] == 0 and j["compare"]["ref_used"] == N_SP and j["adapter"]["delivered"] == N_SP
    and j["start_us"] == 0 and j["total_frames_hint"] == N_SP and idle_ok(r),
    f"delivered {j.get('adapter', {}).get('delivered')}/{N_SP}, mismatches {j.get('compare', {}).get('mismatches')}, idle {idle_ok(r)}")
pull_ok, pull_d = True, []
for pull in (160, 997, 4800, 480000):
    rp = run(f"m02_pull{pull}", file=fx("sp_ref.wav"), pull=pull, compare_wav=fx("sp_ref.wav"), compare_at=0)
    jp = job(rp)
    ok = eng(jp) == OK and jp["compare"]["mismatches"] == 0 and jp["adapter"]["delivered"] == N_SP and \
        jp["adapter"]["max_media_request"] <= pull and idle_ok(rp)
    pull_ok &= ok
    pull_d.append(f"{pull}: {jp.get('adapter', {}).get('media_calls')} calls ok={ok}")
rec("M02", "media pull sizes 160 / 997 / 4800 / 480000: identical PCM", pull_ok, "; ".join(pull_d))
r = run("m03_offset", file=fx("sp_off.mkv"), compare_wav=fx("sp_ref.wav"), compare_at=0)
j = job(r)
rec("M03", "nonzero media start (+12.345 s): start_us 12345000, PCM identical (timestamp identity)",
    eng(j) == OK and j["start_us"] == 12345000 and j["compare"]["mismatches"] == 0 and j["adapter"]["delivered"] == N_SP and idle_ok(r),
    f"start_us {j.get('start_us')}, mismatches {j.get('compare', {}).get('mismatches')}")
for cid, f, exp_start in (("M04", "sp_aac.mp4", 600000), ("M05", "sp_opus.webm", 0)):
    if f not in FX["fixtures"]:
        rec(cid, f, False, "fixture not generated")
        continue
    r = run(cid.lower(), file=fx(f))
    j = job(r)
    rec(cid, f"{f}: decoded and resampled to 16 kHz mono, start_us from the first buffer ({exp_start})",
        eng(j) == OK and abs(j.get("start_us", -1) - exp_start) <= 25000 and abs(j["adapter"]["delivered"] - N_SP) <= SR and idle_ok(r),
        f"start_us {j.get('start_us')}, delivered {j.get('adapter', {}).get('delivered')} (~{N_SP})")
for cid, f, rf, exp_gaps, exp_sil in (("M06", "sp_gap3.mkv", "sp_gap3_ref.wav", 0, 0), ("M07", "sp_gap15.mkv", "sp_gap15_ref.wav", 1, 15 * SR),
                                      ("M07b", "sp_gap300.mkv", "sp_gap300_ref.wav", 1, 300 * SR), ("M08", "sp_ovl.mkv", "sp_ovl_ref.wav", 0, 0)):
    r = run(cid.lower(), file=fx(f), compare_wav=fx(rf), compare_at=0)
    j = job(r)
    rec(cid, f"{f}: PCM == expected continuous timeline (gaps exact silence at true media time, overlap removed)",
        eng(j) == OK and j["compare"]["mismatches"] == 0 and j["compare"]["ref_used"] == j["compare"]["ref_frames"] and
        j["adapter"]["delivered"] == j["compare"]["ref_frames"] and j["adapter"]["gaps"] == exp_gaps and
        j["adapter"]["silence_frames"] == exp_sil and j["adapter"]["max_held_frames"] <= 480000 and idle_ok(r),
        f"delivered {j.get('adapter', {}).get('delivered')} (ref {j.get('compare', {}).get('ref_frames')}), gaps {j.get('adapter', {}).get('gaps')}, "
        f"silence {j.get('adapter', {}).get('silence_frames')}, mismatches {j.get('compare', {}).get('mismatches')}")
for cid, f, rng, rf in (("M09", "sp_ref.wav", (20500000, 55250000), "sp_slice_ref_20500000_55250000.wav"),
                        ("M10", "sp_off.mkv", (15000000, 40000000), "sp_slice_off_15000000_40000000.wav")):
    r = run(cid.lower(), file=fx(f), range=f"{rng[0]}:{rng[1]}", compare_wav=fx(rf), compare_at=0, duration_us=200000000)
    j = job(r)
    exp = (rng[1] - rng[0]) * SR // 1000000
    rec(cid, f"seek to media subrange [{rng[0]}, {rng[1]}) us of {f}: exact samples, start_us, hint, range end",
        eng(j) == OK and j["start_us"] == rng[0] and j["adapter"]["delivered"] == exp and j["total_frames_hint"] == exp and
        j["compare"]["mismatches"] == 0 and j["adapter"]["eos"] == 2 and idle_ok(r),
        f"start_us {j.get('start_us')}, delivered {j.get('adapter', {}).get('delivered')} (expect {exp})")
ramp_bad = []
for f in ("r16_ref.wav", "r16_off.mkv", "r16_gap5.mkv", "r16_gap12.mkv", "r16_ovl.mkv"):
    m = FX["fixtures"][f]
    gl = m.get("gap_us")
    exp_sil = (gl[1] - gl[0]) * SR // 1000000 if gl else 0
    for pull in (0, 7, 4800):
        r = run(f"m11_{f.split('.')[0]}_p{pull}", file=fx(f), ramp16=1, ramp_offset=m["ramp_offset"], pull=pull)
        j = job(r)
        if not (eng(j) == OK and j["ramp16"]["mismatches"] == 0 and j["ramp16"]["silence"] == exp_sil and
                j["adapter"]["delivered"] == m["frames"] and j["start_us"] == m["start_us"] and idle_ok(r)):
            ramp_bad.append(f"{f}/p{pull}: rc {eng(j)} start {j.get('start_us')} mism {j.get('ramp16', {}).get('mismatches')}")
rec("M11", "16 kHz index ramps (offset 3.5 s, 5 s gap, 12 s gap, 0.2 s overlap) x pulls 0/7/4800: every sample == oracle",
    not ramp_bad, "; ".join(ramp_bad[:4]) or "15 runs exact")
run("m12_clean10", file=os.path.join(A.fx, "qa_ramp10_clean.wav"), dump_pcm=os.path.join(A.out, "pcm", "clean10.f32"))
run("m12_clean20", file=os.path.join(A.fx, "qa_ramp20_clean.wav"), dump_pcm=os.path.join(A.out, "pcm", "clean20.f32"))
c10, c20 = f32(os.path.join(A.out, "pcm", "clean10.f32")), f32(os.path.join(A.out, "pcm", "clean20.f32"))
QA = [("overlap_ramp.mkv", c10, [2.8, 3.0], None), ("ovpart_ramp.mkv", c10, [2.995, 3.0], None),
      ("ovmulti_ramp.mkv", c10, [2.8, 3.0, 5.995, 6.0, 7.5, 8.0], None), ("ovodd_ramp.mkv", c10, [2.998, 3.0], None),
      ("ovgap_ramp.mkv", c20, [2.9, 3.0, 5.0, 17.0], (5.0, 17.0))]
db_bad, n_db = [], 0
for f, clean, pts, gap in QA:
    p = os.path.join(A.qafx, f)
    if not os.path.exists(p):
        db_bad.append(f + " missing")
        continue
    for pull in (7, 333, 4800, 480000):
        nm = f"m12_{f.split('.')[0]}_p{pull}"
        r = run(nm, file=p, pull=pull, dump_pcm=os.path.join(A.out, "pcm", nm + ".f32"))
        j = job(r)
        got = f32(os.path.join(A.out, "pcm", nm + ".f32"))
        exp = array.array("f", clean)
        if gap:
            for k in range(int(gap[0] * SR), min(int(gap[1] * SR), len(exp))):
                exp[k] = 0.0
        excl = set()
        for t in pts:
            cc = int(round(t * SR))
            excl.update(range(max(0, cc - 64), cc + 64))
        n = min(len(got), len(exp))
        diff = sum(1 for k in range(n) if k not in excl and got[k] != exp[k])
        n_db += 1
        if not (eng(j) == OK and len(got) == len(exp) and diff == 0 and j["start_us"] == 0 and idle_ok(r)):
            db_bad.append(f"{f} p{pull}: {len(got)}/{len(exp)} frames, {diff} differ")
rec("M12", "Media QA DA4/DB1 overlap fixtures (unmodified QA generator) x 4 pulls: exact outside +-4 ms of overlap points, "
    "ovgap 12 s gap silence", not db_bad, "; ".join(db_bad[:4]) or f"{n_db} runs exact")

# ================================================================== M13-M16: errors
r = run("m13_noaudio", file=fx("video_only.mp4"))
j = job(r)
rec("M13", "no audio stream: bb_mpcm_open -> BBF_E_UNAVAILABLE, nothing leaked", j.get("rc_adapter") == E_UNAVAILABLE and idle_ok(r),
    f"rc_adapter {j.get('rc_adapter')}")
bad = []
for f in ("sp_aac_trunc.mp4", "sp_aac_nomoov.mp4", "sp_off_corrupt.mkv"):
    r = run("m14_" + f.split(".")[0], file=fx(f))
    j = job(r)
    final = eng(j) if eng(j) not in (None, -1000) else (j.get("rc_adapter") if j.get("rc_adapter") not in (None, -1000) else j.get("rc_open_reader"))
    ok = r.get("_exit") == 0 and final in (OK, E_FORMAT, E_IO, E_UNAVAILABLE) and (idle_ok(r) if j.get("rc_open_reader") == OK else True)
    if not ok:
        bad.append(f"{f}: open {j.get('rc_open_reader')} adapter {j.get('rc_adapter')} engine {eng(j)}")
rec("M14", "truncated / unopenable / corrupt sources: partial data or BBF_E_FORMAT, no crash, accounts drain", not bad, "; ".join(bad))
r = run("m16_ioerr", file=fx("sp_ref.wav"), fail_after_calls=5, pull=4800)
j = job(r)
rec("M16", "injected media@1 BBF_E_IO after 5 pulls: delivered samples kept, error propagated, nothing leaked",
    eng(j) == E_IO and 0 < j["adapter"]["delivered"] < N_SP and idle_ok(r), f"engine {eng(j)}, delivered {j.get('adapter', {}).get('delivered')}")

# ================================================================== C: cancellation
r = run("c01_flag", file=fx("sp_long.mkv"), cancel_after_frames=10 * SR)
j = job(r)
rec("C01", "job flag cancel after 10 s of PCM: BBF_CANCELLED, host job result CANCELLED, accounts drain",
    eng(j) == CANCELLED and j.get("job_result") == CANCELLED and idle_ok(r), f"engine {eng(j)} job {j.get('job_result')} frames {j.get('engine_reads', {}).get('frames')}")
# cancel lands after 120 s of delivered PCM: the next media pull (30 s of audio) is in flight on the job thread
r = run("c02_reader", file=fx("sp_long_aac.mp4"), pull=480000, engine_pull=480000, reader_cancel_after_frames=120 * SR)
j = job(r)
cj = j.get("cancel", {})
rec("C02", "per-reader cancel (host-gated media@1.cancel) during 30 s pulls: BBF_OK from the gate, job CANCELLED within 250 ms, "
    "reader stays cancelled (sticky)",
    cj.get("per_reader_rc") == OK and eng(j) == CANCELLED and 0 <= cj.get("ms_cancel_to_end", 1e9) <= 250 and
    cj.get("after_cancel_rc") in (CANCELLED, 1000, -1000) and idle_ok(r),
    f"gate {cj.get('per_reader_rc')}, engine {eng(j)}, cancel->end {cj.get('ms_cancel_to_end')} ms, after {cj.get('after_cancel_rc')}")
r = run("c03_flagonly", file=fx("sp_long_aac.mp4"), pull=480000, engine_pull=480000, flag_cancel_after_frames=120 * SR)
j = job(r)
rec("C03", "control: flag-only cancel with the same pulls also ends CANCELLED (bounded by one pull), per-reader cancel not used",
    eng(j) == CANCELLED and j.get("cancel", {}).get("requested") == 1 and j.get("cancel", {}).get("per_reader_rc") == -1000 and idle_ok(r),
    f"engine {eng(j)}, cancel->end {j.get('cancel', {}).get('ms_cancel_to_end')} ms (per-reader C02: {cj.get('ms_cancel_to_end')} ms)")
r = run("c04_concurrent", file=fx("sp_long_aac.mp4"), file_b=fx("sp_ref.wav"), compare_wav_b=fx("sp_ref.wav"), compare_at=0,
        pull=480000, engine_pull=480000, reader_cancel_after_frames=120 * SR)
ja, jb = job(r), job(r, "job_b")
rec("C04", "concurrent readers: A cancelled per reader, B unaffected (PCM byte-identical, BBF_OK)",
    ja.get("cancel", {}).get("per_reader_rc") == OK and eng(ja) == CANCELLED and eng(jb) == OK and
    jb.get("compare", {}).get("mismatches") == 0 and jb.get("adapter", {}).get("delivered") == N_SP and idle_ok(r),
    f"A {eng(ja)} (gate {ja.get('cancel', {}).get('per_reader_rc')}), B {eng(jb)} delivered {jb.get('adapter', {}).get('delivered')} "
    f"mismatches {jb.get('compare', {}).get('mismatches')}")
r = run("c05_processwide", file=fx("sp_long_aac.mp4"), file_b=fx("sp_long_aac.mp4"), pull=48000, engine_pull=48000,
        media_cancel_all_after_frames=5 * SR)
ja, jb = job(r), job(r, "job_b")
rec("C05", "process-wide stop (host unload request: job cancel + cancel_all) cancels every reader; never used for one job",
    cyc(r).get("media_cancel_all_called") == 1 and final_rc(ja) == CANCELLED and final_rc(jb) == CANCELLED and idle_ok(r),
    f"A {final_rc(ja)} B {final_rc(jb)} (B open {jb.get('rc_open_reader')} adapter {jb.get('rc_adapter')} engine {eng(jb)})")

import shutil  # noqa: E402
oc = {}
for nm, cancel in (("c06_open_control", 0), ("c06_open_cancel", 1)):
    src = os.path.join(A.out, nm + ".mp4")   # private copy: no other handle may be open for the oplock
    shutil.copyfile(fx("sp_aac.mp4"), src)
    oc[nm] = run(nm, "opencancel", src, oc_cancel=cancel)
c0, c1 = oc["c06_open_control"], oc["c06_open_cancel"]
held = all(x.get("oplock_granted") == 1 and x.get("oplock_break_seen") == 1 and x.get("open_done_before_release") == 0 for x in (c0, c1))
rec("C06", "cancel during media@1.open() on Windows: the process-wide stop lands while open() is held inside the engine's file "
    "open (oplock) -> BBF_CANCELLED (F-GH02-1), module drains and unloads; control without cancel -> BBF_OK",
    held and c0.get("rc_open") == OK and c1.get("cancel_all_requested") == 1 and c1.get("rc_open") == CANCELLED and
    (c1.get("unload_check") or {}).get("jobs_active") == 0 and (c1.get("unload_check") or {}).get("module_work") == 0 and
    c1.get("rc_unload") in ("BBF_OK", "already_unloaded"),
    f"held in open: {held}; control {c0.get('rc_open_name')} ({c0.get('ms_open')} ms); cancel {c1.get('rc_open_name')} "
    f"(break->cancel {c1.get('ms_break_to_cancel')} ms, cancel->release {c1.get('ms_cancel_to_release')} ms, err "
    f"{(c1.get('err') or '')[:80]}), unload {c1.get('rc_unload')}")

# ================================================================== L: lifecycle
r = run("l01_cycles", file=fx("sp_ref.wav"), compare_wav=fx("sp_ref.wav"), compare_at=0, cycles=5)
cs = r.get("cycles") or []
okc = len(cs) == 5 and all(c.get("rc_require_media") == "BBF_OK" and (c.get("job") or {}).get("rc_engine") == OK and
                           (c.get("job") or {}).get("compare", {}).get("mismatches") == 0 for c in cs) and all(idle_ok(r, i) for i in range(5))
loads = [c.get("media", {}).get("loads") for c in cs]
ws = [c.get("mem_after_jobs", {}).get("working_set", 0) for c in cs]
rec("L01", "5 x (require -> job -> unload): identical PCM, new load generation each time, module unmapped, runtime process-pinned, "
    "memory flat", okc and loads == sorted(loads) and len(set(loads)) == 5 and (max(ws[1:]) - min(ws[1:])) < 32 * 1024 * 1024 and
    r.get("after_host_free", {}).get("media_mapped") == 0,
    f"loads {loads}, ws MiB {[round(w / 1048576, 1) for w in ws]}, after host free {r.get('after_host_free')}")
r = run("l02_unload_mid", file=fx("sp_long_aac.mp4"), pull=480000, engine_pull=480000, unload_after_frames=120 * SR)
j = job(r)
rec("L02", "unload requested while a job runs: job cancelled, accounts drain, destroy + unmap (no crash, no leak)",
    cyc(r).get("rc_unload_during_job") == OK and eng(j) == CANCELLED and cyc(r).get("mapping_after_unload", {}).get("media_module_mapped") == 0,
    f"unload {cyc(r).get('rc_unload_during_job')}, engine {eng(j)}, after {cyc(r).get('media_after_unload')}")
import shutil  # noqa: E402
NEG = os.path.join(A.out, "pkgroot_negative")
shutil.rmtree(NEG, ignore_errors=True)
shutil.copytree(ROOT, NEG)
r = run("l03_negative", "negative", root=NEG)
n1 = r.get("n1_remove_runtime_in_use", {})
# tamper one runtime library of the VERIFIED store (as a user-rights attacker would: clear read-only, flip a byte)
tp = os.path.join(r.get("runtime_dir", ""), "bin", "swscale-9.dll")
tamper = "not attempted"
try:
    import stat
    if os.name == "nt":
        subprocess.run(["icacls", tp, "/reset"], capture_output=True)
        subprocess.run(["attrib", "-r", tp], capture_output=True)
    os.chmod(tp, stat.S_IWRITE | stat.S_IREAD)
    with open(tp, "r+b") as f:
        f.seek(4096)
        b0 = f.read(1)
        f.seek(4096)
        f.write(bytes([b0[0] ^ 0x5A]))
    tamper = "flipped byte 4096"
except Exception as e:  # noqa: BLE001
    tamper = f"tamper failed: {e}"
r2 = run("l04_tampered", "tampered", root=NEG)
n2 = r2.get("n2_tamper", {})
n2["tamper"] = tamper
rec("L03", "runtime removal while the loaded module holds its load-time lease: refused (BBF_E_BUSY or dependency)",
    n1.get("rc") not in (None, "BBF_OK"), f"{n1}")
rec("L04", "tampered runtime library in the verified store: load-time lease refused (BBF_E_VERIFY, version marked broken), "
    "module FAILED and not mapped, capability then unavailable",
    tamper.startswith("flipped") and n2.get("load") == "BBF_E_VERIFY" and n2.get("require") != "BBF_OK" and
    (n2.get("media") or {}).get("state") == "FAILED" and n2.get("media_module_mapped") == 0, f"{n2}")

# ================================================================== report
json.dump({"results": results, "runs": runs}, open(os.path.join(A.out, "results.json"), "w"), indent=1)
with open(os.path.join(A.out, "results.md"), "w", encoding="utf-8") as f:
    npass = sum(r["status"] == "PASS" for r in results)
    f.write(f"# PH06-GH02 Media adoption (product host) - {npass}/{len(results)} PASS\n\n| Case | Status | Title | Details |\n|---|---|---|---|\n")
    for x in results:
        f.write(f"| {x['id']} | {x['status']} | {x['title']} | {x['details'].replace('|', '/')[:400]} |\n")
print(f"RESULT {sum(r['status'] == 'PASS' for r in results)}/{len(results)} PASS")
sys.exit(0 if all(r["status"] == "PASS" for r in results) else 1)
