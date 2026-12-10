#!/usr/bin/env python3
"""Deterministic synthetic media fixtures for the Media Engine tests (G-MEDIA).

    gen_fixtures.py FFMPEG_EXE OUT_DIR [--quick]

All media is generated from FFmpeg's lavfi sources (testsrc2, sine, aevalsrc) - no third-party or owner media. The
FFmpeg CLI is a TEST-ONLY generator (CI: the SHA-256-pinned BtbN LGPL build; it is never shipped and the engine never
spawns a process). Encoders are chosen from what the generator build offers; a fixture whose encoder is missing is
recorded as skipped in fixtures.json and the dependent tests report NOT RUN.
"""
import json, os, shutil, subprocess, sys

FF, OUT = sys.argv[1], sys.argv[2]
QUICK = "--quick" in sys.argv
os.makedirs(OUT, exist_ok=True)
BITEXACT = ["-fflags", "+bitexact", "-flags:v", "+bitexact", "-flags:a", "+bitexact", "-map_metadata", "-1"]


def encoders():
    out = subprocess.run([FF, "-hide_banner", "-encoders"], capture_output=True, text=True).stdout
    return {l.split()[1] for l in out.splitlines() if len(l.split()) > 1 and len(l.split()[0]) == 6}


ENC = encoders()


def pick(*names):
    for n in names:
        if n in ENC:
            return n
    return None


H264 = pick("libopenh264", "libx264", "h264_mf")
HEVC = pick("libkvazaar", "libx265")
AV1 = pick("libsvtav1", "libaom-av1", "librav1e")
VP9 = pick("libvpx-vp9")
OPUS = pick("libopus", "opus")
MP3 = pick("libmp3lame")
VORBIS = pick("libvorbis", "vorbis")

manifest = {"generator": subprocess.run([FF, "-hide_banner", "-version"], capture_output=True, text=True).stdout.splitlines()[0],
            "encoders": {"h264": H264, "hevc": HEVC, "av1": AV1, "vp9": VP9, "opus": OPUS, "mp3": MP3, "vorbis": VORBIS},
            "fixtures": {}, "skipped": {}}


def h264_args(gop=30):
    if H264 == "libx264":
        return ["-c:v", "libx264", "-preset", "veryfast", "-g", str(gop), "-pix_fmt", "yuv420p"]
    if H264 == "libopenh264":
        return ["-c:v", "libopenh264", "-g", str(gop), "-b:v", "1500k", "-pix_fmt", "yuv420p"]
    return ["-c:v", H264, "-g", str(gop), "-pix_fmt", "yuv420p"]


def run(name, args, need=None, note=""):
    dst = os.path.join(OUT, name)
    if need is not None and not need:
        manifest["skipped"][name] = "encoder not available in the generator build"
        print("SKIP", name)
        return False
    cmd = [FF, "-hide_banner", "-loglevel", "error", "-y"] + args + BITEXACT + [dst]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        if os.path.exists(dst):
            os.remove(dst)   # never leave a partial fixture behind (it would be reported as corrupt media)
        manifest["skipped"][name] = "generator failed (rc %d): " % r.returncode + r.stderr.strip()[-300:]
        print("FAIL", name, r.stderr[-400:])
        return False
    manifest["fixtures"][name] = {"bytes": os.path.getsize(dst), "note": note}
    print("OK  ", name, os.path.getsize(dst))
    return True


lav = ["-f", "lavfi", "-i"]
st_audio = "aevalsrc=0.5*sin(2*PI*440*t)|0.5*sin(2*PI*660*t):s=48000:c=stereo"
run("cfr_h264_aac.mp4", lav + ["testsrc2=size=640x360:rate=30000/1001:duration=6"] + lav + [st_audio + ":d=6"] +
    h264_args(30) + ["-c:a", "aac", "-b:a", "128k", "-shortest", "-movflags", "+faststart"], H264, "CFR 29.97, keyframe every 30")
run("video_only_h264.mp4", lav + ["testsrc2=size=320x240:rate=25:duration=3"] + h264_args(25) + ["-an"], H264)
run("audio_only_aac.m4a", lav + ["sine=frequency=1000:sample_rate=44100:duration=5"] + ["-c:a", "aac", "-b:a", "96k", "-ac", "1"], True)
run("audio_only_s16.wav", lav + ["aevalsrc=0.25*sin(2*PI*300*t)|0.25*sin(2*PI*500*t):s=22050:c=stereo:d=4"] + ["-c:a", "pcm_s16le"], True)
run("audio_51_aac.m4a", lav + ["aevalsrc=0.1*sin(2*PI*200*t)|0.1*sin(2*PI*300*t)|0.1*sin(2*PI*400*t)|0.1*sin(2*PI*50*t)|0.1*sin(2*PI*500*t)|0.1*sin(2*PI*600*t):s=48000:c=5.1:d=3"] +
    ["-c:a", "aac", "-b:a", "256k"], True)
