#!/usr/bin/env python3
"""PH06-J02 R3 (QA F15): verify the dependency closure of the ORT engineering runtime bundle on Windows.
For every DLL in the bundle, every imported DLL must be (a) another file in the bundle, (b) a Windows API set
(api-ms-win-*, ext-ms-win-*), or (c) a Windows System32 DLL that is NOT a Visual C++ runtime DLL (those must never be
assumed installed). Delay-load imports are checked the same way. Exit 1 on any unresolved import.
  runtime_closure.py BUNDLE_DIR OUT.json"""
import json, os, re, sys
import pefile

VC = re.compile(r"^(vcruntime\d+(_\d+)?|msvcp\d+(_\w+)?|concrt\d+|vccorlib\d+|ucrtbased|vcruntime\d+d|msvcp\d+d)\.dll$", re.I)
SYS32 = os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32")

def imports(p):
    pe = pefile.PE(p, fast_load=True)
    pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_IMPORT"], pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT"]])
    out = []
    for attr, kind in (("DIRECTORY_ENTRY_IMPORT", "import"), ("DIRECTORY_ENTRY_DELAY_IMPORT", "delay")):
        for e in getattr(pe, attr, []): out.append((e.dll.decode(), kind))
    return out

def main():
    d = sys.argv[1]; bundle = {n.lower() for n in os.listdir(d)}; rep = {"bundle": sorted(bundle), "dlls": {}, "unresolved": []}
    for n in sorted(os.listdir(d)):
        if not n.lower().endswith(".dll"): continue
        rows = []
        for dep, kind in imports(os.path.join(d, n)):
            l = dep.lower()
            if l in bundle: how = "bundle"
            elif l.startswith(("api-ms-win-", "ext-ms-win-")): how = "windows-api-set"
            elif VC.match(l): how = "UNRESOLVED (Visual C++ runtime is never assumed installed)"
            elif os.path.isfile(os.path.join(SYS32, dep)): how = "windows-system32"
            else: how = "UNRESOLVED"
            rows.append({"dll": dep, "kind": kind, "resolved_by": how})
            if how.startswith("UNRESOLVED"): rep["unresolved"].append(f"{n} -> {dep} ({kind})")
        rep["dlls"][n] = rows
    rep["result"] = "PASS" if not rep["unresolved"] else "FAIL"
    json.dump(rep, open(sys.argv[2], "w", encoding="utf-8"), indent=1)
    for n, rows in rep["dlls"].items():
        print(n + ": " + ", ".join(f"{r['dll']}[{r['resolved_by'].split()[0]}]" for r in rows))
    print(f"runtime closure: {rep['result']} unresolved={rep['unresolved']}")
    sys.exit(0 if rep["result"] == "PASS" else 1)

if __name__ == "__main__":
    main()
