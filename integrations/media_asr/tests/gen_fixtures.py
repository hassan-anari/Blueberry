#!/usr/bin/env python3
"""PH06-GH01 Media->ASR integration fixtures (test-only; nothing here ships).

    gen_fixtures.py FFMPEG ASR_FX_DIR OUT_DIR

ASR_FX_DIR is the rights-cleared Persian speech set prepared by PR #7's prepare.py (FLEURS fa_ir, CC BY 4.0; formerly the
`asr-fixtures` artifact of ASR run 48327097364, since PH06-GH-R03 regenerated sample-identically in CI by
regen_asr_fixtures.py from the pinned upstream revision). FFMPEG is the SHA-256-pinned test-only BtbN CLI also used by Media QA.
Every expected value is a generator parameter (offsets, gaps, ranges) or a lossless reference WAV written here, never an
engine output. Writes OUT_DIR/fixtures.json (what each file is, its expected media timeline and reference).

Speech (16 kHz mono s16 source = concatenated FLEURS clips):
  sp_ref.wav            clean reference, ~90 s                       (WAV through media@1 = lossless)
  sp_off.mkv            same PCM, every timestamp +12.345 s           (pcm_s16le; start_us 12 345 000)
  sp_aac.mp4            H.264 160x120 + AAC 48 kHz stereo, audio starts 0.600 s after the video (lossy)
  sp_opus.webm          Opus 48 kHz mono (lossy, another container)
  sp_gap3.mkv           A (30 s) | 3 s timestamp gap | B (30 s)       (media@1 fills: <= 10 s)
  sp_gap15.mkv          A | 15 s gap | B                              (media@1 jumps: > 10 s; adapter fills lazily)
  sp_gap300.mkv         A | 300 s gap | B                             (long discontinuity: 4.8 M silence frames, O(1) memory)
  sp_ovl.mkv            A then B' = B with 0.2 s of A's end repeated, true timestamps (overlap)
  sp_long.mkv           20 min (sp_ref looped), pcm_s16le             (long-stream bounds, performance)
  sp_long_aac.mp4       20 min AAC 48 kHz stereo + H.264              (decode + resample cost)
  video_only.mp4        H.264, no audio stream                        (missing audio)
  sp_aac_trunc.mp4      sp_aac.mp4 (faststart) truncated at 55 %      (truncated)
  sp_aac_nomoov.mp4     sp_aac.mp4 (moov at end) truncated at 55 %    (unopenable)
  sp_off_corrupt.mkv    sp_off.mkv with 64 KiB overwritten at 40 %    (corrupt)
  refs: sp_gapN_ref.wav / sp_ovl_ref.wav (expected continuous PCM), sp_slice_*.wav (requested subranges)
Ramps (16 kHz mono s16, sample n = (n mod 30011) + 1: exact index oracle, no resampling):
  r16_ref.wav, r16_off.mkv (+3.5 s), r16_gap5.mkv (gap 2-7 s), r16_gap12.mkv (gap 4-16 s), r16_ovl.mkv (0.2 s overlap)
48 kHz stereo ramps identical to Media QA's ramp_wav (L = n & 0x7FFF, R = n >> 15), the clean references for the QA
DA4/DB1 overlap fixtures:  qa_ramp10_clean.wav, qa_ramp20_clean.wav
"""
import array, json, os, struct, subprocess, sys

FF, FX, OUT = sys.argv[1], os.path.abspath(sys.argv[2]), os.path.abspath(sys.argv[3])
os.makedirs(OUT, exist_ok=True)
SR = 16000
BITEXACT = ["-fflags", "+bitexact", "-flags:v", "+bitexact", "-flags:a", "+bitexact", "-map_metadata", "-1"]
man = {"generator": subprocess.run([FF, "-hide_banner", "-version"], capture_output=True, text=True).stdout.splitlines()[0],
       "fixtures": {}}
ENC = set()
for l in subprocess.run([FF, "-hide_banner", "-encoders"], capture_output=True, text=True).stdout.splitlines():
    p = l.split()
    if len(p) > 1 and len(p[0]) == 6:
        ENC.add(p[1])
H264 = "libopenh264" if "libopenh264" in ENC else "libx264"


def run(args):
    subprocess.run([FF, "-v", "error", "-y"] + args, check=True)


