#!/usr/bin/env python3
"""File-by-file package inventory (Phase 01R-C PACKAGE_SIZE_AUDIT).

    package_inventory.py --label NAME --zip PKG.zip [--zip PKG2.zip ...] --out OUT.json [--md OUT.md]
                         [--objdump x86_64-w64-mingw32-objdump]

For every file: extracted size, compressed size inside the zip, SHA-256, category, and for PE files
the DLL imports (direct dependencies) resolved inside the package, which gives the transitive closure
from each executable. Categories (see the audit for the rules):
  Required   loaded or read by the user runtime (bb_lab.exe and what it imports / opens)
  Optional   optional component (ASR runtime / models tooling)
  Test-only  QA / benchmark / fixture tooling
  Notice     licence / attribution / readme text (required to ship, tiny)
  Redundant  byte-identical copy of another shipped file
  Unused     shipped but neither imported nor opened by any shipped program
"""
import argparse, hashlib, json, os, re, subprocess, sys, zipfile, collections

APP_EXES = {"bb_lab.exe"}
OPTIONAL = {"bbasr.exe", "MODELS.md", "download_models.ps1"}
TEST_ONLY = {"bbmedia.exe", "ui_text_probe.exe", "ffmpeg.exe", "ffprobe.exe", "run_selftest.cmd", "README-QA.txt"}
TOOLS_RUNTIME = {"run_benchmark.cmd", "hw_diagnostics.cmd"}


def pe_imports(objdump, data, tmpdir, name):
    if not objdump:
        return None
    p = os.path.join(tmpdir, re.sub(r"[^A-Za-z0-9_.-]", "_", name))
    with open(p, "wb") as f:
        f.write(data)
    try:
        out = subprocess.run([objdump, "-p", p], capture_output=True, text=True, timeout=120).stdout
    except Exception:
        return None
    finally:
        os.remove(p)
    return sorted({m.group(1) for m in re.finditer(r"DLL Name:\s*(\S+)", out)}, key=str.lower)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--label", required=True)
    ap.add_argument("--zip", action="append", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--md")
    ap.add_argument("--objdump", default=os.environ.get("OBJDUMP", "objdump"))
    a = ap.parse_args()
    tmpdir = os.path.join(os.path.dirname(os.path.abspath(a.out)), "_inv_tmp")
    os.makedirs(tmpdir, exist_ok=True)
    files = []
    zips = []
    for zp in a.zip:
        z = zipfile.ZipFile(zp)
        zips.append({"zip": os.path.basename(zp), "bytes": os.path.getsize(zp)})
        for info in z.infolist():
            if info.is_dir():
                continue
            data = z.read(info)
            rel = info.filename.split("/", 1)[1] if "/" in info.filename else info.filename
            base = os.path.basename(rel)
            e = {"path": rel, "zip": os.path.basename(zp), "bytes": info.file_size, "compressed": info.compress_size,
                 "sha256": hashlib.sha256(data).hexdigest()}
            if base.lower().endswith((".exe", ".dll")):
                e["imports"] = pe_imports(a.objdump, data, tmpdir, base)
            files.append(e)
    by_name = {os.path.basename(f["path"]).lower(): f for f in files if f["path"].lower().endswith(".dll")}
    # transitive closure of package DLLs reachable from each executable
    def closure(start):
        seen, stack = set(), [start]
        while stack:
            f = stack.pop()
            for d in f.get("imports") or []:
                t = by_name.get(d.lower())
                if t and t["path"] not in seen:
                    seen.add(t["path"])
                    stack.append(t)
        return seen
    reach = {}
    for f in files:
        if f["path"].lower().endswith(".exe"):
            for p in closure(f):
                reach.setdefault(p, set()).add(os.path.basename(f["path"]))
    first_by_hash = {}
    for f in sorted(files, key=lambda x: (x["path"].count("/"), x["path"])):
        first_by_hash.setdefault(f["sha256"], f["path"])
    for f in files:
        base = os.path.basename(f["path"])
        users = sorted(reach.get(f["path"], []))
        f["imported_by"] = users
        if base in APP_EXES:
            cat = "Required"
        elif base in OPTIONAL or f["path"].startswith("models/"):
            cat = "Optional"
        elif base in TEST_ONLY:
            cat = "Test-only"
        elif base in TOOLS_RUNTIME:
            cat = "Required"
        elif base.lower().endswith(".dll"):
            if any(u in APP_EXES for u in users):
                cat = "Required"
            elif users and all(u in TEST_ONLY for u in users):
                cat = "Test-only"
            elif users and all(u in OPTIONAL or u in TEST_ONLY for u in users):
                cat = "Optional"
            else:
                cat = "Unused"
        elif f["path"].startswith(("licenses/",)) or base.lower().startswith(("readme", "sha256sums")):
            cat = "Notice"
        elif f["path"].startswith(("fonts/", "subtitle_fonts/")):
            cat = "Required"
        elif f["path"].startswith("fixtures/"):
            cat = "Test-only"
        else:
            cat = "Unclassified"
        if first_by_hash[f["sha256"]] != f["path"] and cat in ("Required", "Unclassified"):
            cat = "Redundant"
            f["duplicate_of"] = first_by_hash[f["sha256"]]
        f["category"] = cat
    tot = collections.OrderedDict()
    for f in files:
        t = tot.setdefault(f["category"], {"files": 0, "bytes": 0, "compressed": 0})
        t["files"] += 1; t["bytes"] += f["bytes"]; t["compressed"] += f["compressed"]
    res = {"label": a.label, "zips": zips, "extracted_bytes": sum(f["bytes"] for f in files),
           "compressed_bytes": sum(f["compressed"] for f in files), "by_category": tot,
           "files": sorted(files, key=lambda x: -x["bytes"])}
    with open(a.out, "w", encoding="utf-8") as o:
        json.dump(res, o, indent=1)
    if a.md:
        with open(a.md, "w", encoding="utf-8") as o:
            o.write(f"### {a.label}\n\nZIP(s): " + ", ".join(f"`{z['zip']}` {z['bytes']:,} B" for z in zips) +
                    f"; extracted {res['extracted_bytes']:,} B; sum of compressed entries {res['compressed_bytes']:,} B\n\n")
            o.write("| Category | Files | Extracted B | Compressed B |\n|---|---:|---:|---:|\n")
            for k, v in tot.items():
                o.write(f"| {k} | {v['files']} | {v['bytes']:,} | {v['compressed']:,} |\n")
            o.write("\n| File | Extracted B | Compressed B | Category | Direct imports (PE; UCRT api-ms-win-* omitted) | Reached from |\n|---|---:|---:|---|---|---|\n")
            for f in res["files"]:
                imps = ", ".join(d for d in (f.get("imports") or []) if not d.lower().startswith("api-ms-win-")) if f.get("imports") is not None else ""
                extra = f" (dup of `{f['duplicate_of']}`)" if f.get("duplicate_of") else ""
                o.write(f"| `{f['path']}` | {f['bytes']:,} | {f['compressed']:,} | {f['category']}{extra} | {imps} | {', '.join(f['imported_by'])} |\n")
    try:
        os.rmdir(tmpdir)
    except OSError:
        pass
    print(json.dumps({"label": a.label, "extracted_bytes": res["extracted_bytes"], "zips": zips, "by_category": tot}))


if __name__ == "__main__":
    main()
