#!/usr/bin/env python3
"""PH06-SEM-FP32-I04: offline verifier for the staged Semantic FP32 recovery assets (read-only).

    verify_recovery_assets.py DIR [--expect-runtime SHA256] [--expect-plugin SHA256]

Checks: every SHA256SUMS line; RECOVERY_IDENTITY digests = files; the runtime package manifest's archive digest and
per-file digests; the ENGINEERING TEST Ed25519 signature over the manifest; the archive's bin/ DLLs = the loose
assets; no weight files present. Exit 0 = OK.
"""
import hashlib, io, json, os, sys, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
DOMAIN = b"blueberry.package-manifest.v1"


def sha(b):
    return hashlib.sha256(b).hexdigest()


def verify(d, expect_runtime=None, expect_plugin=None):
    import ed25519_ref
    fails = []
    rd = lambda n: open(os.path.join(d, n), "rb").read()
    for line in open(os.path.join(d, "SHA256SUMS.txt")):
        h, n = line.strip().split("  ", 1)
        if sha(rd(n)) != h:
            fails.append(f"SHA256SUMS mismatch {n}")
    ident = json.load(open(os.path.join(d, "RECOVERY_IDENTITY.json")))
    for n, v in ident["assets"].items():
        if n == "RECOVERY_IDENTITY.json":
            continue
        b = rd(n)
        if sha(b) != v["sha256"] or len(b) != v["bytes"]:
            fails.append(f"identity mismatch {n}")
    rp = ident["runtime_package"]
    base = f"{rp['id']}-{rp['version']}"
    mb, sb, zb = rd(base + ".manifest.json"), rd(base + ".manifest.json.sig"), rd(base + ".zip")
    m = json.loads(mb); s = json.loads(sb)
    if sha(mb) != rp["manifest_sha256"]:
        fails.append("manifest digest")
    if m["archive"]["sha256"] != sha(zb) or m["archive"]["bytes"] != len(zb):
        fails.append("archive digest")
    trust = json.load(open(os.path.join(d, "test-trust-runtime.json")))
    pub = bytes.fromhex(next(k["public_key_hex"] for k in trust["keys"] if k["key_id"] == s["key_id"]))
    if not ed25519_ref.verify(pub, DOMAIN + b"\n" + mb, bytes.fromhex(s["sig"])):
        fails.append("manifest signature (ENGINEERING TEST key)")
    with zipfile.ZipFile(io.BytesIO(zb)) as z:
        for f in m["files"]:
            if sha(z.read(f["path"])) != f["sha256"]:
                fails.append(f"archive file {f['path']}")
        if z.read("bin/bb_onnxruntime_mt.dll") != rd("bb_onnxruntime_mt.dll"):
            fails.append("archive runtime != loose bb_onnxruntime_mt.dll")
        if z.read("bin/bbss_ort.dll") != rd("bbss_ort.dll"):
            fails.append("archive plugin != loose bbss_ort.dll")
    if expect_runtime and sha(rd("bb_onnxruntime_mt.dll")) != expect_runtime:
        fails.append("runtime != expected")
    if expect_plugin and sha(rd("bbss_ort.dll")) != expect_plugin:
        fails.append("plugin != expected")
    if any(n.lower().endswith((".onnx", ".ort", ".safetensors", ".pt")) for n in os.listdir(d)):
        fails.append("weight file present")
    for f in fails:
        print("FAIL", f)
    print("RESULT", "OK" if not fails else f"{len(fails)} failure(s)")
    return len(fails)


if __name__ == "__main__":
    args = sys.argv[1:]
    d = args[0]
    er = args[args.index("--expect-runtime") + 1] if "--expect-runtime" in args else None
    ep = args[args.index("--expect-plugin") + 1] if "--expect-plugin" in args else None
    sys.path.insert(0, d)
    sys.exit(1 if verify(d, er, ep) else 0)
