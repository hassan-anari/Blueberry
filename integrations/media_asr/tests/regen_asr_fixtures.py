#!/usr/bin/env python3
"""PH06-GH-R03 (B-3): regenerate the FLEURS fa_ir `fleurs_core` speech set inside CI from the pinned upstream revision.

    regen_asr_fixtures.py --pins pins.json --out ASR_FX_DIR [--cache DIR] [--verify-against OLD_ASR_FX_DIR]

Replaces the download of the expiring `asr-fixtures` artifact (run 48327097364, artifact 16295073378, expiry
2026-12-11 18:13 +0330). Test-only; nothing here ships, nothing produced here is uploaded.

Same inputs, same selection, same samples as engines/asr/bench/prepare.py --sets fleurs_core (PR #7, unmodified):
  * sources  google/fleurs @ 70bb2e84 data/fa_ir/test.tsv + audio/test.tar.gz, fetched and SHA-256 verified by
             prepare.py's own fetch() and SRC table (imported, not copied: one source of truth for URL + checksum)
  * select   prepare.py's rule: first recording of each of the first 120 sentence ids in numeric order
  * convert  the FLEURS sources are 16 kHz mono pcm_f32le WAV; prepare.py converted them with the Ubuntu 24.04 `ffmpeg`
             (Lavf 60.16.100, x86-64), i.e. s16 = clip(lrintf(x * 32768)) with round-half-to-even. That conversion is done
             here exactly in Python (no FFmpeg, no platform SIMD, no unpinned tool), so the result does not depend on the
             runner OS or CPU. (An aarch64 FFmpeg 8.1.4 rounds .5 ties away from zero: +-1 LSB on ~0.1 % of samples.)
  * outputs  ASR_FX_DIR/fleurs_core.ref.jsonl (byte-identical to the artifact's), fleurs_core.tsv,
             wav/fleurs_test/<file>.wav (canonical 44-byte PCM header), REGEN.json (what was verified)
Integrity: every source archive is SHA-256 checked by prepare.fetch(); every source member is read from the verified
archive only; every output clip's PCM-data SHA-256 must equal the pin in pins.json "asr_fixtures_fleurs_core", which was
taken from the expiring artifact 16295073378 (sha256:6c736568...8bf4) itself; the WAV file hashes and the jsonl hash are
pinned too. Any difference fails the run: the regenerated set IS the accepted set (sample-identical), so the adoption
expectations (gen_fixtures.py, run_adoption*.py) are unchanged.
"""
import argparse, array, hashlib, io, json, math, os, struct, sys, tarfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(REPO, "engines", "asr", "bench"))
import prepare  # noqa: E402  (SRC, fetch, fleurs_rows reused unmodified)

SR = 16000


def sha(b):
    return hashlib.sha256(b).hexdigest()


def fail(msg):
    sys.exit("regen_asr_fixtures: " + msg)


def wav_chunks(b):
    if b[:4] != b"RIFF" or b[8:12] != b"WAVE":
        fail("not a RIFF/WAVE source")
    i, fmt, data = 12, None, None
    while i + 8 <= len(b):
        ck, sz = b[i:i + 4], struct.unpack_from("<I", b, i + 4)[0]
        if ck == b"fmt ":
            fmt = b[i + 8:i + 8 + sz]
        elif ck == b"data":
            data = b[i + 8:i + 8 + sz]
        i += 8 + sz + (sz & 1)
    if fmt is None or data is None:
        fail("WAV without fmt/data")
    return fmt, data


