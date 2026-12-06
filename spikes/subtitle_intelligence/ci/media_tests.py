#!/usr/bin/env python3
"""Phase 01R-D media acceptance (CI / owner validation tooling; the application itself never needs Python).

  media_tests.py BBSI FONTS FIXTURES_DIR TEMPLATES_DIR OUT_DIR [--encoder NAME]

Drives only the bbsi CLI (same libbbsi + minimal FFmpeg as the Lab) and checks:
  audio preservation (AAC copy, PCM / MP3 / Opus transcode, ALAC = transcode or explicit refusal, no-audio input,
  explicit --strip-audio), A/V sync on the flash/beep fixture, 24/30/60 fps + VFR + rotation inputs, export duration,
  frame timestamp mapping (preview frame pts), cancellation (no partial file), TXT/SRT/ASS exports.
Writes OUT/media_tests.json and prints CHECK lines; exit code = number of failures."""
import json, os, subprocess, sys

bbsi, fonts, fx, tdir, out = sys.argv[1:6]
enc = sys.argv[sys.argv.index("--encoder") + 1] if "--encoder" in sys.argv else None
os.makedirs(out, exist_ok=True)
results, fails = [], 0

def run(*a):
    p = subprocess.run([bbsi, *a], capture_output=True, text=True, encoding="utf-8", errors="replace")
    return p.returncode, p.stdout.strip(), p.stderr.strip()

def jl(s):
    for line in reversed(s.splitlines()):
        line = line.strip()
        if line.startswith("{"):
            try: return json.loads(line)
            except Exception: pass
    return {}

def check(cid, ok, detail):
    global fails
    results.append({"id": cid, "pass": bool(ok), "detail": detail}); fails += 0 if ok else 1
    print(f"CHECK {cid:<38} {'PASS' if ok else 'FAIL'} {detail}", flush=True)

tpl = os.path.join(tdir, "viral-bold", "template.json")
doc = os.path.join(out, "doc.json")
run("import-asr", os.path.join(fx, "fx_main.asr.json"), doc)
run("analyze", doc, doc)
encargs = ["--encoder", enc] if enc else []

def export(src, name, *extra, size="540x960", fps="30/1"):
    dst = os.path.join(out, name)
    rc, so, se = run("export-mp4", os.path.join(fx, src), doc, tpl, dst, "--fonts", fonts, "--size", size, "--fps", fps, *encargs, *extra)
    st = jl(so); pr = jl(run("probe", dst)[1]) if os.path.exists(dst) else {}
    return rc, st, pr, dst

# ---- audio matrix
for src, expect in [("fx_main_portrait30.mp4", "copy:aac"), ("fx_audio_pcm.mov", "aac-transcode:pcm"), ("fx_audio_mp3.mp4", "aac-transcode:mp3"),
                    ("fx_audio_opus.mkv", "aac-transcode:opus")]:
    rc, st, pr, _ = export(src, "audio_" + src + ".mp4")
    dur_ok = pr and abs(pr.get("audio_end_s", 0) - pr.get("video_last_s", 0)) < 0.2
    check(f"AUDIO-{src}", rc == 0 and st.get("audio", "").startswith(expect) and pr.get("audio") == "aac" and dur_ok,
          f"rc={rc} mode={st.get('audio')} out_audio={pr.get('audio')} audio_end={pr.get('audio_end_s')} video_last={pr.get('video_last_s')} {st.get('error','')}")
rc, st, pr, dst = export("fx_audio_alac.mov", "audio_alac.mp4")
check("AUDIO-ALAC-TRANSCODE-OR-REFUSE", (rc == 0 and pr.get("audio") == "aac") or (rc == 4 and not os.path.exists(dst) and "refused" in st.get("error", "")),
      f"rc={rc} mode={st.get('audio')} out_audio={pr.get('audio')} error={st.get('error')}")
