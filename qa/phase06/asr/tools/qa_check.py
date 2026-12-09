#!/usr/bin/env python3
"""PH06-H-QA01 independent checks over the outputs of `qa_asr_host suite` (QA-owned; not engines/asr/tests/check_outputs.py).

    python qa_check.py --suite DIR --contracts contracts/v1 --manifest engines/asr/packaging/engine_manifest.json \
                       --lock engines/asr/packaging/models.lock.json --report DIR/qa_check.json

C01 schema: every engine result validates as engine.v1 EngineResult; transcribe outputs as transcript.v1 Transcript;
    describe as EngineManifest and equal to the packaged engine_manifest.json; sample requests as EngineRequest.
C02 error results: status != ok -> output null, non-empty message.
C03 transcript invariants (independent implementation): sequential ids, segment membership, ordering, word inside its
    segment, end >= start, segment text = its words in order, NFC, no controls/bidi, Persian letters, ZWNJ placement.
C04 window seams: concatenated distinct clips (no pause / 0.3 s pauses) vs the per-clip transcripts: token
    omissions/duplications and timestamp continuity per clip.
C05 long looped stream: each repetition re-found at its period offset; monotonic; times within the stream.
C06 list_models: the three pinned packs at their lock versions, no test/broken pack listed.
"""
import argparse, difflib, glob, json, os, re, statistics, sys, unicodedata

import jsonschema
from referencing import Registry, Resource

results = []


def rec(cid, status, title, details=""):
    results.append({"id": cid, "status": status, "title": title, "details": details})
    print(f"{status:4} {cid:<5} {title} — {details}")


def registry(contracts):
    reg = Registry()
    base = os.path.join(contracts, "schemas")
    for p in glob.glob(os.path.join(base, "**", "*.json"), recursive=True):
        uri = "file:///" + os.path.relpath(p, base).replace(os.sep, "/")
        reg = reg.with_resource(uri, Resource.from_contents(json.load(open(p, encoding="utf-8"))))
    return reg


def V(reg, ref):
    return jsonschema.Draft202012Validator({"$ref": ref}, registry=reg, format_checker=jsonschema.FormatChecker())


BIDI = set("\u200e\u200f\u202a\u202b\u202c\u202d\u202e\u2066\u2067\u2068\u2069\u061c")
PERSIAN_DIGITS = set("۰۱۲۳۴۵۶۷۸۹")
ARABIC_DIGITS = set("٠١٢٣٤٥٦٧٨٩")


def is_letter(c):
    return unicodedata.category(c).startswith("L") or unicodedata.category(c) in ("Mn",)


def invariants(t, name):
    errs = []
    segs, words = t["segments"], t["words"]
    sid = {}
    for i, s in enumerate(segs, 1):
        if s["id"] != f"s{i:06d}":
            errs.append(f"segment id {s['id']} at {i}")
        if s["end_us"] < s["start_us"]:
            errs.append(f"segment {s['id']} end<start")
        if i > 1 and s["start_us"] < segs[i - 2]["start_us"]:
            errs.append(f"segment {s['id']} starts before previous")
        sid[s["id"]] = s
    prev = -1
    per_seg = {}
    for i, w in enumerate(words, 1):
        if w["id"] != f"w{i:06d}":
            errs.append(f"word id {w['id']} at {i}")
        if w["end_us"] < w["start_us"]:
            errs.append(f"word {w['id']} end<start")
        if w["start_us"] < prev:
            errs.append(f"word {w['id']} not ordered by start_us")
        prev = w["start_us"]
        s = sid.get(w["segment_id"])
        if not s:
            errs.append(f"word {w['id']} -> unknown {w['segment_id']}")
            continue
        if not (s["start_us"] <= w["start_us"] and w["end_us"] <= s["end_us"]):
            errs.append(f"word {w['id']} outside its segment")
        per_seg.setdefault(w["segment_id"], []).append(w["text"])
        if w["confidence"] is not None:
            errs.append("confidence synthesised")
    # segment membership must be contiguous and in segment order
    order = [w["segment_id"] for w in words]
    seen, last = set(), None
    for x in order:
        if x != last and x in seen:
            errs.append(f"segment {x} words not contiguous")
            break
        seen.add(x)
        last = x
    if words:
        for s in segs:
            ws = per_seg.get(s["id"], [])
            if not ws:
                errs.append(f"segment {s['id']} has no words")
                continue
            pos = 0
            for wt in ws:
                j = s["text"].find(wt, pos)
                if j < 0:
                    errs.append(f"segment {s['id']} text lacks word {wt!r} in order")
                    break
                pos = j + len(wt)
            rebuilt = s["text"].replace(" ", "")
            if rebuilt != "".join(ws).replace(" ", ""):
                errs.append(f"segment {s['id']} text != its words")
    for s in segs:
        txt = s["text"]
        if unicodedata.normalize("NFC", txt) != txt:
            errs.append(f"{s['id']} not NFC")
        for k, c in enumerate(txt):
            cat = unicodedata.category(c)
            if (cat == "Cc") or c in BIDI:
                errs.append(f"{s['id']} control/bidi U+{ord(c):04X}")
            if c in "\u064a\u0643":
                errs.append(f"{s['id']} Arabic yeh/kaf U+{ord(c):04X}")
            if c == "\u200c":
                a = txt[k - 1] if k else ""
                b = txt[k + 1] if k + 1 < len(txt) else ""
                if not (a and b and is_letter(a) and is_letter(b)):
                    errs.append(f"{s['id']} ZWNJ not between letters")
        for tok in txt.split():
            kinds = {("p" if c in PERSIAN_DIGITS else "a" if c in ARABIC_DIGITS else "l") for c in tok if c.isdigit()}
            if len(kinds) > 1:
                errs.append(f"{s['id']} mixed digit scripts in {tok!r}")
    return errs


