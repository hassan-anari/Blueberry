#!/usr/bin/env python3
"""Independent model of transcript_ref verification (BB-PRODUCT-ADMISSION03, B-1 closure).

Written from the normative text docs/development/phase03/contracts/transcript-1.0/TRANSCRIPT_REF.md section 3 only. It
shares NO code with the reference model (tools/contracts/transcript_ref.py) or with contractlib: its own RFC 8785
canonicaliser, its own JSON number formatting and its own ordered rule table. Its purpose is to show that the normative
text alone determines status, reason AND rule for every case in contracts/v1/fixtures/transcript/cases.json.

  python tools/contracts/transcript_ref_independent.py            # verify every fixture case, print a summary
Exit status 1 on any disagreement with a fixture."""
import hashlib
import json
import math
import sys
from pathlib import Path

FIX = Path(__file__).resolve().parents[2] / "contracts" / "v1" / "fixtures" / "transcript"


# ---------------------------------------------------------------- RFC 8785 (own implementation)
def _num(v):
    if isinstance(v, bool):
        raise TypeError
    if isinstance(v, int):
        return str(v)
    if not math.isfinite(v):
        raise ValueError("non-finite")
    if v == 0:
        return "0"
    if v == int(v) and abs(v) < 1e21:
        return str(int(v))
    sign = "-" if v < 0 else ""
    r = repr(abs(v))                       # shortest round-trip digits (same digit choice as ECMAScript)
    mant, _, ex = r.partition("e")
    ex = int(ex) if ex else 0
    if "." in mant:
        ip, fp = mant.split(".")
    else:
        ip, fp = mant, ""
    digits = (ip + fp).lstrip("0")
    point = len(ip.lstrip("0")) + ex if ip.strip("0") else ex - (len(fp) - len(fp.lstrip("0")))
    digits = digits.rstrip("0") or "0"
    k, n = len(digits), point             # value = 0.digits * 10^n
    if k <= n <= 21:
        return sign + digits + "0" * (n - k)
    if 0 < n <= 21:
        return sign + digits[:n] + "." + digits[n:]
    if -6 < n <= 0:
        return sign + "0." + "0" * (-n) + digits
    e = n - 1
    es = ("+" if e > 0 else "-") + str(abs(e))
    return sign + digits[0] + ("." + digits[1:] if k > 1 else "") + "e" + es


def _str(s):
    out = ['"']
    for ch in s:
        o = ord(ch)
        if ch == '"':
            out.append('\\"')
        elif ch == "\\":
            out.append("\\\\")
        elif ch == "\b":
            out.append("\\b")
        elif ch == "\t":
            out.append("\\t")
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\f":
            out.append("\\f")
        elif ch == "\r":
            out.append("\\r")
        elif o < 0x20:
            out.append("\\u%04x" % o)
        else:
            out.append(ch)
    out.append('"')
    return "".join(out)


def jcs(v):
    if v is None:
        return "null"
    if v is True:
        return "true"
    if v is False:
        return "false"
    if isinstance(v, (int, float)):
        return _num(v)
    if isinstance(v, str):
        return _str(v)
    if isinstance(v, list):
        return "[" + ",".join(jcs(x) for x in v) + "]"
    keys = sorted(v, key=lambda k: k.encode("utf-16-be"))
    return "{" + ",".join(_str(k) + ":" + jcs(v[k]) for k in keys) + "}"


def h(v):
    return hashlib.sha256(jcs(v).encode("utf-8")).hexdigest()


# ---------------------------------------------------------------- rules (section 3 table, in order)
class Stop(Exception):
    pass


