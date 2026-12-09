#!/usr/bin/env python3
"""PH06-G-QA01 independent QA fixtures for the Media Engine (media@1).

    qa_fixtures.py FFMPEG_EXE OUT_DIR

Synthetic only (Python-generated PCM and FFmpeg lavfi sources); no third-party or owner media. The FFmpeg CLI is a
TEST-ONLY generator (CI: the same SHA-256-pinned BtbN LGPL build the author used; never shipped, never called by the
engine). Every expected value used by qa_media.c is a generator parameter, not an engine output:

  ramp48k_s16.wav        48 kHz stereo s16, 480000 frames; frame n: L = n & 0x7FFF, R = n >> 15 (exact index oracle)
  sine440_44k_f32.wav    44.1 kHz stereo f32, 10 s, 0.5*sin(2*pi*440*t) both channels (phase 0 at t = 0)
  antiphase_48k_f32.wav  48 kHz stereo f32, L = +0.5 sin, R = -0.5 sin (mono average must cancel)
  fullscale_48k_f32.wav  48 kHz stereo f32, 0.99*sin(2*pi*1000*t) both channels (no clip, no attenuation)
  tones_48k_mono_f32.wav 48 kHz mono f32, 0.25 sin 7 kHz + 0.25 sin 9.5 kHz (passband / alias rejection at 16 kHz)
  big_600s.wav           48 kHz stereo s16, 600 s (probe fingerprint cancellation)
  luma_cfr25.{mp4,mkv}   160x120, 25 fps, 100 frames, GOP 25; frame n has uniform luma 16 + 2*(n mod 100)
  luma_hevc.mp4          same content, HEVC
  vfr_luma.{mp4,mkv}     50 frames, explicit times: 40 ms steps, then 120 ms steps (frames 20-29), then 40 ms; luma = index
  hts_luma.mp4           60 frames at 30000/1001 fps in a 3,000,000 Hz track time base; luma = index
  rot{90,180,270}.mp4    320x180 grey with a red 80x45 block top-left; display matrix = clockwise rotation
  av_offset.mp4          luma video 0-4 s + mono AAC 48 kHz starting at 0.5 s
  odd321x181_vp9.webm    VP9 321x181; odd_rot90_vp9.mp4 VP9 321x181 with a 90 degree display matrix
  colour_bars_{360,720}.mp4  8 vertical colour bars (75 %), untagged (matrix rule: < 720 lines BT.601, >= 720 BT.709)
  gap_{15ms,300ms}.mkv   16 kHz sine 3 s with a timestamp gap at 1.0 s; gap_12s.mkv: 20 s with a gap 4-16 s
  damaged set            trunc_5/mid/95.mp4, nofs_trunc_95.mp4, zeroed_mid.mp4, moov_garbled.mp4, trunc_mid.{mkv,webm,wav},
                         header_only.wav, garbage.bin, empty.mp4, text.txt
"""
import json, math, os, random, struct, subprocess, sys

FF, OUT = sys.argv[1], sys.argv[2]
os.makedirs(OUT, exist_ok=True)
BITEXACT = ["-fflags", "+bitexact", "-flags:v", "+bitexact", "-flags:a", "+bitexact", "-map_metadata", "-1"]
ENC = set()
for l in subprocess.run([FF, "-hide_banner", "-encoders"], capture_output=True, text=True).stdout.splitlines():
    p = l.split()
    if len(p) > 1 and len(p[0]) == 6:
        ENC.add(p[1])


def pick(*n):
    return next((x for x in n if x in ENC), None)


H264, HEVC, VP9 = pick("libopenh264", "libx264"), pick("libkvazaar", "libx265"), pick("libvpx-vp9")
man = {"generator": subprocess.run([FF, "-hide_banner", "-version"], capture_output=True, text=True).stdout.splitlines()[0],
       "encoders": {"h264": H264, "hevc": HEVC, "vp9": VP9}, "fixtures": {}, "skipped": {}}


def h264(gop):
    if H264 == "libx264":
        return ["-c:v", "libx264", "-preset", "veryfast", "-crf", "8", "-g", str(gop), "-bf", "0", "-pix_fmt", "yuv420p"]
    return ["-c:v", "libopenh264", "-g", str(gop), "-b:v", "4M", "-pix_fmt", "yuv420p"]