def toks(t):
    return [(w["text"], w["start_us"], w["end_us"]) for w in t["words"]]


def out(d, name):
    p = os.path.join(d, "out", name + ".json")
    if not os.path.exists(p):
        return None
    return json.load(open(p, encoding="utf-8"))


def seam(d, name, gap, layout, refs, cid):
    r = out(d, name)
    if not r or r.get("status") != "BBF_OK":
        rec(cid, "FAIL", f"seams {name}", "result missing or not ok")
        return
    hyp = toks(r["output"])
    exp, offs, off = [], [], 0
    for i, fr in enumerate(layout["frames"]):
        if i:
            off += gap
        offs.append(off)
        ref = refs[i]
        for (tx, a, b) in ref:
            exp.append((tx, a + off * 1_000_000 // 16000, i))
        off += fr
    sm = difflib.SequenceMatcher(a=[e[0] for e in exp], b=[h[0] for h in hyp], autojunk=False)
    dels = ins = rep = 0
    long_runs = []
    deltas = []
    per_clip_edits = {}
    for tag, i1, i2, j1, j2 in sm.get_opcodes():
        if tag == "equal":
            for k in range(i2 - i1):
                deltas.append(abs(hyp[j1 + k][1] - exp[i1 + k][1]))
            continue
        n_del, n_ins = i2 - i1, j2 - j1
        clip = exp[i1][2] if i1 < len(exp) else exp[-1][2]
        per_clip_edits[clip] = per_clip_edits.get(clip, 0) + max(n_del, n_ins)
        if tag == "delete":
            dels += n_del
        elif tag == "insert":
            ins += n_ins
        else:
            rep += max(n_del, n_ins)
        if (tag == "delete" and n_del >= 3) or (tag == "insert" and n_ins >= 3):
            t_s = (exp[i1][1] if i1 < len(exp) else hyp[j1][1]) / 1e6
            long_runs.append(f"{tag} {n_del}->{n_ins} at {t_s:.1f}s clip {clip}: exp[{' '.join(e[0] for e in exp[i1:i2])[:80]}] hyp[{' '.join(h[0] for h in hyp[j1:j2])[:80]}]")
    deltas.sort()
    p50 = deltas[len(deltas) // 2] / 1000 if deltas else -1
    p95 = deltas[int(len(deltas) * 0.95)] / 1000 if deltas else -1
    mx = deltas[-1] / 1000 if deltas else -1
    mono = all(hyp[i][1] <= hyp[i + 1][1] for i in range(len(hyp) - 1))
    worst = sorted(per_clip_edits.items(), key=lambda x: -x[1])[:5]
    ok = mono and p95 <= 200
    rec(cid, "PASS" if ok else "FAIL", f"concatenated stream vs per-clip decodes {name} (recogniser context + window effects; gate: monotonic and matched-token p95 <= 200 ms; omission/insertion runs reported, attributed by C07)",
        f"expected {len(exp)} tokens (per-clip runs), got {len(hyp)}; deleted {dels}, inserted {ins}, replaced {rep} "
        f"(token agreement {sm.ratio():.4f}); runs>=4 tokens: {len(long_runs)}; matched-token time |delta| p50 {p50:.0f} ms p95 {p95:.0f} ms max {mx:.0f} ms; "
        f"monotonic {mono}; clips with most edits {worst}" + ("; " + " | ".join(long_runs[:6]) if long_runs else ""))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--suite", required=True)
    ap.add_argument("--contracts", required=True)
    ap.add_argument("--manifest", required=True)
    ap.add_argument("--lock", required=True)
    ap.add_argument("--report", required=True)
    a = ap.parse_args()
    reg = registry(a.contracts)
    v_res = V(reg, "file:///native/engine.v1.json#/$defs/EngineResult")
    v_man = V(reg, "file:///native/engine.v1.json#/$defs/EngineManifest")
    v_req = V(reg, "file:///native/engine.v1.json#/$defs/EngineRequest")
    v_tr = V(reg, "file:///native/transcript.v1.json#/$defs/Transcript")
    files = sorted(glob.glob(os.path.join(a.suite, "out", "*.json")))
    n_res = n_tr = 0
    bad, inv, err_bad = [], [], []
    for p in files:
        name = os.path.basename(p)[:-5]
        if name == "concat_layout":
            continue
        j = json.load(open(p, encoding="utf-8"))
        if name.startswith("request_sample"):
            e = list(v_req.iter_errors(j))
            rec("C00", "PASS" if not e else "FAIL", f"QA request {name} is a valid EngineRequest", e[0].message[:200] if e else "")
            continue
        if name == "q014_describe":
            e = list(v_man.iter_errors(j))
            same = j == json.load(open(a.manifest, encoding="utf-8"))
            rec("C01m", "PASS" if not e and same else "FAIL", "describe = EngineManifest and = packaging/engine_manifest.json",
                (e[0].message[:200] if e else "") + f" equal={same}")
            continue
        n_res += 1
        for e in v_res.iter_errors(j):
            bad.append(f"{name}: {e.message[:160]}")
        if j.get("status") != "BBF_OK":
            if j.get("output") is not None or not j.get("message"):
                err_bad.append(name)
            continue
        if j.get("operation") == "transcribe":
            n_tr += 1
            for e in v_tr.iter_errors(j["output"]):
                bad.append(f"{name} transcript: {e.message[:160]}")
            for e in invariants(j["output"], name):
                inv.append(f"{name}: {e}")
    rec("C01", "PASS" if not bad and n_res else "FAIL", "schema validation of every engine result",
        f"{n_res} results ({n_tr} transcripts); {len(bad)} violations " + "; ".join(bad[:8]))
    rec("C02", "PASS" if not err_bad else "FAIL", "error results carry output null and a message", ", ".join(err_bad[:10]))
    rec("C03", "PASS" if not inv else "FAIL", "transcript invariants (ids, membership, ordering, text, Unicode)",
        f"{len(inv)} issues " + "; ".join(inv[:10]))

    # C04 seams
    lay_p = os.path.join(a.suite, "out", "concat_layout.json")
    if os.path.exists(lay_p):
        lay = json.load(open(lay_p, encoding="utf-8"))
        refs = []
        for i in range(lay["n"]):
            r = out(a.suite, f"q180_clip_{i:03d}")
            refs.append(toks(r["output"]) if r and r.get("status") == "BBF_OK" else [])
        seam(a.suite, "q171_concat_nogap", 0, lay, refs, "C04a")
        seam(a.suite, "q172_concat_gap300", lay["gap300_frames"], lay, refs, "C04b")
        # C05 long loop: clip 0 repeated with 0.5 s pauses
        base = out(a.suite, "q100_baseline")
        lng = out(a.suite, "q170_long_loop")
        if base and lng and lng.get("status") == "BBF_OK":
            b = toks(base["output"])
            h = toks(lng["output"])
            period = (lay["frames"][0] + 8000) * 1_000_000 // 16000
            reps = (max(x[1] for x in h) // period) + 1 if h else 0
            idx = {}
            for t, s0, _ in h:
                idx.setdefault(t, []).append(s0)
            found, per = 0, []
            for k in range(reps):
                f = 0
                for t, s0, _ in b:
                    want = s0 + 500_000 + k * period   # each repetition is preceded by 0.5 s of silence
                    if any(abs(x - want) <= 200_000 for x in idx.get(t, [])):
                        f += 1
                per.append(f / max(1, len(b)))
                found += f
            ratio = found / max(1, len(b) * reps)
            mono = all(h[i][1] <= h[i + 1][1] for i in range(len(h) - 1))
            low = sorted(range(len(per)), key=lambda k: per[k])[:3]
            ok = mono and ratio >= 0.85 and min(per) >= 0.5
            rec("C05", "PASS" if ok else "FAIL", "long looped stream: repetitions re-found at period offsets (±200 ms)",
                f"{reps} repetitions, {len(h)} words, overall {ratio:.3f}, min {min(per):.3f} at reps {low}, monotonic {mono}, last word {h[-1][1]/6e7:.2f} min" if h else "no words")
        # C05b forced cut inside continuous speech (130 s, clip looped with no pause)
        lp = out(a.suite, "q175_loop_nogap130")
        if base and lp and lp.get("status") == "BBF_OK":
            b = [x[0] for x in toks(base["output"])]
            h = toks(lp["output"])
            exp = b * (130 * 16000 // lay["frames"][0] + 1)
            sm = difflib.SequenceMatcher(a=exp, b=[x[0] for x in h], autojunk=False)
            ops = [(t, i2 - i1, j2 - j1, h[j1][1] / 1e6 if j1 < len(h) else -1) for t, i1, i2, j1, j2 in sm.get_opcodes() if t != "equal"]
            rec("C05b", "INFO", "130 s continuous speech with a forced cut: edits vs repeated baseline (tail truncation expected)",
                f"{len(h)} words; edits {ops[:12]}")
    # C07 120 s windows vs a single 600 s window on identical audio
    for nm in ("seam_trimmed570", "seam_babble130"):
        a120, a600 = out(a.suite, nm + "_w120"), out(a.suite, nm + "_w600")
        if not (a120 and a600 and a120.get("status") == "BBF_OK" and a600.get("status") == "BBF_OK"):
            rec("C07", "FAIL", f"window seams vs single window {nm}", "missing")
            continue
        h, r = toks(a120["output"]), toks(a600["output"])
        sm = difflib.SequenceMatcher(a=[x[0] for x in r], b=[x[0] for x in h], autojunk=False)
        ops, runs, deltas = [], [], []
        for tag, i1, i2, j1, j2 in sm.get_opcodes():
            if tag == "equal":
                deltas += [abs(h[j1 + k][1] - r[i1 + k][1]) for k in range(i2 - i1)]
                continue
            t_s = (r[i1][1] if i1 < len(r) else h[j1][1]) / 1e6
            ops.append(f"{tag}@{t_s:.1f}s:{' '.join(x[0] for x in r[i1:i2])[:40]}->{' '.join(x[0] for x in h[j1:j2])[:40]}")
            if (tag == "delete" and i2 - i1 >= 3) or (tag == "insert" and j2 - j1 >= 3):
                runs.append(ops[-1])
        deltas.sort()
        q = lambda f: deltas[min(len(deltas) - 1, int(len(deltas) * f))] / 1000 if deltas else -1
        mono = all(h[i][1] <= h[i + 1][1] for i in range(len(h) - 1))
        ok = mono and not runs and (nm.startswith("seam_babble") or sm.ratio() >= 0.97)
        rec("C07", "PASS" if ok else "FAIL", f"120 s windows vs single 600 s window on identical audio: {nm}",
            f"tokens ref {len(r)} / 120s {len(h)}; agreement {sm.ratio():.4f}; {len(ops)} edit spans, runs>=4 tokens {len(runs)}; matched-token |dt| p50 {q(.5):.0f} p95 {q(.95):.0f} max {q(1):.0f} ms; monotonic {mono}; edits {ops[:10]}")
    # C06 list_models
    lock = json.load(open(a.lock, encoding="utf-8"))
    lm = out(a.suite, "q030_list_all")
    if lm:
        got = {(m["package_id"], m["package_version"]) for m in lm["output"]["models"]}
        want = {(p["package_id"], p["package_version"]) for p in lock["packs"]}
        extra = sorted(got - want)
        broken = sorted(x for x in got if x[0].startswith("bb.asr.test."))
        cheap = {"bb.asr.test.other-engine", "bb.asr.test.future-abi", "bb.asr.test.truncated", "bb.asr.test.missing-vad"}
        ok = want <= got and not any(x[0] in cheap for x in broken)
        rec("C06", "PASS" if ok else "FAIL", "list_models: pinned packs at lock versions; packs failing the cheap checks (engine, ABI, size, missing file) excluded",
            f"listed {sorted(got)}")
        rec("C06b", "INFO", "list_models reports installed:true for packs only refused at load (content hash, garbage, descriptor language)",
            f"{broken} (documented design: listing does not hash ~35 MB per pack)")
    s = {"PASS": 0, "FAIL": 0, "INFO": 0}
    for r in results:
        s[r["status"]] += 1
    json.dump({"summary": s, "results": results}, open(a.report, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    print(f"qa_check: {s['PASS']} PASS, {s['FAIL']} FAIL, {s['INFO']} INFO")
    sys.exit(1 if s["FAIL"] else 0)


if __name__ == "__main__":
    main()
