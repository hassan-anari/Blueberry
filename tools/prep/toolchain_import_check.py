#!/usr/bin/env python3
"""PRV-R09-D02 C — Windows CI only: the pinned Semantic conversion toolchain imports on the pinned CPython 3.12.10
embeddable runtime with the Microsoft Visual C++ runtime of the SYSTEM (the official redistributable), and with no
third-party msvc-runtime wheel. No model, no weights: only the pinned runtime and wheels (SHA-256 verified).

    toolchain_import_check.py WORKDIR

Lays the environment out as the service does (src/prep/prep.c: py/ + w/<sha16>/ + python312._pth), runs the pinned
python.exe with the service's allow-listed environment (PATH = system folders only) and prints, as evidence: the versions
of torch / onnxruntime / onnx / transformers / numpy, and the file each Microsoft C++ runtime DLL was loaded from.
Fails when any of them was loaded from outside the system folder or the environment's own wheels.
"""
import hashlib, json, os, subprocess, sys, urllib.request, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))


def fetch(url, dst, sha, size):
    if not (os.path.exists(dst) and os.path.getsize(dst) == size):
        urllib.request.urlretrieve(url, dst)
    h = hashlib.sha256(open(dst, "rb").read()).hexdigest()
    if h != sha or os.path.getsize(dst) != size:
        raise SystemExit(f"REFUSED: {url} is not its pinned bytes")


def main():
    work = os.path.abspath(sys.argv[1])
    d = json.load(open(os.path.join(ROOT, "packaging", "prep", "prep-recipes.v1.json")))
    tc = d["toolchains"]["semantic-fp32-convert-1"]
    rt = d["runtimes"][tc["runtime"]]
    assert not any("msvc" in w["name"] for w in tc["wheels"]), "third-party msvc-runtime wheel still pinned"
    dl = os.path.join(work, "dl"); env = os.path.join(work, "env"); py = os.path.join(env, "py")
    os.makedirs(dl, exist_ok=True)
    f = os.path.join(dl, rt["sha256"]); fetch(rt["url"], f, rt["sha256"], rt["bytes"])
    zipfile.ZipFile(f).extractall(py)
    pth = ["python312.zip", "."]
    for w in tc["wheels"]:
        f = os.path.join(dl, w["sha256"]); fetch(w["url"], f, w["sha256"], w["bytes"])
        wd = os.path.join(env, "w", w["sha256"][:16])
        zipfile.ZipFile(f).extractall(wd)
        pth.append("..\\w\\" + w["sha256"][:16])
    pth.append("import site")
    open(os.path.join(py, rt["pth"]), "w").write("\n".join(pth) + "\n")
    sysroot = os.environ.get("SystemRoot", r"C:\Windows")
    child_env = {k: os.environ[k] for k in ("SYSTEMROOT", "SystemRoot", "SYSTEMDRIVE", "WINDIR", "TEMP", "TMP", "PATHEXT",
                                             "NUMBER_OF_PROCESSORS", "PROCESSOR_ARCHITECTURE") if k in os.environ}
    child_env["PATH"] = sysroot + "\\System32;" + sysroot
    home = os.path.join(work, "home"); os.makedirs(home, exist_ok=True)
    child_env.update({"PYTHONNOUSERSITE": "1", "PYTHONDONTWRITEBYTECODE": "1", "PYTHONUTF8": "1", "HF_HUB_OFFLINE": "1",
                      "TRANSFORMERS_OFFLINE": "1", "USERPROFILE": home, "HOME": home, "HF_HOME": os.path.join(home, "hf")})
    probe = r'''
import ctypes, ctypes.wintypes as W, json, os, sys
import numpy, onnx, onnxruntime, torch, transformers, tokenizers
k32 = ctypes.WinDLL("kernel32", use_last_error=True)
k32.GetModuleHandleW.restype = W.HMODULE
k32.GetModuleFileNameW.argtypes = [W.HMODULE, W.LPWSTR, W.DWORD]
loaded = {}
for n in ("msvcp140.dll", "msvcp140_1.dll", "vcruntime140.dll", "vcruntime140_1.dll", "vcruntime140_threads.dll"):
    h = k32.GetModuleHandleW(n)
    if h:
        b = ctypes.create_unicode_buffer(1024); k32.GetModuleFileNameW(h, b, 1024); loaded[n] = b.value
x = torch.ones(2, 3) @ torch.ones(3, 2)
print(json.dumps({"python": sys.version.split()[0], "torch": torch.__version__, "onnxruntime": onnxruntime.__version__,
                  "onnx": onnx.__version__, "transformers": transformers.__version__, "tokenizers": tokenizers.__version__,
                  "numpy": numpy.__version__, "torch_matmul": x.tolist(), "ort_providers": onnxruntime.get_available_providers(),
                  "loaded": loaded}, indent=1))
'''
    r = subprocess.run([os.path.join(py, "python.exe"), "-B", "-c", probe], env=child_env, cwd=work, capture_output=True, text=True)
    print(r.stdout); print(r.stderr[-4000:], file=sys.stderr)
    if r.returncode != 0:
        raise SystemExit(f"FAIL: the pinned toolchain does not import with the system Microsoft runtime (exit {r.returncode})")
    out = json.loads(r.stdout[r.stdout.index("{"):])
    sys32 = (sysroot + "\\System32\\").lower()
    for n in ("msvcp140.dll", "vcruntime140_threads.dll"):
        p = out["loaded"].get(n, "")
        if not p.lower().startswith(sys32):
            raise SystemExit(f"FAIL: {n} was loaded from {p or 'nowhere'}, not from the system folder")
    pyn = os.path.normcase(os.path.abspath(py)) + os.sep   # the runtime's own vcruntime140/_1 (python.org embeddable)
    for n, p in out["loaded"].items():
        if not (p.lower().startswith(sys32) or os.path.normcase(os.path.abspath(p)).startswith(pyn)):
            raise SystemExit(f"FAIL: {n} loaded from an unexpected place: {p}")
    assert out["torch"] == "2.15.0+cpu" and out["onnxruntime"] == "1.32.0", out
    print("TOOLCHAIN IMPORT WITH SYSTEM MICROSOFT RUNTIME: PASS")


if __name__ == "__main__":
    main()
