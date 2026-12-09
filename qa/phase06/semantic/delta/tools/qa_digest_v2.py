#!/usr/bin/env python3
"""PH06-J-QA02 (QA-owned) F7: independent implementation of the documented `bbsem-projection-v2` digest and an
injectivity test of the component's digest.
  qa_digest_v2.py gen OUT.jsonl               write QA projections (words + an equivalent full transcript JSON)
  qa_digest_v2.py check IN.jsonl HOST.jsonl OUT.json
Encoding as documented (INTERFACE_PROPOSAL.md P1 J02; bbsem_input.c header comment): SHA-256 over
"bbsem-projection-v2\\n" followed by fields, each written "<decimal byte length>:<bytes>", in the order transcript_id,
language, direction, word count, then per word id, start_us, end_us, segment_id, text (numbers in decimal).
check: PASS when (1) the host digest from bbsem_input_from_words AND from bbsem_input_from_transcript_json equal QA's
digest for every projection, and (2) no two different projections share a digest."""
import hashlib, itertools, json, random, sys

TID = "3f1c2a4e-8b7d-4c1e-9a2b-5d6e7f8a9b0c"

def enc(tid, lang, d, words):
    h = hashlib.sha256(b"bbsem-projection-v2\n")
    def f(b):
        h.update(str(len(b)).encode() + b":" + b)
    f(tid.encode()); f(lang.encode()); f(d.encode()); f(str(len(words)).encode())
    for w in words:
        f(w[0].encode()); f(str(w[1]).encode()); f(str(w[2]).encode()); f(w[3].encode()); f(w[4].encode("utf-8"))
    return h.hexdigest()