vfr_vf = "select='not(eq(mod(n\\,5)\\,2))*not(eq(mod(n\\,7)\\,3))'"
run("vfr_h264.mp4", lav + ["testsrc2=size=320x240:rate=30:duration=4"] + ["-vf", vfr_vf, "-fps_mode", "vfr"] + h264_args(30) + ["-an", "-video_track_timescale", "15360"], H264, "VFR: frames dropped by a pattern")
run("vfr_h264.mkv", lav + ["testsrc2=size=320x240:rate=30:duration=4"] + ["-vf", vfr_vf, "-fps_mode", "vfr"] + h264_args(30) + ["-an"], H264)
base_rot = os.path.join(OUT, "_rot_src.mp4")
if run("_rot_src.mp4", lav + ["testsrc2=size=320x180:rate=30:duration=2"] + h264_args(30) + ["-an"], H264):
    for deg in (90, 270, 180):
        # display_rotation is counter-clockwise in FFmpeg; the engine reports clockwise degrees to apply for display
        run(f"rotated{deg}_h264.mp4", ["-display_rotation:v:0", str((360 - deg) % 360), "-i", base_rot, "-c", "copy"], H264, f"display matrix {deg} cw")
    os.remove(base_rot)
    manifest["fixtures"].pop("_rot_src.mp4", None)
def run_variants(name, variants, need, note):
    """the BtbN kvazaar build intermittently crashes (0xC0000005) on some parameter sets: try fixed alternatives, record
    the one used; every attempt is deterministic"""
    for i, args in enumerate(variants):
        if run(name, args, need, note + (" [variant %d]" % i if i else "")):
            manifest["skipped"].pop(name, None)
            return True
    return False


# cpuid=0: kvazaar without SIMD (its AVX2 paths crashed with 0xC0000005 on Intel CI runners); fixtures stay deterministic
KVZ = ["cpuid=0,threads=0,owf=0,preset=ultrafast,qp=22", "threads=0,owf=0,preset=ultrafast,qp=22", "threads=0,owf=0,preset=superfast,qp=22",
       "cpuid=0,threads=0,owf=0,preset=ultrafast"]
run_variants("hevc_aac.mp4", [lav + ["testsrc2=size=320x240:rate=24:duration=2"] + lav + ["sine=frequency=500:sample_rate=48000:duration=2"] +
             (["-c:v", "libkvazaar", "-kvazaar-params", k] if HEVC == "libkvazaar" else ["-c:v", "libx265", "-x265-params", "log-level=error"] if HEVC else []) +
             ["-pix_fmt", "yuv420p", "-c:a", "aac", "-shortest", "-tag:v", "hvc1"] for k in (KVZ if HEVC == "libkvazaar" else [""])], HEVC, "HEVC + AAC")
run("av1_10bit.mkv", lav + ["testsrc2=size=320x180:rate=24:duration=1"] +
    (["-c:v", AV1] + (["-preset", "12"] if AV1 == "libsvtav1" else ["-cpu-used", "8"] if AV1 == "libaom-av1" else [])) + ["-pix_fmt", "yuv420p10le", "-an"] if AV1 else [], AV1)
run("vp9_opus.webm", lav + ["testsrc2=size=320x240:rate=30:duration=2"] + lav + ["sine=frequency=700:sample_rate=48000:duration=2"] +
    (["-c:v", "libvpx-vp9", "-deadline", "realtime", "-cpu-used", "8", "-b:v", "500k"] if VP9 else []) +
    (["-c:a", OPUS, "-b:a", "64k"] + (["-strict", "-2"] if OPUS == "opus" else []) if OPUS else []) + ["-shortest"], VP9 and OPUS)
