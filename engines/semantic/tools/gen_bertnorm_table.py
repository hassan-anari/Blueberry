#!/usr/bin/env python3
"""PH06-J02 R1: generate src/bbsem_bertnorm_table.h from the PINNED upstream tokenizer by exhaustive probing.

The table is not hand-written: every Unicode scalar value U+0000..U+10FFFF (surrogates excluded) is passed through the
upstream normaliser (tokenizer.json `normalizer`) and the upstream pre-tokeniser (`pre_tokenizer`) of the pinned HF
`tokenizers` library, and the observed behaviour is recorded:
  DEL  code points the normaliser removes (clean_text controls/U+0000/U+FFFD, nonspacing marks after NFD, ...)
  BAR  removed code points that still block NFD canonical reordering (class-0 nonspacing marks)
  ISO  code points the normaliser isolates with spaces (handle_chinese_chars), with their inner mapping in MAP
  MAP  code points whose normalised form differs (whitespace -> ' ', NFD + accent strip + lowercase, ...)
  PUN  code points the pre-tokeniser splits off as single-character pre-tokens (BERT punctuation)
  SPC  code points the pre-tokeniser treats as separators (whitespace, removed)
Hangul syllables are decomposed algorithmically in C (Unicode 3.12); the generator asserts the library does exactly that
for all 11 172 syllables, so they are not tabulated.

Normalisation is applied per code point and BertNormalizer is a per-character pipeline (clean_text filter+map, chinese
padding, NFD, Mn filter, per-char lowercase); the only cross-character step is NFD canonical reordering, which can only
move characters with a non-zero combining class. The generator records every RETAINED character with a non-zero
canonical combining class (CCC) so the C side can apply the same stable reordering, and verifies it against the library.

Usage:
  gen_bertnorm_table.py TOKENIZER.json OUT.h            generate
  gen_bertnorm_table.py TOKENIZER.json OUT.h --check    regenerate in memory and require byte equality with OUT.h
The tokenizer.json SHA-256 must equal the pin in model/PIN.txt (7ee3c3a8...39c1)."""
import hashlib, sys, unicodedata
import tokenizers
from tokenizers import Tokenizer

PIN_TOKENIZER_JSON = "7ee3c3a8ef6fa2772f58c302dcf621f69349a4c0a397aab949f029bff9a739c1"
PIN_TOKENIZERS_VERSION = "0.23.3"

def ranges(cps):
    out = []
    for c in sorted(cps):
        if out and out[-1][1] == c - 1: out[-1][1] = c
        else: out.append([c, c])
    return out

def hangul_nfd(cp):
    s = cp - 0xAC00
    l, v, t = 0x1100 + s // 588, 0x1161 + (s % 588) // 28, 0x11A7 + s % 28
    return chr(l) + chr(v) + (chr(t) if t != 0x11A7 else "")

def build(tok_path):
    raw = open(tok_path, "rb").read()
    h = hashlib.sha256(raw).hexdigest()
    if h != PIN_TOKENIZER_JSON: sys.exit(f"tokenizer.json sha256 {h} is not the pinned {PIN_TOKENIZER_JSON}")
    if tokenizers.__version__ != PIN_TOKENIZERS_VERSION: sys.exit(f"tokenizers {tokenizers.__version__} is not the pinned {PIN_TOKENIZERS_VERSION}")
    tk = Tokenizer.from_file(tok_path)
    N, P = tk.normalizer, tk.pre_tokenizer
    dele, iso, maps, pun, spc = [], [], {}, [], []
    for cp in range(0x110000):
        if 0xD800 <= cp <= 0xDFFF: continue
        ch = chr(cp)
        o = N.normalize_str(ch)
        if 0xAC00 <= cp <= 0xD7A3:
            assert o == hangul_nfd(cp), (hex(cp), o)
        elif o == "":
            dele.append(cp)
        elif o != ch:
            if len(o) >= 3 and o[0] == " " and o[-1] == " " and not o[1:-1].isspace() and " " not in o[1:-1]:
                iso.append(cp)
                if o[1:-1] != ch: maps[cp] = o[1:-1]
            else:
                maps[cp] = o
        # pre-tokeniser class of the raw character (applies to normalised text characters)
        pt = [p for p, _ in P.pre_tokenize_str("a" + ch + "a")]
        if pt == ["a", "a"]: spc.append(cp)
        elif pt == ["a", ch, "a"]: pun.append(cp)
        else: assert pt == ["a" + ch + "a"], (hex(cp), pt)
    # retained characters with non-zero canonical combining class: verify the library reorders them like NFD
    # library canonical combining class of retained non-starters: the normalisation tables inside the library may be
    # older than Python's unicodedata, so the class is inferred from the library itself (unicodedata value or 0) and
    # the pairwise reordering model is then verified exhaustively against the library.
    cand = []
    for cp in range(0x110000):
        if 0xD800 <= cp <= 0xDFFF or unicodedata.combining(chr(cp)) == 0: continue
        if N.normalize_str("a" + chr(cp)) != "a": cand.append(cp)
    n1 = {x: N.normalize_str(chr(x)) for x in cand}
    swaps = set()
    for x in cand:
        for y in cand:
            if x == y: continue
            o = N.normalize_str("a" + chr(x) + chr(y))
            if o == "a" + n1[y] + n1[x] and n1[x] + n1[y] != n1[y] + n1[x]: swaps.add((x, y))
            elif o != "a" + n1[x] + n1[y]: sys.exit(f"unexpected pair output U+{x:04X} U+{y:04X}: {o!r}")
    involved = {c for p in swaps for c in p}
    lib = {x: (unicodedata.combining(chr(x)) if x in involved else 0) for x in cand}  # never reordered -> class 0
    for x in cand:  # exhaustive verification of the pairwise canonical-ordering model
        for y in cand:
            if x != y and ((x, y) in swaps) != (lib[x] > lib[y] > 0):
                sys.exit(f"reorder model mismatch U+{x:04X}({lib[x]}) U+{y:04X}({lib[y]})")
    keep = [(x, lib[x]) for x in cand if lib[x]]
    # removed characters that still block canonical reordering: nonspacing marks with class 0 are stripped AFTER NFD
    # (clean_text removals happen before NFD and never block). Probe: U+1D16D (class 226) . c . U+1D165 (class 216).
    X, Y = 0x1D16D, 0x1D165
    assert lib.get(X) == 226 and lib.get(Y) == 216
    bar = []
    for cp in dele:
        o = N.normalize_str("a" + chr(X) + chr(cp) + chr(Y))
        if o == "a" + chr(X) + chr(Y): bar.append(cp)
        elif o != "a" + chr(Y) + chr(X): sys.exit(f"unexpected barrier probe U+{cp:04X}: {o!r}")
    ccc = dict(keep)
    def predict(cp):  # C-side model for x . cp . y
        out = list(maps.get(cp, chr(cp)))
        if cp in iso_set: out = [" "] + out + [" "]
        seq = [chr(X)] + out + [chr(Y)]
        # stable sort runs of non-zero class
        res, run = [], []
        for ch in seq:
            k = ccc.get(ord(ch), 0)
            if k: run.append(ch)
            else: res += sorted(run, key=lambda c: ccc[ord(c)]); run = []; res.append(ch)
        res += sorted(run, key=lambda c: ccc[ord(c)])
        return "a" + "".join(res)
    iso_set = set(iso)
    for cp in list(maps) + iso:
        o = N.normalize_str("a" + chr(X) + chr(cp) + chr(Y))
        if o != predict(cp): sys.exit(f"reorder model mismatch for mapped U+{cp:04X}: {o!r} vs {predict(cp)!r}")
    return h, dele, iso, maps, pun, spc, keep, bar

