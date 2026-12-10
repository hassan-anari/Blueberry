#!/usr/bin/env python3
"""Diagnostics only (CR-002 I01): re-run a test executable that crashed under CTest inside the Windows console
debugger (cdb, Debugging Tools for Windows on the runner image) and resolve the faulting stack with MinGW addr2line.
Never changes a verdict: it prints evidence and always exits 0. A MinGW -static executable has no PDB, so cdb's raw
return addresses are rebased to the image's preferred base and resolved from the executable's DWARF.
Usage: python tools/ci/win_crash_trace.py <exe> [<exe> ...]"""
import glob, os, re, shutil, subprocess, sys

CDB_CANDIDATES = [
    r"C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\cdb.exe",
    r"C:\Program Files\Windows Kits\10\Debuggers\x64\cdb.exe",
]


def find_cdb():
    for c in CDB_CANDIDATES:
        if os.path.exists(c):
            return c
    for c in glob.glob(r"C:\Program Files*\Windows Kits\*\Debuggers\x64\cdb.exe"):
        return c
    return shutil.which("cdb")


def image_base(exe):
    objdump = shutil.which("objdump")
    if not objdump:
        return None
    out = subprocess.run([objdump, "-p", exe], capture_output=True, text=True).stdout
    m = re.search(r"^ImageBase\s+([0-9a-fA-F]+)", out, re.M)
    return int(m.group(1), 16) if m else None


def trace(cdb, exe):
    name = os.path.splitext(os.path.basename(exe))[0]
    # plain re-runs first: is the crash deterministic outside CTest?
    for i in range(3):
        try:
            p = subprocess.run([exe], capture_output=True, text=True, timeout=300, cwd=os.path.dirname(exe) or ".")
            print("plain run %d: exit=%d (0x%08x) last stdout: %s" % (i + 1, p.returncode, p.returncode & 0xFFFFFFFF,
                  (p.stdout.strip().splitlines() or [""])[-1][:200]), flush=True)
        except Exception as ex:
            print("plain run %d failed: %s" % (i + 1, ex))
    ev = ".echo ===FAULT===;r;.echo ===MODULES===;lm;.echo ===STACK===;k 60;q"
    cmds = 'sxe -c "%s" av; sxe -c "%s" c0000374; sxe -c "%s" c00000fd; g; .echo ===EXITED===; q' % (ev, ev, ev)
    print("=== %s (cdb -hd: no debug heap, same heap as the CTest run) ===" % exe, flush=True)
    try:
        p = subprocess.run([cdb, "-hd", "-lines", "-c", cmds, exe], capture_output=True, text=True, timeout=300,
                           cwd=os.path.dirname(exe) or ".")
    except Exception as ex:   # diagnostics only
        print("cdb failed: %s" % ex)
        return
    out = "\n".join(l for l in p.stdout.splitlines() if "NatVis" not in l and not l.startswith("ModLoad"))
    print(out[-30000:])
    base = None
    for m in re.finditer(r"^([0-9a-f`]{8,17})\s+([0-9a-f`]{8,17})\s+(\S+)", out, re.M):
        if m.group(3).lower() == name.lower():
            base = int(m.group(1).replace("`", ""), 16)
    pref = image_base(exe)
    addrs = []
    st = out.split("===STACK===", 1)[1] if "===STACK===" in out else ""
    for m in re.finditer(r"^[0-9a-f`]+\s+([0-9a-f`]{8,17})\s+(\S+)", st, re.M):
        if m.group(2).lower().startswith(name.lower()):
            addrs.append(int(m.group(1).replace("`", ""), 16))
    rip = re.search(r"rip=([0-9a-f]{16})", out)
    if rip:
        addrs.insert(0, int(rip.group(1), 16))
    a2l = shutil.which("addr2line")
    if base is None or pref is None or not a2l or not addrs:
        print("addr2line resolution unavailable (base=%s preferred=%s addr2line=%s frames=%d)" % (base, pref, a2l, len(addrs)))
        return
    rebased = ["0x%x" % (a - base + pref) for a in addrs if base <= a < base + 0x10000000]
    if not rebased:
        print("no frame inside %s" % name)
        return
    r = subprocess.run([a2l, "-f", "-C", "-i", "-p", "-e", exe] + rebased, capture_output=True, text=True)
    print("--- resolved (%s, base 0x%x -> preferred 0x%x) ---" % (name, base, pref))
    print(r.stdout)


def main():
    cdb = find_cdb()
    if not cdb:
        print("crash trace NOT AVAILABLE: cdb.exe not found on this runner")
        return 0
    print("cdb=%s" % cdb)
    for exe in sys.argv[1:]:
        if os.path.exists(exe):
            trace(cdb, exe)
        else:
            print("missing executable %s" % exe)
    return 0


if __name__ == "__main__":
    sys.exit(main())