run("audio_gap.mkv", lav + ["sine=frequency=440:sample_rate=16000:duration=3"] + ["-af", "aselect='not(between(t\\,1.0\\,1.5))'", "-c:a", "pcm_s16le"], True, "timestamp gap 1.0-1.5 s")
# PH06-G02 regression fixtures (R2/R3/R5)
run("audio_gap12.mkv", lav + ["sine=frequency=440:sample_rate=16000:duration=20"] +
    ["-af", "asetnsamples=n=16,aselect='not(between(t\\,4.0\\,15.9995))'", "-c:a", "pcm_s16le"], True, "timestamp gap 4-16 s (> 10 s: time jump)")
run("ramp48k_f32.wav", lav + ["aevalsrc='n/480000':s=48000:d=2"] + ["-c:a", "pcm_f32le"], True, "48 kHz mono ramp: sample n = n/480000")
run("fine_tb_h264.mp4", lav + ["testsrc2=size=160x120:rate=30000/1001:duration=2"] + h264_args(30) + ["-an", "-video_track_timescale", "3000000"],
    H264, "29.97 fps in a 3 MHz track time base")
if HEVC == "libkvazaar":
    # random-access GOP with reordering and leading pictures (same parameter family as the QA generator)
    run_variants("hevc_opengop.mp4", [lav + ["testsrc2=size=160x120:rate=25:duration=4"] + ["-c:v", "libkvazaar", "-kvazaar-params", prm,
                 "-pix_fmt", "yuv420p", "-tag:v", "hvc1", "-an"] for prm in (
                     "cpuid=0,threads=0,owf=0,preset=ultrafast,qp=8,gop=8,period=24,open-gop=1",
                     "cpuid=0,threads=0,owf=0,preset=ultrafast,qp=22,gop=8,period=24,open-gop=1",
                     "threads=0,owf=0,preset=ultrafast,qp=8,gop=8,period=24,open-gop=1",
                     "cpuid=0,threads=0,owf=0,preset=ultrafast,qp=8,gop=8,period=24")], HEVC, "reordered random-access HEVC (kvazaar)")
elif HEVC:
    run("hevc_opengop.mp4", lav + ["testsrc2=size=160x120:rate=25:duration=4"] + ["-c:v", "libx265", "-x265-params",
        "log-level=error:keyint=24:min-keyint=24:open-gop=1:bframes=3", "-pix_fmt", "yuv420p", "-tag:v", "hvc1", "-an"], HEVC, "open-GOP HEVC (CRA + RASL)")
# PH06-G03 (N1): overlapping audio timestamps over a 48 kHz stereo s16 index ramp (frame n: L = n & 0x7FFF, R = n >> 15,
# media time n / 48000 s). Segments are concatenated with "duration" shorter than their content, so the next segment's
# timestamps step back: clamped by the muxer (whole repeated frames) or partially overlapping (non-frame-aligned).
def ramp_wav(name, secs):
    import array, struct
    a = array.array("h")
    for n in range(48000 * secs):
        a.append(n & 0x7FFF); a.append(n >> 15)
    if sys.byteorder != "little":
        a.byteswap()
    data = a.tobytes()
    fmt = struct.pack("<HHIIHH", 1, 2, 48000, 48000 * 4, 4, 16)
    body = b"WAVE" + b"fmt " + struct.pack("<I", len(fmt)) + fmt + b"data" + struct.pack("<I", len(data)) + data
    p = os.path.join(OUT, name)
    open(p, "wb").write(b"RIFF" + struct.pack("<I", len(body)) + body)
    return p


_r10 = ramp_wav("_ramp10.wav", 10)
# segments (start, end) in seconds; each next start lies before the previous end: overlaps 0.2 s (frame aligned),
# 0.193 s (partial frame: 144 samples of the first unclamped frame repeat), 0.05 s, 0.1 s
_segs = [(0.0, 3.0), (2.8, 5.0), (4.807, 6.5), (6.45, 8.0), (7.9, 10.0)]
_parts = []
for i, (a, b) in enumerate(_segs):
    nm = "_ovl%d.mkv" % i
    if run(nm, ["-i", _r10, "-af", f"atrim=start={a}:end={b},asetnsamples=n=480:p=0", "-c:a", "pcm_s16le"], True, "overlap part"):
        _parts.append((os.path.join(OUT, nm), a, b))