def hevc(gop):
    if HEVC == "libkvazaar":
        return ["-c:v", "libkvazaar", "-kvazaar-params", f"threads=0,owf=0,preset=ultrafast,qp=8,period={gop}", "-pix_fmt", "yuv420p", "-tag:v", "hvc1"]
    return ["-c:v", "libx265", "-x265-params", f"log-level=error:crf=8:keyint={gop}:min-keyint={gop}", "-pix_fmt", "yuv420p", "-tag:v", "hvc1"]


def ff(name, args, need=True, note=""):
    dst = os.path.join(OUT, name)
    if not need:
        man["skipped"][name] = "encoder not available"
        print("SKIP", name)
        return False
    r = subprocess.run([FF, "-hide_banner", "-loglevel", "error", "-y"] + args + BITEXACT + [dst], capture_output=True, text=True)
    if r.returncode != 0:
        if os.path.exists(dst):
            os.remove(dst)
        man["skipped"][name] = "generator failed: " + r.stderr.strip()[-300:]
        print("FAIL", name, r.stderr[-300:])
        return False
    man["fixtures"][name] = {"bytes": os.path.getsize(dst), "note": note}
    print("OK  ", name, os.path.getsize(dst))
    return True


def wav(name, rate, ch, fmt, frames, sample, note=""):
    """fmt 'pcm16' or 'f32'; sample(n, c) -> value (int or float)"""
    bps = 2 if fmt == "pcm16" else 4
    tag = 1 if fmt == "pcm16" else 3
    data = bytearray()
    pk = "<h" if fmt == "pcm16" else "<f"
    for n in range(frames):
        for c in range(ch):
            data += struct.pack(pk, sample(n, c))
    with open(os.path.join(OUT, name), "wb") as f:
        fmtck = struct.pack("<HHIIHH", tag, ch, rate, rate * ch * bps, ch * bps, bps * 8)
        if tag == 3:
            fmtck += struct.pack("<H", 0)
        body = b"WAVE" + b"fmt " + struct.pack("<I", len(fmtck)) + fmtck
        if tag == 3:
            body += b"fact" + struct.pack("<II", 4, frames)
        body += b"data" + struct.pack("<I", len(data)) + bytes(data)
        f.write(b"RIFF" + struct.pack("<I", len(body)) + body)
    man["fixtures"][name] = {"bytes": os.path.getsize(os.path.join(OUT, name)), "note": note}
    print("OK  ", name)


TWO_PI = 2 * math.pi
wav("ramp48k_s16.wav", 48000, 2, "pcm16", 480000, lambda n, c: (n & 0x7FFF) if c == 0 else (n >> 15), "index ramp")
wav("sine440_44k_f32.wav", 44100, 2, "f32", 441000, lambda n, c: 0.5 * math.sin(TWO_PI * 440 * n / 44100))
wav("antiphase_48k_f32.wav", 48000, 2, "f32", 96000, lambda n, c: (0.5 if c == 0 else -0.5) * math.sin(TWO_PI * 300 * n / 48000))
wav("fullscale_48k_f32.wav", 48000, 2, "f32", 96000, lambda n, c: 0.99 * math.sin(TWO_PI * 1000 * n / 48000))
wav("tones_48k_mono_f32.wav", 48000, 1, "f32", 96000, lambda n, c: 0.25 * math.sin(TWO_PI * 7000 * n / 48000) + 0.25 * math.sin(TWO_PI * 9500 * n / 48000))
# big file: one second repeated (content irrelevant; size drives the fingerprint time)
one = bytearray()
for n in range(48000):
    v = int(8000 * math.sin(TWO_PI * 440 * n / 48000))
    one += struct.pack("<hh", v, v)
with open(os.path.join(OUT, "big_600s.wav"), "wb") as f:
    size = len(one) * 600
    f.write(b"RIFF" + struct.pack("<I", 36 + size) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 2, 48000, 192000, 4, 16) + b"data" + struct.pack("<I", size))
    for _ in range(600):
        f.write(one)
man["fixtures"]["big_600s.wav"] = {"bytes": os.path.getsize(os.path.join(OUT, "big_600s.wav"))}

lav = ["-f", "lavfi", "-i"]
luma = "color=c=black:s=160x120:r=25:d=4,format=yuv420p,geq=lum='16+2*mod(N\\,100)':cb=128:cr=128"
if ff("luma_cfr25.mp4", lav + [luma] + h264(25) + ["-an", "-movflags", "+faststart"], H264, "luma = 16 + 2*index"):
    ff("luma_cfr25.mkv", ["-i", os.path.join(OUT, "luma_cfr25.mp4"), "-c", "copy"])
    ff("nofs_luma.mp4", lav + [luma] + h264(25) + ["-an"], H264, "moov at the end")
