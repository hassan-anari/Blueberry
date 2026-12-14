#!/usr/bin/env python3
"""Phase 01R-A benchmark corpus preparation (dev/CI tooling only; never shipped).

  python prepare.py --out DIR --ffmpeg FFMPEG [--sets fleurs_test,fleurs_core,...] [--cache DIR]

Every source is downloaded from a pinned revision and SHA-256 / MD5 verified. Audio is converted ONCE by FFmpeg to
16 kHz mono PCM16 WAV; every engine then reads the same WAV through the same host code (identical preprocessing).
Nothing produced here is committed: only these scripts and the small derived reference alignments.

Sources (all natural human speech; no synthetic speech anywhere):
  FLEURS fa_ir        google/fleurs @ 70bb2e84 (CC-BY-4.0). Read Wikipedia sentences, many speakers.
  Common Voice fa     aliyzd95/common_voice_26_0_fa @ 842a5820, test split (CV data CC0-1.0; unofficial filtered
                      mirror of Mozilla CV 26.0). Crowd-read, many speakers/devices, includes colloquial written text.
  HamBam              Hamedan-Bamberg Corpus of Contemporary Spoken Persian v3.0 (CC-BY-4.0, fd-repo.uni-bamberg.de
                      record v80bg-h0243). Spontaneous colloquial speech, human-transcribed in a LATIN scheme with
                      human utterance time boundaries.
  DEMAND noise        zenodo 1227121 (CC-BY-4.0): real recorded cafeteria (PCAFETER) and street (STRAFFIC) noise,
                      channel 1, mixed into FLEURS speech at a given SNR -> labelled "natural speech + recorded noise (mixed)".
"""
import argparse, csv, hashlib, io, json, math, os, random, re, struct, subprocess, sys, tarfile, urllib.request, wave, zipfile

FLEURS_REV = "70bb2e84b976b7e960aa89f1c648e09c59f894dd"
FLEURS = f"https://huggingface.co/datasets/google/fleurs/resolve/{FLEURS_REV}/data/fa_ir"
SRC = {
    "fleurs_test_tsv": (f"{FLEURS}/test.tsv", "2f96b4df444a63964e689db45ce9445c9759b41578d010a5f758dbd29b004579"),
    "fleurs_test_tar": (f"{FLEURS}/audio/test.tar.gz", "f787ae225da693ed28c734c18aac1932c0f271473c3fb49a98db5e9b222fa11d"),
    "fleurs_dev_tsv": (f"{FLEURS}/dev.tsv", "cac693cd94e40fa00dcffff99a684920d1ff15589f091f977f17a2b702938b12"),
    "fleurs_dev_tar": (f"{FLEURS}/audio/dev.tar.gz", "05e562f18e9b7b99383c5ce487828606265f873d00386fad120592570a7348ef"),
    "cv_test": ("https://huggingface.co/datasets/aliyzd95/common_voice_26_0_fa/resolve/842a58201a36b4618d9e1ed42f2ed88af59e57f3/data/test-00000-of-00001.parquet",
                "1d814f2ba8af2d419b1c50ca8f25b65e7cdf05dfcac9c98e5d35f2c89695f32b"),
    "hambam_ann": ("https://fd-repo.uni-bamberg.de/records/v80bg-h0243/files/hambam_annotations.zip?download=1", "md5:99609df7e0fdda95ce42be4909b6b39c"),
    "hambam_mp3": ("https://fd-repo.uni-bamberg.de/records/v80bg-h0243/files/hambam_mp3.zip?download=1", "md5:8db25485206e4402ee56519ecc90f3bd"),
    "demand_cafe": ("https://zenodo.org/records/1227121/files/PCAFETER_16k.zip?download=1", "md5:99927d148128254141a9417d051510bb"),
    "demand_street": ("https://zenodo.org/records/1227121/files/STRAFFIC_16k.zip?download=1", "md5:2efa87262f272bbf9ba578088e81939c"),
}
ALL_SETS = ["fleurs_test", "fleurs_core", "fleurs_dev40", "cv_test400", "noise", "fleurs_long", "hambam_long"]


