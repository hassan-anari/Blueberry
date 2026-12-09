#!/usr/bin/env python3
"""PH06-J-QA02 (QA-owned) Q3: Rules-only regression of the reviewed J02 bbsem.exe against the reviewed J01 bbsem.exe.
  qa_rules_cmp.py gen CASES.jsonl DIR          write one schema-complete transcript per case (words = text split on
                                               U+0020; 300 ms slots; one segment); cases the J02 projection must refuse
                                               (U+0000, word text outside 1..200 code points) are skipped and listed
  qa_rules_cmp.py run EXE_J01 EXE_J02 DIR OUT.json
Runs `analyze --provider rules` with both executables on every transcript and compares, per word, everything a
recommendation carries (word_id, importance, confidence, emphasis, highlight, break_after, flags, every *_source,
uncertain, approved). PASS = identical for every word of every case and both exit 0. Provenance/binding fields that J02
deliberately extended (projection digest v2, activation, runtime identity) are reported, not compared."""
import json, os, subprocess, sys

HDR = {"schema": "blueberry.transcript.v1", "content_id": None,
       "source": {"asset_id": "7a8b9c0d-1e2f-4a7b-8c8d-9e0f1a2b3c4d", "asset_sha256": "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "audio_stream": 0, "range_us": None},
       "language": "fa", "direction": "rtl", "engine": {"id": "qa", "version": "1", "package_id": "qa", "package_version": "1", "word_timing": "native"},
       "low_confidence_threshold": 0.5, "created_at": "2026-12-10T00:00:00Z"}
KEYS = ["word_id", "importance", "confidence", "emphasis", "highlight", "break_after", "flags", "score_source", "emphasis_source", "highlight_source", "break_source", "uncertain", "approved"]

def gen(cases, d):
    os.makedirs(d, exist_ok=True); n = 0; skipped = []
    for i, l in enumerate(open(cases, encoding="utf-8")):
        if not l.strip(): continue
        c = json.loads(l); ws = [w for w in c["text"].split(" ") if w]
        if not ws or "\u0000" in c["text"] or any(len(w) > 200 for w in ws):
            skipped.append(c["id"]); continue
        t = dict(HDR); t["transcript_id"] = "%08x-0000-4000-8000-%012x" % (0x5a000000 + i, i)
        t["segments"] = [{"id": "s000001", "start_us": 0, "end_us": 300000 * len(ws), "text": "", "confidence": None}]
        t["words"] = [{"id": "w%06d" % (k + 1), "text": w, "start_us": 300000 * k, "end_us": 300000 * k + 250000, "confidence": None, "segment_id": "s000001"} for k, w in enumerate(ws)]
        json.dump(t, open(os.path.join(d, "%s.json" % c["id"]), "w", encoding="utf-8"), ensure_ascii=False); n += 1
    print(json.dumps({"transcripts": n, "skipped": skipped}))

def run(e1, e2, d, outp):
    diffs, fails, n, words, prov = [], [], 0, 0, None
    for f in sorted(os.listdir(d)):
        if not f.endswith(".json") or f.endswith(".out.json"): continue
        p = os.path.join(d, f); outs = []
        for k, e in enumerate((e1, e2)):
            o = os.path.join(os.environ.get("RUNNER_TEMP", "/tmp"), "rc_%d.json" % k)
            r = subprocess.run([e, "analyze", p, "--provider", "rules", "--out", o], capture_output=True, text=True, encoding="utf-8", errors="replace")
            if r.returncode != 0: fails.append([f, k, r.returncode, r.stderr[-200:]]); outs.append(None); continue
            outs.append(json.load(open(o, encoding="utf-8")))
        if None in outs: continue
        n += 1; a, b = outs
        if prov is None: prov = {"j01": a.get("provenance"), "j02": b.get("provenance"), "j01_binding": a.get("binding"), "j02_binding": b.get("binding")}
        wa, wb = a["words"], b["words"]
        if len(wa) != len(wb): diffs.append([f, "word count", len(wa), len(wb)]); continue
        for x, y in zip(wa, wb):
            words += 1
            for k in KEYS:
                if x.get(k) != y.get(k): diffs.append([f, x.get("word_id"), k, x.get(k), y.get(k)])
    res = {"cases_compared": n, "words_compared": words, "n_diffs": len(diffs), "diffs": diffs[:30], "n_exec_failures": len(fails), "exec_failures": fails[:10],
           "provenance_example": prov, "result": "PASS" if n and not diffs and not fails else "FAIL"}
    json.dump(res, open(outp, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    print(json.dumps({k: res[k] for k in ("cases_compared", "words_compared", "n_diffs", "n_exec_failures", "result")}))

if __name__ == "__main__":
    gen(sys.argv[2], sys.argv[3]) if sys.argv[1] == "gen" else run(sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5])