def ff_try(name, variants, note):
    """first working variant wins (encoder option sets differ between generator builds); the variant used is recorded"""
    for i, args in enumerate(variants):
        if ff(name, args, True, note + " [variant %d]" % i):
            man["skipped"].pop(name, None)
            return True
    return False


if HEVC == "libkvazaar":
    kv = lambda prm, size="160x120": lav + [luma.replace("160x120", size)] + ["-c:v", "libkvazaar", "-kvazaar-params", prm, "-pix_fmt", "yuv420p", "-tag:v", "hvc1", "-an"]
    base = "threads=0,owf=0,preset=ultrafast"
    # QA02: the author's adaptation A3 adopted after independent assessment: kvazaar's cpuid=0 (no SIMD) variants appended
    # AFTER the original variants (BtbN kvazaar crashes in AVX2 paths on Intel runners); stream properties re-verified by
    # tools/fixture_oracle.py (frame oracle + reordering/leading-picture structure) on every run.
    ff_try("luma_hevc.mp4", [kv(base + ",qp=8,period=24"), kv(base + ",period=24"), kv(base), kv(base, "320x240")]
           + [kv("cpuid=0," + base + ",qp=8,period=24"), kv("cpuid=0," + base)], "HEVC low delay")
    # random-access GOP (reordering, leading pictures): kvazaar is the only reordering encoder in the LGPL generator
    ff_try("luma_hevc_ra.mp4", [kv(base + ",qp=8,gop=8,period=24,open-gop=1"), kv(base + ",gop=8,period=24"), kv(base + ",gop=8"),
                                kv(base + ",gop=8", "320x240")]
           + [kv("cpuid=0," + base + ",qp=8,gop=8,period=24,open-gop=1"), kv("cpuid=0," + base + ",gop=8,period=24")],
           "HEVC random access GOP 8")
    # QA02 A3 controls: the same random-access parameter set forced with SIMD (as in variant 0) and without (cpuid=0)
    ff("luma_hevc_ra_simd.mp4", kv(base + ",qp=8,gop=8,period=24,open-gop=1"), True, "HEVC RA, kvazaar SIMD (variant 0 forced)")
    ff("luma_hevc_ra_nosimd.mp4", kv("cpuid=0," + base + ",qp=8,gop=8,period=24,open-gop=1"), True, "HEVC RA, kvazaar cpuid=0 (A3 variant forced)")
elif HEVC:
    ff("luma_hevc.mp4", lav + [luma] + hevc(25) + ["-an"], True)
vfr_expr = "if(lt(N\\,20)\\,40*N\\,if(lt(N\\,30)\\,800+120*(N-20)\\,2000+40*(N-30)))"
vfr = "color=c=black:s=160x120:r=25:d=2,format=yuv420p,geq=lum='16+2*N':cb=128:cr=128,settb=1/1000,setpts='" + vfr_expr + "'"
ff("vfr_luma.mp4", lav + [vfr] + ["-fps_mode", "passthrough"] + h264(250) + ["-an", "-video_track_timescale", "1000"], H264, "explicit VFR times")
ff("vfr_luma.mkv", lav + [vfr] + ["-fps_mode", "passthrough"] + h264(250) + ["-an"], H264, "explicit VFR times")
hts = "color=c=black:s=160x120:r=30000/1001:d=2.002,format=yuv420p,geq=lum='16+2*N':cb=128:cr=128"
ff("hts_luma.mp4", lav + [hts] + h264(30) + ["-an", "-video_track_timescale", "3000000", "-frames:v", "60"], H264, "3 MHz track time base")
rot_src = os.path.join(OUT, "_rot_src.mp4")
if ff("_rot_src.mp4", lav + ["color=c=gray:s=320x180:r=30:d=1,drawbox=x=0:y=0:w=80:h=45:color=red:t=fill"] + h264(30) + ["-an"], H264):
    for deg in (90, 180, 270):
        ff(f"rot{deg}.mp4", ["-display_rotation:v:0", str((360 - deg) % 360), "-i", rot_src, "-c", "copy"], True, f"{deg} cw")
    os.remove(rot_src)
    man["fixtures"].pop("_rot_src.mp4", None)
