#!/usr/bin/env python3
"""PH06-J02 R3: assemble the ONNX Runtime ENGINEERING runtime bundle (selected candidate, NOT a product package).

The bundle is a plain directory plus an engineering ZIP; it is never signed, never installed by the package manager and
never loaded by product builds of the component (BBSEM_ENGINEERING_RUNTIME gate). Layout:
  bbss_ort.dll                         Blueberry ABI-3 plugin (built in this run)
  onnxruntime.dll                      official ONNX Runtime 1.32.0 win-x64 (release zip SHA-256 pinned in CI; DLL pinned
                                       in bbsem_pins.h as BBSEM_PIN_ORT_DLL_SHA256)
  vcruntime140.dll vcruntime140_1.dll  Microsoft Visual C++ runtime, app-local copy from the Visual Studio
  msvcp140.dll msvcp140_1.dll          "VC\\Redist\\MSVC\\<ver>\\x64\\Microsoft.VC143.CRT" folder (F15 dependency closure)
  bbsem-runtime.json                   manifest the host verifies (sizes + SHA-256, load order, runtime role)
  LICENSE-onnxruntime-MIT.txt, ThirdPartyNotices-onnxruntime.txt, NOTICE-runtime-bundle.txt
Every DLL's Authenticode result (checked by the CI step before this script) is recorded in the manifest; a DLL that is
not validly Microsoft-signed is refused here.
  make_runtime_bundle.py --plugin DLL --ort-dir DIR --vc-dir DIR --vc-version V --authenticode JSON --out DIR
                         [--source-sha SHA] [--run-url URL]"""
import argparse, hashlib, io, json, os, shutil, sys, zipfile

LOAD_ORDER = ["vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll", "msvcp140_1.dll", "onnxruntime.dll"]
RUNTIME_ID = "ort-1.32.0-cpu-win-x64"
PIN_ORT_DLL = "348c3d29d6995eee37e3451825eaddb7ea7400be3afda6ca2286b12bc775f042"

def fsha(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""): h.update(b)
    return h.hexdigest()

def main():
    ap = argparse.ArgumentParser()
    for k in ("--plugin", "--ort-dir", "--vc-dir", "--vc-version", "--authenticode", "--out"): ap.add_argument(k, required=True)
    ap.add_argument("--source-sha", default=""); ap.add_argument("--run-url", default="")
    a = ap.parse_args()
    sig = json.load(open(a.authenticode, encoding="utf-8-sig"))
    os.makedirs(a.out, exist_ok=True)
    src = {"bbss_ort.dll": a.plugin, "onnxruntime.dll": os.path.join(a.ort_dir, "lib", "onnxruntime.dll")}
    for n in LOAD_ORDER[:4]: src[n] = os.path.join(a.vc_dir, n)
    for n, p in src.items(): shutil.copyfile(p, os.path.join(a.out, n))
    if fsha(os.path.join(a.out, "onnxruntime.dll")) != PIN_ORT_DLL: sys.exit("onnxruntime.dll is not the pinned official 1.32.0 build")
    for n in LOAD_ORDER:
        s = sig.get(n, {})
        if s.get("status") != "Valid" or "O=Microsoft Corporation" not in s.get("subject", ""):
            sys.exit(f"{n}: Authenticode {s} is not a valid Microsoft signature; refused")
    shutil.copyfile(os.path.join(a.ort_dir, "LICENSE"), os.path.join(a.out, "LICENSE-onnxruntime-MIT.txt"))
    shutil.copyfile(os.path.join(a.ort_dir, "ThirdPartyNotices.txt"), os.path.join(a.out, "ThirdPartyNotices-onnxruntime.txt"))
    notice = (
        "Blueberry semantic runtime bundle ort-1.32.0-cpu-win-x64 (PH06-J02 ENGINEERING CANDIDATE - NOT ACTIVATED, NOT A RELEASE)\n"
        "bbss_ort.dll: Blueberry component plugin (engines/semantic/providers/ort), final Blueberry licence pending (G11).\n"
        "onnxruntime.dll: ONNX Runtime 1.32.0, (c) Microsoft Corporation, MIT licence (LICENSE-onnxruntime-MIT.txt,\n"
        "  ThirdPartyNotices-onnxruntime.txt), unmodified official release binary.\n"
        "vcruntime140.dll, vcruntime140_1.dll, msvcp140.dll, msvcp140_1.dll: Microsoft Visual C++ runtime "
        f"{a.vc_version}, unmodified, app-local copy of files Microsoft lists as\n"
        "  redistributable (Visual Studio 'Distributable Code', redist list; app-local deployment as documented in\n"
        "  'Redistributing Visual C++ Files'). Redistribution in a Blueberry release requires owner/legal approval (G11/D4).\n"
        "The ShenavaSanj model weights are NOT included and are not redistributed by this bundle.\n")
    open(os.path.join(a.out, "NOTICE-runtime-bundle.txt"), "w", encoding="utf-8", newline="\n").write(notice)
    ent = lambda n: {"name": n, "bytes": os.path.getsize(os.path.join(a.out, n)), "sha256": fsha(os.path.join(a.out, n))}
    order = []
    for n in LOAD_ORDER:
        e = ent(n); e["role"] = "runtime" if n == "onnxruntime.dll" else "dependency"
        e["authenticode"] = sig[n]; order.append(e)
    man = {"schema": "blueberry.internal.semantic_runtime.v1", "runtime_id": RUNTIME_ID,
           "activation": "engineering-candidate-not-activated",
           "trust": "NONE - integrity/identity manifest only; executable runtime trust is the coordinated D4/N-12 contract",
           "plugin": ent("bbss_ort.dll"), "load_order": order,
           "other_files": [ent(n) for n in ("LICENSE-onnxruntime-MIT.txt", "ThirdPartyNotices-onnxruntime.txt", "NOTICE-runtime-bundle.txt")],
           "dependency_closure_policy": "every non-system import of onnxruntime.dll and of each listed DLL is satisfied by a file in "
                                        "this bundle (ci/runtime_closure.py); system = Windows API sets and System32 DLLs that are "
                                        "not Visual C++ runtime DLLs; the host loads load_order by absolute path and verifies that "
                                        "each module resolved to the bundle file",
           "vc_runtime": {"version": a.vc_version, "source": "Visual Studio VC\\Redist\\MSVC\\<ver>\\x64\\Microsoft.VC143.CRT (CI runner)"},
           "source_sha": a.source_sha, "run_url": a.run_url}
    js = json.dumps(man, indent=1) + "\n"
    open(os.path.join(a.out, "bbsem-runtime.json"), "w", encoding="utf-8", newline="\n").write(js)
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED) as z:
        for n in sorted(os.listdir(a.out)):
            zi = zipfile.ZipInfo(f"ort-1.32.0-cpu-win-x64/{n}", (2026, 1, 1, 0, 0, 0)); zi.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(zi, open(os.path.join(a.out, n), "rb").read())
    zb = buf.getvalue()
    zp = os.path.join(os.path.dirname(os.path.abspath(a.out)), "bbsem-runtime-ort-1.32.0-win64-engineering.zip")
    open(zp, "wb").write(zb)
    print(json.dumps({"bundle": a.out, "manifest_sha256": hashlib.sha256(js.encode()).hexdigest(), "zip": zp, "zip_bytes": len(zb),
                      "zip_sha256": hashlib.sha256(zb).hexdigest(), "files": [ent(n) for n in sorted(os.listdir(a.out))]}, indent=1))

if __name__ == "__main__":
    main()
