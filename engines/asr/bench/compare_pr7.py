#!/usr/bin/env python3
"""Compare scored asr@1 module runs with the frozen PR #7 feasibility evidence at the same configuration
(same tinyasr revision, same pinned model files, 4 threads, beam 4, same pinned fixture sources and scorer).

    python compare_pr7.py --results results.json --out comparison.json --md comparison.md [--wer-tol 0.01]

Gate: every compared (set, model) row scored with 0 failed files, the same file count, and
|WER - WER_PR7| <= wer-tol (absolute). RTF / memory are reported as ratios only (different CI VM; not a gate)."""
import argparse, json, os

HERE = os.path.dirname(os.path.abspath(__file__))
LOCK = json.load(open(os.path.join(HERE, "..", "packaging", "models.lock.json"), encoding="utf-8"))
REF = json.load(open(os.path.join(HERE, "pr7_reference.json"), encoding="utf-8"))
MAP = {p["package_id"]: p["pr7_catalog_id"] for p in LOCK["packs"]}
ROLE = {p["package_id"]: p["role"] for p in LOCK["packs"]}


def f(x, n=4):
    return "-" if x is None else f"{x:.{n}f}"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--results", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--md", required=True)
    ap.add_argument("--wer-tol", type=float, default=0.01)
    ap.add_argument("--raw", default=None, help="JSONL of same-runner direct tinyasr runs: {set, package, rtf, ...}")
    a = ap.parse_args()
    raw = {}
    if a.raw and os.path.exists(a.raw):
        for line in open(a.raw, encoding="utf-8-sig"):
            if line.strip():
                d = json.loads(line)
                raw[(d["set"], d["package"])] = d
    ours = json.load(open(a.results, encoding="utf-8"))["results"]
    ref = {(r["set"], r["package"]): r for r in REF["results"]}
    rows, ok = [], True
    for r in ours:
        p7 = ref.get((r["set"], MAP.get(r["package"])))
        row = {"set": r["set"], "package": r["package"], "role": ROLE.get(r["package"]), "variant": r["variant"],
               "files": r["files"], "errors": r.get("errors"), "failed": r.get("failed"),
               "wer": r.get("wer"), "cer": r.get("cer"), "wer_raw": r.get("wer_raw"), "num_recall": r.get("num_recall"),
               "latin_recall": r.get("latin_recall"), "rtf": r.get("rtf"), "first_result_s": r.get("process_first_result_s"),
               "peak_ws_mb": (r.get("peak_working_set") or 0) / 1e6 or None,
               "peak_private_mb": (r.get("peak_private") or 0) / 1e6 or None}
        rw = raw.get((r["set"], r["package"]))
        if rw:
            row.update({"raw_tinyasr_rtf_same_runner": rw["rtf"],
                        "module_overhead_ratio": r["rtf"] / rw["rtf"] if r.get("rtf") and rw.get("rtf") else None})
        if p7:
            row.update({"pr7_files": p7["files"], "pr7_wer": p7["wer"], "pr7_cer": p7["cer"], "pr7_rtf": p7["rtf"],
                        "pr7_peak_ws_mb": (p7.get("peak_working_set") or 0) / 1e6 or None,
                        "d_wer": r["wer"] - p7["wer"] if r.get("wer") is not None else None,
                        "d_cer": r["cer"] - p7["cer"] if r.get("cer") is not None else None,
                        "rtf_ratio": r["rtf"] / p7["rtf"] if r.get("rtf") and p7.get("rtf") else None})
            good = (r.get("failed") or 0) == 0 and r["files"] == p7["files"] and row["d_wer"] is not None \
                and abs(row["d_wer"]) <= a.wer_tol
            row["gate"] = "PASS" if good else "FAIL"
            ok &= good
        else:
            row["gate"] = "n/a (no PR #7 row)"
        rows.append(row)
    verdict = "PASS" if ok and rows else "FAIL"
    json.dump({"pr7_source": REF["source"], "wer_tolerance_abs": a.wer_tol, "gate": verdict, "rows": rows},
              open(a.out, "w", encoding="utf-8"), indent=1, ensure_ascii=False)
    with open(a.md, "w", encoding="utf-8") as m:
        m.write("| set | model | files | WER | PR #7 WER | dWER | CER | PR #7 CER | RTF | PR #7 RTF | first result s | "
                "peak WS MB | PR #7 peak WS MB | gate |\n")
        m.write("|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|\n")
        for r in rows:
            m.write(f"| {r['set']} | {r['package']} ({r['role']}) | {r['files']} | {f(r['wer'])} | {f(r.get('pr7_wer'))} | "
                    f"{f(r.get('d_wer'))} | {f(r['cer'])} | {f(r.get('pr7_cer'))} | {f(r['rtf'])} | {f(r.get('pr7_rtf'))} | "
                    f"{f(r['first_result_s'], 2)} | {f(r['peak_ws_mb'], 0)} | {f(r.get('pr7_peak_ws_mb'), 0)} | {r['gate']} |\n")
        if raw:
            m.write("\nSame-runner baseline (direct tinyasr call as the PR #7 plugin, same WAVs, 4 threads beam 4):\n\n")
            m.write("| set | model | module RTF | direct tinyasr RTF | module / direct |\n|---|---|---:|---:|---:|\n")
            for r in rows:
                if r.get("raw_tinyasr_rtf_same_runner"):
                    m.write(f"| {r['set']} | {r['package']} | {f(r['rtf'])} | {f(r['raw_tinyasr_rtf_same_runner'])} | "
                            f"{f(r.get('module_overhead_ratio'), 3)} |\n")
    print(open(a.md, encoding="utf-8").read())
    print("comparison gate:", verdict)
    return 0 if verdict == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
