#!/usr/bin/env python3
"""Prepares the real-engine e2e inputs (Phase 01R-E) from pinned, verified sources. DEVELOPMENT / CI ONLY.

  fa.wav          one natural Persian FLEURS utterance (google/fleurs fa_ir dev, pinned dataset revision and member
                  SHA-256), converted float32 -> PCM s16le 16 kHz mono
  fa.ref.txt      its human transcription from the pinned dev.tsv (SHA-256 verified)
  fa_speech.mp4   H.264 video + AAC audio carrying the same speech (exercises audio extraction through media@1)
  clip.mp4        H.264 + AAC synthetic test clip (testsrc2), for decode / seek / frame / export
  scene.json      PR #6 scenes/01_talking_head.json (frozen input, unchanged)

The dev archive is streamed and reading stops at the pinned member, so only a few MB are transferred.
The reference FFmpeg (BtbN LGPL build pinned in PR #4's workflow) only creates fixtures; it is never shipped.
"""
import argparse, array, hashlib, os, shutil, struct, subprocess, sys, tarfile, urllib.request

REV = "70bb2e84b976b7e960aa89f1c648e09c59f894dd"
BASE = f"https://huggingface.co/datasets/google/fleurs/resolve/{REV}/data/fa_ir"
TSV_SHA = "cac693cd94e40fa00dcffff99a684920d1ff15589f091f977f17a2b702938b12"
MEMBER = "10049006222377318397.wav"
MEMBER_SHA = "1d61a7c35bd23de657aac5d557036e170ff8733ecae4616271e52f8514b4c61f"

ap = argparse.ArgumentParser()
ap.add_argument("--out", required=True)
ap.add_argument("--ffmpeg", required=True, help="reference ffmpeg executable (fixture generation only)")
ap.add_argument("--scene", required=True, help="PR #6 scenes/01_talking_head.json")
ap.add_argument("--cache", default="", help="optional cache dir for the raw member + tsv")
a = ap.parse_args()
os.makedirs(a.out, exist_ok=True)
cache = a.cache or a.out
os.makedirs(cache, exist_ok=True)


def get(url):
    with urllib.request.urlopen(url, timeout=120) as r:
        return r.read()


tsv_p = os.path.join(cache, "fleurs_fa_dev.tsv")
if not os.path.exists(tsv_p) or hashlib.sha256(open(tsv_p, "rb").read()).hexdigest() != TSV_SHA:
    open(tsv_p, "wb").write(get(BASE + "/dev.tsv"))
tsv = open(tsv_p, "rb").read()
assert hashlib.sha256(tsv).hexdigest() == TSV_SHA, "dev.tsv checksum mismatch"
ref = None
for line in tsv.decode("utf-8").splitlines():
    p = line.split("\t")
    if len(p) > 2 and p[1] == MEMBER:
        ref = p[2]
assert ref, "member not in dev.tsv"

raw_p = os.path.join(cache, MEMBER)
if not os.path.exists(raw_p) or hashlib.sha256(open(raw_p, "rb").read()).hexdigest() != MEMBER_SHA:
    with urllib.request.urlopen(BASE + "/audio/dev.tar.gz", timeout=300) as r:
        t = tarfile.open(fileobj=r, mode="r|gz")
        for m in t:
            if m.isfile() and m.name.split("/")[-1] == MEMBER:
                open(raw_p, "wb").write(t.extractfile(m).read())
                break
raw = open(raw_p, "rb").read()
assert hashlib.sha256(raw).hexdigest() == MEMBER_SHA, "FLEURS member checksum mismatch"

# parse RIFF, convert IEEE float32 (format 3) or PCM16 (format 1) mono to PCM16
assert raw[:4] == b"RIFF" and raw[8:12] == b"WAVE"
pos, fmt, data = 12, None, None
while pos + 8 <= len(raw):
    cid, sz = raw[pos:pos + 4], struct.unpack("<I", raw[pos + 4:pos + 8])[0]
    body = raw[pos + 8:pos + 8 + sz]
    if cid == b"fmt ":
        fmt = struct.unpack("<HHIIHH", body[:16])
    elif cid == b"data":
        data = body
    pos += 8 + sz + (sz & 1)
tag, ch, rate, _, _, bits = fmt
assert ch == 1 and rate == 16000, fmt
if tag == 3 and bits == 32:
    f = array.array("f"); f.frombytes(data[: len(data) // 4 * 4])
    pcm = array.array("h", (max(-32768, min(32767, int(round(x * 32767.0)))) for x in f))
elif tag == 1 and bits == 16:
    pcm = array.array("h"); pcm.frombytes(data)
else:
    raise SystemExit(f"unsupported wav format {fmt}")
if sys.byteorder != "little":
    pcm.byteswap()
pb = pcm.tobytes()
wav = os.path.join(a.out, "fa.wav")
with open(wav, "wb") as o:
    o.write(b"RIFF" + struct.pack("<I", 36 + len(pb)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, 16000, 32000, 2, 16))
    o.write(b"data" + struct.pack("<I", len(pb)) + pb)
open(os.path.join(a.out, "fa.ref.txt"), "w", encoding="utf-8").write(ref.strip() + "\n")
dur = len(pcm) / 16000.0


def ff(*args):
    subprocess.run([a.ffmpeg, "-hide_banner", "-loglevel", "error", "-y", *args], check=True)


ff("-f", "lavfi", "-i", f"color=c=0x2a4d69:s=720x1280:r=30:d={dur:.2f}", "-i", wav,
   "-c:v", "libopenh264", "-b:v", "1M", "-c:a", "aac", "-ar", "48000", "-shortest", os.path.join(a.out, "fa_speech.mp4"))
ff("-f", "lavfi", "-i", "testsrc2=s=1080x1920:r=30:d=6", "-f", "lavfi", "-i", "sine=f=440:r=48000:d=6",
   "-c:v", "libopenh264", "-b:v", "4M", "-g", "30", "-c:a", "aac", "-shortest", os.path.join(a.out, "clip.mp4"))
shutil.copy(a.scene, os.path.join(a.out, "scene.json"))

info = {"fleurs_revision": REV, "member": MEMBER, "member_sha256": MEMBER_SHA, "duration_s": round(dur, 3), "reference": ref.strip(),
        "files": {n: hashlib.sha256(open(os.path.join(a.out, n), "rb").read()).hexdigest()
                  for n in ("fa.wav", "fa.ref.txt", "fa_speech.mp4", "clip.mp4", "scene.json")}}
import json
json.dump(info, open(os.path.join(a.out, "inputs_info.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
print(json.dumps(info, ensure_ascii=False))
