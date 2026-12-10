#!/usr/bin/env python3
"""PH04-AB-M1-QA01 (owner: E-QA) — F-M1-02 cross-language canonical digest parity.

Three canonicalisers, compared byte for byte on the same JSON text:
  QA   an independent RFC 8785 (JCS) implementation written here from the RFC (no server/desktop code)
  SRV  the server's own canonicaliser: blueberry_server.contract.canonical / sha256_of (the reviewed tree)
  C    the desktop's canonicaliser bb_ag_jcs (qa_jcs_driver, built from the reviewed tree)
and the whole LocalActionRequest path: server request_digest vs desktop bb_br_request_parse (qa_jcs_driver --request).

Corpus: the committed golden vectors, hand-written edge cases (Persian / ZWNJ / astral / escapes / controls /
number forms / key order by UTF-16 code units), and a seeded random corpus. JSON-number values outside the IEEE-754
safe-integer range are a documented divergence class (RFC 8785 §3.2.2.3 treats every number as a double).

usage: qa_digest_parity.py --repo <reviewed tree> --driver <qa_jcs_driver> [--out <dir>] [--random N] [--seed S]
exit 0 when no divergence outside the documented class; prints QA PASS/FAIL/FINDING/INFO lines."""
import argparse, hashlib, json, math, os, random, struct, subprocess, sys

RESULTS = []


def q(kind, cid, text):
    RESULTS.append((kind, cid, text))
    print(f"QA {kind} {cid} {text}", flush=True)


# ------------------------------------------------------------------ independent RFC 8785 implementation
def qa_number(x):
    """ECMAScript Number::toString for an IEEE-754 double (RFC 8785 §3.2.2.3), from the shortest round-trip digits."""
    if isinstance(x, bool):
        raise TypeError
    d = float(x)                       # every JSON number is a double in JCS (ints beyond 2^53 round)
    if math.isnan(d) or math.isinf(d):
        raise ValueError("non-finite")
    if d == 0:
        return "0"
    sign = "-" if d < 0 else ""
    d = abs(d)
    # shortest digits that round-trip: Python's repr is the shortest round-trip (David Gay); re-derive digits/exponent
    r = repr(d)
    if "e" in r:
        mant, exp = r.split("e")
        exp = int(exp)
    else:
        mant, exp = r, 0
    if "." in mant:
        ip, fp = mant.split(".")
    else:
        ip, fp = mant, ""
    digits = (ip + fp).lstrip("0")
    lead_zeros = len(ip + fp) - len((ip + fp).lstrip("0"))
    # value = 0.digits * 10^n  with n = len(ip) + exp - lead_zeros
    n = len(ip) + exp - lead_zeros
    digits = digits.rstrip("0") or "0"
    k = len(digits)
    if k <= n <= 21:
        s = digits + "0" * (n - k)
    elif 0 < n <= 21:
        s = digits[:n] + "." + digits[n:]
    elif -6 < n <= 0:
        s = "0." + "0" * (-n) + digits
    else:
        e = n - 1
        s = digits[0] + ("." + digits[1:] if k > 1 else "") + "e" + ("+" if e >= 0 else "-") + str(abs(e))
    return sign + s


def qa_string(s):
    out = ['"']
    for ch in s:
        o = ord(ch)
        if ch == '"':
            out.append('\\"')
        elif ch == "\\":
            out.append("\\\\")
        elif o < 0x20:
            out.append({8: "\\b", 9: "\\t", 10: "\\n", 12: "\\f", 13: "\\r"}.get(o, "\\u%04x" % o))
        elif 0xD800 <= o <= 0xDFFF:
            raise ValueError("lone surrogate")
        else:
            out.append(ch)
    out.append('"')
    return "".join(out)


def utf16_key(k):
    return [struct.unpack(">H", k.encode("utf-16-be")[i:i + 2])[0] for i in range(0, len(k.encode("utf-16-be")), 2)]


