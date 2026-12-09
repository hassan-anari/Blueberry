#!/usr/bin/env python3
"""Benchmark orchestrator (dev/CI tooling only): runs the native `bbasr` for every (set, package, variant) of a plan.

  python run_bench.py --lab LAB_DIR --fixtures FX --out RUNS --plan PLAN_NAME [--threads 4]

Every engine runs in its own bbasr process per (set, package, variant), so model load (cold start), peak working set
and peak private bytes are per model. Variants: t<N> = N threads with engine-default decoding; t<N>b1 = greedy;
t<N>b4 = beam 4 (engines with beam). Additional probes per package: streaming (`bbasr stream`) on a long fixture and
cancellation latency (`bbasr cancel-test`).
"""
import argparse, json, os, subprocess, sys, time

ALL_TZ = ["asr.fa.tinyasr-en-fa", "asr.fa.shenava-rizeh-v1.5-tzf", "asr.fa.shenava-rizeh-v1.6-tzf"]
ALL_TRACT = ["asr.fa.shenava-rizeh-v1.0-tract-int4", "asr.fa.shenava-rizeh-v1.0-tract-int8", "asr.fa.shenava-rizeh-pizeh-v1.0-tract-int4"]
COMMON_SETS = ["fleurs_test", "fleurs_dev40", "cv_test400", "noise_cafe10", "noise_cafe5", "noise_street10", "noise_street5", "fleurs_long", "hambam_long"]
PLANS = {
    # name: list of (sets, packages, variants)
    "tinyasr": [(COMMON_SETS, ALL_TZ, ["t4b4", "t4b1"]), (["fleurs_core"], ALL_TZ, ["t1b4", "t2b4", "t4b4", "t4b1"])],
    "tract": [(COMMON_SETS, ALL_TRACT, ["t4"]), (["fleurs_core"], ALL_TRACT + ["asr.fa.shenava-rizeh-v1.0-tract-fp32"], ["t1", "t2", "t4"])],
    "vosk": [(COMMON_SETS + ["fleurs_core"], ["asr.fa.vosk-small-fa-0.42"], ["t1"])],
    "whisper_a": [(["fleurs_dev40", "fleurs_core"], ["asr.fa.whisper-large-v3-turbo-q5_0"], ["t4b1"])],
    "whisper_b": [(["cv_test400", "fleurs_long", "hambam_long", "noise_cafe5"], ["asr.fa.whisper-large-v3-turbo-q5_0"], ["t4b1"])],
    "smoke": [(["fleurs_dev40"], ALL_TZ[:1] + ALL_TRACT[:1], ["t4"])],
}
STREAM_FIXTURE = ("fleurs_long", "fl_60s_0")
CANCEL_FIXTURE = ("fleurs_long", "fl_180s_0")


def variant_args(v):
    t = v[1:].split("b")[0]
    args = ["--threads", t]
    if "b" in v:
        args += ["--beam", v.split("b")[1]]
    return args


def wav_of(fx, setname, uid):
    for l in open(os.path.join(fx, setname + ".tsv"), encoding="utf-8"):
        i, p = l.rstrip("\n").split("\t")
        if i == uid:
            return p
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lab", required=True)
    ap.add_argument("--fixtures", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--plan", required=True)
    ap.add_argument("--probes-only", action="store_true", help="skip the benchmark runs; streaming + cancel probes only")
    a = ap.parse_args()
    try:  # Windows CI consoles are cp1252; transcripts are Persian
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    except Exception:  # noqa
        pass
    exe = os.path.join(a.lab, "bbasr.exe" if os.name == "nt" else "bbasr")
    os.makedirs(a.out, exist_ok=True)
    log = []
    pkgs_seen = []
    for sets, pkgs, variants in PLANS[a.plan]:
        for pkg in pkgs:
            if pkg not in pkgs_seen:
                pkgs_seen.append(pkg)
            for s in ([] if a.probes_only else sets):
                tsv = os.path.join(a.fixtures, s + ".tsv")
                if not os.path.exists(tsv):
                    log.append({"set": s, "package": pkg, "status": "NOT RUN", "reason": "fixture set missing"})
                    continue
                for v in variants:
                    out = os.path.join(a.out, f"{s}__{pkg}__{v}.jsonl")
                    t0 = time.time()
                    r = subprocess.run([exe, "run", pkg, tsv, out, *variant_args(v)], capture_output=True, text=True, encoding="utf-8", errors="replace")
                    log.append({"set": s, "package": pkg, "variant": v, "rc": r.returncode, "wall_s": round(time.time() - t0, 2),
                                "stderr_tail": r.stderr[-600:]})
                    print(f"{s} {pkg} {v}: rc {r.returncode} {time.time() - t0:.1f}s", flush=True)
    # streaming + cancellation probes, once per package
    for pkg in pkgs_seen:
        for kind, (s, uid) in (("stream", STREAM_FIXTURE), ("cancel", CANCEL_FIXTURE)):
            w = wav_of(a.fixtures, s, uid) if os.path.exists(os.path.join(a.fixtures, s + ".tsv")) else None
            if not w:
                continue
            cmd = [exe, "stream", pkg, w, "--threads", "4"] if kind == "stream" else [exe, "cancel-test", pkg, w, "--after-s", "2.0", "--threads", "4"]
            r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
            line = (r.stdout.strip().splitlines() or ["{}"])[-1]
            try:
                d = json.loads(line)
            except Exception:  # noqa
                d = {"raw": line}
            d.update({"probe": kind, "package": pkg, "fixture": uid, "rc": r.returncode, "stderr_tail": r.stderr[-400:]})
            with open(os.path.join(a.out, f"probe__{pkg}__{kind}.json"), "w", encoding="utf-8") as f:
                json.dump(d, f, ensure_ascii=False, indent=1)
            print(f"probe {kind} {pkg}: {line[:200]}", flush=True)
    with open(os.path.join(a.out, f"runlog_{a.plan}.json"), "w", encoding="utf-8") as f:
        json.dump(log, f, ensure_ascii=False, indent=1)


if __name__ == "__main__":
    main()