def outcome(ref, view, project_cid, limit):
    """returns (status, reason, rule) of the first failing check, or ("BBF_OK", None, None)"""
    def fail(status, reason, rule):
        raise Stop((status, reason, rule))
    try:
        parts = ref.get("parts")
        if ref.get("digest_basis") != "sha256-jcs-rfc8785":
            fail("BBF_E_FORMAT", "digest_basis", "R0a")
        if type(parts) is not list or len(parts) < 1 or len(parts) > 64:
            fail("BBF_E_FORMAT", "part_count", "R0b")
        c = ref.get("commitment")
        good = type(c) is dict and sorted(c) == ["extent_us", "part_count", "scope"] and \
            c["scope"] in ("whole_source", "requested_range") and type(c["part_count"]) is int and 1 <= c["part_count"] <= 64
        if good and c["extent_us"] is not None:
            e = c["extent_us"]
            good = type(e) is dict and sorted(e) == ["end_us", "start_us"] and type(e["start_us"]) is int and \
                type(e["end_us"]) is int and 0 <= e["start_us"] < e["end_us"] and \
                (c["scope"] == "requested_range" or e["start_us"] == 0)
        if not good:
            fail("BBF_E_FORMAT", "commitment", "R0c")
        if project_cid is not None and ref.get("content_id") != project_cid:
            fail("BBF_E_VERIFY", "cross_content", "R0d")
        docs = [p["document_id"] for p in parts]
        if len(docs) != len(set(docs)):
            fail("BBF_E_VERIFY", "duplicate_part", "R1")
        bodies = []
        header = ("transcript_id", "content_id", "language", "direction", "engine", "low_confidence_threshold", "created_at")
        for idx, p in enumerate(parts):
            if p.get("rev") != 1:
                fail("BBF_E_VERIFY", "transcript_mutated", "R2")
            stored = view.get((p["document_id"], 1))
            if stored is None:
                fail("BBF_E_NOT_FOUND", "missing_part", "R3")
            d = stored["data"]
            recomputed = h(d)
            if stored["sha256"] != recomputed:
                fail("BBF_E_VERIFY", "revision_tampered", "R4")
            if p["revision_sha256"] != recomputed:
                fail("BBF_E_VERIFY", "revision_digest", "R4")
            if (d.get("doc_kind"), d.get("schema")) != ("transcript", "blueberry.transcript.v1"):
                fail("BBF_E_VERIFY", "not_a_transcript", "R5")
            b = d.get("body") or {}
            if h(b) != p["body_sha256"]:
                fail("BBF_E_VERIFY", "body_digest", "R6")
            if not (d.get("content_id") == b.get("content_id") == ref["content_id"]):
                fail("BBF_E_VERIFY", "cross_content", "R7")
            if b.get("transcript_id") != ref["transcript_id"]:
                fail("BBF_E_VERIFY", "cross_transcript", "R8")
            if idx:
                f = bodies[0]
                if any(jcs(b.get(k)) != jcs(f.get(k)) for k in header) or \
                   any(jcs(b["source"].get(k)) != jcs(f["source"].get(k)) for k in ("asset_id", "asset_sha256", "audio_stream")):
                    fail("BBF_E_VERIFY", "cross_transcript", "R8")
            if jcs(p.get("range_us")) != jcs(b["source"].get("range_us")) or (p.get("range_us") is None and len(parts) > 1):
                fail("BBF_E_VERIFY", "range_mismatch", "R9")
            if len(jcs(d).encode("utf-8")) > limit:
                fail("BBF_E_ARG", "part_size", "R10")
            bodies.append(b)
        for i in range(len(parts) - 1):
            prev, cur = parts[i]["range_us"], parts[i + 1]["range_us"]
            if cur["start_us"] < prev["start_us"]:
                fail("BBF_E_VERIFY", "part_order", "R11a")
            if cur["start_us"] > prev["end_us"]:
                fail("BBF_E_VERIFY", "range_gap", "R11b")
            if cur["start_us"] < prev["end_us"]:
                fail("BBF_E_VERIFY", "range_overlap", "R11c")
        segs_seen, words_seen = set(), set()
        seg_t = word_t = -1
        for p, b in zip(parts, bodies):
            rng, mine = p["range_us"], set()
            for s in b["segments"]:
                if rng is not None and (s["start_us"] < rng["start_us"] or s["end_us"] > rng["end_us"]):
                    fail("BBF_E_VERIFY", "segment_split", "R12a")
                if s["id"] in segs_seen or s["start_us"] < seg_t:
                    fail("BBF_E_VERIFY", "segment_order", "R12b")
                segs_seen.add(s["id"]); mine.add(s["id"]); seg_t = s["start_us"]
            for w in b["words"]:
                if w["id"] in words_seen or w["start_us"] < word_t:
                    fail("BBF_E_VERIFY", "word_order", "R12c")
                if w["segment_id"] not in mine:
                    fail("BBF_E_VERIFY", "word_segment", "R12d")
                words_seen.add(w["id"]); word_t = w["start_us"]
        n, e = len(parts), c["extent_us"]
        if c["part_count"] != n:
            fail("BBF_E_VERIFY", "incomplete_set" if c["part_count"] > n else "extent_mismatch", "R13a")
        lo, hi = parts[0]["range_us"], parts[-1]["range_us"]
        if e is None or lo is None:
            if not (e is None and lo is None and n == 1 and c["scope"] == "whole_source"):
                fail("BBF_E_VERIFY", "extent_mismatch", "R13b")
        else:
            if lo["start_us"] != e["start_us"]:
                fail("BBF_E_VERIFY", "incomplete_set" if lo["start_us"] > e["start_us"] else "extent_mismatch", "R13c")
            if hi["end_us"] != e["end_us"]:
                fail("BBF_E_VERIFY", "incomplete_set" if hi["end_us"] < e["end_us"] else "extent_mismatch", "R13d")
        for (doc, rev), stored in view.items():
            d = stored["data"]
            b = d.get("body") if type(d.get("body")) is dict else {}
            if rev == 1 and d.get("doc_kind") == "transcript" and d.get("schema") == "blueberry.transcript.v1" and \
                    d.get("content_id") == ref["content_id"] and b.get("transcript_id") == ref["transcript_id"] and doc not in docs:
                fail("BBF_E_VERIFY", "unreferenced_part", "R14")
        return ("BBF_OK", None, None), bodies
    except Stop as s:
        return s.args[0], None


