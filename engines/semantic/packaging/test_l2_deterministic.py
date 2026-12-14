#!/usr/bin/env python3
"""PH06-SEM-ACT03 (C) — L2 deterministic packaging mechanics, FIXTURES ONLY (no model weights, no download).

Builds the committed 112 B fake model (tests/fixtures/fake_model) + a fixed licence text into a model-class package with
make_packages.py --deterministic, twice, in two separate processes with different environments (working directory,
umask, TZ, PYTHONHASHSEED, file mtimes, input order), and checks:
  D1  identical archive, manifest and signature bytes (Ed25519 is deterministic)
  D2  every entry ZIP_STORED, sorted by name bytes, one fixed timestamp, create_system 3, versions 20, no extra fields
  D3  the archive bytes are a pure function of the file bytes: re-packing the extracted payload gives the same digest
  D4  one changed byte changes the archive and manifest digests (no silent equality)
  D5  the content-pin gate still refuses: cmd_model with non-pinned ONNX bytes emits nothing
  D6  the default (non-deterministic) mode is unchanged: DEFLATE entries (existing TEST packages keep their format)
Prints "L2-FIXTURE archive=<sha256> manifest=<sha256>" so CI can compare the digest across operating systems.
This proves the packaging mechanics only. It is NOT evidence that the real FP32 conversion is reproducible on two
devices: that is the owner-run procedure in PHYSICAL_AND_PERSIAN_ACCEPTANCE_PROCEDURE.md / ACT03 records.
"""
import hashlib, io, json, os, subprocess, sys, tempfile, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
FX = os.path.join(HERE, "..", "tests", "fixtures", "fake_model")
LICENSE = b"Fixture licence text for the L2 packaging mechanics test (not a model licence).\n"
PID, VER = "bb.semantic.test-fixture-l2", "0.0.2-l2"


def sha(b):
    return hashlib.sha256(b).hexdigest()


def build(out, reverse):
    sys.path.insert(0, HERE)
    import make_packages as mp
    mp.DETERMINISTIC = True
    names = ["bbsem-model.json", "vocab.txt", "fake_int8.onnx"]
    if reverse:
        names.reverse()
    files = {}
    for n in names:
        files[n] = open(os.path.join(FX, n), "rb").read()
    files["LICENSE-fixture.txt"] = LICENSE
    if os.environ.get("L2_FLIP"):
        files["vocab.txt"] = files["vocab.txt"][:-1] + bytes([files["vocab.txt"][-1] ^ 1])
    src = {"repository": "https://github.com/hassan-anari/Blueberry", "revision": "local-build"}
    prov = {"builder": "local (user machine)", "signing": "test fixture key (engineering only)"}
    e = mp.emit(out, PID, VER, files, "L2 fixture", "CC0-1.0", src, prov, "L2 deterministic packaging fixture")
    d = os.path.join(out, "packages", PID)
    return {k: open(os.path.join(d, f"{PID}-{VER}{k}"), "rb").read() for k in (".zip", ".manifest.json", ".manifest.json.sig")}, e


def child(out, reverse):
    b, _ = build(out, reverse == "1")
    print(json.dumps({k: sha(v) for k, v in b.items()}))


def run_child(tag, reverse, extra_env):
    out = tempfile.mkdtemp(prefix=f"l2-{tag}-")
    env = dict(os.environ, **extra_env)
    r = subprocess.run([sys.executable, os.path.abspath(__file__), "--child", out, reverse], cwd=tempfile.gettempdir() if tag == "a" else out,
                       env=env, capture_output=True, text=True, check=True)
    return json.loads(r.stdout.strip().splitlines()[-1]), out