def qa_jcs(v):
    if v is None:
        return "null"
    if v is True:
        return "true"
    if v is False:
        return "false"
    if isinstance(v, (int, float)):
        return qa_number(v)
    if isinstance(v, str):
        return qa_string(v)
    if isinstance(v, list):
        return "[" + ",".join(qa_jcs(x) for x in v) + "]"
    if isinstance(v, dict):
        return "{" + ",".join(qa_string(k) + ":" + qa_jcs(v[k]) for k in sorted(v, key=utf16_key)) + "}"
    raise TypeError(type(v))


def parse_exact(text):
    """JSON parse keeping integers as Python int (like the server) and refusing duplicate keys."""
    def hook(pairs):
        d = {}
        for k, val in pairs:
            if k in d:
                raise ValueError("duplicate key")
            d[k] = val
        return d
    return json.loads(text, object_pairs_hook=hook)


# ------------------------------------------------------------------ corpus
def edge_corpus():
    s = []
    add = s.append
    add('{"b":1,"a":2}')
    add('{"\\u20ac":1,"\\r":2,"\\ufb33":3,"1":4,"\\ud83d\\ude00":5,"\\u0080":6,"\\u00f6":7}')   # RFC 8785 §3.2.3 sort example
    add('{"\uff61":1,"\U0001F600":2}')                       # UTF-16 order: surrogate (D83D) before FF61; code points disagree
    add('{"a":"\\u0000\\u001f\\u007f\\u2028\\u2029"}')
    add('{"a":"\\b\\f\\n\\r\\t\\"\\\\/"}')
    add('{"a":"\\ud83d\\ude00 \\u00e9 e\\u0301"}')          # escaped surrogate pair, NFC vs NFD kept as is
    add('{"fa":"زیرنویس","zwnj":"می‌خواهم","mixed":"Plan هفته 7"}')
    add('{"n":[0,-0,0.0,-0.0,1,-1,1.0,1.5,-1.5,1e21,1e20,123456789012345680000,1e-6,1e-7,0.000001,5e-324,1.7976931348623157e308,'
        '0.1,0.2,0.30000000000000004,9007199254740991,-9007199254740991,4.35,2.5e-3,1E3,1e+3,333333333.33333329,1e23]}')
    add('{"nested":{"z":{"y":[{"b":null,"a":true},[],{}]},"a":false}}')
    add('[]')
    add('{}')
    add('"x"')
    add('{"rev":7,"rev_f":7.0,"neg":-7}')
    # documented divergence class: integers outside the safe range (doubles in JCS, exact ints in Python)
    add('{"big":9007199254740993}')
    add('{"big":100000000000000000000000}')
    return s


def rand_str(rng):
    pools = ["abcXYZ019 _-", "هفتهٔزیرنویس‌", "€ö\u0080\u00e9", "\u2028\u2029\u007f", "\U0001F600\U00010348", '\\"/', "\t\n\r\b\f\u0001\u001f"]
    n = rng.randint(0, 8)
    return "".join(rng.choice(rng.choice(pools)) for _ in range(n))


def rand_num(rng):
    c = rng.randint(0, 6)
    if c == 0:
        return rng.randint(-9007199254740991, 9007199254740991)
    if c == 1:
        return rng.randint(-1000, 1000)
    if c == 2:
        return rng.uniform(-1e6, 1e6)
    if c == 3:
        return float(rng.choice(["1e-7", "1e21", "1e20", "123e-20", "0.1", "5e-324", "1.7976931348623157e308"])) * rng.choice([1, -1])
    if c == 4:
        return struct.unpack("<d", struct.pack("<Q", rng.getrandbits(63)))[0]   # random finite double bits
    if c == 5:
        return rng.random() * 10 ** rng.randint(-30, 30)
    return rng.choice([0, 0.0, -0.0])