def write_wav(path, samples, rate=SR, ch=1):
    a = array.array("h", samples)
    if sys.byteorder != "little":
        a.byteswap()
    data = a.tobytes()
    fmt = struct.pack("<HHIIHH", 1, ch, rate, rate * 2 * ch, 2 * ch, 16)
    body = b"WAVE" + b"fmt " + struct.pack("<I", len(fmt)) + fmt + b"data" + struct.pack("<I", len(data)) + data
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", len(body)) + body)


def read_wav16(path):
    with open(path, "rb") as f:
        b = f.read()
    assert b[:4] == b"RIFF" and b[8:12] == b"WAVE"
    i, rate, ch = 12, None, None
    while i + 8 <= len(b):
        ck, sz = b[i:i + 4], struct.unpack("<I", b[i + 4:i + 8])[0]
        if ck == b"fmt ":
            tag, ch, rate = struct.unpack("<HHI", b[i + 8:i + 16])
            assert tag == 1 and ch == 1 and rate == SR, (path, tag, ch, rate)
        elif ck == b"data":
            a = array.array("h")
            a.frombytes(b[i + 8:i + 8 + sz])
            if sys.byteorder != "little":
                a.byteswap()
            return a
        i += 8 + sz + (sz & 1)
    raise ValueError(path)


def note(name, **kv):
    p = os.path.join(OUT, name)
    kv["bytes"] = os.path.getsize(p)
    man["fixtures"][name] = kv


# ------------------------------------------------------------------ speech source: consecutive fleurs_core clips
rows = [json.loads(l) for l in open(os.path.join(FX, "fleurs_core.ref.jsonl"), encoding="utf-8")]
clips, total, used = [], 0, []
for r in rows:
    a = read_wav16(os.path.join(FX, r["wav"]))
    clips.append(a)
    used.append({"id": r["id"], "frames": len(a), "ref": r["ref"]})
    total += len(a)
    if total >= 90 * SR:
        break
sp = array.array("h")
for a in clips:
    sp.extend(a)
write_wav(os.path.join(OUT, "sp_ref.wav"), sp)
note("sp_ref.wav", kind="speech", lossless=True, start_us=0, frames=len(sp), clips=used)
N = len(sp)
A, B = sp[:30 * SR], sp[30 * SR:60 * SR]
write_wav(os.path.join(OUT, "_A.wav"), A)
write_wav(os.path.join(OUT, "_B.wav"), B)

pcm = ["-c:a", "pcm_s16le"]
run(["-i", os.path.join(OUT, "sp_ref.wav"), "-af", "asetnsamples=n=320:p=0"] + pcm + ["-output_ts_offset", "12.345"] + BITEXACT +
    [os.path.join(OUT, "sp_off.mkv")])
note("sp_off.mkv", kind="speech", lossless=True, start_us=12345000, frames=N, ref="sp_ref.wav", offset_frames=197520)

video = ["-f", "lavfi", "-i", "color=c=0x303030:s=160x120:r=25"]
run(video + ["-itsoffset", "0.6", "-i", os.path.join(OUT, "sp_ref.wav"), "-map", "0:v", "-map", "1:a", "-t", "%.3f" % (N / SR + 0.6),
             "-c:v", H264, "-g", "50", "-b:v", "200k", "-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", "128k", "-ar", "48000", "-ac", "2",
             "-movflags", "+faststart"] + BITEXACT + [os.path.join(OUT, "sp_aac.mp4")])
note("sp_aac.mp4", kind="speech", lossless=False, start_us=600000, frames=N, ref="sp_ref.wav", codec="aac 48k stereo")
run(video + ["-itsoffset", "0.6", "-i", os.path.join(OUT, "sp_ref.wav"), "-map", "0:v", "-map", "1:a", "-t", "%.3f" % (N / SR + 0.6),
             "-c:v", H264, "-g", "50", "-b:v", "200k", "-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", "128k", "-ar", "48000", "-ac", "2"]
    + BITEXACT + [os.path.join(OUT, "_aac_moov_end.mp4")])
if "libopus" in ENC:
    run(["-i", os.path.join(OUT, "sp_ref.wav"), "-c:a", "libopus", "-b:a", "48k", "-ar", "48000", "-ac", "1"] + BITEXACT +
        [os.path.join(OUT, "sp_opus.webm")])
    note("sp_opus.webm", kind="speech", lossless=False, start_us=0, frames=N, ref="sp_ref.wav", codec="opus 48k mono")


