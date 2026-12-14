#!/usr/bin/env python3
"""Convert `bbasr_harness bench` output (one engine_result per line, produced through the real asr@1 module and a
host PCM pull source) into the run format score.py (PR #7 tooling, reused unmodified) reads.

    python bench_to_runs.py --bench BENCH.jsonl --set SET --package PKG --threads 4 --beam 4 --out RUNS_DIR

Writes RUNS_DIR/<set>__<package>__t<threads>b<beam>.jsonl: one {"id", "result": {"text"}, "ms", "audio_s"} per file
plus a summary line. RTF follows the PR #7 definition (summed inference time / audio time, model already loaded): the
first file of the process includes the cold model load and is excluded from rtf and reported as
process_first_result_s / first_file_infer_s instead.
"""
import argparse, json, os


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bench", required=True)
    ap.add_argument("--set", required=True)
    ap.add_argument("--package", required=True)
    ap.add_argument("--threads", type=int, default=4)
    ap.add_argument("--beam", type=int, default=4)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    loaded, rows = None, []
    for line in open(a.bench, encoding="utf-8"):
        d = json.loads(line)
        if d.get("event") == "loaded":
            loaded = d
        else:
            rows.append(d)
    out = os.path.join(a.out, f"{a.set}__{a.package}__t{a.threads}b{a.beam}.jsonl")
    audio = infer = 0.0
    failed = 0
    peak_ws = peak_pv = 0.0
    first = None
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        for d in rows:
            r = d.get("result") or {}
            ok = d.get("rc") == 0 and r.get("status") == "BBF_OK"
            text = " ".join(s["text"] for s in (r.get("output") or {}).get("segments", [])) if ok else ""
            rec = {"id": d["id"], "ms": d.get("ms"), "audio_s": d.get("audio_s"), "result": {"text": text}}
            if not ok:
                rec["error"] = {"rc": d.get("rc"), "status": r.get("status"), "message": r.get("message")}
                failed += 1
            f.write(json.dumps(rec, ensure_ascii=False) + "\n")
            peak_ws = max(peak_ws, d.get("peak_ws_mb") or 0)
            peak_pv = max(peak_pv, d.get("peak_private_mb") or 0)
            if d.get("first"):
                first = d
            elif ok:
                audio += d["audio_s"]
                infer += d["ms"] / 1000.0
        summ = {"summary": True, "package_id": a.package, "engine": "tinyasr (bb.asr asr@1 module)", "threads": a.threads,
                "beam": a.beam, "audio_s": round(audio, 3), "infer_s": round(infer, 3),
                "rtf": round(infer / audio, 5) if audio else None,
                "process_first_result_s": round(((loaded or {}).get("module_load_ms", 0) + (first or {}).get("ms", 0)) / 1000.0, 3) if first else None,
                "first_file_infer_s": round(first["ms"] / 1000.0, 3) if first else None,
                "first_file_audio_s": first.get("audio_s") if first else None,
                "module_load_s": round((loaded or {}).get("module_load_ms", 0) / 1000.0, 4),
                "peak_working_set": int(peak_ws * 1e6) if peak_ws else None,
                "peak_private": int(peak_pv * 1e6) if peak_pv else None,
                "ws_after_load": int((loaded or {}).get("ws_mb", 0) * 1e6) or None,
                "private_after_load": int((loaded or {}).get("private_mb", 0) * 1e6) or None,
                "failed": failed, "files": len(rows)}
        f.write(json.dumps(summ) + "\n")
    print(f"{out}: {len(rows)} files, {failed} failed, rtf {summ['rtf']}")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
