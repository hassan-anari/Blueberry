#!/usr/bin/env python3
"""PH04-AB-M1-QA02 (owner: E-QA): independent check of the QA-M1-F04 correction (Agent safe-number domain).
For a corpus of boundary and random documents: server `agent.numbers.unsafe_number` (loaded from the reviewed tree by
path, no server deps) and desktop `bb_ag_jcs_sha256_agent` (qa_numdomain_driver) must agree on admit/refuse, and for every
admitted document the desktop digest must equal sha256(QA RFC 8785) (qa_digest_parity.qa_jcs)."""
import hashlib, importlib.util, json, random, subprocess, sys, os
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
from qa_digest_parity import qa_jcs, parse_exact  # QA's own RFC 8785
src, drv = sys.argv[1], sys.argv[2]
spec = importlib.util.spec_from_file_location("numbers_r01", os.path.join(src, "server/blueberry_server/agent/numbers.py"))
mod = importlib.util.module_from_spec(spec); spec.loader.exec_module(mod)
M = 2 ** 53
edge = []
for v in [M - 1, M, M + 1, -(M - 1), -M, -(M + 1), 10 ** 15, 10 ** 16, 9999999999999999, 0, -0, 2 ** 63, -(2 ** 64)]:
    edge.append('{"route_id":"HOME-01","n":%d}' % v)
for t in ["9007199254740991", "9007199254740992", "-9007199254740991", "-9007199254740992", "0009007199254740991",
          "9007199254740991.0", "9007199254740993.0", "1e16", "1E300", "-0", "-0.0", "1.5e-7", "12345678901234567890.5",
          "[9007199254740992]", "{\"a\":{\"b\":[1,2,9007199254740992]}}", "true", "null", "\"9007199254740993\""]:
    edge.append('{"route_id":"HOME-01","n":%s}' % t)
rng = random.Random(20261210)
docs = list(edge)
for _ in range(3000):
    k = rng.choice([rng.randint(-M + 1, M - 1), rng.randint(M, 2 ** 70) * rng.choice([1, -1]), rng.random() * 10 ** rng.randint(-5, 30),
                    rng.randint(-10 ** 6, 10 ** 6)])
    docs.append(json.dumps({"route_id": "HOME-01", "args": {"x": [k, {"y": k}]}}))
out = subprocess.run([drv], input="\n".join(docs) + "\n", capture_output=True, text=True).stdout.split("\n")
bad, adm, ref, inval = [], 0, 0, 0
for d, line in zip(docs, out):
    rc, dg = line.split(" ")
    try:
        s_unsafe = mod.unsafe_number(json.loads(d)) is not None
    except ValueError:
        if rc != "-1": bad.append(("domain", d, "server-invalid-json", rc))
        else: inval += 1
        continue
    d_unsafe = rc == "-2"
    if rc == "-1": bad.append(("desktop-parse", d)); continue
    if s_unsafe != d_unsafe: bad.append(("domain", d, s_unsafe, d_unsafe)); continue
    if d_unsafe: ref += 1; continue
    adm += 1
    exp = hashlib.sha256(qa_jcs(parse_exact(d)).encode()).hexdigest()
    if exp != dg: bad.append(("digest", d))
print(f"QA INFO ND-01 {len(docs)} documents ({len(edge)} boundary + 3000 random): admitted {adm}, refused {ref}, invalid JSON refused by both {inval}")
print(f"QA {'PASS' if not [b for b in bad if b[0]=='domain'] else 'FAIL'} ND-02 server and desktop agree on admit/refuse: disagreements {[b[1:] for b in bad if b[0]=='domain'][:5]}")
print(f"QA {'PASS' if not [b for b in bad if b[0]=='digest'] else 'FAIL'} ND-03 every admitted document: desktop digest = sha256(QA RFC 8785): mismatches {[b[1] for b in bad if b[0]=='digest'][:5]}")
print(f"QA INFO ND-04 desktop parse failures {len([b for b in bad if b[0]=='desktop-parse'])}")
sys.exit(1 if [b for b in bad if b[0] in ('domain','digest')] else 0)