def rand_val(rng, depth=0):
    c = rng.randint(0, 9 if depth < 4 else 4)
    if c == 0:
        return None
    if c == 1:
        return rng.choice([True, False])
    if c in (2, 3):
        v = rand_num(rng)
        if isinstance(v, float) and (math.isnan(v) or math.isinf(v)):
            v = 0.5
        return v
    if c == 4:
        return rand_str(rng)
    if c in (5, 6):
        return [rand_val(rng, depth + 1) for _ in range(rng.randint(0, 4))]
    d = {}
    for _ in range(rng.randint(0, 5)):
        d[rand_str(rng) or "k"] = rand_val(rng, depth + 1)
    return d


def random_corpus(n, seed):
    rng = random.Random(seed)
    out = []
    for _ in range(n):
        v = rand_val(rng)
        # vary the input text form: ASCII-escaped or raw, spaced or compact
        out.append(json.dumps(v, ensure_ascii=rng.choice([True, False]), separators=rng.choice([(",", ":"), (", ", ": ")])))
    return out


def unsafe_int(v):
    if isinstance(v, bool):
        return False
    if isinstance(v, int):
        return abs(v) > 9007199254740991
    if isinstance(v, list):
        return any(unsafe_int(x) for x in v)
    if isinstance(v, dict):
        return any(unsafe_int(x) for x in v.values())
    return False


