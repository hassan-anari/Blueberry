#!/usr/bin/env python3
"""Turns a downloaded G-MEDIA-evidence artifact into the markdown tables used in TEST_EVIDENCE.md.

    summarize_evidence.py EVIDENCE_DIR > section.md
"""
import json, os, sys

ev = sys.argv[1]


def load(*p):
    path = os.path.join(ev, *p)
    if not os.path.exists(path):
        return None
    with open(path, encoding="utf-8-sig") as f:
        txt = f.read().strip()
    try:
        return json.loads(txt)
    except ValueError:
        return txt


r = load("selftest", "results.json")
if isinstance(r, dict):
    print(f"### Regression suite: {r['pass']} PASS, {r['fail']} FAIL, {r['not_run']} NOT RUN (minimal build expected: {r['expect_minimal_build']})\n")
    print("| ID | Test | Result | ms | Detail |\n|---|---|---|---|---|")
    for t in r["tests"]:
        d = t["detail"].replace("|", "/")[:220]
        print(f"| {t['id']} | {t['title']} | {t['result']} | {t['ms']} | {d} |")
    print()
b = load("bench", "bench.json")
if isinstance(b, dict):
    print("### Benchmarks (CI VM, clean extracted bundle)\n")
    print("| Metric | Value |\n|---|---|")
    for k, v in b.items():
        if isinstance(v, dict):
            for k2, v2 in v.items():
                print(f"| {k}.{k2} | {v2} |")
        else:
            print(f"| {k} | {v} |")
    print()
s = load("bench", "soak.json")
if isinstance(s, dict):
    print(f"### Soak: {len(s['cycles'])} load/decode/unload cycles: first {s['first_mib']} MiB, after 10 {s['after10_mib']} MiB, "
          f"last {s['last_mib']} MiB private; growth after warm-up {s['growth_after_warmup_kib_per_cycle']} KiB/cycle\n")
h = load("bench", "hwdiag.json")
if isinstance(h, dict):
    print("### Hardware decode diagnostics\n\n| Mode | Status | Frames | fps | Hardware frames | Decoder |\n|---|---|---|---|---|---|")
    for m in h["file_frames"]:
        print(f"| {m['mode']} | {m.get('status')} | {m.get('frames')} | {m.get('fps')} | {m.get('hardware_frames')} | {m.get('decoder', '')} |")
    print()
for name in ("SIZES.json",):
    z = load(name)
    if isinstance(z, dict):
        print("### Package sizes\n\n| Package | Compressed (ZIP) | Installed | Files |\n|---|---|---|---|")
        for k in ("runtime.ffmpeg-min", "module.media"):
            p = z[k]
            print(f"| {p['id']} {p['version']} | {p['archive_bytes']:,} | {p['installed_bytes']:,} | {p['files']} |")
        print(f"\nRuntime DLLs: " + ", ".join(f"{k} {v:,}" for k, v in z["runtime_dlls"].items()) + f"; module DLL {z['module_dll_bytes']:,} bytes; bundle installed {z['bundle_installed_bytes']:,} bytes.\n")
