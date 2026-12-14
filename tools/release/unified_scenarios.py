#!/usr/bin/env python3
"""PH09-REL-INT01 unified engineering installation verification (engineering-unified TEST-TRUST configuration).

usage: unified_scenarios.py --bundle-n DIR --bundle-n1 DIR --eng DIR --pkg-test EXE --inapp-test EXE --fixture DIR
                            --work DIR --report FILE [--core-bundle DIR] [--gui]

Runs against REAL bundles of the integrated engineering configuration (-DBB_ENG_DIRECTOR_STUDIO=ON
-DBB_ENG_MEDIA_WORKFLOW=ON -DBB_ENG_SUBTITLE_STUDIO=ON, trust engineering-test-trust) in an isolated per-user root. The
optional packages are the accepted identities acquired by the owner procedure (tools/release/acquire_installer_packages.py:
Draft Releases through packaging/distribution/recovery, never an Actions artifact) into --eng (an engineering/ folder
outside the installation and the data root): Director 0.8.2 + packs 1.0.1, runtime.ffmpeg-min 8.1.4-bb.4,
module.media 1.1.1, module.asr 1.1.0, font.base 1.0.0, bb.tpl.core 1.0.0, bb.subtitle 1.1.0 (never rebuilt or re-issued):
  U1 clean per-user installation         U2 explicit engineering-test-trust identity (and cross-trust refusal)
  U3 core-only bundle                    U4 optional packages through the EXISTING package manager (installed core)
  U5 package integrity                   U6 launch + module availability (director_view@1, media@1, asr@1, subtitle@1)
  U7 in-app update, repair, rollback     U8 user workspaces preserved     U9 uninstall boundary
  U10 (BB-PRODUCT-INT06, with --sem) optional Semantic set installed and removed by the product's own installer on the
      installed core: the issued FP32 engineering engine bb.subtitle 1.2.0-eng.1 + runtime.semantic-ort 1.32.0-bb.2
      (acquired by tools/release/acquire_semantic_optional.py from the restricted drafts) + the FAKE fixture model
      (no weights); subtitle@1 from the FP32 engine, then removal re-activates 1.1.0. Not FP32 inference acceptance.
Exit 1 when any check FAILs."""
import argparse, json, os, shutil, subprocess, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import install_scenarios as S  # noqa: E402  (shared Env, checks, fixtures)

WIN, EXE = S.WIN, S.EXE
check, not_run = S.check, S.not_run


def run_pkg(env, exe, mode, kit):
    rc, out = env.run(os.path.abspath(exe), mode, env.data, os.path.abspath(kit), timeout=900)
    cases = [l for l in out.splitlines() if l.startswith("CASE ")]
    fails = [l for l in cases if " FAIL " in l]
    return rc, out, cases, fails


