#!/usr/bin/env python3
"""Phase 01A Persian ASR evaluation harness (G09).

  python asr_eval.py prepare --ffmpeg FFMPEG --out DIR [--n 40] [--noisy 15]
  python asr_eval.py models  --out DIR --set ci|full
  python asr_eval.py run     --bbasr BBASR --out DIR --set ci|full [--threads 4]
  python asr_eval.py timing  --bbasr BBASR --out DIR --models a,b

Corpus provenance (all downloads pinned + SHA-256 verified):
  * NATURAL speech: Google FLEURS, fa_ir "dev" split, CC-BY-4.0, dataset revision
    70bb2e84b976b7e960aa89f1c648e09c59f894dd. First N distinct sentence ids (numeric order).
    FLEURS is read speech of Wikipedia sentences: it is NOT the representative Blueberry
    corpus (spontaneous creator speech, code-switching, shop acoustics). See BENCHMARK_REPORT.
  * SYNTHETIC derivations of those natural clips (labelled as such):
      noisy_snr10 / noisy_snr5  : + pink noise (ffmpeg anoisesrc) at 10 / 5 dB SNR
      denoised_snr10 / _snr5    : the noisy clips through ffmpeg afftdn (optional cleanup)
      timing composite          : 6 clips joined with 1.5 s digital silence; reference
                                  utterance on/offsets from an energy VAD (approximate).
Models: ggerganov/whisper.cpp ggml weights (MIT), HF revision 5359861c739e955e79d9a303bcbc70fb988958b1.
"""
import argparse, csv, hashlib, io, json, math, os, re, struct, subprocess, sys, tarfile, urllib.request, wave

FLEURS_REV = "70bb2e84b976b7e960aa89f1c648e09c59f894dd"
FLEURS = f"https://huggingface.co/datasets/google/fleurs/resolve/{FLEURS_REV}/data/fa_ir"
FLEURS_TSV_SHA = "cac693cd94e40fa00dcffff99a684920d1ff15589f091f977f17a2b702938b12"
FLEURS_TAR_SHA = "05e562f18e9b7b99383c5ce487828606265f873d00386fad120592570a7348ef"
MODEL_REV = "5359861c739e955e79d9a303bcbc70fb988958b1"
MODELS = {  # name: (bytes, sha256, dtw preset)
    "tiny":              (77691713,   "be07e048e1e599ad46341c8d2a135645097a538221678b7acdd1b1919c6e1b21", "tiny"),
    "tiny-q8_0":         (43537433,   "c2085835d3f50733e2ff6e4b41ae8a2b8d8110461e18821b09a15c40c42d1cca", "tiny"),
    "base":              (147951465,  "60ed5bc3dd14eea856493d334349b405782ddcaf0028d4b5df4088345fba2efe", "base"),
    "base-q5_1":         (59707625,   "422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898", "base"),
    "base-q8_0":         (81768585,   "c577b9a86e7e048a0b7eada054f4dd79a56bbfa911fbdacf900ac5b567cbb7d9", "base"),
    "small":             (487601967,  "1be3a9b2063867b937e64e2ec7483364a79917e157fa98c5d94b5c1fffea987b", "small"),
    "small-q5_1":        (190085487,  "ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb", "small"),
    "small-q8_0":        (264464607,  "49c8fb02b65e6049d5fa6c04f81f53b867b5ec9540406812c643f177317f779f", "small"),
    "medium-q5_0":       (539212467,  "19fea4b380c3a618ec4723c3eef2eb785ffba0d0538cf43f8f235e7b3b34220f", "medium"),
    "medium-q8_0":       (823369779,  "42a1ffcbe4167d224232443396968db4d02d4e8e87e213d3ee2e03095dea6502", "medium"),
    "large-v3-turbo-q5_0": (574041195, "394221709cd5ad1f40c46e6031ca61bce88931e6e088c188294c6d5a55ffa7e2", "turbo"),
    "large-v3-turbo-q8_0": (874188075, "317eb69c11673c9de1e1f0d459b253999804ec71ac4c23c17ecf5fbe24e259a1", "turbo"),
    "large-v3-turbo":    (1624555275, "1fc70f774d38eb169993ac391eea357ef47c88757ef72ee5943879b7e8e2bc69", "turbo"),
    "large-v3-q5_0":     (1081140203, "d75795ecff3f83b5faa89d1900604ad8c780abd5739fae406de19f23ecd98ad1", "large-v3"),
}
SETS = {
    # clean set for every model; noise/denoise sets only for the shortlisted models
    "ci": {"clean": ["tiny", "base", "base-q5_1", "base-q8_0", "small", "small-q5_1", "small-q8_0",
                     "medium-q5_0", "large-v3-turbo-q5_0", "large-v3-turbo-q8_0"],
           "noise": ["base-q8_0", "small-q8_0", "large-v3-turbo-q5_0"]},
    "full": {"clean": list(MODELS), "noise": ["small-q8_0", "medium-q5_0", "large-v3-turbo-q5_0", "large-v3-turbo"]},
}


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def fetch(url, dst, sha):
    if os.path.exists(dst) and sha256(dst) == sha:
        return dst
    tmp = dst + ".part"
    print(f"download {url}", flush=True)
    with urllib.request.urlopen(url) as r, open(tmp, "wb") as f:
        while True:
            b = r.read(1 << 20)
            if not b:
                break
            f.write(b)
    got = sha256(tmp)
    if got != sha:
        os.remove(tmp)
        raise SystemExit(f"checksum mismatch for {url}: {got} != {sha}")
    os.replace(tmp, dst)
    return dst