def concat(name, parts, durations, note_kw):
    """parts: wav paths (each converted to its own MKV); durations: concat-demuxer `duration` placing part k+1 at the
    running sum (true timestamps of the joined timeline)."""
    mk = []
    for k, p in enumerate(parts):
        q = os.path.join(OUT, "_%s_%d.mkv" % (name.split(".")[0], k))
        run(["-i", p, "-af", "asetnsamples=n=320:p=0"] + pcm + BITEXACT + [q])
        mk.append(q)
    lst = os.path.join(OUT, "_%s.ffconcat" % name.split(".")[0])
    with open(lst, "w") as f:
        f.write("ffconcat version 1.0\n")
        for k, q in enumerate(mk):
            f.write("file '%s'\n" % q.replace("\\", "/"))
            if k < len(durations):
                f.write("duration %r\n" % durations[k])
    run(["-f", "concat", "-safe", "0", "-i", lst, "-c", "copy"] + BITEXACT + [os.path.join(OUT, name)])
    for q in mk + [lst]:
        os.remove(q)
    note(name, **note_kw)


zero = lambda s: array.array("h", [0]) * int(round(s * SR))
for g in (3, 15, 300):
    concat("sp_gap%d.mkv" % g, [os.path.join(OUT, "_A.wav"), os.path.join(OUT, "_B.wav")], [30.0 + g],
           dict(kind="speech", lossless=True, start_us=0, gap_us=[30000000, (30 + g) * 1000000], ref="sp_gap%d_ref.wav" % g))
    write_wav(os.path.join(OUT, "sp_gap%d_ref.wav" % g), A + zero(g) + B)
# overlap: B' starts 0.2 s before A ends and repeats A's last 0.2 s (true timestamps) -> expected = A + B contiguous
write_wav(os.path.join(OUT, "_Bp.wav"), A[-int(0.2 * SR):] + B)
concat("sp_ovl.mkv", [os.path.join(OUT, "_A.wav"), os.path.join(OUT, "_Bp.wav")], [29.8],
       dict(kind="speech", lossless=True, start_us=0, overlap_us=[29800000, 30000000], ref="sp_ovl_ref.wav"))
write_wav(os.path.join(OUT, "sp_ovl_ref.wav"), A + B)
# subranges (media time): [20.5 s, 55.25 s) of sp_ref.wav; [15 s, 40 s) of sp_off.mkv (= [2.655 s, 27.655 s) of the source)
write_wav(os.path.join(OUT, "sp_slice_ref_20500000_55250000.wav"), sp[int(20.5 * SR):int(55.25 * SR)])
write_wav(os.path.join(OUT, "sp_slice_off_15000000_40000000.wav"), sp[int(15 * SR) - 197520:int(40 * SR) - 197520])
man["ranges"] = {"sp_ref.wav": [20500000, 55250000, "sp_slice_ref_20500000_55250000.wav"],
                 "sp_off.mkv": [15000000, 40000000, "sp_slice_off_15000000_40000000.wav"]}
# long stream: 20 minutes (and its clean WAV for the ASR-only baseline, never through Media)
lp = array.array("h")
while len(lp) < 1200 * SR:
    lp.extend(sp)
del lp[1200 * SR:]
write_wav(os.path.join(OUT, "sp_long_ref.wav"), lp)
note("sp_long_ref.wav", kind="speech", lossless=True, start_us=0, frames=len(lp))
del lp
loops = int(20 * 60 * SR / N) + 1
run(["-stream_loop", str(loops - 1), "-i", os.path.join(OUT, "sp_ref.wav"), "-t", "1200", "-af", "asetnsamples=n=1600:p=0"] + pcm +
    BITEXACT + [os.path.join(OUT, "sp_long.mkv")])
note("sp_long.mkv", kind="speech", lossless=True, start_us=0, frames=1200 * SR, loop_frames=N)
run(video + ["-stream_loop", str(loops - 1), "-i", os.path.join(OUT, "sp_ref.wav"), "-map", "0:v", "-map", "1:a", "-t", "1200",
             "-c:v", H264, "-g", "250", "-b:v", "100k", "-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", "96k", "-ar", "48000", "-ac", "2",
             "-movflags", "+faststart"] + BITEXACT + [os.path.join(OUT, "sp_long_aac.mp4")])
