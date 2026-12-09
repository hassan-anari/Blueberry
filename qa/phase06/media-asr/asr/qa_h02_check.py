#!/usr/bin/env python3
"""PH06-GH-QA01 Gate A verdicts over `qa_h02_host` outputs (QA-owned, independent of engines/asr/tests).

    python qa_h02_check.py --dir DIR --contracts contracts/v1 [--negative] --report DIR/report.json

F1  time bounds: exact limit accepted with exact offsets (no clamping); one us past, Q111, unknown / misleading
    total_frames hints and mid-stream crossings refused with BBF_E_ARG, a schema-valid error result (output null) and no
    pull after the crossing read; start_us > 2^53-1 refused with 0 reads; the instance stays usable.
F2  equal-size valid replacement raced against loads: the parser only ever consumed the signed bytes (no load produced the
    alternative model's transcript); the alternative in place of the signed file is BBF_E_VERIFY.
    --negative: the previous executable (1.0.0) is expected to show the window (alternative transcripts > 0) - sensitivity.
F6  forced cuts on the pause-free fixture at the product 120 s window path: forced cuts happen; no word spans a cut; no
    token duplicated across a cut; identical words/cuts under 160-frame pulls + unknown length + 1 h offset and near the
    time limit; matched tokens within +-2 s of a cut within the unchanged 300 ms bound of the single-window reference;
    cancellation inside the window after a forced cut and in the last window -> BBF_CANCELLED, no result, no later pull,
    drained; the next call identical. Omissions near cuts are reported as information only (not an accuracy claim).
"""
import argparse, difflib, glob, json, os, re, statistics, sys

MAXUS = 2**53 - 1
OK, CANCELLED, E_ARG, E_VERIFY = 0, 1, -1, -5
results = []


def rec(cid, ok, title, details=""):
    st = ok if isinstance(ok, str) else ("PASS" if ok else "FAIL")
    results.append({"id": cid, "status": st, "title": title, "details": details})
    print(f"{st:4} {cid:<7} {title} - {details}")


def load(d):
    cases = {}
    for line in open(os.path.join(d, "cases.jsonl"), encoding="utf-8"):
        line = line.strip()
        if line:
            c = json.loads(line)
            cases[c["id"]] = c
    return cases


def out(d, cid):
    p = os.path.join(d, "out", cid + ".json")
    return json.load(open(p, encoding="utf-8")) if os.path.exists(p) else None


def all_times(o):
    ts = []
    def walk(x):
        if isinstance(x, dict):
            for k, v in x.items():
                if k.endswith("_us") and isinstance(v, int) and k not in ("start_us_request",):
                    ts.append(v)
                walk(v)
        elif isinstance(x, list):
            for v in x:
                walk(v)
    walk(o)
    return ts


def words(o):
    t = (o or {}).get("output") or {}
    return t.get("words") or []


def validators(contracts):
    try:
        import jsonschema
        from referencing import Registry, Resource
    except ImportError:
        return None, None
    reg = Registry()
    base = os.path.join(contracts, "schemas")
    for p in glob.glob(os.path.join(base, "**", "*.json"), recursive=True):
        uri = "file:///" + os.path.relpath(p, base).replace(os.sep, "/")
        reg = reg.with_resource(uri, Resource.from_contents(json.load(open(p, encoding="utf-8"))))
    V = lambda ref: jsonschema.Draft202012Validator({"$ref": ref}, registry=reg, format_checker=jsonschema.FormatChecker())
    return V("file:///native/engine.v1.json#/$defs/EngineResult"), V("file:///native/transcript.v1.json#/$defs/Transcript")


def schema_errs(vr, vt, o):
    if vr is None:
        return ["jsonschema unavailable"]
    e = [x.message for x in vr.iter_errors(o)]
    if o.get("output") is not None:
        e += [x.message for x in vt.iter_errors(o["output"])]
    return e


def shifted(a, b, d):
    """words of b == words of a shifted by d exactly (text and both times)"""
    return len(a) == len(b) and len(a) > 0 and all(
        x["text"] == y["text"] and y["start_us"] == x["start_us"] + d and y["end_us"] == x["end_us"] + d for x, y in zip(a, b))


