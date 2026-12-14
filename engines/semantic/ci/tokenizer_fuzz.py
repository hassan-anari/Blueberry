#!/usr/bin/env python3
"""PH06-J02 R1: deterministic differential fuzz of the native tokenizer against the pinned upstream tokenizer.
Generates N cases (fixed seed) mixing code points from every class the normaliser table distinguishes (removed,
reorder barriers, isolated CJK, mapped incl. NFD/lowercase/Hangul, punctuation, separators, retained non-starters with
their combining classes) with Persian/Latin text, then compares `bbsem tokenize` with the upstream reference.
  tokenizer_fuzz.py gen TABLE.h N OUT_CASES.jsonl
  tokenizer_fuzz.py ref TOKENIZER.json CASES.jsonl OUT_REF.jsonl
  tokenizer_fuzz.py cmp CASES.jsonl REF.jsonl NATIVE.jsonl          exit 1 on any mismatch"""
import json, random, re, sys

def table_codepoints(h):
    txt = open(h, encoding="utf-8").read(); pools = {}
    for name in ("BN_DEL", "BN_BAR", "BN_ISO", "BN_PUN", "BN_SPC"):
        m = re.search(r"static const uint32_t %s\[\]\[2\] = \{(.*?)\};" % name, txt, re.S)
        rs = [(int(a, 16), int(b, 16)) for a, b in re.findall(r"\{0x([0-9A-F]+), 0x([0-9A-F]+)\}", m.group(1))]
        pools[name] = rs
    m = re.search(r"BN_MAP\[\] = \{(.*?)\};", txt, re.S); pools["BN_MAP"] = [(int(a, 16), int(a, 16)) for a in re.findall(r"\{0x([0-9A-F]+), \d+, \d+\}", m.group(1))]
    m = re.search(r"BN_CCC\[\] = \{(.*?)\};", txt, re.S); pools["BN_CCC"] = [(int(a, 16), int(a, 16)) for a in re.findall(r"\{0x([0-9A-F]+), \d+\}", m.group(1))]
    return pools

def pick(rng, rs):
    a, b = rs[rng.randrange(len(rs))]
    c = rng.randint(a, min(b, a + 4096))
    return chr(c) if not 0xD800 <= c <= 0xDFFF else "x"

def gen(h, n, out):
    rng = random.Random(20261209); pools = table_codepoints(h)
    base = list("سلامکتابمیخواهمبرویدabcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789۰۱۲۳٤٥كيىة") + ["\u200c", "ه\u200cها", "é", "Ö", "ß", "İ", "Σ", "ǅ"]
    weights = [("base", 10), ("BN_MAP", 4), ("BN_CCC", 3), ("BN_DEL", 2), ("BN_BAR", 2), ("BN_PUN", 2), ("BN_ISO", 1), ("BN_SPC", 1)]
    with open(out, "w", encoding="utf-8") as f:
        for i in range(n):
            words = []
            for _ in range(rng.randint(1, 8)):
                w = ""
                for _ in range(rng.randint(1, 12)):
                    k = rng.choices([k for k, _ in weights], [x for _, x in weights])[0]
                    w += rng.choice(base) if k == "base" else pick(rng, pools[k])
                w = w.replace(" ", "")
                if w: words.append(w)
            if rng.random() < 0.02: words.append("ب" * rng.choice([99, 100, 101]))
            f.write(json.dumps({"id": f"fz{i:05d}", "cat": "fuzz", "text": " ".join(words)}, ensure_ascii=False) + "\n")

def ref(tok, cases, out):
    from tokenizers import Tokenizer
    tk = Tokenizer.from_file(tok); tk.no_truncation(); tk.no_padding()
    with open(out, "w", encoding="utf-8") as o:
        for l in open(cases, encoding="utf-8"):
            r = json.loads(l); w = [x for x in r["text"].split(" ") if x]
            e = tk.encode(w, is_pretokenized=True)
            o.write(json.dumps({"id": r["id"], "input_ids": e.ids, "word_ids": [-1 if x is None else x for x in e.word_ids]}) + "\n")

def cmp(cases, r, n):
    R = {j["id"]: j for j in map(json.loads, open(r, encoding="utf-8"))}
    N = {j["id"]: j for j in map(json.loads, open(n, encoding="utf-8"))}
    C = [json.loads(l) for l in open(cases, encoding="utf-8")]
    bad = [c["id"] for c in C if N.get(c["id"]) is None or (N[c["id"]]["input_ids"], N[c["id"]]["word_ids"]) != (R[c["id"]]["input_ids"], R[c["id"]]["word_ids"])]
    print(json.dumps({"cases": len(C), "identical": len(C) - len(bad), "mismatch": bad[:10],
                      "examples": [ascii(next(c["text"] for c in C if c["id"] == b))[:200] for b in bad[:3]]}))
    sys.exit(1 if bad else 0)

if __name__ == "__main__":
    {"gen": lambda: gen(sys.argv[2], int(sys.argv[3]), sys.argv[4]), "ref": lambda: ref(sys.argv[2], sys.argv[3], sys.argv[4]),
     "cmp": lambda: cmp(sys.argv[2], sys.argv[3], sys.argv[4])}[sys.argv[1]]()
