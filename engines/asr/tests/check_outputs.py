#!/usr/bin/env python3
"""Validate the raw asr@1 outputs written by `bbasr_harness selftest` (DIR/out/*.json) against the accepted
contracts/v1 schemas (unmodified) and check the cross-variant invariants the selftest defers to this script.

    python check_outputs.py --out DIR [--contracts contracts/v1] [--report DIR/check_outputs.json]

Checks (ids continue the selftest numbering; each one is PASS/FAIL in the report):
  V01  every engine_result validates as blueberry.engine_result.v1 (transcript.v1 / asr_models.v1 output by operation)
  V02  describe validates as blueberry.engine_manifest.v1 and equals packaging/engine_manifest.json
  V03  error results: status != BBF_OK -> output null, non-empty message
  T01  transcript structure: unique ids, words in segment, start<=end, monotonic, segment text contains words in order
  T02  Persian text: NFC, no C0/C1 controls, no bidi controls, Persian-script dominant, ZWNJ only between letters,
       Arabic yeh/kaf (U+064A/U+0643) absent, digits of one script per number token
  T03  pull-pattern invariance: full / random / tiny / unknown-total / total-hint longer+shorter / concurrent /
       repeated outputs identical to p01
  T04  media-relative timing: p04 (start_us 5 s) == p01 + 5 000 000 us exactly, text identical
  T05  silence -> no words; empty stream -> no segments; word_timing none -> segments only, no words
  T06  model switching: engine.package_id follows the request; returning to v1.5 reproduces the warm v1.5 output
  T07  long recording: times inside [start, start+duration], monotonic, each repetition of the clip recognised at
       its period offset (>= 90 % of period-0 words found within 120 ms after shifting)
  T08  list_models: every pinned pack present at its lock version; packs invalid by descriptor/engine/ABI/size/missing
       file excluded (content-level corruption is refused at load, A14/A17/A18)
  T09  PH06-H02 F1 time bounds: every time of every result <= 2^53-1 us; p17/p18 (valid near-limit start_us, wrong
       hints) == p01 + start_us exactly; p15/p16/p19 (stream past the maximum) are BBF_E_ARG error results, no output
"""
import argparse, glob, json, os, sys, unicodedata

try:
    import jsonschema
    from referencing import Registry, Resource
except ImportError:  # pragma: no cover
    sys.exit("pip install jsonschema referencing")

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
LOCK = json.load(open(os.path.join(HERE, "..", "packaging", "models.lock.json"), encoding="utf-8"))
MANIFEST = json.load(open(os.path.join(HERE, "..", "packaging", "engine_manifest.json"), encoding="utf-8"))
results = []


def rec(cid, title, ok, details=""):
    results.append({"id": cid, "title": title, "status": "PASS" if ok else "FAIL", "details": details})
    print(f"{'PASS' if ok else 'FAIL'} {cid:<4} {title} — {details}")


def registry(contracts):
    reg = Registry()
    base = os.path.join(contracts, "schemas")
    for p in glob.glob(os.path.join(base, "**", "*.json"), recursive=True):
        uri = "file:///" + os.path.relpath(p, base).replace(os.sep, "/")
        reg = reg.with_resource(uri, Resource.from_contents(json.load(open(p, encoding="utf-8"))))
    return reg


def validator(reg, uri_def):
    return jsonschema.Draft202012Validator({"$ref": uri_def}, registry=reg)


def load(d, name):
    p = os.path.join(d, name + ".json")
    if not os.path.exists(p):
        return None
    txt = open(p, encoding="utf-8").read()
    return json.loads(txt) if txt.strip() not in ("", "null") else None


def words(r):
    return [(w["text"], w["start_us"], w["end_us"]) for w in (r or {}).get("output", {}).get("words", [])] if r else []


def segs(r):
    return [(s["text"], s["start_us"], s["end_us"]) for s in (r or {}).get("output", {}).get("segments", [])] if r else []


BIDI = set("\u200e\u200f\u202a\u202b\u202c\u202d\u202e\u2066\u2067\u2068\u2069")
PERSIAN_DIGITS = set("۰۱۲۳۴۵۶۷۸۹")
ARABIC_DIGITS = set("٠١٢٣٤٥٦٧٨٩")


def is_letter(c):
    return unicodedata.category(c).startswith("L") or unicodedata.category(c) == "Mn"