def main():
    if len(sys.argv) >= 4 and sys.argv[1] == "--child":
        if os.environ.get("L2_UMASK"):
            os.umask(int(os.environ["L2_UMASK"], 8))
        return child(sys.argv[2], sys.argv[3])
    fails = 0

    def rec(i, ok, msg):
        nonlocal fails
        print(f"{'PASS' if ok else 'FAIL'} {i} {msg}")
        fails += 0 if ok else 1

    for n in os.listdir(FX):   # different mtimes must not matter
        os.utime(os.path.join(FX, n), (1_000_000_000, 1_000_000_000))
    a, outa = run_child("a", "0", {"TZ": "UTC", "PYTHONHASHSEED": "1", "L2_UMASK": "022"})
    for n in os.listdir(FX):
        os.utime(os.path.join(FX, n), None)
    b, outb = run_child("b", "1", {"TZ": "Asia/Tehran", "PYTHONHASHSEED": "4242", "L2_UMASK": "077"})
    rec("D1", a == b, f"two processes (cwd, umask, TZ, hash seed, mtimes, input order differ): archive {a['.zip'][:16]} / {b['.zip'][:16]}, "
                      f"manifest {a['.manifest.json'][:16]} / {b['.manifest.json'][:16]}, signature {a['.manifest.json.sig'][:16]} / {b['.manifest.json.sig'][:16]}")
    zb = open(os.path.join(outa, "packages", PID, f"{PID}-{VER}.zip"), "rb").read()
    z = zipfile.ZipFile(io.BytesIO(zb))
    infos = z.infolist()
    names = [i.filename for i in infos]
    ok = names == sorted(names, key=lambda s: s.encode("utf-8")) and all(
        i.compress_type == zipfile.ZIP_STORED and i.date_time == (2026, 1, 1, 0, 0, 0) and i.create_system == 3 and i.create_version == 20 and
        i.extract_version == 20 and i.extra == b"" and i.external_attr == (0o100644 << 16) for i in infos) and z.comment == b""
    rec("D2", ok, f"entries {names}: STORED, sorted, fixed timestamp/creator/attributes, no extra fields")
    sys.path.insert(0, HERE)
    import make_packages as mp
    mp.DETERMINISTIC = True
    again = mp.zip_payload({i.filename: z.read(i) for i in reversed(infos)})
    rec("D3", sha(again) == a[".zip"], f"re-pack of the extracted payload: {sha(again)[:16]} == {a['.zip'][:16]}")
    f, _ = run_child("c", "0", {"L2_FLIP": "1"})
    rec("D4", f[".zip"] != a[".zip"] and f[".manifest.json"] != a[".manifest.json"], "one flipped byte changes the archive and the manifest digests")
    class A: pass
    x = A(); d = tempfile.mkdtemp(prefix="l2-pin-")
    open(os.path.join(d, "shenavasanj_fp32.onnx"), "wb").write(b"not the pinned bytes")
    open(os.path.join(d, "vocab.txt"), "wb").write(b"[PAD]\n")
    open(os.path.join(d, "LICENSE"), "wb").write(LICENSE)
    x.onnx_dir, x.variant, x.license, x.out, x.version, x.source_sha, x.run_url = d, "fp32", os.path.join(d, "LICENSE"), os.path.join(d, "o"), "1.0.0-bb.9", "local-build", ""
    try:
        mp.cmd_model(x); refused = False
    except SystemExit as e:
        refused = "frozen pins" in str(e)
    rec("D5", refused and not os.path.exists(os.path.join(d, "o")), "content-pin gate refuses non-pinned FP32 bytes; nothing emitted")
    mp.DETERMINISTIC = False
    dz = zipfile.ZipFile(io.BytesIO(mp.zip_payload({"a.txt": b"x" * 100})))
    rec("D6", all(i.compress_type == zipfile.ZIP_DEFLATED for i in dz.infolist()), "default mode unchanged (DEFLATE) for the existing TEST packages")
    print(f"L2-FIXTURE archive={a['.zip']} manifest={a['.manifest.json']}")
    print(f"test_l2_deterministic: {6 - fails} PASS, {fails} FAIL")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
