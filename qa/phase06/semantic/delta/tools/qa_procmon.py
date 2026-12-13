#!/usr/bin/env python3
"""PH06-J-QA02 (QA-owned) F10: count how often each process opened and read the INT8 ONNX file, from a Process Monitor
CSV export.  qa_procmon.py PROCMON.csv ONNX_BASENAME ONNX_BYTES OUT.json NAME=PID [NAME=PID ...]
Per PID: data opens = CreateFile SUCCESS on the file whose Detail requests read data (Generic Read / Read Data);
attribute-only opens and QueryOpen are listed separately; bytes read = sum of ReadFile lengths; file mappings =
CreateFileMapping operations on the file.  The verdict is applied in DELTA_REVIEW.md (criterion D-F10)."""
import csv, json, re, sys

def main():
    path, base, size, outp = sys.argv[1], sys.argv[2].lower(), int(sys.argv[3]), sys.argv[4]
    pids = dict(a.split("=", 1)[::-1] for a in sys.argv[5:])  # pid -> name
    st = {n: {"pid": p, "data_opens": 0, "other_opens": 0, "read_bytes": 0, "read_ops": 0, "mappings": 0, "first_ops": []} for p, n in pids.items()}
    rows = 0
    with open(path, encoding="utf-8-sig", errors="replace", newline="") as f:
        for r in csv.DictReader(f):
            rows += 1
            p = r.get("PID", "")
            if p not in pids or not r.get("Path", "").lower().endswith(base): continue
            s = st[pids[p]]; op = r.get("Operation", ""); det = r.get("Detail", ""); res = r.get("Result", "")
            if len(s["first_ops"]) < 12: s["first_ops"].append([op, res, det[:120]])
            if op == "CreateFile" and res == "SUCCESS":
                if re.search(r"Generic Read|Read Data", det): s["data_opens"] += 1
                else: s["other_opens"] += 1
            elif op == "ReadFile" and res in ("SUCCESS", "END OF FILE"):
                m = re.search(r"Length: ([\d,]+)", det)
                if m and res == "SUCCESS": s["read_bytes"] += int(m.group(1).replace(",", "")); s["read_ops"] += 1
            elif op == "CreateFileMapping":
                s["mappings"] += 1
    for s in st.values(): s["read_multiple_of_file"] = round(s["read_bytes"] / size, 3) if size else None
    json.dump({"csv_rows": rows, "file": base, "bytes": size, "per_process": st}, open(outp, "w"), indent=1)
    print(json.dumps({n: {k: v for k, v in s.items() if k != "first_ops"} for n, s in st.items()}))

main()