def persian_text_issues(t):
    iss = []
    if unicodedata.normalize("NFC", t) != t:
        iss.append("not NFC")
    for c in t:
        cat = unicodedata.category(c)
        if (cat == "Cc") or c in BIDI:
            iss.append(f"control U+{ord(c):04X}")
        if c in "\u064a\u0643":
            iss.append(f"Arabic letter U+{ord(c):04X}")
    for i, c in enumerate(t):
        if c == "\u200c" and not (0 < i < len(t) - 1 and is_letter(t[i - 1]) and is_letter(t[i + 1])):
            iss.append("ZWNJ not between letters")
    for tok in t.split():
        ds = {("fa" if c in PERSIAN_DIGITS else "ar" if c in ARABIC_DIGITS else "ascii") for c in tok if c.isdigit()}
        if len(ds) > 1:
            iss.append(f"mixed digit scripts in {tok!r}")
    letters = [c for c in t if unicodedata.category(c).startswith("L")]
    if letters:
        arab = sum("\u0600" <= c <= "\u06ff" or "\ufb50" <= c <= "\ufdff" for c in letters)
        if arab / len(letters) < 0.5:
            iss.append(f"Persian-script share {arab / len(letters):.2f}")
    return iss


def transcript_structure(o):
    issues = []
    sids = [s["id"] for s in o["segments"]]
    wids = [w["id"] for w in o["words"]]
    if len(set(sids)) != len(sids) or len(set(wids)) != len(wids):
        issues.append("duplicate ids")
    smap = {s["id"]: s for s in o["segments"]}
    prev = -1
    for s in o["segments"]:
        if s["end_us"] < s["start_us"] or s["start_us"] < prev:
            issues.append(f"segment {s['id']} timing")
        prev = s["start_us"]
    prev = -1
    pos = {}
    for w in o["words"]:
        s = smap.get(w["segment_id"])
        if not s:
            issues.append(f"word {w['id']} -> unknown segment")
            continue
        if w["end_us"] < w["start_us"] or w["start_us"] < prev:
            issues.append(f"word {w['id']} timing")
        if w["start_us"] < s["start_us"] or w["end_us"] > s["end_us"]:
            issues.append(f"word {w['id']} outside its segment")
        prev = w["start_us"]
        k = s["text"].find(w["text"], pos.get(s["id"], 0))
        if k < 0:
            issues.append(f"word {w['id']} {w['text']!r} not in segment text order")
        else:
            pos[s["id"]] = k + len(w["text"])
    return issues


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True, help="selftest --out DIR")
    ap.add_argument("--contracts", default=os.path.join(ROOT, "contracts", "v1"))
    ap.add_argument("--report")
    args = ap.parse_args()
    od = os.path.join(args.out, "out")
    reg = registry(args.contracts)
    v_res = validator(reg, "file:///native/engine.v1.json#/$defs/EngineResult")
    v_man = validator(reg, "file:///native/engine.v1.json#/$defs/EngineManifest")

    # sanity: the validator accepts the accepted fixtures and refuses the invalid ones
    fx = os.path.join(args.contracts, "fixtures", "native")
    for good, bad in (("op-asr-transcribe-result", "op-asr-transcribe-result-invalid"),
                      ("op-asr-list-models-result", "op-asr-list-models-result-invalid")):
        g = json.load(open(os.path.join(fx, good + ".json"), encoding="utf-8"))
        b = json.load(open(os.path.join(fx, bad + ".json"), encoding="utf-8"))
        ok = v_res.is_valid(g) and not v_res.is_valid(b)
        rec("V00", f"validator sanity on accepted fixtures {good}", ok, "valid fixture accepted, invalid refused" if ok else "validator disagrees with fixtures")

    names = sorted(os.path.basename(p)[:-5] for p in glob.glob(os.path.join(od, "*.json")))
    outs = {n: load(od, n) for n in names}
    bad, n_res = [], 0
    for n, r in outs.items():
        if isinstance(r, dict) and r.get("schema") == "blueberry.engine_result.v1":
            n_res += 1
            errs = sorted(v_res.iter_errors(r), key=lambda e: list(e.path))
            if errs:
                bad.append(f"{n}: {errs[0].message[:160]} at {list(errs[0].path)}")
    rec("V01", "engine_result.v1 contract validation (per-operation output)", not bad and n_res > 0, f"{n_res} results; " + ("; ".join(bad[:4]) or "all valid"))

    d = outs.get("describe")
    errs = list(v_man.iter_errors(d)) if d else ["missing"]
    rec("V02", "describe -> engine_manifest.v1, equals packaging/engine_manifest.json", not errs and d == MANIFEST,
        "valid, identical" if not errs and d == MANIFEST else f"errors={len(errs)} identical={d == MANIFEST}")

    eb = []
    for n, r in outs.items():
        if isinstance(r, dict) and r.get("schema") == "blueberry.engine_result.v1" and r["status"] != "BBF_OK":
            if r["output"] is not None or not r["message"]:
                eb.append(n)
    n_err = sum(1 for r in outs.values() if isinstance(r, dict) and r.get("status", "BBF_OK") != "BBF_OK")
    rec("V03", "error results carry null output and a message", not eb and n_err > 0, f"{n_err} error results; bad={eb}")

    tr = {n: r for n, r in outs.items() if isinstance(r, dict) and r.get("operation") == "transcribe" and r.get("status") == "BBF_OK"}
    st = {n: transcript_structure(r["output"]) for n, r in tr.items()}
    badst = {n: v[:3] for n, v in st.items() if v}
    rec("T01", "transcript structure (ids, segment membership, monotonic timing, word order)", not badst and tr,
        f"{len(tr)} transcripts; " + (json.dumps(badst, ensure_ascii=False)[:400] if badst else "all consistent"))

    pi = {}
    for n, r in tr.items():
        for s in r["output"]["segments"]:
            for i in persian_text_issues(s["text"]):
                pi.setdefault(n, set()).add(i)
    sample = (tr.get("p01_full") or {}).get("output", {}).get("segments", [{}])
    stext = sample[0].get("text", "") if sample else ""
    zw = sum(any("\u200c" in s["text"] for s in r["output"]["segments"]) for r in tr.values())
    rec("T02", "Persian text: NFC, no controls, Persian letters/digits, ZWNJ placement", not pi,
        (json.dumps({k: sorted(v) for k, v in pi.items()}, ensure_ascii=False)[:400] if pi else f"clean; {zw} transcripts use ZWNJ; p01: {stext[:80]}"))

    base = tr.get("p01_full")
    same = {}
    for n in ("p01_warm", "p02_random", "p03_tiny", "p05_unknown_total", "p13_hint_longer", "p14_hint_shorter", "l03_repeat1", "l03_repeat9", "l04_conc_a", "l04_conc_b", "l02_v15_again"):
        if n in outs:
            same[n] = n in tr and base is not None and words(tr[n]) == words(base) and segs(tr[n]) == segs(base)
    rec("T03", "pull pattern / repetition / concurrency invariance (identical text and timing to p01)", same and all(same.values()),
        ", ".join(f"{k}={'same' if v else 'DIFF'}" for k, v in same.items()))

    p4 = tr.get("p04_start5s")
    ok4 = p4 is not None and base is not None and [(t, a - 5_000_000, b - 5_000_000) for t, a, b in words(p4)] == words(base) and \
        [(t, a - 5_000_000, b - 5_000_000) for t, a, b in segs(p4)] == segs(base) and len(words(base)) > 0
    rec("T04", "media-relative timing: start_us 5 s shifts every time by exactly +5 000 000 us", ok4,
        f"{len(words(p4)) if p4 else 0} words; first word {words(p4)[0][1] if p4 and words(p4) else None} vs {words(base)[0][1] if base and words(base) else None}")

    s9, s10, s11 = tr.get("p09_silence"), tr.get("p10_empty"), tr.get("p11_no_timing")
    ok5 = s9 is not None and not words(s9) and s10 is not None and not segs(s10) and not words(s10) and \
        s11 is not None and segs(s11) and not words(s11) and [t for t, _, _ in segs(s11)] == [t for t, _, _ in segs(base)]
    rec("T05", "silence / empty stream / word_timing none", ok5,
        f"silence words={len(words(s9)) if s9 else '-'}, empty segs={len(segs(s10)) if s10 else '-'}, none: segs={len(segs(s11)) if s11 else '-'} words={len(words(s11)) if s11 else '-'}")

    sw = {}
    for n, pid in (("l02_enfa", "bb.asr.fa.tinyasr-en-fa"), ("l02_v16", "bb.asr.fa.shenava-rizeh-v1.6"), ("l02_v15_again", "bb.asr.fa.shenava-rizeh-v1.5")):
        r = tr.get(n)
        sw[n] = bool(r) and r["output"]["engine"]["package_id"] == pid
    rec("T06", "model switching: transcript engine identity follows the request", all(sw.values()) and sw,
        ", ".join(f"{k}={'ok' if v else 'WRONG'}" for k, v in sw.items()))

    lg, meta = tr.get("p12_long"), outs.get("p12_long_meta")
    if lg and meta and base:
        per = meta["period_frames"] * 1_000_000 // 16000
        total = meta["minutes"] * 60 * 1_000_000
        w = words(lg)
        inside = all(0 <= a <= b <= total for _, a, b in w)
        mono = all(w[i][1] <= w[i + 1][1] for i in range(len(w) - 1))
        p0 = [(t, a) for t, a, _ in words(base)]
        reps, hit, need = 0, 0, 0
        k = 0
        while (k + 1) * per <= total:
            seg = [(t, a - k * per) for t, a, _ in w if k * per <= a < (k + 1) * per]
            for t, a in p0:
                need += 1
                hit += any(t == t2 and abs(a - a2) <= 120_000 for t2, a2 in seg)
            reps += 1
            k += 1
        frac = hit / max(1, need)
        rec("T07", "long recording: bounded timing, monotonic, every repetition at its period offset", inside and mono and frac >= 0.9,
            f"{len(w)} words over {reps} full periods of {per} us; inside={inside} monotonic={mono} period-aligned {hit}/{need} ({frac:.3f})")
    else:
        rec("T07", "long recording output present", False, "p12_long or its meta missing")

    lm = outs.get("list_models_all") or outs.get("list_models_fa")
    ids = {m["package_id"]: m["package_version"] for m in (lm or {}).get("output", {}).get("models", [])}
    want = {p["package_id"]: p["package_version"] for p in LOCK["packs"]}
    # listing is cheap by design: packs refused by descriptor / engine / ABI / size / missing-file checks are excluded;
    # content-level corruption (hash, garbage, language absent from the model) is only detectable by reading the
    # weights and is refused at load (A14, A17, A18), so those test packs may still be listed.
    must_exclude = ["bb.asr.test.other-engine", "bb.asr.test.future-abi", "bb.asr.test.truncated", "bb.asr.test.missing-vad"]
    ok8 = lm is not None and all(ids.get(k) == v for k, v in want.items()) and not any(k in ids for k in must_exclude)
    rec("T08", "list_models: pinned packs at lock versions; descriptor/size-invalid packs excluded", ok8,
        json.dumps(ids) + "; excluded: " + ",".join(k for k in must_exclude if k not in ids))

    # PH06-H02 F1: the canonical time range is never left; near-limit requests keep exact offsets
    MAX_US = 9_007_199_254_740_991
    top = max([b for r in tr.values() for _, _, b in words(r) + segs(r)] or [0])
    near = {}
    for n in ("p17_near_max_valid", "p18_hint_overflows_stream_fits"):
        r, off = tr.get(n), None
        if r and base and words(r):
            off = words(r)[0][1] - words(base)[0][1]
        near[n] = r is not None and off is not None and off > MAX_US - 3_600_000_000 and \
            [(t, a - off, b - off) for t, a, b in words(r)] == words(base) and [(t, a - off, b - off) for t, a, b in segs(r)] == segs(base)
    refused = {}
    for n in ("p15_start_near_max_overflow", "p16_start_near_max_unknown_total", "p19_overflow_midstream"):
        r = outs.get(n)
        refused[n] = isinstance(r, dict) and r.get("status") == "BBF_E_ARG" and r.get("output") is None and bool(r.get("message"))
    rec("T09", "F1 time bounds: all times <= 2^53-1 us; near-limit offsets exact; overflowing streams refused (BBF_E_ARG)",
        top <= MAX_US and near and all(near.values()) and all(refused.values()),
        f"max time {top}; " + ", ".join(f"{k}={'exact' if v else 'DIFF'}" for k, v in near.items()) + "; " +
        ", ".join(f"{k}={'E_ARG' if v else 'WRONG'}" for k, v in refused.items()))

    fails = [r for r in results if r["status"] == "FAIL"]
    print(f"check_outputs: {len(results) - len(fails)} PASS, {len(fails)} FAIL")
    if args.report:
        json.dump({"checks": results}, open(args.report, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
