#!/usr/bin/env python3
"""PRV-R03: consistency of the provisioning pins (stdlib only; no network).

  python tools/release/check_provisioning_set.py

Checks that packaging/distribution/provisioning-set.v1.json, the compiled table k_items in src/provision/bb_provision.c,
the accepted inventory (package-inventory.v1.json release_store assets), the unified-installer pins of
tests/release/test_rel_unified_pkg.c and the public eligibility register name exactly the same identities and digests;
that the set is ordered (requirements first); that the essential set is exactly runtime.ffmpeg-min + module.media; and
that every engineering signer key equals the one the product already uses."""
import json, os, re, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
KEYS = {"test-director-ci": "93f18842e485e68041a5f1bde914f98daf8396b5f305f7a9d8ce17109a037e00",
        "test-g-media-native": "e906b0e016e678e3f67e47215bf0f1abf47f3dcd8b4f64c74c7642127f25c9c2",
        "test-h-asr-native": "d87c98f88a745c3ac3a7a312bec420dac377fbce09be365a05263daec8e80563",
        "test-bb-subtitle-ci": "e22288d87e20a53cbba0c98db69193a2cd17aa6835a5fb95c374dbc131705751"}


def rd(p):
    return open(os.path.join(ROOT, p), encoding="utf-8").read()


def main():
    bad = []
    s = json.loads(rd("packaging/distribution/provisioning-set.v1.json"))
    pk = s["packages"]
    ids = [p["id"] for p in pk]
    src = rd("src/provision/bb_provision.c")
    rows = re.findall(r'\{ "([^"]+)", "([^"]+)", "([^"]+)", (\d), "([0-9a-f]{64})",\s*"([0-9a-f]{64})", (\d+), (\d+), (K_\w+), "([^"]*)", "([^"]*)" \}', src)
    kmac = dict(re.findall(r'#define (K_\w+) "([^"]+)", "([0-9a-f]{64})"', src) and
                [(m[0], m[1]) for m in re.findall(r'#define (K_\w+) "([^"]+)", "([0-9a-f]{64})"', src)])
    for m in re.findall(r'#define K_\w+ "([^"]+)", "([0-9a-f]{64})"', src):
        if KEYS.get(m[0]) != m[1]:
            bad.append(f"compiled key {m[0]} differs from the product's engineering key")
    if len(rows) != len(pk):
        bad.append(f"compiled table has {len(rows)} rows, JSON {len(pk)}")
    for r, p in zip(rows, pk):
        c = dict(id=r[0], version=r[1], group=r[2], essential=r[3] == "1", manifest_sha256=r[4], archive_sha256=r[5],
                 archive_bytes=int(r[6]), unpacked_bytes=int(r[7]), signer=kmac.get(r[8]), layout=r[9], requires=[d for d in r[10].split(",") if d])
        for k, v in c.items():
            if p.get(k) != v:
                bad.append(f"{p['id']}: {k} compiled {v!r} != JSON {p.get(k)!r}")
    for i, p in enumerate(pk):
        for d in p["requires"]:
            if d not in ids[:i]:
                bad.append(f"{p['id']}: requirement {d} does not precede it")
    if sorted(p["id"] for p in pk if p["essential"]) != sorted(s["essential"]) or sorted(s["essential"]) != ["module.media", "runtime.ffmpeg-min"]:
        bad.append("essential set is not exactly runtime.ffmpeg-min + module.media (PRV-005)")
    inv = {f"{e['id']}@{e['version']}": e for e in json.loads(rd("packaging/distribution/package-inventory.v1.json"))["packages"]}
    for p in pk:
        e = inv.get(f"{p['id']}@{p['version']}")
        if not e:
            bad.append(f"{p['id']}@{p['version']} not in the inventory"); continue
        a = e["release_store"]["assets"]
        n = f"{p['id']}-{p['version']}"
        for name, h in ((f"{n}.manifest.json", p["manifest_sha256"]), (f"{n}.manifest.json.sig", p["signature_sha256"]), (p["archive_name"], p["archive_sha256"])):
            if a.get(name, {}).get("sha256") != h:
                bad.append(f"{name}: pin differs from the inventory release record")
        if a.get(p["archive_name"], {}).get("bytes") != p["archive_bytes"]:
            bad.append(f"{p['archive_name']}: size differs from the inventory")
    t = rd("tests/release/test_rel_unified_pkg.c")
    for p in pk:
        m = re.search(r'\{ "%s", "%s", "[^"]+", "([0-9a-f]{64})", "([0-9a-f]{64})"' % (re.escape(p["id"]), re.escape(p["version"])), t)
        if not m or m.group(1) != p["archive_sha256"] or m.group(2) != p["manifest_sha256"]:
            bad.append(f"{p['id']}: unified-installer pins differ")
    elj = json.loads(rd("packaging/distribution/public-eligibility.v1.json"))["packages"]
    el = {f"{e['id']}@{e['version']}" for e in elj}
    if not {f"{p['id']}@{p['version']}" for p in pk} <= el:
        bad.append("public eligibility register does not list every identity of the provisioning set")
    for e in elj:   # D01: an identity outside the compiled set is a catalog candidate and can never be "eligible" yet
        if f"{e['id']}@{e['version']}" not in {f"{p['id']}@{p['version']}" for p in pk} and e["status"] == "eligible":
            bad.append(f"{e['id']}@{e['version']}: eligible but not a compiled pin of the app")
    # D01: every identity that needs a corresponding-source kit has a kit spec
    kits = json.loads(rd("packaging/distribution/source-kits.v1.json"))["kits"]
    for e in elj:
        if e.get("source_kit_required") and f"{e['id']}@{e['version']}" not in kits:
            bad.append(f"{e['id']}@{e['version']}: source kit required but not specified")
    # D01 C: no public package/index tag can ever look like an application update tag (updater: ^v<semver>$ only)
    for tag in [f"public-pkg/{p['id']}/v{p['version']}" for p in pk] + ["bb-packages-index-v1"]:
        if re.match(r"^v[0-9]", tag):
            bad.append(f"{tag}: could be read as an application update tag")
    for b in bad:
        print("FAIL", b)
    print(f"PROVISIONING SET {'FAIL' if bad else 'PASS'}: {len(pk)} identities, essential = {s['essential']}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