ff("av_offset.mp4", lav + [luma] + ["-itsoffset", "0.5"] + lav + ["sine=frequency=1000:sample_rate=48000:duration=3.5"] +
   h264(25) + ["-c:a", "aac", "-b:a", "96k", "-ac", "1", "-map", "0:v", "-map", "1:a"], H264, "audio starts at 0.5 s")
vp9 = ["-c:v", "libvpx-vp9", "-deadline", "realtime", "-cpu-used", "8", "-b:v", "1M", "-pix_fmt", "yuv420p"]
ff("odd321x181_vp9.webm", lav + ["color=c=gray:s=321x181:r=30:d=1,drawbox=x=0:y=0:w=81:h=45:color=red:t=fill,format=yuv420p"] + vp9 + ["-an"], VP9, "odd dimensions")
ff("odd_rot90_vp9.mp4", ["-display_rotation:v:0", "270", "-i", os.path.join(OUT, "odd321x181_vp9.webm"), "-c", "copy"],
   VP9 is not None and os.path.exists(os.path.join(OUT, "odd321x181_vp9.webm")), "odd dims, 90 cw")
bars = "geq=r='191*(eq(floor(X*8/W)\\,0)+eq(floor(X*8/W)\\,1)+eq(floor(X*8/W)\\,4)+eq(floor(X*8/W)\\,5))':" \
       "g='191*(eq(floor(X*8/W)\\,0)+eq(floor(X*8/W)\\,1)+eq(floor(X*8/W)\\,2)+eq(floor(X*8/W)\\,3))':" \
       "b='191*(eq(floor(X*8/W)\\,0)+eq(floor(X*8/W)\\,2)+eq(floor(X*8/W)\\,4)+eq(floor(X*8/W)\\,6))'"
for h, w in ((360, 640), (720, 1280)):
    ff(f"colour_bars_{h}.mp4", lav + [f"color=c=black:s={w}x{h}:r=25:d=0.4,format=gbrp,{bars}"] + h264(25) + ["-an"], H264, "8 bars")
gsrc = ["-f", "lavfi", "-i", "sine=frequency=440:sample_rate=16000:duration=%g"]
for name, dur, a, b in (("gap_15ms.mkv", 3, 1.0, 1.015), ("gap_300ms.mkv", 3, 1.0, 1.3), ("gap_12s.mkv", 20, 4.0, 16.0)):
    ff(name, ["-f", "lavfi", "-i", f"sine=frequency=440:sample_rate=16000:duration={dur}", "-af",
              f"asetnsamples=n=16,aselect='not(between(t\\,{a}\\,{b - 0.0005}))'", "-c:a", "pcm_s16le"], True, f"gap {a}-{b} s")

# damaged inputs (deterministic)
def put(name, data, note):
    with open(os.path.join(OUT, name), "wb") as f:
        f.write(data)
    man["fixtures"][name] = {"bytes": len(data), "note": note}


def rd(name):
    p = os.path.join(OUT, name)
    return open(p, "rb").read() if os.path.exists(p) else None


