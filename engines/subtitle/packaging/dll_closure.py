#!/usr/bin/env python3
# Copied unchanged (below this header) from PR #8 @ 62cd866b spikes/subtitle_intelligence/ci/dll_closure.py, itself an
# unchanged copy of PR #4 @ 0aa0039e spikes/native_media/scripts/dll_closure.py. Used by phase06-subtitle.yml (I-SUBTITLE).
# Copied unchanged from PR #4 @ 0aa0039e59cdadd04ce89f8f8b50afe2a0cb2f7a (spikes/native_media/scripts/dll_closure.py).
"""DLL closure check for the staged components (Phase 01R-C).

    dll_closure.py RUNTIME_DIR [OVERLAY_DIR ...]

Every PE import of every .exe/.dll must resolve to (a) a file in the runtime folder or the same
overlay, or (b) a Windows system DLL present in %SystemRoot%\\System32 that is NOT a redistributable
runtime (MinGW libgcc/libstdc++/libwinpthread, MSVC vcruntime/msvcp, zlib, ...). Exit 1 otherwise.
Also prints, per executable, the package DLLs loaded at start-up (transitive import closure).
"""
import os, re, subprocess, sys

DENY = re.compile(r"^(lib.*|vcruntime.*|msvcp.*|concrt.*|zlib.*|.*\.so.*)$", re.I)
SYS = os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32")
OBJDUMP = os.environ.get("OBJDUMP", "objdump")


def imports(path):
    out = subprocess.run([OBJDUMP, "-p", path], capture_output=True, text=True).stdout
    return [m.group(1) for m in re.finditer(r"DLL Name:\s*(\S+)", out)]


def main():
    dirs = sys.argv[1:]
    runtime = dirs[0]
    bad = 0
    for d in dirs:
        local = {f.lower(): os.path.join(d, f) for f in os.listdir(d)}
        rt = {f.lower(): os.path.join(runtime, f) for f in os.listdir(runtime)}
        pes = sorted(f for f in os.listdir(d) if f.lower().endswith((".exe", ".dll")))
        print(f"== {d}")
        for f in pes:
            sys_dlls, pkg_dlls = [], []
            for imp in imports(os.path.join(d, f)):
                k = imp.lower()
                if k in local or k in rt:
                    pkg_dlls.append(imp)
                elif not DENY.match(k) and (k.startswith("api-ms-win-") or os.path.exists(os.path.join(SYS, imp))):
                    sys_dlls.append(imp)
                else:
                    print(f"  MISSING/NOT-ALLOWED {f} -> {imp}")
                    bad += 1
            print(f"  {f}: package={sorted(pkg_dlls)} system={sorted(set(x for x in sys_dlls if not x.lower().startswith('api-ms-win-')))} ucrt_apisets={sum(1 for x in sys_dlls if x.lower().startswith('api-ms-win-'))}")
        # start-up closure of each exe inside the package
        for f in pes:
            if not f.lower().endswith(".exe"):
                continue
            seen, stack = [], [os.path.join(d, f)]
            while stack:
                p = stack.pop()
                for imp in imports(p):
                    q = local.get(imp.lower()) or rt.get(imp.lower())
                    if q and q not in seen:
                        seen.append(q); stack.append(q)
            total = sum(os.path.getsize(x) for x in seen)
            print(f"  start-up package DLLs of {f}: {[os.path.basename(x) for x in seen]} ({total:,} bytes)")
    print("RESULT", "PASS" if bad == 0 else f"FAIL ({bad} unresolved or redistributable-runtime imports)")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
