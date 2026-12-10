#!/usr/bin/env python3
"""Development-time references from the upstream tokenizer and Python ONNX Runtime (CI Linux job only; not a runtime
dependency). PH06-J01 J4.

  hf_reference.py HF_DIR ONNX_DIR OUT_DIR NAME=EVAL.jsonl [NAME=EVAL.jsonl ...]

Per eval file:
  OUT/tok_<NAME>.jsonl        HF BertTokenizerFast(is_split_into_words, truncation, max_length=64): input_ids, word_ids
                              (same format as tokenizer_parity.py expects; words = text.split() as the model card)
  OUT/ortpy_<V>_<NAME>.jsonl  word scores = first sub-word token score from Python onnxruntime CPU for variant V
                              (int8, fp32), only for examples whose encoding fits one window (<= 64 tokens, nothing
                              truncated); others are listed as "skipped_multiwindow". Words with no token -> null.
"""
import json, os, sys

def main():
    hf, onnxd, out = sys.argv[1], sys.argv[2], sys.argv[3]
    os.makedirs(out, exist_ok=True)
    from transformers import AutoTokenizer
    import numpy as np, onnxruntime as ort
    tok = AutoTokenizer.from_pretrained(hf)
    sess = {}
    for v in ("int8", "fp32"):
        p = os.path.join(onnxd, f"shenavasanj_{v}.onnx")
        if os.path.exists(p):
            so = ort.SessionOptions(); so.intra_op_num_threads = 2
            sess[v] = ort.InferenceSession(p, so, providers=["CPUExecutionProvider"])
    summary = {}
    for arg in sys.argv[4:]:
        name, path = arg.split("=", 1)
        rows = [json.loads(l) for l in open(path, encoding="utf-8") if l.strip()]
        ft = open(os.path.join(out, f"tok_{name}.jsonl"), "w", encoding="utf-8")
        fs = {v: open(os.path.join(out, f"ortpy_{v}_{name}.jsonl"), "w", encoding="utf-8") for v in sess}
        skipped = 0
        for r in rows:
            words = r["text"].split()
            e = tok(words, is_split_into_words=True, truncation=True, max_length=64)
            wids = [(-1 if w is None else w) for w in e.word_ids()]
            ft.write(json.dumps({"id": r["id"], "input_ids": e["input_ids"], "word_ids": wids}) + "\n")
            full = tok(words, is_split_into_words=True, truncation=False)
            if len(full["input_ids"]) > 64:
                skipped += 1
                for v in sess: fs[v].write(json.dumps({"id": r["id"], "skipped_multiwindow": True}) + "\n")
                continue
            ids = np.array([full["input_ids"]], dtype=np.int64)
            for v, s in sess.items():
                o = s.run(None, {"input_ids": ids, "attention_mask": np.ones_like(ids), "token_type_ids": np.zeros_like(ids)})[0][0]
                sc = [None] * len(words); seen = set()
                for ti, w in enumerate(full.word_ids()):
                    if w is not None and w not in seen: seen.add(w); sc[w] = round(float(o[ti]), 6)
                fs[v].write(json.dumps({"id": r["id"], "words": words, "scores": sc}, ensure_ascii=False) + "\n")
        ft.close(); [f.close() for f in fs.values()]
        summary[name] = {"examples": len(rows), "multiwindow_skipped_for_ortpy": skipped}
    json.dump(summary, open(os.path.join(out, "hf_reference_summary.json"), "w"), indent=1)
    print(json.dumps(summary))

if __name__ == "__main__":
    main()