def f32_to_s16(fmt, data):
    tag, ch, rate, _, align, bits = struct.unpack_from("<HHIIHH", fmt, 0)
    if (tag, ch, rate, bits) != (3, 1, SR, 32):
        fail(f"unexpected FLEURS source format tag={tag} ch={ch} rate={rate} bits={bits} (expected pcm_f32le 16 kHz mono)")
    f = array.array("f")
    f.frombytes(data[: len(data) - len(data) % 4])
    if sys.byteorder != "little":
        f.byteswap()
    out = array.array("h", bytes(2 * len(f)))
    for k, x in enumerate(f):
        if x != x:  # NaN never occurs in FLEURS; refuse rather than guess
            fail("NaN sample")
        v = round(x * 32768.0)  # Python round(): half to even == lrintf under the default FP rounding mode
        out[k] = 32767 if v > 32767 else (-32768 if v < -32768 else v)
    if sys.byteorder != "little":
        out.byteswap()
    return out.tobytes()


def wav_s16(pcm):
    fmt = struct.pack("<HHIIHH", 1, 1, SR, SR * 2, 2, 16)
    body = b"WAVE" + b"fmt " + struct.pack("<I", len(fmt)) + fmt + b"data" + struct.pack("<I", len(pcm)) + pcm
    return b"RIFF" + struct.pack("<I", len(body)) + body


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pins", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--cache")
    ap.add_argument("--verify-against", help="optional: an old asr-fixtures directory; its fleurs_core PCM must be identical")
    ap.add_argument("--write-pins", help="maintainer only: write the pin block computed from --verify-against to this file")
    a = ap.parse_args()
    pins = json.load(open(a.pins, encoding="utf-8"))
    pin = pins.get("asr_fixtures_fleurs_core")
    out = os.path.abspath(a.out)
    cache = os.path.abspath(a.cache or os.path.join(out, "_cache"))
    os.makedirs(cache, exist_ok=True)
    wdir = os.path.join(out, "wav", "fleurs_test")
    os.makedirs(wdir, exist_ok=True)

    if prepare.FLEURS_REV != "70bb2e84b976b7e960aa89f1c648e09c59f894dd":
        fail("prepare.py FLEURS revision changed: " + prepare.FLEURS_REV)
    tsv = prepare.fetch(cache, "fleurs_test_tsv")      # SHA-256 verified
    tar = prepare.fetch(cache, "fleurs_test_tar")      # SHA-256 verified
    rows = prepare.fleurs_rows(tsv)
    by_sid = {}
    for r in rows:
        r["duration_s"] = r["samples"] / 16000
        by_sid.setdefault(int(r["sid"]), []).append(r)
    core = [by_sid[k][0] for k in sorted(by_sid)][:120]   # prepare.py: first recording of the first --core-n=120 ids
    need = {r["file"] for r in core}

    got = {}
    with tarfile.open(tar) as t:
        for m in t:
            base = os.path.basename(m.name)
            if m.isfile() and base in need and base not in got:
                fmt, data = wav_chunks(t.extractfile(m).read())
                got[base] = f32_to_s16(fmt, data)
    missing = need - set(got)
    if missing:
        fail(f"{len(missing)} selected clips missing from the verified archive")

    report = {"source": {k: {"url": prepare.SRC[k][0], "sha256": prepare.SRC[k][1]} for k in ("fleurs_test_tsv", "fleurs_test_tar")},
              "selection": "prepare.py fleurs_core: first recording of the first 120 FLEURS fa_ir test sentence ids (numeric order)",
              "conversion": "pcm_f32le -> s16 clip(round_half_even(x*32768)), exact (Python); no FFmpeg",
              "clips": {}}
    jl, tl = [], []
    for r in core:
        pcm = got[r["file"]]
        w = wav_s16(pcm)
        rel = "wav/fleurs_test/" + r["file"]
        open(os.path.join(out, rel), "wb").write(w)
        it = dict(id="fc_" + r["file"][:-4], wav=rel, ref=r["raw"], sid=r["sid"], gender=r["gender"], duration_s=r["duration_s"],
                  numbers_or_latin=prepare.has_number_or_latin(r["raw"]), source="FLEURS fa_ir test")
        jl.append(json.dumps(it, ensure_ascii=False) + "\n")
        tl.append(f"{it['id']}\t{os.path.join(out, rel)}\n")
        report["clips"][r["file"]] = {"frames": len(pcm) // 2, "pcm_sha256": sha(pcm), "wav_sha256": sha(w)}
    jbytes = "".join(jl).encode("utf-8")
    open(os.path.join(out, "fleurs_core.ref.jsonl"), "wb").write(jbytes)
    with open(os.path.join(out, "fleurs_core.tsv"), "w", encoding="utf-8", newline="\n") as f:
        f.writelines(tl)
    report["ref_jsonl_sha256"] = sha(jbytes)
    report["set_pcm_sha256"] = sha("".join(f"{k} {v['pcm_sha256']}\n" for k, v in sorted(report["clips"].items())).encode())
    report["set_wav_sha256"] = sha("".join(f"{k} {v['wav_sha256']}\n" for k, v in sorted(report["clips"].items())).encode())

    if a.verify_against:   # maintainer cross-check against an old artifact copy (PCM-data identity)
        bad = 0
        for fn, c in report["clips"].items():
            _, d = wav_chunks(open(os.path.join(a.verify_against, "wav", "fleurs_test", fn), "rb").read())
            if sha(d) != c["pcm_sha256"]:
                bad += 1
        oj = open(os.path.join(a.verify_against, "fleurs_core.ref.jsonl"), "rb").read()
        report["verify_against"] = {"dir": a.verify_against, "pcm_identical": len(report["clips"]) - bad, "pcm_different": bad,
                                    "ref_jsonl_identical": sha(oj) == report["ref_jsonl_sha256"]}
        print("verify-against:", report["verify_against"])
        if bad or sha(oj) != report["ref_jsonl_sha256"]:
            fail("regenerated set differs from the old artifact")
        if a.write_pins:
            json.dump({"source_artifact": {"run": 48327097364, "id": 16295073378,
                                           "digest": "sha256:6c73656841b3240281c65489306b1c81c1217dfa2e09b502a2328c1bf4e98bf4"},
                       "ref_jsonl_sha256": report["ref_jsonl_sha256"], "set_pcm_sha256": report["set_pcm_sha256"],
                       "set_wav_sha256": report["set_wav_sha256"],
                       "clips": {k: {"pcm_sha256": v["pcm_sha256"], "wav_sha256": v["wav_sha256"]} for k, v in sorted(report["clips"].items())}},
                      open(a.write_pins, "w"), indent=1)

    if pin is None:
        if not a.write_pins:
            fail("pins.json has no asr_fixtures_fleurs_core block")
    else:
        errs = []
        if report["ref_jsonl_sha256"] != pin["ref_jsonl_sha256"]:
            errs.append("fleurs_core.ref.jsonl")
        if set(report["clips"]) != set(pin["clips"]):
            errs.append("clip set")
        for k, c in report["clips"].items():
            p = pin["clips"].get(k, {})
            if c["pcm_sha256"] != p.get("pcm_sha256") or c["wav_sha256"] != p.get("wav_sha256"):
                errs.append(k)
        report["pin_check"] = {"ok": not errs, "differences": errs, "set_pcm_sha256": report["set_pcm_sha256"],
                               "pinned_set_pcm_sha256": pin["set_pcm_sha256"]}
        if errs:
            json.dump(report, open(os.path.join(out, "REGEN.json"), "w"), indent=1)
            fail(f"regenerated fixtures differ from the pins: {errs[:5]}")
    json.dump(report, open(os.path.join(out, "REGEN.json"), "w"), indent=1)
    print(f"fleurs_core regenerated: {len(report['clips'])} clips, {sum(c['frames'] for c in report['clips'].values()) / SR / 60:.1f} min, "
          f"set_pcm_sha256 {report['set_pcm_sha256']}, ref_jsonl {report['ref_jsonl_sha256']}, pins "
          f"{'OK' if pin else 'not checked'}")


if __name__ == "__main__":
    main()
