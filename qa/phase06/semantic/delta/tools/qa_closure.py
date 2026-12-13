#!/usr/bin/env python3
"""PH06-J-QA02 (QA-owned) F15: independent dependency-closure check of the reviewed ORT runtime bundle (Windows; needs
dumpbin on PATH).  qa_closure.py BUNDLE_DIR OUT.json
For every DLL in the bundle, every import and delay-load import (dumpbin /dependents) is classified: bundle (a file of
the bundle), apiset (api-ms-win-* / ext-ms-*), system (present in System32 and NOT a Visual C++ runtime DLL), or
UNRESOLVED. PASS = 0 unresolved normal imports. Delay-load imports are reported (they resolve only when used)."""
import json, os, re, subprocess, sys

VC = re.compile(r"^(vcruntime|msvcp|concrt|vccorlib|vcomp|mfc|vcamp|atl)\d", re.I)

def deps(dll):
    out = subprocess.run(["dumpbin", "/nologo", "/dependents", dll], capture_output=True, text=True).stdout
    normal, delay, cur = [], [], None
    for line in out.splitlines():
        if "has the following dependencies" in line: cur = normal; continue
        if "has the following delay load dependencies" in line: cur = delay; continue
        m = re.match(r"^\s+(\S+\.dll)\s*$", line, re.I)
        if m and cur is not None: cur.append(m.group(1).lower())
        elif line.strip().startswith("Summary"): cur = None
    return normal, delay

def main():
    b, outp = sys.argv[1], sys.argv[2]
    files = {f.lower() for f in os.listdir(b)}
    sys32 = os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32")
    res, unresolved, delay_unres = {}, 0, 0
    for f in sorted(files):
        if not f.endswith(".dll"): continue
        n, d = deps(os.path.join(b, f)); rows = []
        for kind, lst in (("import", n), ("delay", d)):
            for x in lst:
                if x in files: c = "bundle"
                elif x.startswith(("api-ms-win-", "ext-ms-")): c = "apiset"
                elif os.path.exists(os.path.join(sys32, x)) and not VC.match(x): c = "system"
                else: c = "UNRESOLVED"
                if c == "UNRESOLVED": (unresolved := unresolved + 1) if kind == "import" else None
                if c == "UNRESOLVED" and kind == "delay": delay_unres += 1
                rows.append([kind, x, c])
        res[f] = rows
    out = {"bundle": b, "dlls": res, "unresolved_imports": unresolved, "unresolved_delay_loads": delay_unres,
           "vc_runtime_in_bundle": sorted(x for x in files if VC.match(x)), "result": "PASS" if unresolved == 0 else "FAIL"}
    json.dump(out, open(outp, "w"), indent=1)
    print(json.dumps({k: out[k] for k in ("unresolved_imports", "unresolved_delay_loads", "vc_runtime_in_bundle", "result")}))

main()
