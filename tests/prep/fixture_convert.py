#!/usr/bin/env python3
"""PRV-R09 CI FIXTURE stand-in for a conversion step (never shipped in a real recipe; no model, no weights).

    fixture_convert.py --work DIR --out DIR

Exercises what the real Semantic step relies on, inside the service's environment: the pinned toolchain wheels are
importable (bbprep_fixture_mod.VALUE == 42), wheel data files were installed into the runtime prefix
(BBPREP_ENV_ROOT/FIXTURE_RT.dll.txt), the step runs offline from files the service downloaded (DIR/hf/fixture.tzf),
and it emits one data package (kind semantic-model, class model) signed with the public-seed fixture key, carrying the
content pin the recipe declares. Prints "N. ..." stage lines like build_local_model_package.py.
Fixture failure switches (environment): BBPREP_FIXTURE_FAIL=1 exits 2 after printing REFUSED;
BBPREP_FIXTURE_SLEEP=<s> sleeps in step 3 (cancellation of a running step)."""
import argparse, hashlib, io, json, os, sys, time, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "engines", "asr", "packaging"))
import ed25519_ref  # noqa: E402

DOMAIN = b"blueberry.package-manifest.v1"
SEED = hashlib.sha256(b"blueberry.test-fixture.prv-r09.asr-model.v1 (public seed, test signing only)").digest()
KID = "test-prv-r09-fixture-model"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--work", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    # PRV-R09-D01 B: the service's allow-listed environment must not carry the caller's credentials or proxies
    leaked = [k for k in ("BBPREP_LEAK_SENTINEL", "GITHUB_TOKEN", "HF_TOKEN", "AWS_SECRET_ACCESS_KEY", "HTTPS_PROXY",
                          "HTTP_PROXY", "VIRTUAL_ENV") if k in os.environ]
    if leaked:
        print(f"REFUSED: inherited environment reached the step: {', '.join(leaked)}", flush=True)
        sys.exit(3)
    print("1. upstream snapshot (already downloaded by the service)", flush=True)
    src = open(os.path.join(a.work, "hf", "fixture.tzf"), "rb").read()
    print("2. conversion toolchain", flush=True)
    import bbprep_fixture_mod  # noqa: E402  (a pinned fixture wheel)
    assert bbprep_fixture_mod.VALUE == 42
    rt = os.path.join(os.environ["BBPREP_ENV_ROOT"], "FIXTURE_RT.dll.txt")
    if not os.path.isfile(rt):
        print(f"REFUSED: wheel data file missing from the runtime prefix ({rt})", flush=True)
        sys.exit(2)
    if os.environ.get("BBPREP_FIXTURE_FAIL") == "1":
        print("REFUSED: fixture failure requested", flush=True)
        sys.exit(2)
    print("3. conversion", flush=True)
    time.sleep(float(os.environ.get("BBPREP_FIXTURE_SLEEP", "0")))
    onnx = b"fixture-onnx:" + src[:64]
    print("4. content pins", flush=True)
    files = {"fixture.onnx": onnx, "bbsem-model.json": b'{"fixture":true}\n'}
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED) as z:
        for n in sorted(files):
            z.writestr(zipfile.ZipInfo(n, date_time=(2026, 12, 13, 0, 0, 0)), files[n])
    arch = buf.getvalue()
    pid, ver = "bb.test.prep-convert-fixture", "1.0.0"
    m = {"schema": 1, "id": pid, "version": ver, "kind": "semantic-model", "title": "fixture", "license": "LicenseRef-fixture",
         "signing_class": "model", "platforms": ["any"], "core_api": {"min": 1, "max": 1},
         "source": {"fixture": "PRV-R09 CI"}, "provenance": {"fixture": True},
         "archive": {"url": f"{pid}-{ver}.zip", "sha256": hashlib.sha256(arch).hexdigest(), "bytes": len(arch),
                     "unpacked_bytes": sum(len(v) for v in files.values())},
         "files": [{"path": n, "sha256": hashlib.sha256(files[n]).hexdigest(), "bytes": len(files[n])} for n in sorted(files)]}
    mb = (json.dumps(m, indent=1) + "\n").encode()
    sig = (json.dumps({"alg": "ed25519", "key_id": KID, "sig": ed25519_ref.sign(SEED, DOMAIN + b"\n" + mb).hex()}) + "\n").encode()
    print("5. package", flush=True)
    os.makedirs(a.out, exist_ok=True)
    open(os.path.join(a.out, f"{pid}-{ver}.zip"), "wb").write(arch)
    open(os.path.join(a.out, f"{pid}-{ver}.manifest.json"), "wb").write(mb)
    open(os.path.join(a.out, f"{pid}-{ver}.manifest.json.sig"), "wb").write(sig)
    print("DONE", flush=True)


if __name__ == "__main__":
    main()
