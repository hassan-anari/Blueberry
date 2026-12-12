#!/usr/bin/env python3
"""PH06-SEM-FP32-I04: assemble the exact recovered runtime + plugin assets and their verification records for the
owner-approved package store (access-restricted GitHub DRAFT release, PR #130 owns canonical publication).

    stage_recovery_assets.py --rec REC_OUT --rdist RUNTIME_DIST --evid EVIDENCE_DIR --out ASSETS
                             --source-sha SHA --run-url URL --attempt N

No model weights are ever copied (the model is recorded by content pin and package identity only).
"""
import argparse, hashlib, json, os, shutil, sys

HERE = os.path.dirname(os.path.abspath(__file__))
WEIGHT_EXT = (".onnx", ".ort", ".safetensors", ".pt", ".bin")
HIST = {"bb_onnxruntime_mt.dll": "5ce3f3fa46c48c85e15158d8282ebe3af1e0281a66e0f3f643cac62c925f3794",
        "bbss_ort.dll": "e9cb84dfb9b87b8e5b4b65e82f381f7c85a5450914c2e466de014ee0e5f2b3ca",
        "runtime_payload_archive_1.32.0": "84a0486d2b239e28111394813871455241d190b8a821221cbf28c951b1e53d03"}


def fsha(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def jl(p, default=None):
    try:
        return json.load(open(p, encoding="utf-8-sig"))
    except Exception:
        return default


def main():
    ap = argparse.ArgumentParser()
    for k in ("--rec", "--rdist", "--evid", "--out", "--source-sha", "--run-url", "--attempt"):
        ap.add_argument(k, required=True)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    cp = lambda src, name: shutil.copyfile(src, os.path.join(a.out, name))
    cp(os.path.join(a.rec, "onnxruntime.dll"), "bb_onnxruntime_mt.dll")
    cp(os.path.join(a.rec, "bbss_ort.dll"), "bbss_ort.dll")
    for n in ("ThirdPartyNotices-onnxruntime.txt", "LICENSE-onnxruntime.txt", "ort_build_config.json", "plugin_build_config.json"):
        cp(os.path.join(a.rec, n), n)
    rp = jl(os.path.join(a.rdist, "RUNTIME_PACKAGE.json"))
    pdir = os.path.join(a.rdist, "packages", rp["id"])
    for n in sorted(os.listdir(pdir)):
        cp(os.path.join(pdir, n), n)
    cp(os.path.join(a.rdist, "test-trust-runtime.json"), "test-trust-runtime.json")
    cp(os.path.join(HERE, "verify_recovery_assets.py"), "verify_recovery_assets.py")
    cp(os.path.join(HERE, "ed25519_ref.py"), "ed25519_ref.py")
    ev = a.evid
    meas = os.path.join(ev, "fp32-recovery-measurement")
    for src, name in ((os.path.join(ev, "fp32-recovery-reproducibility", "reproducibility.json"), "reproducibility.json"),
                      (os.path.join(meas, "VERDICTS.md"), "VERDICTS.md"), (os.path.join(meas, "package_identity.json"), "package_identity.json")):
        if os.path.exists(src):
            cp(src, name)
    repro = jl(os.path.join(a.out, "reproducibility.json"), {})
    pkgid = jl(os.path.join(a.out, "package_identity.json"), {})
    legs = {leg: jl(os.path.join(ev, f"fp32-recovery-build-{leg}", "identity.json"), {}) for leg in ("a", "b")}
    assets = {}
    for n in sorted(os.listdir(a.out)):
        if n.lower().endswith(WEIGHT_EXT):
            raise SystemExit(f"refusing: weight-like file {n}")
        p = os.path.join(a.out, n)
        assets[n] = {"sha256": fsha(p), "bytes": os.path.getsize(p)}
    ident = {
        "schema": "blueberry.internal.semantic_fp32_recovery_identity.v1",
        "task": "PH06-SEM-FP32-I04", "status": "ENGINEERING CANDIDATE - not activated, not production-signed, not published",
        "source_revision": a.source_sha, "run": a.run_url, "attempt": a.attempt,
        "runtime": {"asset": "bb_onnxruntime_mt.dll", "sha256": assets["bb_onnxruntime_mt.dll"]["sha256"], "bytes": assets["bb_onnxruntime_mt.dll"]["bytes"],
                    "upstream": "microsoft/onnxruntime v1.32.0 @ fab30a46491a40f5e4c968b80e8a59acbbb91b53, deps.txt 55d7f2e164b3df46db354d945c028993e301c3dc73b8b8c53b9eae8fd0c129cf",
                    "build": jl(os.path.join(a.out, "ort_build_config.json"))},
        "plugin": {"asset": "bbss_ort.dll", "sha256": assets["bbss_ort.dll"]["sha256"], "bytes": assets["bbss_ort.dll"]["bytes"],
                   "build": jl(os.path.join(a.out, "plugin_build_config.json"))},
        "runtime_package": rp,
        "legs": legs,
        "reproducibility": {"verdict": repro.get("verdict"), "verdict_short": repro.get("verdict_short"),
                            "binaries": {k: {x: v.get(x) for x in ("a_sha256", "b_sha256", "bit_identical", "differing_bytes", "differing_bytes_by_section")}
                                         for k, v in repro.get("binaries", {}).items()}},
        "model": {"content_pin_fp32": "189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2",
                  "upstream": "Reza2kn/ShenavaSanj-v1.0 @ c1f2c771b50e3febf38c095d2c2093063128e195",
                  "package_identity_test_trust": {k: pkgid.get("model_package", {}).get(k) for k in ("id", "version", "manifest_sha256", "archive_sha256", "archive_bytes", "installed_bytes")},
                  "weights_in_assets": False, "acquisition": "local: pinned upstream snapshot + unchanged reference.py export (engines/semantic/model/PIN.txt)"},
        "historical_identities_not_substituted": HIST,
        "differs_from_historical": {"bb_onnxruntime_mt.dll": assets["bb_onnxruntime_mt.dll"]["sha256"] != HIST["bb_onnxruntime_mt.dll"],
                                    "bbss_ort.dll": assets["bbss_ort.dll"]["sha256"] != HIST["bbss_ort.dll"]},
        "assets": assets,
    }
    json.dump(ident, open(os.path.join(a.out, "RECOVERY_IDENTITY.json"), "w"), indent=1, sort_keys=True)
    notes = f"""**STAGING DRAFT - not published, not a release.** PH06-SEM-FP32-I04 deterministic Semantic runtime recovery.

Custody copy of the exact bytes measured by run {a.run_url} (attempt {a.attempt}), source `{a.source_sha}`.
Engineering candidate identities only: runtime `{rp['runtime_id']}`, package `{rp['id']}` {rp['version']} (ENGINEERING TEST signature).
The historical identities (`5ce3f3fa...3794`, `e9cb84df...b3ca`, payload `84a0486d...3d03`) are unrecoverable and are NOT these bytes.
Canonical publication, layout and recovery integration belong to the package-distribution workstream (PR #130).
No model weights. No production signing, activation, public semantic@1 or deployment.

Verify: `python verify_recovery_assets.py .` (checks SHA256SUMS, RECOVERY_IDENTITY, the manifest TEST signature and the
archive contents against the loose DLLs).

Reproducibility: {repro.get('verdict')}
"""
    open(os.path.join(a.out, "RELEASE_NOTES.md"), "w").write(notes)
    with open(os.path.join(a.out, "SHA256SUMS.txt"), "w") as s:
        for n in sorted(os.listdir(a.out)):
            if n != "SHA256SUMS.txt":
                s.write(f"{fsha(os.path.join(a.out, n))}  {n}\n")
    sys.dont_write_bytecode = True
    sys.path.insert(0, a.out)
    import verify_recovery_assets  # noqa: E402
    if verify_recovery_assets.verify(a.out):
        raise SystemExit("self-verification failed")
    print(json.dumps({k: ident[k] for k in ("runtime", "plugin", "reproducibility")}, indent=1, default=str))


if __name__ == "__main__":
    main()
