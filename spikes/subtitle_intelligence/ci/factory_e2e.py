#!/usr/bin/env python3
"""Template Factory acceptance: post-build publication with an unchanged application (CI / owner tooling).

  factory_e2e.py LAB_DIR SOURCE_ROOT OUT_DIR

LAB_DIR is the staged portable Subtitle Lab (bb_subtitle_lab + bbsi + fonts + catalog). For each post-build family
(templates/post_build/<slug>) the sequence is:
  1 build (done before)  2 hash executables  3 import the authored package into a fresh factory workspace
  4 validate  5 render a Persian preview  6 publish to the Lab's test catalog  7 the existing Lab refreshes the catalog
  8 installs  9 customises  10 applies to a caption document  11 exports MP4  12 executable hashes unchanged.
Then versioning: publish gradient-rise 1.1.0, show a project pinned to 1.0.0 still renders identically, activate 1.1.0,
roll back, refuse an in-place republish of 1.0.0, and use installed templates offline (catalog source removed).
Writes OUT/factory_e2e.json; exit code = failures."""
import hashlib, json, os, shutil, subprocess, sys

lab, root, out = sys.argv[1:4]
X = ".exe" if os.name == "nt" else ""
bbsi = os.path.join(lab, "bbsi" + X); app = os.path.join(lab, "bb_subtitle_lab" + X)
os.makedirs(out, exist_ok=True)
res, fails = [], 0
def sha(p): return hashlib.sha256(open(p, "rb").read()).hexdigest()
def run(cmd, env=None, timeout=1800):
    e = dict(os.environ); e.update(env or {})
    p = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=e, timeout=timeout)
    return p.returncode, p.stdout, p.stderr
def check(cid, ok, detail):
    global fails
    res.append({"id": cid, "pass": bool(ok), "detail": detail}); fails += 0 if ok else 1
    print(f"CHECK {cid:<44} {'PASS' if ok else 'FAIL'} {detail}", flush=True)