def ff(ffmpeg, *args):
    subprocess.run([ffmpeg, "-hide_banner", "-loglevel", "error", "-y", *args], check=True)


def read_pcm(path):
    with wave.open(path) as w:
        n = w.getnframes()
        data = w.readframes(n)
    return struct.unpack("<%dh" % n, data)


def vad(samples, rate=16000, win=0.02, thresh_db=-40):
    """first/last 20 ms window whose RMS is above thresh dBFS (approximate speech on/offset)."""
    hop = int(rate * win)
    on = off = None
    for i in range(0, len(samples) - hop, hop):
        seg = samples[i:i + hop]
        rms = math.sqrt(sum(s * s for s in seg) / hop) / 32768.0
        if rms > 0 and 20 * math.log10(rms) > thresh_db:
            if on is None:
                on = i / rate
            off = (i + hop) / rate
    return on or 0.0, off or len(samples) / rate


def prepare(a):
    out = os.path.abspath(a.out)
    os.makedirs(os.path.join(out, "wav"), exist_ok=True)
    tsv = fetch(f"{FLEURS}/dev.tsv", os.path.join(out, "fleurs_fa_dev.tsv"), FLEURS_TSV_SHA)
    rows = []
    seen = set()
    with open(tsv, encoding="utf-8") as f:
        for r in csv.reader(f, delimiter="\t", quoting=csv.QUOTE_NONE):
            if len(r) < 4 or r[0] in seen:
                continue
            seen.add(r[0])
            rows.append(r)
    rows.sort(key=lambda r: int(r[0]))
    rows = rows[: a.n]
    want = {r[1]: r for r in rows}
    tar = fetch(f"{FLEURS}/audio/dev.tar.gz", os.path.join(out, "fleurs_fa_dev.tar.gz"), FLEURS_TAR_SHA)
    with tarfile.open(tar, "r:gz") as t:
        for m in t:
            name = os.path.basename(m.name)
            if name in want and m.isfile():
                raw = os.path.join(out, "wav", "raw_" + name)
                with open(raw, "wb") as f:
                    f.write(t.extractfile(m).read())
    man = open(os.path.join(out, "manifest_clean.tsv"), "w", encoding="utf-8", newline="\n")
    noisy = {k: open(os.path.join(out, f"manifest_{k}.tsv"), "w", encoding="utf-8", newline="\n")
             for k in ("noisy_snr10", "noisy_snr5", "denoised_snr10", "denoised_snr5")}
    for i, r in enumerate(rows):
        sid, fname, raw_text = r[0], r[1], r[2]
        src = os.path.join(out, "wav", "raw_" + fname)
        if not os.path.exists(src):
            print("missing audio", fname)
            continue
        clean = os.path.join(out, "wav", f"{sid}_clean.wav")
        ff(a.ffmpeg, "-i", src, "-ac", "1", "-ar", "16000", "-c:a", "pcm_s16le", clean)
        cat = "clean_num_latin" if re.search(r"[0-9۰-۹A-Za-z]", raw_text) else "clean"
        man.write(f"{sid}\t{clean}\t{raw_text}\t{cat}\n")
        if i < a.noisy:
            for snr in (10, 5):
                nz = os.path.join(out, "wav", f"{sid}_snr{snr}.wav")
                # speech RMS measured by ffmpeg volumedetect is avoided: anoisesrc amplitude is set from the
                # clip's own RMS so the SNR is exact for this clip
                pcm = read_pcm(clean)
                rms = math.sqrt(sum(s * s for s in pcm) / max(1, len(pcm))) / 32768.0
                amp = rms / (10 ** (snr / 20.0)) * math.sqrt(3)   # pink-noise crest correction (approx.)
                ff(a.ffmpeg, "-i", clean, "-f", "lavfi", "-i", f"anoisesrc=color=pink:amplitude={amp:.6f}:sample_rate=16000:seed={int(sid)}",
                   "-filter_complex", "[0][1]amix=inputs=2:duration=first:normalize=0", "-ac", "1", "-ar", "16000", "-c:a", "pcm_s16le", nz)
                dn = os.path.join(out, "wav", f"{sid}_snr{snr}_afftdn.wav")
                ff(a.ffmpeg, "-i", nz, "-af", "highpass=f=80,afftdn=nr=18:nf=-30:tn=1", "-c:a", "pcm_s16le", dn)
                noisy[f"noisy_snr{snr}"].write(f"{sid}\t{nz}\t{raw_text}\tnoisy_snr{snr}\n")
                noisy[f"denoised_snr{snr}"].write(f"{sid}\t{dn}\t{raw_text}\tdenoised_snr{snr}\n")
    man.close()
    for f in noisy.values():
        f.close()
    # timing composite: 6 clips + 1.5 s silence between, VAD references
    clips = [os.path.join(out, "wav", f"{r[0]}_clean.wav") for r in rows[:6]]
    ref, t, frames = [], 0.0, []
    for c in clips:
        pcm = read_pcm(c)
        on, off = vad(pcm)
        ref.append((t + on, t + off))
        frames.append(struct.pack("<%dh" % len(pcm), *pcm))
        frames.append(b"\x00\x00" * 24000)
        t += len(pcm) / 16000.0 + 1.5
    comp = os.path.join(out, "timing_composite.wav")
    with wave.open(comp, "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(16000)
        w.writeframes(b"".join(frames))
    with open(os.path.join(out, "timing_ref.tsv"), "w") as f:
        for on, off in ref:
            f.write(f"{on:.3f}\t{off:.3f}\n")
    print(json.dumps({"utterances": len(rows), "noisy": a.noisy, "composite_s": round(t, 2)}))


def models(a):
    d = os.path.join(a.out, "models")
    os.makedirs(d, exist_ok=True)
    s = SETS[a.set]
    for m in sorted(set(s["clean"]) | set(s["noise"])):
        size, sha, _ = MODELS[m]
        fetch(f"https://huggingface.co/ggerganov/whisper.cpp/resolve/{MODEL_REV}/ggml-{m}.bin", os.path.join(d, f"ggml-{m}.bin"), sha)


def bench(a, model, manifest, label):
    path = os.path.join(a.out, "models", f"ggml-{model}.bin")
    res = subprocess.run([a.bbasr, "bench", path, manifest, os.path.join(a.out, "utterances.tsv"),
                          "--threads", str(a.threads), "--label", label], capture_output=True, text=True, encoding="utf-8")
    for line in res.stdout.splitlines():
        if line.startswith("BENCH "):
            j = json.loads(line[6:])
            j["model"] = model
            j["model_bytes"] = MODELS[model][0]
            return j
    print(res.stdout[-2000:], res.stderr[-2000:])
    return {"model": model, "label": label, "error": "no BENCH line", "rc": res.returncode}


def run(a):
    s = SETS[a.set]
    out = []
    for m in s["clean"]:
        j = bench(a, m, os.path.join(a.out, "manifest_clean.tsv"), f"{m}:clean")
        print(json.dumps(j, ensure_ascii=False), flush=True)
        out.append(j)
    for m in s["noise"]:
        for k in ("noisy_snr10", "denoised_snr10", "noisy_snr5", "denoised_snr5"):
            j = bench(a, m, os.path.join(a.out, f"manifest_{k}.tsv"), f"{m}:{k}")
            print(json.dumps(j, ensure_ascii=False), flush=True)
            out.append(j)
    with open(os.path.join(a.out, "asr_results.json"), "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, indent=1)


def timing(a):
    ref = [tuple(map(float, l.split())) for l in open(os.path.join(a.out, "timing_ref.tsv"))]
    rows = []
    for m in a.models.split(","):
        for dtw in (False, True):
            words = os.path.join(a.out, f"timing_{m}_{'dtw' if dtw else 'tok'}.tsv")
            cmd = [a.bbasr, "transcribe", os.path.join(a.out, "models", f"ggml-{m}.bin"), os.path.join(a.out, "timing_composite.wav"), words,
                   "--threads", str(a.threads)]
            if dtw:
                cmd += ["--dtw", MODELS[m][2]]
            r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8")
            info = json.loads(r.stdout.splitlines()[0]) if r.returncode == 0 and r.stdout else {"error": r.stderr[-500:]}
            ws = []
            if os.path.exists(words):
                for l in open(words, encoding="utf-8"):
                    p = l.rstrip("\n").split("\t")
                    if len(p) >= 4:
                        ws.append((int(p[0]) / 1000.0, int(p[1]) / 1000.0))
            on_err = [min((abs(w[0] - on) for w in ws), default=99) for on, off in ref]
            off_err = [min((abs(w[1] - off) for w in ws), default=99) for on, off in ref]
            def stats(v):
                v = sorted(v)
                return {"median_ms": round(1000 * v[len(v) // 2]), "max_ms": round(1000 * v[-1])}
            row = {"model": m, "timestamps": "dtw" if dtw else "token", "onset": stats(on_err), "offset": stats(off_err), "words": len(ws), **info}
            print(json.dumps(row), flush=True)
            rows.append(row)
    with open(os.path.join(a.out, "timing_results.json"), "w") as f:
        json.dump(rows, f, indent=1)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("cmd", choices=["prepare", "models", "run", "timing"])
    p.add_argument("--ffmpeg"); p.add_argument("--bbasr"); p.add_argument("--out", required=True)
    p.add_argument("--n", type=int, default=40); p.add_argument("--noisy", type=int, default=15)
    p.add_argument("--set", default="ci"); p.add_argument("--threads", type=int, default=4)
    p.add_argument("--models", default="small-q8_0,large-v3-turbo-q5_0")
    a = p.parse_args()
    {"prepare": prepare, "models": models, "run": run, "timing": timing}[a.cmd](a)


if __name__ == "__main__":
    main()