def digest(path, algo):
    h = hashlib.new(algo)
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def fetch(cache, key):
    url, want = SRC[key]
    algo, want_hex = (want.split(":", 1) if ":" in want else ("sha256", want))
    base = url.split("?")[0].rsplit("/", 1)[-1]
    dst = os.path.join(cache, key + "__" + base)
    if os.path.exists(dst) and digest(dst, algo) == want_hex:
        return dst
    print(f"download {key}: {url}", flush=True)
    tmp = dst + ".part"
    for attempt in range(5):  # a stalled socket (seen in CI) fails after 120 s and the download restarts
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "blueberry-phase01r-bench"})
            with urllib.request.urlopen(req, timeout=120) as r, open(tmp, "wb") as f:
                while True:
                    b = r.read(1 << 20)
                    if not b:
                        break
                    f.write(b)
            break
        except Exception as e:  # noqa
            print(f"  attempt {attempt + 1} failed: {e}", flush=True)
            if attempt == 4:
                raise
    got = digest(tmp, algo)
    if got != want_hex:
        os.remove(tmp)
        raise SystemExit(f"checksum mismatch {key}: {got} != {want_hex}")
    os.replace(tmp, dst)
    return dst


def ff(ffmpeg, src, dst, extra_in=(), extra_out=()):
    subprocess.run([ffmpeg, "-nostdin", "-hide_banner", "-loglevel", "error", "-y", *extra_in, "-i", src, "-vn", "-ac", "1",
                    "-ar", "16000", "-c:a", "pcm_s16le", *extra_out, dst], check=True)


def read_wav(path):
    with wave.open(path) as w:
        assert w.getframerate() == 16000 and w.getnchannels() == 1 and w.getsampwidth() == 2, path
        b = w.readframes(w.getnframes())
    import array
    a = array.array("h")
    a.frombytes(b)
    return a


