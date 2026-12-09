#!/usr/bin/env python3
"""PH06-J-QA02 (QA-owned): NEW tokenizer delta cases for the F1 re-check, written for this delta review (independent of
the author's tokenizer_fuzz.py and of QA01's 170 cases, which are re-run unchanged).
  qa_delta_cases.py OUT.jsonl [FP32_SUBSET.jsonl]
Each line {"id","cat","text"}; words = text split on U+0020 (the component's word unit). Deterministic (fixed seed).
Categories:
  ar_marks   every Arabic combining mark / sign (U+0610-061A, 064B-065F, 0670, 06D6-06ED, 08D3-08FF) attached to a
             Persian word, standing alone, and stacked
  ar_letters every code point U+0600-06FF, 0750-077F, 08A0-08C9 alone and inside a Persian word; Persian/Arabic
             yeh/kaf/heh variants, tatweel, ALM
  ar_pres    Arabic presentation forms (FB50-FDFF, FE70-FEFF), chunked
  ws_ctrl    every Zs/Zl/Zp/Cc/Cf code point of the BMP and the SMP tag/format ranges, between and inside Persian words
  marks_any  every Mn/Mc/Me code point of the BMP, attached to Latin and Persian bases
  case_acc   Latin-1/Extended-A/B/Additional, Greek, Cyrillic, Armenian, Georgian upper/lower and accents, special cases
             (I-dot, sharp s, final sigma, Kelvin/Angstrom/Ohm signs, ligatures)
  cjk        CJK ideographs/compat, Kana, Hangul syllables/jamo, Thai/Lao (unspaced scripts), fullwidth forms
  emoji      ZWJ sequences, flags, keycaps, skin tones, VS15/VS16 alone and attached
  digits     every Nd code point (all scripts), mixed with Persian units and percent signs
  punct      every P* and S* code point of the BMP, attached and alone
  len        word lengths around the WordPiece 100-character limit and the 200-code-point word limit
  random     2 000 deterministic random words over all assigned planes (no surrogates)"""
import json, random, sys, unicodedata

FA = ["کتاب", "قیمت", "می‌خواهم", "ایران", "فارسی", "خرید", "امروز"]
out = []

def add(cat, words):
    t = " ".join(w for w in words if w)
    if t.strip(" "):
        out.append({"id": "d-%s-%04d" % (cat, sum(1 for o in out if o["cat"] == cat) + 1), "cat": cat, "text": t})

def chunks(seq, k):
    for i in range(0, len(seq), k):
        yield seq[i:i + k]

def assigned(cp):
    if 0xD800 <= cp <= 0xDFFF or cp == 0x20 or cp == 0:
        return False
    return unicodedata.category(chr(cp)) != "Cn"

# ar_marks
marks = [c for r in [(0x610, 0x61A), (0x64B, 0x65F), (0x670, 0x670), (0x6D6, 0x6ED), (0x8D3, 0x8FF)] for c in range(r[0], r[1] + 1) if assigned(c)]
for grp in chunks(marks, 6):
    add("ar_marks", [FA[0][:2] + chr(c) + FA[0][2:] for c in grp] + [chr(c) for c in grp[:2]] + [FA[1] + "".join(chr(c) for c in grp)])
# ar_letters
letters = [c for r in [(0x600, 0x6FF), (0x750, 0x77F), (0x8A0, 0x8C9)] for c in range(r[0], r[1] + 1) if assigned(c)]
for grp in chunks(letters, 8):
    add("ar_letters", [chr(c) for c in grp] + ["ب" + chr(c) + "ی" for c in grp[:4]])
add("ar_letters", ["كتاب", "کتاب", "يك", "یک", "ي", "ی", "ى", "ك", "ک", "ە", "ہ", "ة", "ـــ", "کـتـاب", "\u061c" + FA[2]])
# ar_pres
pres = [c for r in [(0xFB50, 0xFDFF), (0xFE70, 0xFEFF)] for c in range(r[0], r[1] + 1) if assigned(c)]
for grp in chunks(pres, 10):
    add("ar_pres", ["".join(chr(c) for c in grp[:5]), "".join(chr(c) for c in grp[5:])] + [FA[3] + chr(grp[0])])
# ws_ctrl
wsc = [c for c in list(range(0x1, 0x10000)) + list(range(0xE0000, 0xE0080)) + list(range(0x1D173, 0x1D17B)) + [0x110BD, 0x13430, 0x1BCA0]
       if assigned(c) and unicodedata.category(chr(c)) in ("Zs", "Zl", "Zp", "Cc", "Cf")]
for grp in chunks(wsc, 4):
    w = []
    for c in grp:
        w += [FA[0] + chr(c) + FA[1], chr(c), chr(c) + FA[4], FA[5] + chr(c)]
    add("ws_ctrl", w)
# marks_any
mn = [c for c in range(0x300, 0x10000) if assigned(c) and unicodedata.category(chr(c)) in ("Mn", "Mc", "Me")]
for grp in chunks(mn, 8):
    add("marks_any", ["a" + chr(c) + "b" for c in grp] + [FA[6] + "".join(chr(c) for c in grp[:3])])
# case_acc
latin = [c for r in [(0xC0, 0x24F), (0x370, 0x3FF), (0x400, 0x52F), (0x531, 0x58F), (0x10A0, 0x10FF), (0x1E00, 0x1FFF), (0x2C00, 0x2C7F), (0xA640, 0xA69F), (0xA720, 0xA7FF), (0xAB30, 0xAB6F)]
         for c in range(r[0], r[1] + 1) if assigned(c)]
for grp in chunks(latin, 12):
    add("case_acc", ["".join(chr(c) for c in grp[:6]), "x" + "".join(chr(c) for c in grp[6:]) + "y"] + [chr(c) for c in grp[:3]])
