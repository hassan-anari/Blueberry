#!/usr/bin/env python3
"""PH06-J-QA01 (QA-owned): independent FP32 word-score reference with multi-window coverage.

Re-implements, from the J-SEMANTIC documentation (SEMANTIC_ENGINE.md "Model provider") and not from the C source, the
documented scoring: BERT WordPiece via the pinned upstream tokenizer.json; windows of whole words holding <= 62 sub-words
plus [CLS]/[SEP] (max_len 64); the next window re-reads whole words of left context totalling >= 16 sub-words (never the
whole previous window); a word is scored once, by its FIRST sub-word, in the first window where it is not context;
zero-token words stay unscored (null) and are planned as one sub-word; a single word longer than 62 sub-words fills its
own (truncated) window. Inference: Python onnxruntime CPU on the FP32 ONNX (input_ids, attention_mask, token_type_ids).
  qa_fp32_ref.py TOKENIZER.json FP32.onnx OUT.jsonl CASES.jsonl [CASES.jsonl ...]
Out: {"id","words","scores","windows"} per case (words = text split on U+0020, empty items dropped)."""
import json, sys
import numpy as np, onnxruntime as ort
from tokenizers import Tokenizer

MAXSUB, CTX, MAXLEN = 62, 16, 64

def plan(cnt):
    """[(start, end, first_new)] — independent implementation of the documented plan."""
    n, out, start, first_new = len(cnt), [], 0, 0
    while first_new < n:
        end, tok = start, 0
        while end < n and tok + cnt[end] <= MAXSUB: tok += cnt[end]; end += 1
        if end <= first_new:  # left context alone fills the window: restart at the first unscored word
            start, end, tok = first_new, first_new, 0
            while end < n and tok + cnt[end] <= MAXSUB: tok += cnt[end]; end += 1
        if end == start: end = start + 1  # one over-long word: own truncated window
        out.append((start, end, first_new))
        first_new = end
        if end >= n: break
        # smallest whole-word suffix of [start, end) with >= CTX sub-words, keeping at least one word out of context
        ns, c = end, 0
        while ns > start + 1 and c < CTX: ns -= 1; c += cnt[ns]
        start = ns
    return out

def main():
    tk = Tokenizer.from_file(sys.argv[1]); tk.no_padding(); tk.no_truncation()
    so = ort.SessionOptions(); so.intra_op_num_threads = 2
    s = ort.InferenceSession(sys.argv[2], so, providers=["CPUExecutionProvider"])
    with open(sys.argv[3], "w", encoding="utf-8") as o:
        for path in sys.argv[4:]:
            for line in open(path, encoding="utf-8"):
                if not line.strip(): continue
                r = json.loads(line); words = [w for w in r["text"].split(" ") if w]
                raw = [len(tk.encode([w], is_pretokenized=True, add_special_tokens=False).ids) for w in words]
                cnt = [max(1, k) for k in raw]
                scores = [None] * len(words); wins = plan(cnt)
                for (a, b, fn) in wins:
                    e = tk.encode(words[a:b], is_pretokenized=True)
                    ids, wid = e.ids, [(-1 if x is None else x) for x in e.word_ids]
                    if len(ids) > MAXLEN: ids, wid = ids[:MAXLEN - 1] + [ids[-1]], wid[:MAXLEN - 1] + [-1]
                    x = np.array([ids], dtype=np.int64)
                    y = s.run(None, {"input_ids": x, "attention_mask": np.ones_like(x), "token_type_ids": np.zeros_like(x)})[0][0]
                    seen = set()
                    for t, w in enumerate(wid):
                        if w < 0 or w in seen: continue
                        seen.add(w); g = a + w
                        if fn <= g < b and scores[g] is None and raw[g] > 0: scores[g] = min(1.0, max(0.0, float(y[t])))
                o.write(json.dumps({"id": r["id"], "words": words, "scores": [None if v is None else round(v, 6) for v in scores],
                                    "windows": len(wins)}, ensure_ascii=False) + "\n")

if __name__ == "__main__":
    main()
