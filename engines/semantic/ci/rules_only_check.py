"""PH06-J-MODEL02 (#51 x #82 consolidation): the Rules-only objects (bbsem_rules_only archive) must not reference any
dynamic-loading or process-memory API. Usage: rules_only_check.py NM_U.txt OUT.json  (NM_U.txt = `nm -u` of the archive;
exit 1 on any finding)."""
import json, re, sys
src, out = sys.argv[1:3]
txt = open(src, encoding="utf-8", errors="replace").read()
und = sorted({l.split()[-1].lstrip("_") for l in txt.splitlines() if l.strip() and not l.endswith(":")})
pat = re.compile(r"^(__imp_)?_*(dlopen|dlsym|dlclose|dlerror|LoadLibrary\w*|GetProcAddress|FreeLibrary|GetModuleHandle\w*|"
                 r"GetModuleFileName\w*|SetDefaultDllDirectories|AddDllDirectory|GetProcessMemoryInfo|K32GetProcessMemoryInfo|"
                 r"bbf_\w+|OrtGetApiBase)(@\d+)?$")
bad = [u for u in und if pat.match(u)]
r = {"nm_u": src, "undefined_symbols": und, "forbidden": bad, "verdict": "PASS" if not bad else "FAIL"}
json.dump(r, open(out, "w"), indent=1); print(json.dumps({k: r[k] for k in ("forbidden", "verdict")}))
sys.exit(1 if bad else 0)