src = rd("luma_cfr25.mp4")
if src:
    put("trunc_5.mp4", src[: len(src) * 5 // 100], "first 5%")
    put("trunc_mid.mp4", src[: len(src) // 2], "first 50%")
    put("trunc_95.mp4", src[: len(src) * 95 // 100], "first 95%")
    z = bytearray(src)
    o = len(z) // 2
    z[o:o + 4096] = b"\0" * min(4096, len(z) - o)
    put("zeroed_mid.mp4", bytes(z), "4 KiB zeroed at 50%")
    g = bytearray(src)
    i = g.find(b"moov")
    if i > 0:
        rnd = random.Random(7731)
        for k in range(i + 8, min(i + 400, len(g)), 7):
            g[k] = rnd.randrange(256)
        put("moov_garbled.mp4", bytes(g), "moov payload bytes scrambled")
nofs = rd("nofs_luma.mp4")
if nofs:
    put("nofs_trunc_95.mp4", nofs[: len(nofs) * 95 // 100], "moov-at-end file truncated: moov lost")
for n, ext in (("luma_cfr25.mkv", "mkv"), ("odd321x181_vp9.webm", "webm"), ("ramp48k_s16.wav", "wav")):
    d = rd(n)
    if d:
        put("trunc_mid." + ext, d[: len(d) // 2], "first 50% of " + n)
r = rd("ramp48k_s16.wav")
if r:
    put("header_only.wav", r[:44], "WAV header, no data")
rnd = random.Random(0x5EED)
put("garbage.bin", bytes(rnd.randrange(256) for _ in range(65536)), "random bytes")
put("empty.mp4", b"", "zero bytes")
put("text.txt", b"hello, this is not media\n" * 40, "text")
# ---- QA02 timeline fixtures: 48 kHz stereo s16 index ramp (L = n & 0x7FFF, R = n >> 15), sample n at media time n/48000 s
import array
def ramp_wav(name, secs):
    a = array.array("h")
    for n in range(48000 * secs):
        a.append(n & 0x7FFF); a.append(n >> 15)
    if sys.byteorder != "little":
        a.byteswap()
    data = a.tobytes()
    fmtck = struct.pack("<HHIIHH", 1, 2, 48000, 48000 * 4, 4, 16)
    body = b"WAVE" + b"fmt " + struct.pack("<I", len(fmtck)) + fmtck + b"data" + struct.pack("<I", len(data)) + data
    with open(os.path.join(OUT, name), "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", len(body)) + body)
    return os.path.join(OUT, name)
r20 = ramp_wav("_ramp20.wav", 20)
r10 = ramp_wav("_ramp10.wav", 10)
pcm = ["-c:a", "pcm_s16le"]
ff("gapramp_12s.mkv", ["-i", r20, "-af", "asetnsamples=n=480,aselect='not(between(t\\,4\\,15.9995))'"] + pcm, True, "ramp 20 s, gap 4-16 s")
ff("gapramp_5s.mkv", ["-i", r10, "-af", "asetnsamples=n=480,aselect='not(between(t\\,4\\,8.9995))'"] + pcm, True, "ramp 10 s, gap 4-9 s")
ff("gapramp_jitter.mkv", ["-i", r10, "-af", "asetnsamples=n=48,aselect='not(between(mod(n\\,250)\\,247\\,249))'"] + pcm, True,
   "ramp 10 s, 3 ms removed after every 247 ms (1 ms frames)")
ffA, ffB = os.path.join(OUT, "_ovA.mkv"), os.path.join(OUT, "_ovB.mkv")
if ff("_ovA.mkv", ["-i", r10, "-af", "atrim=end=3,asetnsamples=n=480"] + pcm, True, "overlap part A 0-3 s") and \
   ff("_ovB.mkv", ["-i", r10, "-af", "atrim=start=2.8,asetnsamples=n=480"] + pcm, True, "overlap part B 2.8-10 s (pts kept)"):
    lst = os.path.join(OUT, "_ov.ffconcat")
    with open(lst, "w") as f:
        f.write("ffconcat version 1.0\nfile '%s'\nduration 2.8\nfile '%s'\n" % (ffA.replace("\\", "/"), ffB.replace("\\", "/")))
    ff("overlap_ramp.mkv", ["-f", "concat", "-safe", "0", "-i", lst, "-c", "copy"], True,
       "0.2 s overlap: media 2.8-3.0 s repeated (muxer clamps its packet times to 2.99 s), correct timestamps from 3.0 s")
# ---- QA03 (N1) overlap fixtures (asetnsamples p=0: no zero padding of a segment's last frame, which would be real
# container content and not part of the ramp): segments of ONE continuous source, each keeping its true timestamps; the concat
# demuxer's per-file `duration` places segment k at its own start, so every overlap repeats real earlier audio (and the
# muxer clamps repeated non-monotonic timestamps to the last one, like real remuxed recordings).
def overlap_concat(name, src, segs, nsamp, note, container_args=(), samples=False):
    """segs: (start, end) in seconds, or in 48 kHz samples with samples=True (then NUT intermediates, 1/48000 time base)"""
    parts = []
    ext = ".nut" if samples else ".mkv"
    for k, (a, b) in enumerate(segs):
        part = "_%s_%d%s" % (name.split(".")[0], k, ext)
        if samples:
            flt = ("atrim=start_sample=%d" % a) + ((":end_sample=%d" % b) if b is not None else "") + ",asetnsamples=n=%d:p=0" % nsamp
        else:
            flt = ("atrim=start=%r" % a) + ((":end=%r" % b) if b is not None else "") + ",asetnsamples=n=%d:p=0" % nsamp
        if not ff(part, ["-i", src, "-af", flt] + pcm, True, "segment"):
            return False
        parts.append(os.path.join(OUT, part))
    lst = os.path.join(OUT, "_%s.ffconcat" % name.split(".")[0])
    with open(lst, "w") as f:
        f.write("ffconcat version 1.0\n")
        for k, part in enumerate(parts):
            f.write("file '%s'\n" % part.replace("\\", "/"))
            if k + 1 < len(segs):
                d = segs[k + 1][0] - (segs[k][0] if k else 0)
                f.write("duration %r\n" % (d / 48000.0 if samples else d))
    ok = ff(name, ["-f", "concat", "-safe", "0", "-i", lst, "-c", "copy"] + list(container_args), True, note)
    for part in parts:
        try:
            os.remove(part); man["fixtures"].pop(os.path.basename(part), None)
        except OSError:
            pass
    return ok
r10 = ramp_wav("_ramp10.wav", 10)
r20 = ramp_wav("_ramp20.wav", 20)
overlap_concat("ovpart_ramp.mkv", r10, [(0, 3.0), (2.995, None)], 480, "5 ms partial overlap, true timestamps")
overlap_concat("ovmulti_ramp.mkv", r10, [(0, 3.0), (2.8, 6.0), (5.995, 8.0), (7.5, None)], 480,
               "0.2 s repeated (clamped), 5 ms partial (true), 0.5 s repeated (clamped)")
overlap_concat("ovodd_ramp.nut", r10, [(0, 144384), (144284, None)], 1024,
               "1024-sample frames, 100-sample partial overlap, NUT 1/48000 time base", samples=True)
# overlap at 2.9-3.0 s, then a 12 s gap 5-17 s (> 10 s: re-based discontinuity)
if ff("_ovgA.mkv", ["-i", r20, "-af", "atrim=end=3,asetnsamples=n=480:p=0"] + pcm, True, "seg") and \
   ff("_ovgB.mkv", ["-i", r20, "-af", "atrim=start=2.9,asetnsamples=n=480:p=0,aselect='not(between(t\\,5\\,16.9995))'"] + pcm, True, "seg"):
    lst = os.path.join(OUT, "_ovg.ffconcat")
    with open(lst, "w") as f:
        f.write("ffconcat version 1.0\nfile '%s'\nduration 2.9\nfile '%s'\n" % (os.path.join(OUT, "_ovgA.mkv").replace("\\", "/"),
                                                                              os.path.join(OUT, "_ovgB.mkv").replace("\\", "/")))
    ff("ovgap_ramp.mkv", ["-f", "concat", "-safe", "0", "-i", lst, "-c", "copy"], True, "0.1 s overlap at 3 s, gap 5-17 s")
for rate, nm in ((44100, "sine44"), (48000, "sine48")):
    src = os.path.join(OUT, "_%s.wav" % nm)
    subprocess.run([FF, "-v", "error", "-y", "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=%d:duration=10" % rate, "-c:a", "pcm_s16le", src], check=True)
    ff("%s_clean.mkv" % nm, ["-i", src, "-af", "asetnsamples=n=%d:p=0" % (rate // 100)] + pcm, True, "clean reference")
    if rate == 44100:
        overlap_concat("ovsine44_clamped.mkv", src, [(0, 3.0), (2.8, None)], 441, "0.2 s repeated (clamped)")
        overlap_concat("ovsine44_partial.mkv", src, [(0, 3.0), (2.995, None)], 441, "5 ms partial overlap")
    else:
        overlap_concat("ovsine48_multi.mkv", src, [(0, 3.0), (2.8, 6.0), (5.995, 8.0), (7.5, None)], 480, "three overlaps")
    os.remove(src)
for tmp in ["_ovgA.mkv", "_ovgB.mkv"] + [n for n in os.listdir(OUT) if n.endswith(".ffconcat")] + ["_ovA.mkv", "_ovB.mkv"]:
    try:
        os.remove(os.path.join(OUT, tmp)); man["fixtures"].pop(tmp, None)
    except OSError:
        pass

for tmp in ("_ramp20.wav", "_ramp10.wav"):
    try:
        os.remove(os.path.join(OUT, tmp))
    except OSError:
        pass

json.dump(man, open(os.path.join(OUT, "qa_fixtures.json"), "w", encoding="utf-8"), indent=1, ensure_ascii=False)
print("skipped:", man["skipped"])