def whole_of(ref, bodies):
    w = json.loads(json.dumps(bodies[0]))
    w["source"]["range_us"] = ref["commitment"]["extent_us"]
    w["segments"] = [s for b in bodies for s in b["segments"]]
    w["words"] = [x for b in bodies for x in b["words"]]
    return w


def main():
    store = json.loads((FIX / "store.json").read_text(encoding="utf-8"))["rows"]
    cases = json.loads((FIX / "cases.json").read_text(encoding="utf-8"))
    jv = json.loads((FIX / "jcs.json").read_text(encoding="utf-8"))["vectors"]
    rows = {(r["document_id"], r["rev"]): r for r in store}
    bad = []
    for v in jv:
        t = jcs(json.loads(v["input"]))
        if t != v["jcs"] or hashlib.sha256(t.encode()).hexdigest() != v["sha256"]:
            bad.append(f"jcs {v['name']}: {t!r}")
    for r in store:
        if h(r["data"]) != r["computed"]["revision_sha256"] or h(r["data"]["body"]) != r["computed"]["body_sha256"]:
            bad.append(f"row {r['document_id']} rev {r['rev']}: computed digests")
        if (r["sha256"] != h(r["data"])) != r["tampered"]:
            bad.append(f"row {r['document_id']} rev {r['rev']}: tampered flag")
    ok = 0
    for k in cases["cases"]:
        view = {tuple(x): rows[tuple(x)] for x in k["store_view"]}
        got, bodies = outcome(k["transcript_ref"], view, k["project_content_id"], cases["snapshot_max_bytes"])
        want = (k["expect"]["status"], k["expect"]["reason"], k["expect"]["rule"])
        if got != want:
            bad.append(f"{k['name']}: independent {got} != fixture {want}")
            continue
        if bodies is not None:
            w = whole_of(k["transcript_ref"], bodies)
            thr = w["low_confidence_threshold"]
            conf = [x["confidence"] for x in w["words"]]
            if h(w) != k["expect"]["transcript_sha256"] or len(w["words"]) != k["expect"]["words"] or \
                    k["expect"]["confidence"]["unknown"] != conf.count(None) or \
                    k["expect"]["confidence"]["low"] != sum(1 for x in conf if x is not None and x < thr) or \
                    k["expect"]["provenance"]["word_timing"] != w["engine"]["word_timing"] or \
                    jcs(k["expect"]["provenance"]["engine"]) != jcs(w["engine"]):
                bad.append(f"{k['name']}: reassembly/summary differs")
                continue
        ok += 1
    print(f"independent model: {ok}/{len(cases['cases'])} cases, {len(jv)} jcs vectors, {len(store)} rows; disagreements {len(bad)}")
    for b in bad:
        print("  " + b)
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
