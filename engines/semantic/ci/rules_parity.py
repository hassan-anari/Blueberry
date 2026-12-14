#!/usr/bin/env python3
"""Rules base-score parity with PR #8 Windows output (run 47663681173) + J2 change report (PH06-J01).
  rules_parity.py PR8_WIN_RULES.jsonl NATIVE_RULES.jsonl   exit 1 if any pr8_base score or tag differs"""
import json, sys
ref = {j["id"]: j for j in map(json.loads, open(sys.argv[1], encoding="utf-8"))}
mine = [json.loads(l) for l in open(sys.argv[2], encoding="utf-8")]
bad = []; changed = 0; words = 0
for m in mine:
    r = ref.get(m["id"])
    if not r or r["words"] != m["words"]: bad.append(m["id"] + ": words"); continue
    words += len(m["words"])
    if any(abs(a - b) > 1e-9 for a, b in zip(m["pr8_base"], r["scores"])): bad.append(m["id"] + ": base score")
    if m["tags"] != r["tags"]: bad.append(m["id"] + ": tags")
    if any(abs(a - b) > 1e-9 for a, b in zip(m["scores"], r["scores"])): changed += 1
print(json.dumps({"examples": len(mine), "words": words, "base_score_and_tag_mismatch": len(bad), "examples_changed_by_documented_J2_rules": changed, "first": bad[:10]}))
sys.exit(1 if bad or len(mine) != len(ref) else 0)