note("sp_long_aac.mp4", kind="speech", lossless=False, start_us=0, frames=1200 * SR, codec="aac 48k stereo")
# missing audio, truncated, corrupt
run(video + ["-t", "5", "-c:v", H264, "-pix_fmt", "yuv420p"] + BITEXACT + [os.path.join(OUT, "video_only.mp4")])
note("video_only.mp4", kind="no_audio")
for src, dst in ((os.path.join(OUT, "sp_aac.mp4"), "sp_aac_trunc.mp4"), (os.path.join(OUT, "_aac_moov_end.mp4"), "sp_aac_nomoov.mp4")):
    with open(src, "rb") as f:
        b = f.read()
    with open(os.path.join(OUT, dst), "wb") as f:
        f.write(b[:int(len(b) * 0.55)])
    note(dst, kind="truncated", of=os.path.basename(src), keep=0.55)
os.remove(os.path.join(OUT, "_aac_moov_end.mp4"))
with open(os.path.join(OUT, "sp_off.mkv"), "rb") as f:
    b = bytearray(f.read())
o = int(len(b) * 0.4)
import random
rnd = random.Random(0x6E01)
for k in range(65536):
    b[o + k] = rnd.randrange(256)
with open(os.path.join(OUT, "sp_off_corrupt.mkv"), "wb") as f:
    f.write(b)
note("sp_off_corrupt.mkv", kind="corrupt", of="sp_off.mkv", offset=o, length=65536)

# ------------------------------------------------------------------ 16 kHz ramps (exact sample identity)
def ramp(n0, n):
    return array.array("h", ((k % 30011) + 1 for k in range(n0, n0 + n)))


r20 = ramp(0, 20 * SR)
write_wav(os.path.join(OUT, "r16_ref.wav"), r20[:10 * SR])
note("r16_ref.wav", kind="ramp16", start_us=0, frames=10 * SR, ramp_offset=0)
write_wav(os.path.join(OUT, "_r20.wav"), r20)
run(["-i", os.path.join(OUT, "r16_ref.wav"), "-af", "asetnsamples=n=160:p=0"] + pcm + ["-output_ts_offset", "3.5"] + BITEXACT +
    [os.path.join(OUT, "r16_off.mkv")])
note("r16_off.mkv", kind="ramp16", start_us=3500000, frames=10 * SR, ramp_offset=56000)
run(["-i", os.path.join(OUT, "r16_ref.wav"), "-af", "asetnsamples=n=160,aselect='not(between(t\\,2\\,6.9995))'"] + pcm + BITEXACT +
    [os.path.join(OUT, "r16_gap5.mkv")])
note("r16_gap5.mkv", kind="ramp16", start_us=0, frames=10 * SR, gap_us=[2000000, 7000000], ramp_offset=0)
run(["-i", os.path.join(OUT, "_r20.wav"), "-af", "asetnsamples=n=160,aselect='not(between(t\\,4\\,15.9995))'"] + pcm + BITEXACT +
    [os.path.join(OUT, "r16_gap12.mkv")])
note("r16_gap12.mkv", kind="ramp16", start_us=0, frames=20 * SR, gap_us=[4000000, 16000000], ramp_offset=0)
write_wav(os.path.join(OUT, "_rA.wav"), r20[:3 * SR])
write_wav(os.path.join(OUT, "_rB.wav"), r20[int(2.8 * SR):10 * SR])
concat("r16_ovl.mkv", [os.path.join(OUT, "_rA.wav"), os.path.join(OUT, "_rB.wav")], [2.8],
       dict(kind="ramp16", start_us=0, frames=10 * SR, overlap_us=[2800000, 3000000], ramp_offset=0))
for t in ("_r20.wav", "_rA.wav", "_rB.wav", "_A.wav", "_B.wav", "_Bp.wav"):
    os.remove(os.path.join(OUT, t))

# ------------------------------------------------------------------ 48 kHz stereo ramps = Media QA ramp_wav (clean references)
for secs in (10, 20):
    a = array.array("h")
    for n in range(48000 * secs):
        a.append(n & 0x7FFF)
        a.append(n >> 15)
    write_wav(os.path.join(OUT, "qa_ramp%d_clean.wav" % secs), a, rate=48000, ch=2)
    note("qa_ramp%d_clean.wav" % secs, kind="qa_ramp_clean", frames48=48000 * secs)

json.dump(man, open(os.path.join(OUT, "fixtures.json"), "w", encoding="utf-8"), indent=1, ensure_ascii=False)
print("fixtures:", len(man["fixtures"]))