def check_f1(d, vr, vt):
    c = load(d)
    base = out(d, "F1_base")
    bw = words(base)
    clip_frames = c["F1_base"]["frames"]
    L = -(-clip_frames * 1_000_000 // 16000)
    rec("F1-00", c["F1_base"]["rc"] == OK and len(bw) > 5, "baseline transcription (start_us 0)", f"{len(bw)} words, clip {clip_frames} frames = {L} us")
    n_valid = 0
    for cid in ("F1_base", "F1_exact_limit", "F1_exact_limit_unknown", "F1_hint_long_fits", "F1_near_valid", "F1_q110", "F1_max_empty", "F1_after_errors"):
        o = out(d, cid)
        e = schema_errs(vr, vt, o) if o else ["no result"]
        mx = max(all_times(o.get("output") or {}) or [0]) if o else None
        ok = c[cid]["rc"] == OK and not e and (mx is not None and mx <= MAXUS)
        n_valid += ok
        exp = c[cid]["start_us"]
        if cid not in ("F1_max_empty", "F1_base"):
            ok = ok and shifted(bw, words(o), exp)
        if cid == "F1_max_empty":
            ok = ok and words(o) == []
        rec(f"F1-{cid[3:]}"[:22], ok, f"{cid}: accepted, schema-valid, every time = baseline + start_us exactly (no clamping)",
            f"rc {c[cid]['rc']}, start_us {exp}, declared {c[cid]['declared']}, max time {mx} (limit {MAXUS}), "
            f"limit - max = {None if mx is None else MAXUS - mx}, schema errors {len(e)}")
    ex = out(d, "F1_exact_limit")
    if ex and ex.get("output"):
        mx = max(all_times(ex["output"]))
        rec("F1-tight", "INFO", "exact-limit stream: largest emitted time vs the maximum",
            f"stream end = {c['F1_exact_limit']['start_us'] + L} = 2^53-1; largest word/segment time {mx} ({MAXUS - mx} us below)")
    for cid, why in (("F1_one_us_past", "stream ends 1 us past 2^53-1"), ("F1_q111", "Q111: start 2^53-1-1 s, 16.9 s class stream"),
                     ("F1_q111_unknown", "Q111 with unknown length, random pulls"),
                     ("F1_hint_short", "hint 1 s (fits), delivered stream crosses"), ("F1_hint_zero", "hint 0, delivered stream crosses"),
                     ("F1_cross_mid_30min", "30 min source crossing at 2 s (30 s pulls)"), ("F1_cross_mid_1frame", "4 s source crossing at 2 s"),
                     ("F1_cross_mid_100ms", "4 s source crossing at 2 s, 0.1 s pulls"), ("F1_max_one_frame", "start_us = 2^53-1 and one frame")):
        x = c[cid]
        o = out(d, cid)
        e = schema_errs(vr, vt, o) if o else ["no result"]
        err_ok = o is not None and o.get("output") is None and o.get("status") == "BBF_E_ARG" and bool(o.get("message")) and not e
        msg = (o.get("message") or "")[:160] if o else None
        limit_frames = (MAXUS - x["start_us"]) * 16000 // 1_000_000
        pull = 1600 if cid == "F1_cross_mid_100ms" else 480000
        stop_ok = x["reads_after_end"] == 0 and x["frames"] - min(pull, x["frames"]) <= limit_frames
        rec(f"F1-{cid[3:]}"[:22], x["rc"] == E_ARG and err_ok and stop_ok and x["active_after"] == 0,
            f"{why}: BBF_E_ARG, error result (output null, schema-valid), no transcript, pulling stopped at the crossing read",
            f"rc {x['rc']}, result status {o.get('status') if o else None}, reads {x['reads']}, frames {x['frames']} "
            f"(limit at {limit_frames}), {x['ms']:.0f} ms, active {x['active_after']}, error {msg}")
    x = c["F1_start_2p53"]
    rec("F1-start_2p53", x["rc"] == E_ARG and x["reads"] == 0, "start_us 2^53 (above the schema maximum): refused before any pull",
        f"rc {x['rc']}, reads {x['reads']}")
    rec("F1-after", shifted(bw, words(out(d, "F1_after_errors")), 0), "after the refusals the same instance transcribes identically", "")


def check_f2(d, negative):
    c = load(d)
    s = c.get("F2_summary")
    if not s:
        rec("F2-race", False, "F2 race summary missing", "")
        return
    alt = c.get("F2_alt_in_place_of_signed", {})
    detail = (f"{s['iters']} loads while the signed .tzf and an equal-size VALID alternative (v1.6) were swapped every 1-3 ms "
              f"({s['swaps']} swaps, {s['swap_fail']} failed attempts): signed transcript {s['ok_signed_text']}, BBF_E_VERIFY {s['verify']}, "
              f"ALTERNATIVE transcript {s['ok_alternative_text']}, other text {s['ok_other']}, other rc {s['other']}")
    if negative:
        rec("F2-neg", "INFO",
            "negative control (previous executable): hash-then-reread window observable", detail)
        return
    rec("F2-race", s["ok_alternative_text"] == 0 and s["ok_other"] == 0 and s["other"] == 0 and s["swaps"] > 50
        and s["ok_signed_text"] + s["verify"] == s["iters"] and s["ok_signed_text"] > 0,
        "parser consumed only verified bytes: every load is the signed model or BBF_E_VERIFY, never the replacement", detail)
    rec("F2-inplace", alt.get("rc") == E_VERIFY and alt.get("reads", 1) == 0,
        "equal-size valid model in place of the signed file (stable): BBF_E_VERIFY before any pull",
        f"rc {alt.get('rc')}, reads {alt.get('reads')}, err {alt.get('err', '')[:160]}")


CUT_RE = re.compile(r"window cuts: ([0-9FP ]+)")


def cuts_of(case):
    m = CUT_RE.search(case.get("log", ""))
    return [(int(t[:-1]), t[-1] == "F") for t in m.group(1).split()] if m else []


def check_fc(d, vr, vt, bound_ms=300):
    c = load(d)
    info = c["FC_info"]
    n = info["frames"]
    dur = n * 1_000_000 // 16000
    prod, ref, w30 = out(d, "FC_product"), out(d, "FC_w600_reference"), out(d, "FC_w30")
    pc, rc30, rref = cuts_of(c["FC_product"]), cuts_of(c["FC_w30"]), cuts_of(c["FC_w600_reference"])
    forced = [f for f, k in pc if k]
    rec("FC-01", c["FC_product"]["rc"] == OK and len(forced) >= 1 and not rref,
        "product 120 s window path executes the forced-cut branch on the pause-free fixture",
        f"{n} frames ({dur / 1e6:.1f} s); product cuts {' '.join(f'{f}{chr(70) if k else chr(80)}' for f, k in pc)} -> {len(forced)} forced; "
        f"30 s windows {sum(k for _, k in rc30)} forced of {len(rc30)}; reference 600 s: {len(rref)} cuts")
    errs = {k: schema_errs(vr, vt, o) for k, o in (("product", prod), ("w30", w30), ("w600", ref)) if o}
    rec("FC-02", all(not e for e in errs.values()) and len(errs) == 3, "results schema-valid (EngineResult + Transcript)",
        "; ".join(f"{k}: {len(e)} errors" for k, e in errs.items()))
    for name, o, cl in (("product", prod, pc), ("w30", w30, rc30)):
        ws = words(o)
        mono = all(ws[i]["start_us"] <= ws[i + 1]["start_us"] for i in range(len(ws) - 1)) and all(w["end_us"] >= w["start_us"] for w in ws)
        inb = all(0 <= w["start_us"] and w["end_us"] <= dur + 1000 for w in ws)
        span, dup = 0, 0
        for f, _ in cl:
            cu = f * 1_000_000 // 16000
            span += sum(1 for w in ws if w["start_us"] < cu < w["end_us"])
            before = [w for w in ws if w["start_us"] < cu][-3:]
            after = [w for w in ws if w["start_us"] >= cu][:3]
            if before and after and before[-1]["text"] == after[0]["text"]:
                # a repetition straddling the cut that the single-window reference does not have at that place
                rws = words(ref)
                rb = [w for w in rws if w["start_us"] < cu][-1:]
                ra = [w for w in rws if w["start_us"] >= cu][:1]
                if not (rb and ra and rb[0]["text"] == ra[0]["text"]):
                    dup += 1
        rec(f"FC-03{name[0]}", mono and inb and span == 0 and dup == 0,
            f"{name}: ordered, inside the stream, no word spanning a cut, no token duplicated across a cut",
            f"{len(ws)} words, cuts {len(cl)}, monotonic {mono}, in bounds {inb}, spanning {span}, duplicated {dup}")
    pw = words(prod)
    for cid, dlt in (("FC_product_160_unknown_1h", 3_600_000_000), ("FC_product_near_limit", c["FC_product_near_limit"]["start_us"]),
                     ("FC_product_after_cancel", 0)):
        same_cuts = cuts_of(c[cid]) == pc
        rec(f"FC-04{cid[11:14]}", c[cid]["rc"] == OK and shifted(pw, words(out(d, cid)), dlt) and same_cuts,
            f"{cid}: same cuts, identical words, every time = product + {dlt} exactly", f"rc {c[cid]['rc']}, cuts identical {same_cuts}")
    # alignment against the single-window reference
    rws = words(ref)
    sm = difflib.SequenceMatcher(None, [w["text"] for w in rws], [w["text"] for w in pw], autojunk=False)
    pairs = [(rws[a.a + k], pw[a.b + k]) for a in sm.get_matching_blocks() for k in range(a.size)]
    cut_us = [f * 1_000_000 // 16000 for f, _ in pc]
    near = [abs(p["start_us"] - r["start_us"]) for r, p in pairs if any(abs(p["start_us"] - cu) <= 2_000_000 for cu in cut_us)]
    allm = sorted(abs(p["start_us"] - r["start_us"]) for r, p in pairs)
    rec("FC-05", near and max(near) <= bound_ms * 1000,
        f"matched tokens within +-2 s of a product cut: |start - reference| <= {bound_ms} ms (unchanged bound)",
        f"{len(near)} tokens near cuts, max {max(near) // 1000 if near else None} ms; all {len(allm)} matched: p50 "
        f"{allm[len(allm) // 2] // 1000 if allm else None} ms, p95 {allm[int(len(allm) * 0.95)] // 1000 if allm else None} ms; "
        f"token agreement {sm.ratio():.3f}")
    # omissions (information only)
    matched_ref = set()
    for a in sm.get_matching_blocks():
        matched_ref.update(range(a.a, a.a + a.size))
    def runs_near(t_us, win=1_000_000):
        idx = [i for i, w in enumerate(rws) if abs(w["start_us"] - t_us) <= win]
        miss, best, cur = 0, 0, 0
        for i in idx:
            if i not in matched_ref:
                cur += 1; miss += 1; best = max(best, cur)
            else:
                cur = 0
        return best, miss
    fc_r = [runs_near(f * 1_000_000 // 16000) for f, k in pc if k]
    pc_r = [runs_near(f * 1_000_000 // 16000) for f, k in pc if not k]
    away = [t for t in range(3_000_000, dur - 3_000_000, 7_000_000) if all(abs(t - cu) >= 3_000_000 for cu in cut_us)]
    aw_r = [runs_near(t) for t in away]
    rec("FC-06", "INFO", "omission runs (>= 2 consecutive reference tokens missing within +-1 s) - information, not an accuracy claim",
        f"forced cuts {sum(b >= 2 for b, _ in fc_r)}/{len(fc_r)} ({sum(m for _, m in fc_r)} tokens); pause cuts {sum(b >= 2 for b, _ in pc_r)}/{len(pc_r)}; "
        f"points away from cuts {sum(b >= 2 for b, _ in aw_r)}/{len(aw_r)} ({sum(m for _, m in aw_r)} tokens)")
    for cid in ("FC_cancel_after_forced", "FC_cancel_last_window"):
        x = c.get(cid)
        if not x:
            rec(cid, False, "case missing", "")
            continue
        rec(f"FC-07{cid[10:13]}", x["rc"] == CANCELLED and not x["out"] and x["reads_after_end"] == 0 and x["active_after"] == 0
            and 0 <= x["cancel_ms"] <= 250,
            f"{cid}: BBF_CANCELLED, no result, no pull after cancel, worker drained (active_work 0), latency <= 250 ms",
            f"rc {x['rc']}, result {x['out']}, cancel at frame {x.get('cancel_at_frame')}, latency {x['cancel_ms']:.1f} ms, drain {x['drain_ms']} ms, "
            f"reads {x['reads']} frames {x['frames']}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dir", required=True)
    ap.add_argument("--contracts", required=True)
    ap.add_argument("--what", choices=["f1", "f2", "fc"], required=True)
    ap.add_argument("--negative", action="store_true")
    ap.add_argument("--report", required=True)
    a = ap.parse_args()
    vr, vt = validators(a.contracts)
    {"f1": lambda: check_f1(a.dir, vr, vt), "f2": lambda: check_f2(a.dir, a.negative), "fc": lambda: check_fc(a.dir, vr, vt)}[a.what]()
    nf = sum(r["status"] == "FAIL" for r in results)
    json.dump({"what": a.what, "negative": a.negative, "results": results}, open(a.report, "w", encoding="utf-8"), indent=1, ensure_ascii=False)
    print(f"qa_h02_check {a.what}: {sum(r['status'] == 'PASS' for r in results)} PASS, {nf} FAIL, {sum(r['status'] == 'INFO' for r in results)} INFO")
    sys.exit(1 if nf else 0)


if __name__ == "__main__":
    main()
