#!/usr/bin/env python3
"""Per-utterance text identity between asr@1 module runs and the frozen PR #7 runs (same packs, t4b4).

    git show 03a02128c19406b810ed12cb3151c128bfa93f53:docs/phase01r/agent-a/results/runs/<set>__<pr7 id>__t4b4.jsonl.gz > PR7_DIR/...
    python compare_pr7_text.py --pr7 PR7_DIR --runs RUNS_DIR      (RUNS_DIR = unzipped bench_runs.zip of a CI run)

Prints, per (set, model), how many utterances have exactly the same recognised text (whitespace-normalised)."""
import argparse, glob, gzip, json, os

HERE = os.path.dirname(os.path.abspath(__file__))
LOCK = json.load(open(os.path.join(HERE, "..", "packaging", "models.lock.json"), encoding="utf-8"))
BY_PR7 = {p["pr7_catalog_id"]: p["package_id"] for p in LOCK["packs"]}


def texts(path, opener):
    out = {}
    for line in opener(path):
        d = json.loads(line)
        if "id" in d and not d.get("summary"):
            out[d["id"]] = " ".join((d.get("result") or {}).get("text", "").split())
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pr7", required=True)
    ap.add_argument("--runs", required=True)
    a = ap.parse_args()
    for p in sorted(glob.glob(os.path.join(a.pr7, "*__t4b4.jsonl.gz"))):
        s, pr7id, _ = os.path.basename(p)[: -len(".jsonl.gz")].split("__")
        ours = os.path.join(a.runs, f"{s}__{BY_PR7[pr7id]}__t4b4.jsonl")
        if not os.path.exists(ours):
            continue
        ref = texts(p, lambda q: gzip.open(q, "rt", encoding="utf-8"))
        hyp = texts(ours, lambda q: open(q, encoding="utf-8"))
        same = sum(1 for k, v in hyp.items() if ref.get(k) == v)
        print(f"{s:12} {BY_PR7[pr7id]:32} {same}/{len(hyp)} identical (PR #7 {len(ref)})")


if __name__ == "__main__":
    main()
