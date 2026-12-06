#!/usr/bin/env python3
"""Gate helper: fail unless a test JSONL file exists, ends with a summary for <kind> with fail=0 and pass>=<min_pass>,
contains no FAIL rows, and contains a PASS row for every required test-id prefix.
Usage: check_summary.py <file.jsonl> <selftest|e2e> <min_pass> [required test prefixes...]"""
import json, sys
path, kind, min_pass, req = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4:]
try:
    rows = [json.loads(l) for l in open(path, encoding="utf-8") if l.strip()]
except FileNotFoundError:
    sys.exit(f"GATE: {path} missing")
except ValueError as e:
    sys.exit(f"GATE: {path} is not valid JSONL ({e})")
summ = [r for r in rows if r.get("summary") == kind]
if not summ: sys.exit(f"GATE: {path} has no {kind} summary (process ended early?)")
s = summ[-1]
tests = [r for r in rows if "test" in r]
fails = [r["test"] for r in tests if r.get("result") == "FAIL"]
passed = {r["test"].split(" ")[0] for r in tests if r.get("result") == "PASS"}
missing = [p for p in req if p not in passed]
print(f"{path}: pass={s['pass']} fail={s['fail']} not_run={s['not_run']} rows={len(tests)} fails={fails} missing={missing}")
if s["fail"] or fails: sys.exit("GATE: failures present")
if s["pass"] < min_pass: sys.exit(f"GATE: only {s['pass']} passed, expected >= {min_pass} (empty or truncated test set)")
if missing: sys.exit(f"GATE: required tests without PASS: {missing}")
print("GATE: ok")