def main():
    ap = argparse.ArgumentParser()
    for k in ("--bundle-n", "--bundle-n1", "--eng", "--pkg-test", "--inapp-test", "--fixture", "--work", "--report"):
        ap.add_argument(k, required=True)
    ap.add_argument("--core-bundle", default="")
    ap.add_argument("--gui", action="store_true")
    ap.add_argument("--sem", default="", help="BB-PRODUCT-INT06: folder with the acquired optional Semantic set + fixture model")
    ap.add_argument("--sem-engine", default="", help="manifest SHA-256 of bb.subtitle 1.2.0-eng.1 (releases.v1.json)")
    a = ap.parse_args()
    bn, bn1 = os.path.abspath(a.bundle_n), os.path.abspath(a.bundle_n1)
    work = os.path.abspath(a.work)
    os.makedirs(work, exist_ok=True)
    mn = json.load(open(os.path.join(bn, "release-manifest.json")))
    vn, vn1 = mn["version"], json.load(open(os.path.join(bn1, "release-manifest.json")))["version"]
    gui = a.gui and WIN

    # U2 identity of the bundle (before anything is installed)
    zips = [f for f in os.listdir(os.path.dirname(bn)) if f.endswith("-setup.zip")]
    inst_txt = open(os.path.join(bn, "INSTALL.txt"), encoding="utf-8").read()
    check("U2.bundle_labelled_test_trust", mn.get("trust") == "engineering-test-trust" and mn.get("channel") == "engineering" and mn.get("production") is False
          and mn.get("release") is False and "TEST-TRUST" in mn.get("label", "") and "TEST-TRUST" in inst_txt and any("eng-testtrust-setup.zip" in z for z in zips)
          and mn.get("coordination") == "install.lock/1",
          f"trust={mn.get('trust')} channel={mn.get('channel')} label={mn.get('label')} zips={zips}")
    # U3 core only: no engine, model or GPU file in the bundle
    r = subprocess.run([sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), "bbrel.py"), "check-core", bn,
                        "--report", os.path.join(work, "unified-core-only.json")], capture_output=True, text=True)
    check("U3.core_only_bundle", r.returncode == 0, (r.stdout or r.stderr).strip()[-200:])
    if a.core_bundle:
        x = S.Env(work, "u-cross")
        rc, out = x.setup(os.path.abspath(a.core_bundle), "install", "--source", bn)
        check("U2.unsigned_setup_refuses_test_trust_bundle", rc == 3 and "stage=trust" in out and not os.path.exists(os.path.join(x.prefix, "versions")),
              f"exit={rc}")
    else:
        not_run("U2.unsigned_setup_refuses_test_trust_bundle", "no --core-bundle")

    eng = os.path.abspath(a.eng)
    u = S.Env(work, "unified")
    check("U4.acquired_folder_outside_installation_and_data", not eng.startswith(u.prefix) and not eng.startswith(u.data), eng)
    fx = S.seed_user_data(u)
    # U1 clean per-user installation
    rc, out = u.setup(bn, "install")
    act = u.activation() or {}
    rec = json.load(open(os.path.join(u.prefix, "install.json"))) if os.path.exists(os.path.join(u.prefix, "install.json")) else {}
    check("U1.clean_per_user_install", rc == 0 and act.get("current") == vn and u.prefix.startswith(u.lad), f"exit={rc} prefix={u.prefix}")
    check("U2.receipt_trust_is_test_trust", rec.get("trust") == "engineering-test-trust" and rec.get("channel") == "engineering", f"receipt trust={rec.get('trust')}")
    rc_b, out_b = u.launcher("--build-info")
    try:
        bi = json.loads(out_b.strip().splitlines()[-1])
    except Exception:
        bi = {}
    rc_v, out_v = u.setup(bn, "--version")
    check("U2.runtime_identity_test_trust", rc_b == 0 and bi.get("trust") == "engineering-test-trust" and bi.get("dist_channel") == "engineering"
          and bi.get("release") is False and "trust=engineering-test-trust" in out_v, f"build-info trust={bi.get('trust')} release={bi.get('release')}; {out_v.strip()}")
    rc_l, out_l = u.launcher("--version")
    check("U6.launch", rc_l == 0 and f"release={vn}" in out_l and "trust=engineering-test-trust" in out_l, out_l.strip()[-80:])

    # U4/U5/U6 optional packages through the existing package manager on the installed core
    rc, out, cases, fails = run_pkg(u, a.pkg_test, "install", a.eng)
    out_install = out
    for l in cases:
        parts = l.split(" ", 3)
        check(parts[1], parts[2] == "PASS", parts[3] if len(parts) > 3 else "")
    check("U4.driver_completed", rc == 0 and len(cases) >= 2 + 2 * 9 + 4, f"exit={rc} cases={len(cases)} failed={len(fails)}")
    rc_d, out_d = u.launcher("--diagnose-packages")
    # the product's own read-only registry diagnosis of the package root the packages were installed into (it reports
    # registry health, not a package list; the list is the driver's PACKAGES line)
    try:
        dg = json.loads(out_d.strip().splitlines()[-1])
    except Exception:
        dg = {}
    check("U5.product_registry_diagnosis_current", rc_d == 0 and dg.get("classification") == "current" and dg.get("blocks_open") is False
          and any(f.get("artifact") == "packages.db" and f.get("class") == "current" for f in dg.get("findings", [])),
          f"exit={rc_d} classification={dg.get('classification')} blocks_open={dg.get('blocks_open')}")
    plist = next((l for l in out_install.splitlines() if l.startswith("PACKAGES ")), "")
    want = ("bb.director", "bb.materials.core", "bb.assets.interior", "runtime.ffmpeg-min", "module.media", "module.asr", "font.base", "bb.tpl.core", "bb.subtitle")
    check("U5.registry_lists_installed_packages", all(f'"{x}"' in plist for x in want), f"{sum(1 for x in want if chr(34) + x + chr(34) in plist)}/9 listed")
    if a.sem:   # U10 BB-PRODUCT-INT06: optional Semantic installation and removal (before the U8 store snapshot)
        check("U10.semantic_folder_outside_installation_and_data", not os.path.abspath(a.sem).startswith(u.prefix) and not os.path.abspath(a.sem).startswith(u.data), a.sem)
        rc, out = u.run(os.path.abspath(a.pkg_test), "sem", u.data, os.path.abspath(a.eng), os.path.abspath(a.sem), a.sem_engine, timeout=900)
        cases = [l for l in out.splitlines() if l.startswith("CASE U10.")]
        for l in cases:
            parts = l.split(" ", 3)
            check(parts[1], parts[2] == "PASS", parts[3] if len(parts) > 3 else "")
        check("U10.driver_completed", rc == 0 and len(cases) == 6, f"exit={rc} cases={len(cases)}")
        check("U10.installer_bundle_still_core_only", not any(n.startswith(("bb.subtitle-1.2.0", "runtime.semantic-ort", "bb.semantic.")) for n in os.listdir(a.bundle_n)), a.bundle_n)
    pk_before = S.sha_tree(os.path.join(u.data, "packages"))

    # U7 in-app update (existing update manager, test-trust fixture of the SAME configuration)
    fxc = os.path.join(u.base, "fixture")
    shutil.copytree(a.fixture, fxc)
    rc, out = u.run(os.path.abspath(a.inapp_test), fxc, u.prefix, vn, vn1, os.path.join(u.data, "user", "ph09-fixture-workspace"),
                    os.path.join(u.base, "updater-work"), timeout=900)
    a1 = u.activation() or {}
    check("U7.inapp_update_staged", rc == 0 and a1.get("pending") == vn1, f"driver exit={rc} pending={a1.get('pending')}")
    if gui:
        ok, secs, how = S.gui_session(u, lambda: (u.activation() or {}).get("current") == vn1, timeout=120)
        how_c = f"app health check ({secs:.1f}s, {how})"
    else:
        rc2, out2 = u.setup(bn1, "install")
        ok = rc2 == 0
        how_c = f"setup resume-pending exit={rc2}"
    a2 = u.activation() or {}
    check("U7.inapp_update_confirmed", ok and a2.get("current") == vn1 and a2.get("previous") == vn, f"{how_c} {json.dumps(a2)}")
    rc, out, cases, fails = run_pkg(u, a.pkg_test, "check", a.eng)
    check("U7.packages_and_module_after_update", rc == 0 and not fails, f"exit={rc} failed={fails}")
    # repair: damage the current version, reinstall the same bundle
    with open(os.path.join(u.prefix, "versions", vn1, "BUILD_CONFIG.txt"), "a") as fh:
        fh.write("damage\n")
    rc, out = u.setup(bn1, "install")
    st = u.status()
    v1 = next((v for v in st.get("versions", []) if v.get("version") == vn1), {})
    check("U7.repair", rc == 0 and "repairing" in out and v1.get("verified") is True, f"exit={rc} {json.dumps(v1)}")
    rc, out, cases, fails = run_pkg(u, a.pkg_test, "check", a.eng)
    check("U7.packages_and_module_after_repair", rc == 0 and not fails, f"exit={rc} failed={fails}")
    # rollback to the retained known-good version
    rc, out = u.installed_setup("rollback")
    a3 = u.activation() or {}
    rc_l, out_l = u.launcher("--version")
    check("U7.rollback", rc == 0 and a3.get("current") == vn and f"release={vn}" in out_l, f"exit={rc} current={a3.get('current')}")
    rc, out, cases, fails = run_pkg(u, a.pkg_test, "check", a.eng)
    check("U7.packages_and_module_after_rollback", rc == 0 and not fails, f"exit={rc} failed={fails}")
    # U8 user workspaces and installed packages preserved across update, repair and rollback
    pk_after = S.sha_tree(os.path.join(u.data, "packages"))
    store_before = {k: v for k, v in pk_before.items() if k.startswith("store/")}
    store_after = {k: v for k, v in pk_after.items() if k.startswith("store/")}
    check("U8.workspace_preserved", S.fixture_hashes(u) == fx, f"{len(fx)} files")
    check("U8.installed_package_store_preserved", store_before and store_before == store_after, f"{len(store_before)} store files")


    # U9 uninstall: program files + (requested) user data incl. installed packages; nothing else
    rc, out = u.setup(bn1, "uninstall", "--remove-user-data")
    check("U9.uninstall_removes_program_and_requested_data", rc == 0 and not os.path.exists(u.prefix) and not os.path.exists(u.data), f"exit={rc}")

    res = {"versions": {"n": vn, "n1": vn1}, "checks": S.CHECKS,
           "summary": {k: sum(1 for c in S.CHECKS if c["result"] == k) for k in ("PASS", "FAIL", "NOT RUN")}}
    json.dump(res, open(a.report, "w"), indent=2, ensure_ascii=False)
    print(json.dumps(res["summary"]))
    sys.exit(1 if res["summary"]["FAIL"] else 0)


if __name__ == "__main__":
    main()
