#!/usr/bin/env python3
"""PH06-J-QA02 (QA-owned): exhaustive per-code-point tokenizer cases. Every Unicode scalar value U+0001..U+10FFFF except
the surrogates and U+0020 (the word separator), assigned or not, appears once as a word of its own and once between a
Persian and a Latin letter ("ک" + cp + "a"). 64 code points per case.
  qa_allcp_cases.py OUT.jsonl"""
import json, sys
cps = [c for c in range(1, 0x110000) if not (0xD800 <= c <= 0xDFFF) and c != 0x20]
with open(sys.argv[1], "w", encoding="utf-8") as f:
    for k in range(0, len(cps), 64):
        g = cps[k:k + 64]
        words = [chr(c) for c in g] + ["\u06a9" + chr(c) + "a" for c in g]
        f.write(json.dumps({"id": "cp-%06X" % g[0], "cat": "allcp", "text": " ".join(words)}, ensure_ascii=False) + "\n")
print(json.dumps({"code_points": len(cps), "cases": (len(cps) + 63) // 64}))
