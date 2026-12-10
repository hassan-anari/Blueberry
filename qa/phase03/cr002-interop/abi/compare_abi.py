#!/usr/bin/env python3
"""PH03-CR002-QA01 ABI comparison. usage: compare_abi.py abi_expected.json <platform-dir> [<platform-dir> ...]
Each platform dir holds <tree>.json (tree in frozen, base, cand, intc) written by an executed probe.
Checks, per platform: expected sizes/macros/offsets; frozen/older prefixes (every member of the older struct at the same
offset in the newer struct, newer size >= older size); negotiation truth table [0,1] for every member.
Across platforms: every tree JSON identical in structs/macros/negotiation. Prints a markdown table; exit 1 on any FAIL."""
import json, os, sys


def main():
    exp = json.load(open(sys.argv[1]))
    plats = sys.argv[2:]
    data, rows, fails = {}, [], 0

    def rec(plat, check, got, want, src=""):
        nonlocal fails
        ok = got == want
        fails += not ok
        rows.append((plat, check, str(got), str(want), "PASS" if ok else "FAIL", src))

    for pd in plats:
        p = os.path.basename(pd.rstrip("/"))
        data[p] = {t[:-5]: json.load(open(os.path.join(pd, t))) for t in sorted(os.listdir(pd)) if t.endswith(".json")}
        d = data[p]
        for tree in ("cand", "intc"):
            if tree not in d:
                rec(p, f"{tree}: probe present", False, True)
                continue
            e, g = exp[tree], d[tree]
            rec(p, f"{tree}: pointer_bits", g["pointer_bits"], 64)
            for s, (v, src) in e["sizes"].items():
                rec(p, f"{tree}: sizeof({s})", g["structs"].get(s, {}).get("size"), v, src)
            for m, (v, src) in e["macros"].items():
                rec(p, f"{tree}: {m}", g["macros"].get(m), v, src)
            for so, (v, src) in e["offsets"].items():
                s, m = so.split(".")
                rec(p, f"{tree}: offsetof({s}, {m})", g["structs"].get(s, {}).get("members", {}).get(m), v, src)
            bad = sorted(k for k, v in g.get("negotiation", {}).items() if v != [0, 1])
            rec(p, f"{tree}: negotiation truth table ({len(g.get('negotiation', {}))} members, end-1 absent / end present)", bad, [])
        for old, new, s, src in exp["prefix_pairs"]:
            if old not in d or new not in d:
                rec(p, f"prefix {old}->{new} {s}: trees present", False, True)
                continue
            o, n = d[old]["structs"].get(s), d[new]["structs"].get(s)
            if o is None or n is None:
                rec(p, f"prefix {old}->{new} {s}: struct present", False, True)
                continue
            diff = [m for m in o["order"] if n["members"].get(m) != o["members"][m]]
            order_ok = n["order"][:len(o["order"])] == o["order"]
            rec(p, f"prefix {old}({o['size']})->{new}({n['size']}) {s}: members/offsets/order equal, size not smaller",
                (diff, order_ok, n["size"] >= o["size"]), ([], True, True), src)
    if len(plats) > 1:
        ps = list(data)
        for tree in sorted(set.intersection(*[set(data[p]) for p in ps])):
            ref = {k: data[ps[0]][tree][k] for k in ("structs", "macros", "negotiation")}
            for p in ps[1:]:
                cur = {k: data[p][tree][k] for k in ("structs", "macros", "negotiation")}
                rec(f"{ps[0]} vs {p}", f"{tree}: identical layouts, macros and negotiation", cur == ref, True)
    print("| Platform | Check | Got | Expected | Result | Source |\n|---|---|---|---|---|---|")
    for r in rows:
        print("| " + " | ".join(x.replace("|", "\\|") for x in r) + " |")
    print(f"\nABI-QA-SUMMARY checks={len(rows)} fail={fails} platforms={','.join(data)}")
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