def write_wav(path, samples):
    import array
    a = array.array("h", [max(-32768, min(32767, int(round(x)))) for x in samples])
    with wave.open(path, "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(16000)
        w.writeframes(a.tobytes())


def fleurs_rows(tsv):
    rows = []
    with open(tsv, encoding="utf-8") as f:
        for r in csv.reader(f, delimiter="\t", quoting=csv.QUOTE_NONE):
            if len(r) >= 7:
                rows.append({"sid": r[0], "file": r[1], "raw": r[2], "norm": r[3], "samples": int(r[5]), "gender": r[6]})
    return rows


class Out:
    def __init__(self, root):
        self.root = root
        os.makedirs(os.path.join(root, "wav"), exist_ok=True)
        self.sets = {}

    def add(self, setname, uid, wav, ref, **meta):
        self.sets.setdefault(setname, []).append(dict(id=uid, wav=os.path.relpath(wav, self.root), ref=ref, **meta))

    def write(self):
        for s, items in self.sets.items():
            with open(os.path.join(self.root, s + ".tsv"), "w", encoding="utf-8", newline="\n") as f:
                for it in items:
                    f.write(f"{it['id']}\t{os.path.join(self.root, it['wav'])}\n")
            with open(os.path.join(self.root, s + ".ref.jsonl"), "w", encoding="utf-8", newline="\n") as f:
                for it in items:
                    f.write(json.dumps(it, ensure_ascii=False) + "\n")
            dur = sum(it.get("duration_s", 0) for it in items)
            print(f"set {s}: {len(items)} items, {dur / 60:.1f} min", flush=True)


def extract_fleurs(cache, split, ffmpeg, out, names):
    tar = fetch(cache, f"fleurs_{split}_tar")
    need = set(names)
    done = {}
    d = os.path.join(out.root, "wav", f"fleurs_{split}")
    os.makedirs(d, exist_ok=True)
    for n in list(need):
        p = os.path.join(d, n)
        if os.path.exists(p):
            done[n] = p
            need.discard(n)
    if need:
        with tarfile.open(tar) as t:
            for m in t:
                base = os.path.basename(m.name)
                if base in need:
                    raw = os.path.join(d, base + ".src")
                    with t.extractfile(m) as src, open(raw, "wb") as dst:
                        dst.write(src.read())
                    ff(ffmpeg, raw, os.path.join(d, base))
                    os.remove(raw)
                    done[base] = os.path.join(d, base)
    return done


def has_number_or_latin(raw):
    return bool(re.search(r"[0-9۰-۹٠-٩A-Za-z]", raw)) or bool(re.search(r"(^| )(هزار|میلیون|میلیارد|صد|درصد|دلار|تومان|ریال|یورو)( |$)", raw))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--cache", default=None)
    ap.add_argument("--ffmpeg", default="ffmpeg")
    ap.add_argument("--sets", default=",".join(ALL_SETS))
    ap.add_argument("--core-n", type=int, default=120)
    ap.add_argument("--cv-n", type=int, default=400)
    a = ap.parse_args()
    out = Out(os.path.abspath(a.out))
    cache = os.path.abspath(a.cache or os.path.join(a.out, "_cache"))
    os.makedirs(cache, exist_ok=True)
    sets = a.sets.split(",")
    provenance = {"sources": {k: {"url": v[0], "checksum": v[1]} for k, v in SRC.items()}, "sets": {}}

    test_rows = None
    if any(s in sets for s in ("fleurs_test", "fleurs_core", "noise", "fleurs_long")):
        test_rows = fleurs_rows(fetch(cache, "fleurs_test_tsv"))
        files = extract_fleurs(cache, "test", a.ffmpeg, out, [r["file"] for r in test_rows])
        by_sid = {}
        for r in test_rows:
            r["wav"] = files[r["file"]]
            r["duration_s"] = r["samples"] / 16000
            by_sid.setdefault(int(r["sid"]), []).append(r)
        core = [by_sid[k][0] for k in sorted(by_sid)][: a.core_n]
        if "fleurs_test" in sets:
            for r in test_rows:
                out.add("fleurs_test", "ft_" + r["file"][:-4], r["wav"], r["raw"], sid=r["sid"], gender=r["gender"],
                        duration_s=r["duration_s"], numbers_or_latin=has_number_or_latin(r["raw"]), source="FLEURS fa_ir test")
            provenance["sets"]["fleurs_test"] = "all 871 FLEURS fa_ir test recordings (324 sentences)"
        if "fleurs_core" in sets:
            for r in core:
                out.add("fleurs_core", "fc_" + r["file"][:-4], r["wav"], r["raw"], sid=r["sid"], gender=r["gender"],
                        duration_s=r["duration_s"], numbers_or_latin=has_number_or_latin(r["raw"]), source="FLEURS fa_ir test")
            provenance["sets"]["fleurs_core"] = f"first recording of the first {a.core_n} FLEURS test sentence ids (numeric order)"
        if "noise" in sets:
            make_noise(a, cache, out, core)
            provenance["sets"]["noise"] = "fleurs_core + DEMAND PCAFETER / STRAFFIC channel 1 at 10 and 5 dB SNR (speech RMS over the clip)"
        if "fleurs_long" in sets:
            make_fleurs_long(out, core)
            provenance["sets"]["fleurs_long"] = "consecutive fleurs_core recordings concatenated (no added gap) to >=30/60/180 s; clip boundaries are known exactly"

    if "fleurs_dev40" in sets:
        rows = fleurs_rows(fetch(cache, "fleurs_dev_tsv"))
        seen, pick = set(), []
        for r in rows:  # identical selection to Phase 01A asr_eval.py prepare()
            if r["sid"] in seen:
                continue
            seen.add(r["sid"])
            pick.append(r)
        pick.sort(key=lambda r: int(r["sid"]))
        pick = pick[:40]
        files = extract_fleurs(cache, "dev", a.ffmpeg, out, [r["file"] for r in pick])
        for r in pick:
            out.add("fleurs_dev40", "fd_" + r["file"][:-4], files[r["file"]], r["raw"], sid=r["sid"], gender=r["gender"],
                    duration_s=r["samples"] / 16000, numbers_or_latin=has_number_or_latin(r["raw"]), source="FLEURS fa_ir dev")
        provenance["sets"]["fleurs_dev40"] = "the exact 40 FLEURS dev utterances of the Phase 01A Whisper benchmark"

    if "cv_test400" in sets:
        make_cv(a, cache, out)
        provenance["sets"]["cv_test400"] = f"{a.cv_n} CV26 fa test clips, one per speaker, ordered by SHA-256 of the clip name"

    if "hambam_long" in sets:
        make_hambam(a, cache, out)
        provenance["sets"]["hambam_long"] = "HamBam excerpts of ~30/60/180 s cut at human utterance boundaries; Latin-script reference"

    out.write()
    with open(os.path.join(out.root, "provenance.json"), "w", encoding="utf-8") as f:
        json.dump(provenance, f, ensure_ascii=False, indent=1)


def make_noise(a, cache, out, core):
    import numpy as np
    d = os.path.join(out.root, "wav", "noise")
    os.makedirs(d, exist_ok=True)
    for kind, key, member in (("cafe", "demand_cafe", "PCAFETER/ch01.wav"), ("street", "demand_street", "STRAFFIC/ch01.wav")):
        z = fetch(cache, key)
        npath = os.path.join(cache, kind + "_ch01_16k.wav")
        if not os.path.exists(npath):
            with zipfile.ZipFile(z) as zf:
                name = [n for n in zf.namelist() if n.endswith(member)][0]
                raw = npath + ".src"
                with zf.open(name) as s, open(raw, "wb") as o:
                    o.write(s.read())
            ff(a.ffmpeg, raw, npath)
            os.remove(raw)
        noise = np.asarray(read_wav(npath), dtype=np.float64)
        rng = random.Random(1234 + len(kind))
        for snr in (10, 5):
            setname = f"noise_{kind}{snr}"
            for r in core:
                x = np.asarray(read_wav(r["wav"]), dtype=np.float64)
                off = rng.randrange(0, len(noise) - len(x) - 1)
                n = noise[off: off + len(x)]
                px, pn = np.mean(x ** 2), np.mean(n ** 2)
                g = math.sqrt(px / (pn * 10 ** (snr / 10))) if pn > 0 else 0
                y = x + g * n
                peak = np.max(np.abs(y))
                if peak > 32767:
                    y *= 32767 / peak
                p = os.path.join(d, f"{kind}{snr}_{os.path.basename(r['wav'])}")
                if not os.path.exists(p):
                    write_wav(p, y)
                out.add(setname, f"n{kind}{snr}_" + r["file"][:-4], p, r["raw"], sid=r["sid"], duration_s=r["duration_s"],
                        snr_db=snr, noise=f"DEMAND {kind} ch01 offset {off}", source="FLEURS test + DEMAND (mixed)")


def make_fleurs_long(out, core):
    d = os.path.join(out.root, "wav", "long")
    os.makedirs(d, exist_ok=True)
    i = 0
    for target, count in ((30, 3), (60, 3), (180, 2)):
        for k in range(count):
            parts, dur = [], 0.0
            while dur < target and i < len(core):
                parts.append(core[i]); dur += core[i]["duration_s"]; i += 1
            if dur < target:
                break
            samples, bounds, t = [], [], 0.0
            for r in parts:
                s = read_wav(r["wav"])
                bounds.append({"start": round(t, 3), "end": round(t + len(s) / 16000, 3), "sid": r["sid"], "id": "fc_" + r["file"][:-4], "ref": r["raw"]})
                samples.extend(s); t += len(s) / 16000
            p = os.path.join(d, f"fleurs_long_{target}s_{k}.wav")
            write_wav(p, samples)
            out.add("fleurs_long", f"fl_{target}s_{k}", p, " ".join(r["raw"] for r in parts), duration_s=t, clips=bounds,
                    target_s=target, source="FLEURS test (concatenated natural recordings)")


def make_cv(a, cache, out):
    import pyarrow.parquet as pq
    pqf = fetch(cache, "cv_test")
    t = pq.read_table(pqf, columns=["client_id", "path", "sentence", "gender", "age", "accents"])
    rows = t.to_pylist()
    rows.sort(key=lambda r: hashlib.sha256(r["path"].encode()).hexdigest())
    seen, pick = set(), []
    for r in rows:
        if r["client_id"] in seen:
            continue
        seen.add(r["client_id"]); pick.append(r)
        if len(pick) >= a.cv_n:
            break
    want = {r["path"] for r in pick}
    d = os.path.join(out.root, "wav", "cv")
    os.makedirs(d, exist_ok=True)
    f = pq.ParquetFile(pqf)
    got = {}
    for g in range(f.num_row_groups):
        tb = f.read_row_group(g, columns=["path", "audio"]).to_pylist()
        for r in tb:
            if r["path"] in want and r["path"] not in got:
                mp3 = os.path.join(d, r["path"])
                wav = mp3[:-4] + ".wav"
                if not os.path.exists(wav):
                    with open(mp3, "wb") as o:
                        o.write(r["audio"]["bytes"])
                    ff(a.ffmpeg, mp3, wav)
                    os.remove(mp3)
                got[r["path"]] = wav
    for r in pick:
        wav = got[r["path"]]
        with wave.open(wav) as w:
            dur = w.getnframes() / 16000
        out.add("cv_test400", "cv_" + r["path"][:-4].replace("common_voice_fa_", ""), wav, r["sentence"], gender=r["gender"],
                age=r["age"], accent=r["accents"], duration_s=dur, numbers_or_latin=has_number_or_latin(r["sentence"]),
                source="Common Voice 26.0 fa test (mirror)")


HAMBAM_PICK = [  # (file, target seconds): different speakers, genders and genres
    ("ac_f_social", 30), ("oh_f_accident", 30), ("ac_m_corona1", 60), ("oh_f_childhood1", 60),
    ("ac_m_depression", 180), ("acd_m_education", 180)]


def parse_eaf(path):
    """utterance text (tier "utterance", REF_ANNOTATION) joined to its time-aligned parent (tier "utterance_id")"""
    s = open(path, encoding="utf-8").read()
    ts = {m.group(1): int(m.group(2)) for m in re.finditer(r'<TIME_SLOT TIME_SLOT_ID="([^"]+)" TIME_VALUE="(\d+)"', s)}
    tiers = {m.group(1): m.group(2) for m in re.finditer(r'<TIER [^>]*TIER_ID="([^"]+)"[^>]*>(.*?)</TIER>', s, re.S)}
    spans = {}
    for m in re.finditer(r'<ALIGNABLE_ANNOTATION ANNOTATION_ID="([^"]+)"[^>]*TIME_SLOT_REF1="([^"]+)"[^>]*TIME_SLOT_REF2="([^"]+)"', tiers.get("utterance_id", "")):
        if m.group(2) in ts and m.group(3) in ts:
            spans[m.group(1)] = (ts[m.group(2)] / 1000, ts[m.group(3)] / 1000)
    utts = []
    for m in re.finditer(r'<REF_ANNOTATION [^>]*ANNOTATION_REF="([^"]+)"[^>]*>\s*<ANNOTATION_VALUE>(.*?)</ANNOTATION_VALUE>', tiers.get("utterance", ""), re.S):
        if m.group(1) in spans:
            st, en = spans[m.group(1)]
            utts.append({"start": st, "end": en, "text": m.group(2).strip()})
    utts.sort(key=lambda u: u["start"])
    return utts


def make_hambam(a, cache, out):
    ann = fetch(cache, "hambam_ann")
    mp3z = fetch(cache, "hambam_mp3")
    d = os.path.join(out.root, "wav", "hambam")
    os.makedirs(d, exist_ok=True)
    with zipfile.ZipFile(ann) as za, zipfile.ZipFile(mp3z) as zm:
        names = zm.namelist()
        for stem, target in HAMBAM_PICK:
            eaf = [n for n in za.namelist() if n.endswith(f"hambam_{stem}.eaf")][0]
            ep = os.path.join(cache, f"hambam_{stem}.eaf")
            with za.open(eaf) as s, open(ep, "wb") as o:
                o.write(s.read())
            utts = [u for u in parse_eaf(ep) if u["text"] and not u["text"].startswith("#")]
            mp3 = [n for n in names if n.endswith(f"hambam_{stem}.mp3")][0]
            full = os.path.join(cache, f"hambam_{stem}.wav")
            if not os.path.exists(full):
                raw = full + ".mp3"
                with zm.open(mp3) as s, open(raw, "wb") as o:
                    o.write(s.read())
                ff(a.ffmpeg, raw, full)
                os.remove(raw)
            # excerpt: from the start of the 2nd utterance (skip greetings/noise at file start) to the last
            # utterance that ends before start + target; cut 0.25 s outside the boundaries
            first = 1 if len(utts) > 2 else 0
            t0 = max(0.0, utts[first]["start"] - 0.25)
            sel = [u for u in utts[first:] if u["end"] <= t0 + target + 0.25]
            t1 = sel[-1]["end"] + 0.25
            p = os.path.join(d, f"hambam_{stem}_{target}s.wav")
            if not os.path.exists(p):
                ff(a.ffmpeg, full, p, extra_in=("-ss", f"{t0:.3f}", "-to", f"{t1:.3f}"))
            clips = [{"start": round(u["start"] - t0, 3), "end": round(u["end"] - t0, 3), "ref": u["text"]} for u in sel]
            out.add("hambam_long", f"hb_{stem}_{target}s", p, " ".join(u["text"] for u in sel), duration_s=t1 - t0, clips=clips,
                    target_s=target, ref_script="latin (HamBam transcription)", source=f"HamBam v3.0 hambam_{stem}")


if __name__ == "__main__":
    main()
