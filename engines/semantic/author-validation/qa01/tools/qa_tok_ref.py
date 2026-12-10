#!/usr/bin/env python3
"""PH06-J-QA01 (QA-owned): upstream-tokenizer reference for QA cases, written independently of engines/semantic/ci.
Uses the pinned upstream tokenizer.json (HF `tokenizers`, BertNormalizer/BertPreTokenizer/WordPiece as published) with
words = the component's word unit (text split on U+0020, empty items dropped: bbsem's split and the transcript word).
  qa_tok_ref.py TOKENIZER.json CASES.jsonl OUT.jsonl [--max-len N]   (N=0: no truncation)
Out: {"id","input_ids","word_ids"} (-1 for specials)."""
import json, sys
from tokenizers import Tokenizer

def words_of(text):
    return [w for w in text.split(" ") if w]

def main():
    tk = Tokenizer.from_file(sys.argv[1])
    ml = int(sys.argv[sys.argv.index("--max-len") + 1]) if "--max-len" in sys.argv else 0
    tk.no_truncation(); tk.no_padding()
    if ml: tk.enable_truncation(max_length=ml)
    with open(sys.argv[3], "w", encoding="utf-8") as o:
        for l in open(sys.argv[2], encoding="utf-8"):
            if not l.strip(): continue
            r = json.loads(l); w = words_of(r["text"])
            e = tk.encode(w, is_pretokenized=True)
            o.write(json.dumps({"id": r["id"], "input_ids": e.ids, "word_ids": [-1 if x is None else x for x in e.word_ids]}) + "\n")

if __name__ == "__main__":
    main()
