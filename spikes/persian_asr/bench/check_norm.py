#!/usr/bin/env python3
"""CI check: the C normaliser (bb_text.c, used by the lab) and the Python one (bb_norm.py, used by the benchmark)
give byte-identical output on tricky Persian strings and on the committed reference-alignment words."""
import argparse, json, os, subprocess, sys, tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bb_norm as N

CASES = ["محققان دانشگاه پرینستون آمريكا، «سلام»! كتاب‌ها ۱۲۳ و ٤٥٦",
         "دو هزار و ده نفر و سه", "سیصد و پنجاه هزار تومان قیمت دارد؟", "یک میلیون و دویست هزار و پنج",
         "Reels را ساعت ۱۸:۳۰ publish کنم.", "آب‌میوه‌ها گران‌قیمت ولی عالی می‌باشند", "ـــ تطويل ًٌٍ َُِ",
         "نود و نه درصد; ۹۹٪ و ٬۱٬۰۰۰", "\u200fRTL mark\u200e and \u202bembedding\u202c", "e-mail: A.B@example.COM",
         "ده و سپس بیست", "صفر و یک", "هزار", "میلیارد دلار", "  چندین   فاصله\tو\tتب  "]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tests", required=True, help="path to bb_asr_tests executable")
    a = ap.parse_args()
    lines = list(CASES)
    al = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data", "align", "fleurs_core.mms.jsonl")
    if os.path.exists(al):
        for l in open(al, encoding="utf-8"):
            d = json.loads(l)
            lines.append(" ".join(w["w"] for w in d.get("words", [])))
    with tempfile.NamedTemporaryFile("w", encoding="utf-8", delete=False, suffix=".txt", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
        path = f.name
    out = subprocess.run([a.tests, "norm", path], capture_output=True).stdout.decode("utf-8").splitlines()
    bad = 0
    for s, c in zip(lines, out):
        cb, ci = c.split("\t") if "\t" in c else (c, "")
        pb, pi = N.norm(s, False), N.norm(s, True)
        if cb != pb or ci != pi:
            bad += 1
            print("MISMATCH", repr(s), "| C:", repr(cb), repr(ci), "| Py:", repr(pb), repr(pi))
    print(f"normalisation cross-check: {len(lines)} lines, {bad} mismatches")
    sys.exit(1 if bad or len(out) != len(lines) else 0)


if __name__ == "__main__":
    main()