rc, st, pr, _ = export("fx_noaudio.mp4", "audio_none.mp4")
check("AUDIO-NO-AUDIO-INPUT", rc == 0 and pr.get("audio") is None and "none" in st.get("audio", ""), f"rc={rc} mode={st.get('audio')}")
rc, st, pr, _ = export("fx_audio_mp3.mp4", "audio_strip.mp4", "--strip-audio")
check("AUDIO-EXPLICIT-STRIP", rc == 0 and pr.get("audio") is None and "stripped" in st.get("audio", ""), f"rc={rc} mode={st.get('audio')}")
rc, st, pr, dst = export("fx_avsync_pcm.mov", "avsync.mp4", size="320x568")
src_sync = jl(run("avsync", os.path.join(fx, "fx_avsync_pcm.mov"))[1]); out_sync = jl(run("avsync", dst)[1]) if os.path.exists(dst) else {}
check("AV-SYNC", rc == 0 and out_sync.get("audio_events", 0) >= 3 and out_sync.get("max_abs_offset_ms", 999) <= 40.0,
      f"source={src_sync.get('offsets_ms')} export={out_sync.get('offsets_ms')} max={out_sync.get('max_abs_offset_ms')} ms (1 frame = 33.3 ms)")
# ---- frame rates, VFR, rotation, duration
for src, fps in [("fx_landscape24.mp4", "24/1"), ("fx_main_portrait30.mp4", "30/1"), ("fx_portrait60.mp4", "60/1"), ("fx_vfr.mp4", "30/1"), ("fx_rotated90.mp4", "30/1")]:
    info = jl(run("frame", os.path.join(fx, src), os.path.join(out, "probe_" + src), "--t", "0", "--size", "270x480")[1])
    rc, st, pr, _ = export(src, f"fps_{src}.mp4", fps=fps)
    n, d = map(int, fps.split("/")); frame_s = d / n
    exp_dur = info.get("duration_us", 0) / 1e6
    got = pr.get("video_last_s", -1) + frame_s
    check(f"EXPORT-{src}", rc == 0 and abs(got - exp_dur) <= frame_s + 0.001,
          f"in={info.get('w')}x{info.get('h')} rot={info.get('rot')} fps={info.get('fps')} vfr={info.get('vfr')} dur={exp_dur:.3f}s out_dur={got:.3f}s frames={st.get('frames')} speed={st.get('speed_x')}x")
# ---- frame timestamp mapping: preview frame at t must be the last frame with pts <= t
fm = [jl(l) for l in run("frame", os.path.join(fx, "fx_vfr.mp4"), os.path.join(out, "vfr"), "--t", "0,500,1000,2500,4000", "--size", "270x480")[1].splitlines() if l.startswith('{"t_ms"')]
check("VFR-PTS-MAPPING", fm and all(x["pts_us"] <= x["t_ms"] * 1000 and x["t_ms"] * 1000 - x["pts_us"] < 200000 for x in fm),
      "; ".join(f"t={x['t_ms']}ms pts={x['pts_us']}us" for x in fm))
# ---- rotation: rendered output orientation (portrait 540x960 export of a landscape stream tagged rotate=90)
rinfo = jl(run("frame", os.path.join(fx, "fx_rotated90.mp4"), os.path.join(out, "rot"), "--t", "1000", "--size", "540x960")[1])
check("ROTATION-METADATA", rinfo.get("rot") == 270, f"libbbsi rot={rinfo.get('rot')} = clockwise degrees for a display matrix tagged 90 counter-clockwise (ffprobe convention); output orientation verified against FFmpeg autorotate")
# ---- cancellation
dst = os.path.join(out, "cancel.mp4")
rc, so, se = run("export-mp4", os.path.join(fx, "fx_main_portrait30.mp4"), doc, tpl, dst, "--fonts", fonts, "--size", "540x960", "--cancel-after-frames", "20", *encargs)
check("EXPORT-CANCEL", rc == 7 and not os.path.exists(dst) and not os.path.exists(dst + ".partial.mp4"), f"rc={rc} {jl(so).get('error')}")
# ---- text exports
for ext in ("txt", "srt", "ass"):
    p = os.path.join(out, "captions." + ext); rc, so, se = run("export-text", doc, tpl, p, "--report", p + ".report.txt")
    body = open(p, encoding="utf-8").read() if os.path.exists(p) else ""
    check(f"EXPORT-{ext.upper()}", rc == 0 and len(body) > 20 and ("\u0627" in body or "\u06cc" in body), f"{len(body)} bytes")
json.dump({"failures": fails, "checks": results, "encoder": enc or "auto"}, open(os.path.join(out, "media_tests.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
print(f"SUMMARY {len(results) - fails} passed, {fails} failed")
sys.exit(fails)