def transcript(tid, lang, d, words):
    segs = sorted({w[3] for w in words}) or ["s000001"]
    end = max([w[2] for w in words] + [1])
    return json.dumps({"schema": "blueberry.transcript.v1", "transcript_id": tid, "content_id": None,
                       "source": {"asset_id": "7a8b9c0d-1e2f-4a7b-8c8d-9e0f1a2b3c4d", "asset_sha256": "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "audio_stream": 0, "range_us": None},
                       "language": lang, "direction": d,
                       "engine": {"id": "qa", "version": "1", "package_id": "qa", "package_version": "1", "word_timing": "native"},
                       "low_confidence_threshold": 0.5, "created_at": "2026-12-10T00:00:00Z",
                       "segments": [{"id": s, "start_us": 0, "end_us": end, "text": "", "confidence": None} for s in segs],
                       "words": [{"id": w[0], "text": w[4], "start_us": w[1], "end_us": w[2], "confidence": None, "segment_id": w[3]} for w in words]},
                      ensure_ascii=False)

def gen(path):
    out = []
    def add(tid, lang, d, words):
        out.append({"id": "p%06d" % len(out), "tid": tid, "lang": lang, "dir": d, "words": words, "json": transcript(tid, lang, d, words)})
    alpha = ["a", ":", "1", "\n", "\t"]
    texts = ["".join(p) for n in (1, 2, 3) for p in itertools.product(alpha, repeat=n)]
    for t in texts:  # n = 1
        add(TID, "fa", "rtl", [["w000001", 0, 10, "s000001", t]])
    for t1, t2 in itertools.product(texts[:30], texts):  # n = 2 (30 x 155)
        add(TID, "fa", "rtl", [["w000001", 0, 10, "s000001", t1], ["w000002", 10, 20, "s000001", t2]])
    # the original QA01 A5 pair and field-boundary shifts
    add(TID, "fa", "rtl", [["w000001", 0, 250000, "s000001", "a"], ["w000002", 300000, 550000, "s000001", "b"]])
    add(TID, "fa", "rtl", [["w000001", 0, 250000, "s000001", "a\nw000002\t300000\t550000\ts000001\tb"]])
    for t in ["7:w0000021:0", "1:a", "2:10", "s000002", "0:", "10:aaaaaaaaaa"]:
        add(TID, "fa", "rtl", [["w000001", 0, 10, "s000001", t]])
        add(TID, "fa", "rtl", [["w000001", 0, 10, "s000002", t]])
    # every other field varied alone
    base = [["w000001", 0, 10, "s000001", "x"], ["w000002", 10, 20, "s000001", "y"]]
    for lang in ("fa", "en", "fa-IR", "ar"):
        for d in ("rtl", "ltr", "auto"):
            add(TID, lang, d, base)
    for tid in (TID, "00000000-0000-4000-8000-000000000001"):
        add(tid, "fa", "rtl", base)
    for s, e in ((0, 10), (0, 11), (1, 10), (9007199254740990, 9007199254740991)):
        add(TID, "fa", "rtl", [["w000001", s, e, "s000001", "x"]])
    for sid in ("s000001", "s000002", "s1234567"):
        add(TID, "fa", "rtl", [["w000001", 0, 10, sid, "x"]])
    for wid in ("w000001", "w000010", "w12345678"):
        add(TID, "fa", "rtl", [["w000001" if wid != "w000001" else "w000002", 0, 10, "s000001", "x"], [wid, 10, 20, "s000001", "y"]])
    # random Unicode (Persian, ZWNJ, emoji, controls other than U+0000)
    rng = random.Random("PH06-J-QA02-F7")
    pool = list("کتابقیمت\u200c\u200d:1\n\t ab") + ["😀", "\u0001", "\u064b", "\\"]
    for i in range(2000):
        n = rng.randint(1, 4); ws = []; t0 = 0
        for k in range(n):
            txt = "".join(rng.choice(pool) for _ in range(rng.randint(1, 6))).strip(" ") or "z"
            ws.append(["w%06d" % (k + 1), t0, t0 + rng.randint(0, 3), "s%06d" % rng.randint(1, 2), txt]); t0 += rng.randint(0, 3)
        add(TID, "fa", rng.choice(["rtl", "ltr"]), ws)
    with open(path, "w", encoding="utf-8") as f:
        for o in out:
            f.write(json.dumps(o, ensure_ascii=False) + "\n")
    print(json.dumps({"projections": len(out)}))

def check(inp, host, outp):
    P = [json.loads(l) for l in open(inp, encoding="utf-8") if l.strip()]
    H = {j["id"]: j for j in (json.loads(l) for l in open(host, encoding="utf-8") if l.strip())}
    mism, refused, seen, coll = [], [], {}, []
    for p in P:
        q = enc(p["tid"], p["lang"], p["dir"], p["words"]); h = H.get(p["id"])
        key = json.dumps([p["tid"], p["lang"], p["dir"], p["words"]], ensure_ascii=False)
        if not h or h["words_digest"] is None or h["json_digest"] is None:
            refused.append(p["id"]); continue
        if h["words_digest"] != q or h["json_digest"] != q:
            mism.append({"id": p["id"], "qa": q, "words": h["words_digest"], "json": h["json_digest"]})
        d = h["words_digest"]
        if d in seen and seen[d][0] != key:
            coll.append([seen[d][1], p["id"]])
        seen.setdefault(d, (key, p["id"]))
    res = {"projections": len(P), "compared": len(P) - len(refused), "refused_by_component": refused[:20], "n_refused": len(refused),
           "encoding_mismatches": mism[:20], "n_encoding_mismatches": len(mism), "collisions": coll[:20], "n_collisions": len(coll),
           "distinct_digests": len(seen), "distinct_projections": len({json.dumps([p["tid"], p["lang"], p["dir"], p["words"]], ensure_ascii=False) for p in P})}
    res["result"] = "PASS" if not mism and not coll and not refused else "FAIL"
    json.dump(res, open(outp, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    print(json.dumps({k: v for k, v in res.items() if k.startswith(("n_", "result", "projections", "compared", "distinct"))}))

if __name__ == "__main__":
    if sys.argv[1] == "gen":
        gen(sys.argv[2])
    else:
        check(sys.argv[2], sys.argv[3], sys.argv[4])