if len(_parts) == len(_segs):
    lst = os.path.join(OUT, "_ovl.ffconcat")
    with open(lst, "w") as f:
        f.write("ffconcat version 1.0\n")
        for k, (pth, a, b) in enumerate(_parts):
            nxt = _segs[k + 1][0] if k + 1 < len(_segs) else b
            # absolute path: the concat demuxer resolves relative entries against the list's own directory
            f.write("file '%s'\nduration %.3f\n" % (os.path.abspath(pth).replace("\\", "/"), nxt - a))
    run("audio_overlap_ramp.mkv", ["-f", "concat", "-safe", "0", "-i", lst, "-c", "copy"], True,
        "index ramp 10 s with 4 timestamp overlaps (0.2 / 0.193 / 0.05 / 0.1 s)")
    os.remove(lst)
for pth, a, b in _parts:
    os.remove(pth)
    manifest["fixtures"].pop(os.path.basename(pth), None)
os.rename(_r10, os.path.join(OUT, "audio_ramp_ref.wav"))   # the same ramp without overlaps: resampling reference
manifest["fixtures"]["audio_ramp_ref.wav"] = {"bytes": os.path.getsize(os.path.join(OUT, "audio_ramp_ref.wav")), "note": "48 kHz stereo s16 index ramp, 10 s (reference for M28)"}
run("unsupported_mpeg4.mp4", lav + ["testsrc2=size=320x240:rate=25:duration=1"] + ["-c:v", "mpeg4", "-an"], True, "MPEG-4 Part 2: decoder not in the minimal build")
run("unsupported.mp3", lav + ["sine=frequency=440:sample_rate=44100:duration=1"] + ["-c:a", "libmp3lame"], MP3, "MP3 container not in the minimal build")
run("unsupported.ogg", lav + ["sine=frequency=440:sample_rate=44100:duration=1"] + ["-c:a", VORBIS or "vorbis"] + (["-strict", "-2"] if VORBIS == "vorbis" else []), VORBIS, "Ogg container not in the minimal build")
if not QUICK:
    run("cfr_1080p_h264.mp4", lav + ["testsrc2=size=1920x1080:rate=30:duration=10"] + lav + [st_audio + ":d=10"] + h264_args(60) +
        ["-c:a", "aac", "-shortest"], H264, "benchmark 1080p30")
    run("long_audio_aac.m4a", lav + ["aevalsrc=0.3*sin(2*PI*(200+100*sin(2*PI*0.1*t))*t)|0.3*sin(2*PI*330*t):s=48000:c=stereo:d=600"] +
        ["-c:a", "aac", "-b:a", "64k"], True, "10 min stereo 48 kHz: bounded-memory ASR PCM run")
    run("long_video_h264.mp4", lav + ["testsrc2=size=640x360:rate=30:duration=120"] + h264_args(60) + ["-an"], H264, "2 min video: bounded-memory decode")

# damaged files derived from the CFR fixture
src = os.path.join(OUT, "cfr_h264_aac.mp4")
if os.path.exists(src):
    data = open(src, "rb").read()
    open(os.path.join(OUT, "truncated.mp4"), "wb").write(data[: int(len(data) * 0.55)])
    mid = bytearray(data)
    off = len(mid) // 2
    for i in range(off, min(off + 20000, len(mid))):
        mid[i] = 0xFF
    open(os.path.join(OUT, "corrupt_mid.mp4"), "wb").write(bytes(mid))
    manifest["fixtures"]["truncated.mp4"] = {"bytes": int(len(data) * 0.55), "note": "first 55% of cfr_h264_aac.mp4"}
    manifest["fixtures"]["corrupt_mid.mp4"] = {"bytes": len(mid), "note": "20000 bytes overwritten with 0xFF at 50%"}
seed = 0x2545F491
garbage = bytearray()
for _ in range(65536):
    seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF
    garbage.append((seed >> 16) & 0xFF)
open(os.path.join(OUT, "garbage.mp4"), "wb").write(bytes(garbage))
open(os.path.join(OUT, "empty.mp4"), "wb").close()
manifest["fixtures"]["garbage.mp4"] = {"bytes": 65536, "note": "LCG bytes"}
manifest["fixtures"]["empty.mp4"] = {"bytes": 0, "note": "zero bytes"}
vo = os.path.join(OUT, "video_only_h264.mp4")
if os.path.exists(vo):
    shutil.copyfile(vo, os.path.join(OUT, "ویدیو آزمایشی.mp4"))
    manifest["fixtures"]["ویدیو آزمایشی.mp4"] = {"bytes": os.path.getsize(vo), "note": "Unicode (Persian) file name"}
json.dump(manifest, open(os.path.join(OUT, "fixtures.json"), "w", encoding="utf-8"), indent=1, ensure_ascii=False)
print("skipped:", manifest["skipped"])