h0 = {os.path.basename(p): sha(p) for p in (app, bbsi) if os.path.exists(p)}
check("F-02-EXE-HASH-RECORDED", len(h0) == 2, json.dumps(h0))
catalog = os.path.join(lab, "catalog"); library = os.path.join(lab, "templates")
doc = os.path.join(lab, "example", "project.bbcap.json"); media = os.path.join(lab, "example", "fx_main_portrait30.mp4")
asr = os.path.join(lab, "example", "fx_main.asr.json")
dj = json.load(open(doc, encoding="utf-8")); vis = [w for w in dj["words"] if not w.get("deleted")]
TIMES = ",".join(str((vis[i]["start_us"] + vis[i]["end_us"]) // 2000) for i in (1, len(vis) // 2, len(vis) - 2))
ws = os.path.join(out, "factory_ws"); shutil.rmtree(ws, ignore_errors=True); os.makedirs(ws)
fams = ["typewriter-lower-third", "sticker-tilt", "gradient-rise"]
for slug in fams:
    src = os.path.join(root, "templates", "post_build", slug); dst = os.path.join(ws, slug)
    shutil.copytree(src, dst)                                                         # 3 import authored package
    tj = json.load(open(os.path.join(dst, "template.json"), encoding="utf-8")); tid, ver = tj["id"], tj["version"]
    rc, so, se = run([bbsi, "pkg", "manifest", dst]); rc2, so2, se2 = run([bbsi, "validate", os.path.join(dst, "template.json"), "--fonts", os.path.join(lab, "fonts")])
    rc3, so3, se3 = run([bbsi, "pkg", "verify", dst])
    check(f"F-04-VALIDATE {slug}", rc == 0 and rc2 == 0 and rc3 == 0 and "VALID" in so2, so2.strip()[:160] + se2.strip()[:120])
    pv = os.path.join(out, f"preview_{slug}")                                         # 5 Persian preview
    rc, so, se = run([bbsi, "render", doc, os.path.join(dst, "template.json"), pv, "--size", "540x960", "--times", TIMES, "--bg", "gradient", "--fonts", os.path.join(lab, "fonts")])
    lines = [json.loads(l) for l in so.splitlines() if l.startswith("{")]
    check(f"F-05-PREVIEW {slug}", rc == 0 and lines and all(l["words"] > 0 and l["missing_glyphs"] == 0 for l in lines), f"{len(lines)} frames, words={[l['words'] for l in lines]}")
    rc, so, se = run([bbsi, "catalog-build", ws, catalog])                            # 6 publish to the test catalog
    cj = json.load(open(os.path.join(catalog, "catalog.json"), encoding="utf-8"))
    check(f"F-06-PUBLISH {slug}", rc == 0 and any(t["id"] == tid and t["version"] == ver for t in cj["templates"]), so.strip())
    labout = os.path.join(out, f"lab_{slug}")                                         # 7-11 in the existing Lab executable
    rc, so, se = run([app, "--auto", media, asr, labout], env={"BB_LAB_TEMPLATE": f"{tid}@{ver}"})
    aj = json.load(open(os.path.join(labout, "lab_auto.json"), encoding="utf-8")) if os.path.exists(os.path.join(labout, "lab_auto.json")) else {"steps": []}
    st = {s["step"]: s for s in aj["steps"]}
    for k, name in [("catalog_refresh", "F-07-REFRESH"), ("install_template", "F-08-INSTALL"), ("customise_param", "F-09-CUSTOMISE"), ("reload_pinned_template", "F-10-APPLY+PIN"), ("mp4", "F-11-EXPORT-MP4")]:
        s = st.get(k, {}); check(f"{name} {slug}", s.get("ok") is True, s.get("detail", "missing step")[:180])
    proj = json.load(open(os.path.join(labout, "project.bbcap.json"), encoding="utf-8")) if os.path.exists(os.path.join(labout, "project.bbcap.json")) else {}
    pin = proj.get("presentation", proj).get("template", {}) if isinstance(proj.get("presentation", proj), dict) else {}
    check(f"F-10b-PROJECT-PINS-VERSION {slug}", json.dumps(proj).find(f'"{ver}"') >= 0 and json.dumps(proj).find(tid) >= 0, f"{tid}@{ver} recorded in project")
h1 = {os.path.basename(p): sha(p) for p in (app, bbsi)}
check("F-12-EXE-HASH-UNCHANGED", h0 == h1, json.dumps(h1))

# ---- versioning: gradient-rise 1.1.0 (changed default position) published after projects pinned 1.0.0
src = os.path.join(ws, "gradient-rise"); v2 = os.path.join(ws, "gradient-rise-1.1.0"); shutil.copytree(src, v2)
tj = json.load(open(os.path.join(v2, "template.json"), encoding="utf-8")); tj["version"] = "1.1.0"; tj["layout"]["y"] = 0.62
tj["provenance"]["method"] = "ai-assisted"   # 1.1.0 = manual revision of the AI output: default vertical position 0.36 -> 0.62
json.dump(tj, open(os.path.join(v2, "template.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=2)
os.remove(os.path.join(v2, "manifest.json")); run([bbsi, "pkg", "manifest", v2])
rc, so, se = run([bbsi, "catalog-build", ws, catalog])
cj = json.load(open(os.path.join(catalog, "catalog.json"), encoding="utf-8"))
vers = sorted(t["version"] for t in cj["templates"] if t["id"] == "community.gradient-rise")
check("V-01-PUBLISH-NEW-VERSION", rc == 0 and vers == ["1.0.0", "1.1.0"], f"catalog versions {vers}")
pinned = os.path.join(out, "lab_gradient-rise", "project.bbcap.json")
def path_of(v):
    rc, so, se = run([bbsi, "catalog", catalog, library, "path", "community.gradient-rise", v]); return rc, (so.strip().splitlines() or [""])[0]
rc_a, p_old = path_of("1.0.0")
fr_a = os.path.join(out, "pinned_before"); run([bbsi, "render", pinned, p_old, fr_a, "--size", "540x960", "--times", TIMES.split(",")[1], "--fonts", os.path.join(lab, "fonts")])
rc, so, se = run([bbsi, "catalog", catalog, library, "install", "community.gradient-rise", "1.1.0"])
rc2, so2, se2 = run([bbsi, "catalog", catalog, library, "activate", "community.gradient-rise", "1.1.0"])
rc3, p_act = path_of("")
check("V-02-UPDATE-ACTIVATES-1.1.0", rc == 0 and rc2 == 0 and p_act.replace("\\", "/").endswith("1.1.0/template.json"), p_act)
rc_b, p_old2 = path_of("1.0.0")
fr_b = os.path.join(out, "pinned_after"); run([bbsi, "render", pinned, p_old2, fr_b, "--size", "540x960", "--times", TIMES.split(",")[1], "--fonts", os.path.join(lab, "fonts")])
fa_, fb_ = f"{fr_a}_{int(TIMES.split(',')[1]):06d}.png", f"{fr_b}_{int(TIMES.split(',')[1]):06d}.png"
same = os.path.exists(fa_) and os.path.exists(fb_) and sha(fa_) == sha(fb_)
check("V-03-PINNED-PROJECT-UNCHANGED", rc_a == 0 and rc_b == 0 and same, f"project pinned to 1.0.0 renders byte-identical frame after 1.1.0 install+activation")
rc, so, se = run([bbsi, "catalog", catalog, library, "activate", "community.gradient-rise", "1.0.0"]); rc3, p_act = path_of("")
check("V-04-ROLLBACK", rc == 0 and p_act.replace("\\", "/").endswith("1.0.0/template.json"), p_act)
bad = os.path.join(ws, "gradient-rise"); tj0 = json.load(open(os.path.join(bad, "template.json"), encoding="utf-8")); tj0["layout"]["y"] = 0.5
json.dump(tj0, open(os.path.join(bad, "template.json"), "w", encoding="utf-8"), ensure_ascii=False); os.remove(os.path.join(bad, "manifest.json")); run([bbsi, "pkg", "manifest", bad])
rc, so, se = run([bbsi, "catalog-build", ws, catalog])
check("V-05-IMMUTABLE-REPUBLISH-REFUSED", rc != 0 and "immutable" in (so + se), (so + se).strip()[:200])
rc, so, se = run([bbsi, "catalog", catalog, library, "path", "community.gradient-rise", "9.9.9"])
check("V-06-MISSING-VERSION", rc != 0, (so + se).strip()[:160])
off = os.path.join(out, "no_such_catalog"); rc, so, se = run([bbsi, "catalog", off, library, "installed"])
rc2, so2, se2 = run([bbsi, "catalog", off, library, "path", "community.sticker-tilt", ""])
check("V-07-OFFLINE-INSTALLED-USABLE", rc == 0 and "community.sticker-tilt" in so and rc2 == 0, f"{len(so.splitlines())} installed templates usable without the catalog source")
# ---- catalog prototype features (search, categories, preview media, compatibility, installed status, favourites)
def cat(*a):
    rc, so, se = run([bbsi, "catalog", catalog, library, *a]); return [json.loads(l) for l in so.splitlines() if l.startswith("{")]
r1 = cat("search", "sticker"); r2 = cat("search", "", "community"); r3 = cat("list", "--compatible")
check("C-01-SEARCH", any(x.get("id") == "community.sticker-tilt" for x in r1), f"'sticker' -> {[x.get('id') for x in r1 if 'id' in x]}")
check("C-02-CATEGORY", r2 and all(x.get("category") == "community" for x in r2 if "id" in x) and len([x for x in r2 if "id" in x]) >= 4, f"community -> {len([x for x in r2 if 'id' in x])} entries")
check("C-03-PREVIEW-COMPAT-METADATA", all(x.get("preview") and x.get("renderer_min") for x in r3 if "id" in x), f"{len([x for x in r3 if 'id' in x])} compatible entries with preview + renderer_min")
run([bbsi, "catalog", catalog, library, "favorite", "community.gradient-rise", "on"])
r4 = [x for x in cat("search", "gradient-rise") if "id" in x]
check("C-04-INSTALLED-FAVOURITE-STATUS", r4 and all(x["installed"] and x["favorite"] for x in r4) and sum(1 for x in r4 if x["active"]) == 1, json.dumps(r4)[:220])
json.dump({"failures": fails, "checks": res, "exe_sha256_before": h0, "exe_sha256_after": h1}, open(os.path.join(out, "factory_e2e.json"), "w", encoding="utf-8"), indent=1)
print(f"SUMMARY {len(res) - fails} passed, {fails} failed"); sys.exit(fails)
