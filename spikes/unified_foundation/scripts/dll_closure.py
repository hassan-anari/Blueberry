#!/usr/bin/env python3
"""DLL import closure for the staged Windows runtime (QA only). Every import of every .exe/.dll under the given
directories must be either a Windows system DLL (System32 / API sets) or a DLL staged in one of the given
directories. Uses objdump -p (binutils). Prints an inventory and exits 1 on an unresolved import or on a
MinGW/MSYS2 runtime DLL (libgcc*, libwinpthread*, libstdc++*, msys-*)."""
import os, re, subprocess, sys

dirs = [d for d in sys.argv[1:] if os.path.isdir(d)]
staged, bins = set(), []
for d in dirs:
    for root, _, files in os.walk(d):
        for f in files:
            if f.lower().endswith((".dll", ".exe")):
                staged.add(f.lower()); bins.append(os.path.join(root, f))
sysdir = os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32")
bad_rt = re.compile(r"^(libgcc|libwinpthread|libstdc\+\+|msys-|libssp|libgomp)", re.I)
fail = 0
for b in sorted(bins):
    out = subprocess.run(["objdump", "-p", b], capture_output=True, text=True).stdout
    imps = re.findall(r"DLL Name:\s*(\S+)", out)
    res = []
    for i in imps:
        il = i.lower()
        if bad_rt.match(il): res.append(i + "[TOOLCHAIN-RUNTIME]"); fail = 1
        elif il in staged: res.append(i + "[staged]")
        elif il.startswith(("api-ms-win-", "ext-ms-win-")) or os.path.exists(os.path.join(sysdir, i)): res.append(i)
        else: res.append(i + "[UNRESOLVED]"); fail = 1
    print(f"{os.path.relpath(b)} ({os.path.getsize(b)} bytes): " + ", ".join(res))
print("RESULT", "FAIL" if fail else "OK")
sys.exit(fail)
