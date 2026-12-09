#!/usr/bin/env python3
"""PH06-H-QA01 focused Persian analysis (QA-owned): numerals, Latin tokens, ZWNJ words and punctuation on the
rights-cleared FLEURS (CC BY 4.0) / Common Voice (CC0) references, from per-utterance module outputs.
Recall here = reference token found in the hypothesis token multiset after light, category-specific normalisation.
Human references are the datasets' transcripts; no timing ground truth is implied.
    python qa_focus.py --refs DIR(set.ref.jsonl) --runs DIR(set__model__t4b4.jsonl) --out FILE.json"""
import argparse, collections, glob, json, os, re, unicodedata

PD = str.maketrans({**{c: str(i % 10) for i, c in enumerate("۰۱۲۳۴۵۶۷۸۹٠١٢٣٤٥٦٧٨٩")}, ",": None, "٬": None, "٫": "."})
PUNCT = "«»،؛؟!.,:;\"'()[]-–—…"


def toks(s):
    s = unicodedata.normalize("NFC", s).replace("ي", "ی").replace("ك", "ک")
    return [t.strip(PUNCT) for t in s.split() if t.strip(PUNCT)]


def cat(tok):
    if re.search(r"[0-9۰-۹٠-٩]", tok):
        return "numeral"
    if re.search(r"[A-Za-z]", tok):
        return "latin"
    if "\u200c" in tok:
        return "zwnj"
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--refs", required=True)
    ap.add_argument("--runs", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    res = {}
    for runf in sorted(glob.glob(os.path.join(a.runs, "*__t4b4.jsonl"))):
        base = os.path.basename(runf)
        st, model = base.split("__")[:2]
        refp = os.path.join(a.refs, st + ".ref.jsonl")
        if not os.path.exists(refp):
            continue
        refs = {json.loads(l)["id"]: json.loads(l)["ref"] for l in open(refp, encoding="utf-8")}
        hyp = {}
        for l in open(runf, encoding="utf-8"):
            j = json.loads(l)
            if "id" in j and j.get("result"):
                hyp[j["id"]] = j["result"]["text"]
        c = collections.Counter()
        ex = collections.defaultdict(list)
        punct_ref = punct_hyp = 0
        for k, r in refs.items():
            h = hyp.get(k, "")
            ht = toks(h)
            hset = collections.Counter(ht)
            hset_digits = collections.Counter(t.translate(PD) for t in ht)
            hset_nozw = collections.Counter(t.replace("\u200c", "") for t in ht)
            hjoined = "".join(ht).replace("\u200c", "")
            punct_ref += sum(r.count(p) for p in "،.؟")
            punct_hyp += sum(h.count(p) for p in "،.؟")
            for t in toks(r):
                cg = cat(t)
                if not cg:
                    continue
                c[cg + "_n"] += 1
                if cg == "numeral":
                    ok = hset_digits[t.translate(PD)] > 0
                    c["numeral_script_persian_in_hyp"] += any(ch in "۰۱۲۳۴۵۶۷۸۹" for ch in h)
                elif cg == "latin":
                    ok = hset[t] > 0 or hset[t.lower()] > 0
                else:
                    ok = hset[t] > 0
                    if not ok and (hset_nozw[t.replace("\u200c", "")] > 0 or t.replace("\u200c", "") in hjoined):
                        c["zwnj_found_without_zwnj"] += 1
                        if len(ex["zwnj_variant"]) < 5:
                            ex["zwnj_variant"].append(t)
                c[cg + "_hit"] += ok
                if not ok and len(ex[cg]) < 6:
                    ex[cg].append(f"{t} | hyp: {h[:70]}")
        out = {k: v for k, v in c.items()}
        for g in ("numeral", "latin", "zwnj"):
            n = c[g + "_n"]
            out[g + "_recall"] = round(c[g + "_hit"] / n, 3) if n else None
        out["sentence_punct_ref"] = punct_ref
        out["sentence_punct_hyp"] = punct_hyp
        out["examples"] = ex
        res[f"{st}/{model}"] = out
    json.dump(res, open(a.out, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    for k, v in res.items():
        print(f"{k:50} numerals {v.get('numeral_hit',0)}/{v.get('numeral_n',0)} ({v['numeral_recall']}) latin {v.get('latin_hit',0)}/{v.get('latin_n',0)} ({v['latin_recall']}) "
              f"zwnj {v.get('zwnj_hit',0)}/{v.get('zwnj_n',0)} ({v['zwnj_recall']}; {v.get('zwnj_found_without_zwnj',0)} only without ZWNJ) punct ref/hyp {v['sentence_punct_ref']}/{v['sentence_punct_hyp']}")


if __name__ == "__main__":
    main()