# ------------------------------------------------------------------ main
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo", required=True)
    ap.add_argument("--driver", required=True)
    ap.add_argument("--out", default="qa-parity")
    ap.add_argument("--random", type=int, default=3000)
    ap.add_argument("--seed", type=int, default=20261210)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    sys.path.insert(0, os.path.join(a.repo, "server"))
    from blueberry_server.contract import canonical as srv_canonical          # noqa: E402
    from blueberry_server.agent.local_actions import request_digest            # noqa: E402

    texts = edge_corpus() + random_corpus(a.random, a.seed)
    p = subprocess.run([a.driver], input="\n".join(texts) + "\n", capture_output=True, text=True, encoding="utf-8")
    c_lines = p.stdout.splitlines()
    if len(c_lines) != len(texts):
        q("FAIL", "DP-00", f"C driver answered {len(c_lines)} lines for {len(texts)} documents")
        return 1
    div, div_unsafe, agree, rows = 0, 0, 0, []
    for i, (t, cl) in enumerate(zip(texts, c_lines)):
        v = parse_exact(t)
        qa = qa_jcs(v).encode("utf-8")
        srv = srv_canonical(v).encode("utf-8")
        cbytes = bytes.fromhex(cl.split(" ", 2)[2]) if cl.startswith("OK ") else None
        csha = cl.split(" ")[1] if cl.startswith("OK ") else None
        ok_c = cbytes == qa and csha == hashlib.sha256(qa).hexdigest()
        ok_s = srv == qa
        if ok_c and ok_s:
            agree += 1
            continue
        cls = "unsafe_integer" if unsafe_int(v) else "other"
        if cls == "unsafe_integer":
            div_unsafe += 1
        else:
            div += 1
        rows.append({"i": i, "class": cls, "input": t, "qa": qa.decode(), "server": srv.decode(),
                     "c": cbytes.decode("utf-8", "replace") if cbytes is not None else None})
    with open(os.path.join(a.out, "parity_divergences.json"), "w", encoding="utf-8") as f:
        json.dump(rows, f, ensure_ascii=False, indent=1)
    q("INFO", "DP-01", f"{len(texts)} documents ({len(edge_corpus())} edge + {a.random} random, seed {a.seed}); "
      f"QA = server = desktop on {agree}")
    q("PASS" if div == 0 else "FAIL", "DP-02", f"divergences outside the documented unsafe-integer class: {div}")
    q("FINDING" if div_unsafe else "PASS", "DP-03",
      f"integers beyond +/-2^53: server keeps exact int text, desktop and RFC 8785 use the double ({div_unsafe} documents)")

    # golden vectors: committed file == server's computation; desktop parse agrees; tamper refused
    gpath = os.path.join(a.repo, "tests/fixtures/agent_bridge/local_action_golden.json")
    g = json.load(open(gpath, encoding="utf-8"))
    reqs = [r["request"] for r in g["requests"]]
    lines = [json.dumps(r, ensure_ascii=False) for r in reqs]
    # independent recomputation of each digest from the identity members (QA canonicaliser)
    ident_keys = ("action_id", "run_id", "scope", "account_id", "device_id", "op", "op_version", "args", "inputs",
                  "catalogue_digest", "policy_version", "expires_at")
    bad = [r["action_id"] for r in reqs
           if hashlib.sha256(qa_jcs({k: r[k] for k in ident_keys}).encode()).hexdigest() != r["digest"]
           or request_digest(r) != r["digest"]]
    q("PASS" if not bad else "FAIL", "DP-04", f"golden: {len(reqs)} request digests = QA JCS = server request_digest (bad: {bad})")
    for name, cat in g["catalogues"].items():
        body = {k: cat[k] for k in ("catalogue_version", "policy_version", "ops")}
        ok = hashlib.sha256(qa_jcs(body).encode()).hexdigest() == cat["digest"]
        q("PASS" if ok else "FAIL", "DP-05", f"golden catalogue {name}: digest = QA JCS of {{catalogue_version, policy_version, ops}}")

    # request path: desktop bb_br_request_parse recomputes the digest from the received members
    variants = []
    for r in reqs:
        variants.append(("as_sent", json.dumps(r, ensure_ascii=False), True))
        variants.append(("ascii_escaped", json.dumps(r, ensure_ascii=True), True))
        variants.append(("reordered_spaced", json.dumps(dict(reversed(list(r.items()))), ensure_ascii=False, indent=2).replace("\n", " "), True))
        t = dict(r, args=dict(r["args"]))
        if "route_id" in t["args"]:
            t["args"]["route_id"] = "HOME-01" if t["args"]["route_id"] != "HOME-01" else "SET-01"
            variants.append(("tampered_route", json.dumps(t, ensure_ascii=False), False))
        for k, val in (("device_id", "99999999-9999-4999-8999-999999999999"), ("account_id", "79999999-7777-4777-8777-777777777777"),
                       ("catalogue_digest", "0" * 64), ("policy_version", "m1.0x"), ("expires_at", "2099-01-01T00:00:00Z"),
                       ("run_id", "55555555-5555-4555-8555-555555555556")):
            variants.append(("tampered_" + k, json.dumps(dict(r, **{k: val}), ensure_ascii=False), False))
        sc = dict(r, scope=dict(r["scope"], brand_id="33333333-3333-4333-8333-333333333334"))
        variants.append(("tampered_scope_brand", json.dumps(sc, ensure_ascii=False), False))
        nd = dict(r, inputs=[{"content_id": "9c8b7a6d-5e4f-4d3c-8b2a-1f0e9d8c7b6a", "rev": 99}])
        variants.append(("tampered_inputs_rev", json.dumps(nd, ensure_ascii=False), False))
    p = subprocess.run([a.driver, "--request"], input="\n".join(v[1] for v in variants) + "\n", capture_output=True, text=True, encoding="utf-8")
    pl = p.stdout.splitlines()
    wrong = []
    for (kind, text, must_ok), line in zip(variants, pl):
        ok = line.startswith("PARSE 0 ")
        if ok != must_ok:
            wrong.append((kind, line))
    q("PASS" if not wrong and len(pl) == len(variants) else "FAIL", "DP-06",
      f"desktop request parse: {len(variants)} variants (as sent / ASCII-escaped / reordered accepted; tampered route, device, "
      f"account, catalogue digest, policy, expiry, run, scope brand, input revision refused): wrong {wrong[:4]}")
    with open(os.path.join(a.out, "parity_summary.json"), "w") as f:
        json.dump({"results": RESULTS}, f, indent=1)
    return 0 if not any(k == "FAIL" for k, _, _ in RESULTS) else 1


if __name__ == "__main__":
    sys.exit(main())