def emit(h, dele, iso, maps, pun, spc, keep, bar):
    L = []
    L.append("/* GENERATED by engines/semantic/tools/gen_bertnorm_table.py - DO NOT EDIT.")
    L.append(f" * Source: pinned upstream tokenizer.json sha256 {h} (ShenavaSanj-v1.0 @ c1f2c77),")
    L.append(f" * HF tokenizers {PIN_TOKENIZERS_VERSION}: BertNormalizer(clean_text, handle_chinese_chars, strip_accents=lowercase, lowercase)")
    L.append(" * + BertPreTokenizer, probed exhaustively over U+0000..U+10FFFF (surrogates excluded). Hangul: algorithmic. */")
    L.append("#ifndef BBSEM_BERTNORM_TABLE_H\n#define BBSEM_BERTNORM_TABLE_H\n#include <stdint.h>")
    L.append(f'#define BBSEM_BERTNORM_SOURCE "tokenizers-{PIN_TOKENIZERS_VERSION}/tokenizer.json-{h[:12]}"')
    def rng(name, cps):
        r = ranges(cps)
        L.append(f"static const uint32_t {name}[][2] = {{")
        for i in range(0, len(r), 6):
            L.append("    " + " ".join(f"{{0x{a:X}, 0x{b:X}}}," for a, b in r[i:i + 6]))
        L.append("};")
        L.append(f"#define {name}_N {len(r)}")
    rng("BN_DEL", dele); rng("BN_BAR", bar); rng("BN_ISO", iso); rng("BN_PUN", pun); rng("BN_SPC", spc)
    blob = bytearray(); ent = []
    for cp in sorted(maps):
        b = maps[cp].encode("utf-8"); ent.append((cp, len(blob), len(b))); blob += b
    L.append("static const struct { uint32_t cp; uint32_t off; uint8_t len; } BN_MAP[] = {")
    for i in range(0, len(ent), 6):
        L.append("    " + " ".join(f"{{0x{c:X}, {o}, {n}}}," for c, o, n in ent[i:i + 6]))
    L.append("};")
    L.append(f"#define BN_MAP_N {len(ent)}")
    L.append("static const unsigned char BN_BLOB[] = {")
    for i in range(0, len(blob), 24):
        L.append("    " + "".join(f"{x}," for x in blob[i:i + 24]))
    L.append("};")
    L.append("static const struct { uint32_t cp; uint8_t ccc; } BN_CCC[] = {")
    for i in range(0, len(keep), 8):
        L.append("    " + " ".join(f"{{0x{c:X}, {k}}}," for c, k in keep[i:i + 8]))
    if not keep: L.append("    {0, 0}")
    L.append("};")
    L.append(f"#define BN_CCC_N {len(keep)}")
    L.append("#endif")
    return "\n".join(L) + "\n"

if __name__ == "__main__":
    text = emit(*build(sys.argv[1]))
    if "--check" in sys.argv:
        cur = open(sys.argv[2], encoding="utf-8").read()
        if cur != text: sys.exit(f"FAIL {sys.argv[2]} differs from the table regenerated from the pinned tokenizer")
        print(f"PASS {sys.argv[2]} equals the table regenerated from the pinned tokenizer")
    else:
        open(sys.argv[2], "w", encoding="utf-8", newline="\n").write(text)
        print(f"wrote {sys.argv[2]} ({len(text)} bytes)")