add("case_acc", ["İstanbul", "IİıI", "Straße", "STRASSE", "ẞ", "ΟΔΥΣΣΕΥΣ", "ὈΔΥΣΣΕΎΣ", "σς", "\u212a", "\u212b", "\u2126", "ﬁle", "ﬀ", "Ǆ", "ǅ", "ǆ", "Ꭰ", "ꭰ", "Ⓐ", "Ⅻ", "ⅻ", "Ｐａｒｓ"])
add("case_acc", ["Škoda", "Erdoğan", "Łódź", "Æsir", "Øre", "Ðið", "Þór", "Ĳssel", "Ŋ", "Ǿ", "Ș", "Ț", "Ǖ", "Ḁ", "Ỳ", "Ẳ"])
# cjk
cjk = list(range(0x4E00, 0x4E40)) + list(range(0x3400, 0x3410)) + list(range(0xF900, 0xF910)) + list(range(0x20000, 0x20010)) + list(range(0x2F800, 0x2F808)) \
    + list(range(0x3041, 0x3097)) + list(range(0x30A1, 0x30FB)) + [0x30FB, 0x30FC, 0xFF65] + list(range(0xAC00, 0xAC40)) + list(range(0x1100, 0x1120)) + list(range(0x3131, 0x3160)) \
    + list(range(0xE01, 0xE3B)) + list(range(0xE81, 0xEA5)) + list(range(0xFF01, 0xFF5F)) + list(range(0xFF61, 0xFFA0))
cjk = [c for c in cjk if assigned(c)]
for grp in chunks(cjk, 10):
    add("cjk", ["".join(chr(c) for c in grp), FA[0] + chr(grp[0]) + "a", chr(grp[-1]) + FA[1]])
# emoji
E = ["😀", "👍🏽", "👨\u200d👩\u200d👧\u200d👦", "🏳️\u200d🌈", "🇮🇷", "🇺🇸", "1️⃣", "#️⃣", "❤️", "❤︎", "☺", "☺️", "\ufe0f", "\ufe0e", "🧑🏿\u200d💻", "🫠", "🫶🏻", "🏴\U000e0067\U000e0062\U000e0065\U000e006e\U000e0067\U000e007f"]
for i in range(0, len(E), 3):
    add("emoji", [FA[0] + E[i]] + E[i:i + 3] + [E[i] + FA[1], "x" + E[min(i + 1, len(E) - 1)] + "y"])
# digits
nd = [c for c in range(0x30, 0x10000) if assigned(c) and unicodedata.category(chr(c)) == "Nd"] + [c for c in range(0x1D7CE, 0x1D800)] + [c for c in range(0x104A0, 0x104AA)]
for grp in chunks(nd, 10):
    add("digits", ["".join(chr(c) for c in grp), chr(grp[0]) + "٪", chr(grp[1]) + "٬" + chr(grp[2]) + "٫" + chr(grp[3]), FA[1] + chr(grp[4]), "۱۲۳تومان"])
# punct
ps = [c for c in range(0x21, 0x10000) if assigned(c) and unicodedata.category(chr(c))[0] in ("P", "S")]
for grp in chunks(ps, 10):
    add("punct", ["".join(chr(c) for c in grp)] + [FA[0] + chr(c) for c in grp[:3]] + [chr(grp[3]) + FA[1] + chr(grp[4])])
# len (component word limit is 1..200 code points; WordPiece limit 100 characters of the pre-token)
for n in (98, 99, 100, 101, 102, 150, 199, 200):
    add("len", ["a" * n, "ب" * n, ("ab" * n)[:n], "x" + "." * (n - 1) if n > 1 else "x", "کتاب" + "ی" * (n - 4)])
add("len", ["a" * 99 + "\u0301", "a" * 100 + "\u0301", "a" * 50 + " " + "b" * 50, "\u200c" * 120 + "a"])
# random
rng = random.Random("PH06-J-QA02")
pool = [c for c in range(1, 0x30000) if assigned(c)] + [c for c in range(0xE0000, 0xE0200) if assigned(c)]
for i in range(500):
    words = []
    for _ in range(4):
        words.append("".join(chr(rng.choice(pool)) for _ in range(rng.randint(1, 12))))
    add("random", words)
for i in range(1500):
    words = []
    for _ in range(rng.randint(1, 6)):
        w = []
        for _ in range(rng.randint(1, 10)):
            r = rng.random()
            w.append(chr(rng.choice(marks + wsc)) if r < 0.2 else rng.choice(FA)[rng.randint(0, 2)] if r < 0.6 else chr(rng.choice(pool)))
        words.append("".join(w))
    add("random", words)

with open(sys.argv[1], "w", encoding="utf-8") as f:
    for o in out:
        f.write(json.dumps(o, ensure_ascii=False) + "\n")
cats = {}
for o in out:
    cats[o["cat"]] = cats.get(o["cat"], 0) + 1
print(json.dumps({"cases": len(out), "per_category": cats, "unicode": unicodedata.unidata_version}))
if len(sys.argv) > 2:
    # FP32 alignment subset: every non-random delta case that is not too long for a bounded run, plus 150 random ones
    keep = [o for o in out if o["cat"] in ("ar_marks", "ar_letters", "ws_ctrl", "case_acc", "emoji", "digits", "len")] + [o for o in out if o["cat"] == "random"][:150]
    with open(sys.argv[2], "w", encoding="utf-8") as f:
        for o in keep:
            f.write(json.dumps({"id": o["id"], "text": o["text"]}, ensure_ascii=False) + "\n")
    print(json.dumps({"fp32_subset": len(keep)}))
