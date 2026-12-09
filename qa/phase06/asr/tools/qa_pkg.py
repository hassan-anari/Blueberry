#!/usr/bin/env python3
"""PH06-H-QA01 independent model-pack negative controls (QA-owned).

Starts from the installed-store image the packaging step produced (only the three pinned packs are copied), adds
QA-made damaged packs, and runs `qa_asr_host tx1` against each one through the reviewed bb_asr.dll.

    python qa_pkg.py --host qa_asr_host.exe --module bb_asr.dll --store dist/store --wav CLIP.wav --lock models.lock.json \
                     --pr7-catalog pr7_catalog.json --mcache mcache --work DIR --report DIR/qa_pkg.json
"""
import argparse, hashlib, json, os, re, shutil, subprocess, sys

R = []


def rec(cid, status, title, details=""):
    R.append({"id": cid, "status": status, "title": title, "details": details})
    print(f"{status:4} {cid:<5} {title} — {details}")


def sha(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def run(a, store, model, lang="fa"):
    p = subprocess.run([a.host, "tx1", "--module", a.module, "--packages", store, "--model", model, "--wav", a.wav, "--language", lang],
                       capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=600)
    m = re.search(r"^rc=(-?\d+)", p.stdout, re.M)
    lm = re.search(r"^list_models rc=0 (.*)$", p.stdout, re.M)
    listed = []
    if lm:
        try:
            listed = [(x["package_id"], x["package_version"]) for x in json.loads(lm.group(1))["output"]["models"]]
        except Exception:
            pass
    first = p.stdout.splitlines()[0] if p.stdout else p.stderr[:200]
    return (int(m.group(1)) if m else None), listed, first


def clone(src_store, dst_store, pid, ver, new_pid=None, new_ver=None):
    s = os.path.join(src_store, "store", pid, ver)
    d = os.path.join(dst_store, "store", new_pid or pid, new_ver or ver)
    shutil.copytree(s, d)
    m = json.load(open(os.path.join(d, "manifest.json"), encoding="utf-8"))
    m["id"], m["version"] = new_pid or pid, new_ver or ver
    json.dump(m, open(os.path.join(d, "manifest.json"), "w", encoding="utf-8"), indent=1, ensure_ascii=False)
    return d, m


def save_m(d, m):
    json.dump(m, open(os.path.join(d, "manifest.json"), "w", encoding="utf-8"), indent=1, ensure_ascii=False)


def main():
    ap = argparse.ArgumentParser()
    for k in ("host", "module", "store", "wav", "lock", "pr7_catalog", "mcache", "work", "report"):
        ap.add_argument("--" + k.replace("_", "-"), dest=k, required=True)
    a = ap.parse_args()
    lock = json.load(open(a.lock, encoding="utf-8"))
    V15, ENFA, V16 = (p["package_id"] for p in lock["packs"])
    ver = {p["package_id"]: p["package_version"] for p in lock["packs"]}

    # P01 pinned identities: fetched files == lock == frozen PR #7 catalogue (independent hashing)
    cat = json.load(open(a.pr7_catalog, encoding="utf-8"))
    cat_hashes = set(re.findall(r'"([0-9a-f]{64})"', json.dumps(cat)))
    errs = []
    for p in lock["packs"]:
        for f in p["files"]:
            fp = os.path.join(a.mcache, p["package_id"], f["name"])
            h = sha(fp) if os.path.exists(fp) else "missing"
            if h != f["sha256"] or os.path.getsize(fp) != f["bytes"]:
                errs.append(f"{p['package_id']}/{f['name']} sha {h[:12]} size mismatch vs lock")
            if f["sha256"] not in cat_hashes:
                errs.append(f"{p['package_id']}/{f['name']} not in PR #7 catalogue")
        rev = p["source"]["revision"]
        if rev not in json.dumps(cat):
            errs.append(f"{p['package_id']} revision {rev} not in PR #7 catalogue")
    rec("P01", "PASS" if not errs else "FAIL", "model files: SHA-256/size = models.lock = frozen PR #7 catalogue (03a0212); upstream revisions pinned",
        "; ".join(errs) or f"{sum(len(p['files']) for p in lock['packs'])} files verified")

    # installed store copy: pinned packs only, and their installed payload hashes
    work = os.path.abspath(a.work)
    shutil.rmtree(work, ignore_errors=True)
    good = os.path.join(work, "good")
    for p in lock["packs"]:
        shutil.copytree(os.path.join(a.store, "store", p["package_id"], p["package_version"]),
                        os.path.join(good, "store", p["package_id"], p["package_version"]))
    errs = []
    for p in lock["packs"]:
        d = os.path.join(good, "store", p["package_id"], p["package_version"])
        m = json.load(open(os.path.join(d, "manifest.json"), encoding="utf-8"))
        inv = {f["path"]: f for f in m["files"]}
        for f in p["files"]:
            e = inv.get(f["name"])
            if not e or e["sha256"] != f["sha256"] or sha(os.path.join(d, "payload", f["name"])) != f["sha256"]:
                errs.append(f"{p['package_id']}/{f['name']}")
        if m.get("kind") != "asr-model" or m.get("signing_class") != "model":
            errs.append(f"{p['package_id']} kind/signing_class {m.get('kind')}/{m.get('signing_class')}")
        if not any(dd.get("id") == "module.asr" for dd in m.get("dependencies", [])):
            errs.append(f"{p['package_id']} has no dependency on module.asr")
        exe = [x for x in inv if x.lower().endswith((".dll", ".exe", ".so", ".dylib", ".bat", ".ps1", ".cmd"))]
        if exe:
            errs.append(f"{p['package_id']} executable payload {exe}")
    rec("P02", "PASS" if not errs else "FAIL", "installed model packs: signed inventory hashes = lock = payload bytes; class model, data only", "; ".join(errs))

    rc, listed, first = run(a, good, V15)
    rec("P03", "PASS" if rc == 0 and set(listed) == {(k, v) for k, v in ver.items()} else "FAIL", "control: clean store, v1.5 transcribes, exactly the 3 pinned packs listed",
        f"rc {rc}; listed {listed}")

    cases = []

    def case(cid, title, mutate, model, want, listed_expect=None, lang="fa"):
        st = os.path.join(work, cid)
        shutil.copytree(good, st)
        target = mutate(st)
        rc, listed, first = run(a, st, model, lang)
        ok = rc in want if isinstance(want, (list, tuple, set)) else rc == want
        if listed_expect is not None:
            ok = ok and listed_expect(listed)
        rec(cid, "PASS" if ok else "FAIL", title, f"rc {rc} (want {want}); listed {sorted(listed)}; {first[:160]}")

    v15dir = lambda st: os.path.join(st, "store", V15, ver[V15])
    tzf15 = lock["packs"][0]["asr_file"]
    tzf16 = lock["packs"][2]["asr_file"]

    def swapped(st):
        # same byte size, different (valid) model: only a hash check can tell
        d = v15dir(st)
        src = os.path.join(st, "store", V16, ver[V16], "payload", tzf16)
        assert os.path.getsize(src) == os.path.getsize(os.path.join(d, "payload", tzf15))
        shutil.copyfile(src, os.path.join(d, "payload", tzf15))
    case("P10", "v1.5 model file replaced by the equal-size v1.6 weights", swapped, V15, -5)

    def hash_edit(st):
        d = v15dir(st)
        m = json.load(open(os.path.join(d, "manifest.json"), encoding="utf-8"))
        for f in m["files"]:
            if f["path"] == tzf15:
                f["sha256"] = "0" * 64
        save_m(d, m)
    case("P11", "manifest inventory hash edited (installed image tampered after install)", hash_edit, V15, -5)

    def traversal(st):
        d, m = clone(good, st, V15, ver[V15], "bb.asr.qa.traversal", "0.0.1")
        m["files"].append({"path": "../../../evil.txt", "sha256": "0" * 64, "bytes": 1})
        save_m(d, m)
    case("P12", "pack inventory with a ../ path", traversal, "bb.asr.qa.traversal", [-4, -9, -1],
         lambda l: all(x[0] != "bb.asr.qa.traversal" for x in l))

    def desc_unlisted(st):
        d, m = clone(good, st, V15, ver[V15], "bb.asr.qa.unlisted-model", "0.0.1")
        m["files"] = [f for f in m["files"] if f["path"] != tzf15]
        save_m(d, m)
    case("P13", "descriptor names a model file absent from the signed inventory", desc_unlisted, "bb.asr.qa.unlisted-model", -4,
         lambda l: all(x[0] != "bb.asr.qa.unlisted-model" for x in l))

    def bad_json(st):
        d = os.path.join(st, "store", "bb.asr.qa.broken-json", "0.0.1")
        os.makedirs(os.path.join(d, "payload"))
        open(os.path.join(d, "manifest.json"), "w").write("{ not json")
    case("P14", "an unrelated broken manifest.json in the store does not affect other packs", bad_json, V15, 0,
         lambda l: {(k, v) for k, v in ver.items()} <= set(l))

    def no_desc(st):
        d, m = clone(good, st, V15, ver[V15], "bb.asr.qa.no-descriptor", "0.0.1")
        os.remove(os.path.join(d, "payload", "bb-asr-model.json"))
    case("P15", "asr-model package without its engine descriptor", no_desc, "bb.asr.qa.no-descriptor", -24)

    def newer_corrupt(st):
        d, m = clone(good, st, V15, ver[V15], V15, "1.5.1")
        p = os.path.join(d, "payload", tzf15)
        b = bytearray(open(p, "rb").read())
        b[1000] ^= 0x55
        open(p, "wb").write(bytes(b))
    case("P16", "a corrupt newer version (1.5.1) beside the valid 1.5.0: selection + verification", newer_corrupt, V15, [-5, 0])

    def extra_dll(st):
        d = v15dir(st)
        open(os.path.join(d, "payload", "evil.dll"), "wb").write(b"MZ" + b"\0" * 62)
    case("P17", "unlisted extra file in an installed payload (engine ignores; PM class rules own this)", extra_dll, V15, [0, -5, -9])

    def zero_threads(st):
        d = v15dir(st)
        p = os.path.join(d, "payload", "bb-asr-model.json")
        j = json.load(open(p, encoding="utf-8"))
        j["decode"] = {"beam": 10_000, "threads": 10_000}
        raw = (json.dumps(j, indent=1, ensure_ascii=False) + "\n").encode()
        open(p, "wb").write(raw)
        m = json.load(open(os.path.join(d, "manifest.json"), encoding="utf-8"))
        for f in m["files"]:
            if f["path"] == "bb-asr-model.json":
                f["sha256"], f["bytes"] = hashlib.sha256(raw).hexdigest(), len(raw)
        save_m(d, m)
    case("P18", "descriptor decode beam/threads 10000 (clamped, no resource blow-up)", zero_threads, V15, 0)

    case("P19", "language 'auto' on the en-fa fallback", lambda st: None, ENFA, 0, lang="auto")
    case("P20", "no packages root content (empty store)", lambda st: shutil.rmtree(os.path.join(st, "store")), V15, -24, lambda l: l == [])

    s = {"PASS": 0, "FAIL": 0, "INFO": 0}
    for r in R:
        s[r["status"]] += 1
    json.dump({"summary": s, "results": R}, open(a.report, "w", encoding="utf-8"), indent=1, ensure_ascii=False)
    print(f"qa_pkg: {s['PASS']} PASS, {s['FAIL']} FAIL")
    sys.exit(1 if s["FAIL"] else 0)


if __name__ == "__main__":
    main()
