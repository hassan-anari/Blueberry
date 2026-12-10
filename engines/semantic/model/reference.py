#!/usr/bin/env python3
"""ShenavaSanj-v1.0 FP32 reference + ONNX export + quantisation (DEVELOPMENT TIME ONLY; not a Blueberry runtime dependency).

  reference.py MODEL_DIR EVAL_JSONL OUT_DIR [--export] [--quant]

MODEL_DIR = local snapshot of Reza2kn/ShenavaSanj-v1.0 at the pinned revision (see shenavasanj/PIN.txt).
Inference follows the upstream model card exactly: words = text.split(); tokenizer(words, is_split_into_words=True,
truncation=True, max_length=64); score = sigmoid(Linear(last_hidden_state)); word score = first sub-word score.
Outputs:
  OUT/fp32_reference.jsonl   one line per example: words, scores, input_ids, word_ids (for native tokenizer parity)
  OUT/shenavasanj_fp32.onnx  encoder + head + sigmoid, inputs input_ids/attention_mask/token_type_ids [1,S] int64, output scores [1,S]
  OUT/shenavasanj_int8.onnx  onnxruntime dynamic INT8 (MatMulInteger, per-channel off)
  OUT/shenavasanj_int4.onnx  onnxruntime MatMulNBits 4-bit block 32 (com.microsoft contrib op)
  OUT/reference_summary.json params, timings, ORT parity of each variant vs PyTorch FP32
"""
import json, os, sys, time, statistics, platform

def main():
    mdir, evalp, out = sys.argv[1], sys.argv[2], sys.argv[3]
    do_export = "--export" in sys.argv; do_quant = "--quant" in sys.argv
    os.makedirs(out, exist_ok=True)
    import torch, torch.nn as nn, transformers
    from transformers import AutoTokenizer, AutoModel
    torch.set_num_threads(int(os.environ.get("REF_THREADS", "2")))
    t0 = time.perf_counter()
    tok = AutoTokenizer.from_pretrained(mdir)
    enc = AutoModel.from_pretrained(mdir).eval()
    head = nn.Linear(enc.config.hidden_size, 1)
    head.load_state_dict(torch.load(os.path.join(mdir, "head.pt"), map_location="cpu")); head.eval()
    load_s = time.perf_counter() - t0
    n_enc = sum(p.numel() for p in enc.parameters()); n_head = sum(p.numel() for p in head.parameters())
    n_emb = sum(p.numel() for n, p in enc.named_parameters() if n.startswith("embeddings."))
    rows = [json.loads(l) for l in open(evalp, encoding="utf-8") if l.strip()]

    class Full(nn.Module):
        def __init__(s, e, h): super().__init__(); s.e = e; s.h = h
        def forward(s, input_ids, attention_mask, token_type_ids):
            return torch.sigmoid(s.h(s.e(input_ids=input_ids, attention_mask=attention_mask, token_type_ids=token_type_ids).last_hidden_state)).squeeze(-1)
    full = Full(enc, head).eval()

    def run_words(words, maxlen=64):
        e = tok(words, is_split_into_words=True, return_tensors="pt", truncation=True, max_length=maxlen)
        with torch.no_grad():
            p = full(e["input_ids"], e["attention_mask"], e["token_type_ids"])[0].tolist()
        wids = e.word_ids(0); out = [None] * len(words); seen = set()
        for ti, wid in enumerate(wids):
            if wid is not None and wid not in seen: seen.add(wid); out[wid] = p[ti]
        return out, e["input_ids"][0].tolist(), [(-1 if w is None else w) for w in wids], p

    lat = []; recs = []
    run_words(["سلام"])  # warm-up
    for r in rows:
        words = r["text"].split()
        t1 = time.perf_counter(); sc, ids, wids, tokp = run_words(words); lat.append((time.perf_counter() - t1) * 1000)
        recs.append({"id": r["id"], "words": words, "scores": sc, "input_ids": ids, "word_ids": wids, "token_scores": tokp,
                     "truncated": any(s is None for s in sc)})
    with open(os.path.join(out, "fp32_reference.jsonl"), "w", encoding="utf-8") as f:
        for x in recs: f.write(json.dumps(x, ensure_ascii=False) + "\n")
    # card example (upstream published values: خب .02, یعنی .28, چی .83, الان؟ .71)
    card, _, _, _ = run_words("خب یعنی چی الان؟".split())
    summ = {"revision": open(os.path.join(os.path.dirname(__file__), "PIN.txt")).read().split()[1] if os.path.exists(os.path.join(os.path.dirname(__file__), "PIN.txt")) else None,
            "torch": torch.__version__, "transformers": transformers.__version__, "machine": platform.machine(), "threads": torch.get_num_threads(),
            "params_encoder": n_enc, "params_embeddings": n_emb, "params_head": n_head, "params_total": n_enc + n_head,
            "load_s": round(load_s, 3), "n_examples": len(recs), "truncated_examples": sum(x["truncated"] for x in recs),
            "lat_ms_median": round(statistics.median(lat), 2), "lat_ms_p95": round(sorted(lat)[int(0.95 * (len(lat) - 1))], 2),
            "card_example": {"words": "خب یعنی چی الان؟".split(), "scores": [round(x, 3) for x in card], "card_published": [0.02, 0.28, 0.83, 0.71]},
            "tokenizer_max_len_trained": 64, "position_embeddings": enc.config.max_position_embeddings}
    # long-text behaviour: same text tokenised with max_length 64 vs 512 (does truncation drop words?)
    longt = " ".join(r["text"] for r in rows if r["category"] == "long")
    s64, _, _, _ = run_words(longt.split(), 64); s512, ids512, _, _ = run_words(longt.split(), 512)
    summ["long_text"] = {"words": len(longt.split()), "tokens_512": len(ids512), "scored_words_max64": sum(x is not None for x in s64),
                         "scored_words_max512": sum(x is not None for x in s512)}
    if do_export:
        import onnx
        p = os.path.join(out, "shenavasanj_fp32.onnx")
        e = tok("نمونه متن کوتاه".split(), is_split_into_words=True, return_tensors="pt")
        t1 = time.perf_counter()
        torch.onnx.export(full, (e["input_ids"], e["attention_mask"], e["token_type_ids"]), p, opset_version=17,
                          input_names=["input_ids", "attention_mask", "token_type_ids"], output_names=["scores"],
                          dynamic_axes={"input_ids": {1: "seq"}, "attention_mask": {1: "seq"}, "token_type_ids": {1: "seq"}, "scores": {1: "seq"}},
                          do_constant_folding=True, dynamo=False)
        m = onnx.load(p, load_external_data=True)
        onnx.save_model(m, p, save_as_external_data=False)  # single file (<2 GB)
        for fn in os.listdir(out):
            if fn.endswith(".onnx.data") or fn.endswith(".data"): os.remove(os.path.join(out, fn))
        summ["export_s"] = round(time.perf_counter() - t1, 1)
    if do_quant:
        from onnxruntime.quantization import quantize_dynamic, QuantType
        fp = os.path.join(out, "shenavasanj_fp32.onnx")
        quantize_dynamic(fp, os.path.join(out, "shenavasanj_int8.onnx"), weight_type=QuantType.QInt8, per_channel=False)
        try:
            from onnxruntime.quantization.matmul_nbits_quantizer import MatMulNBitsQuantizer
            import onnx
            q = MatMulNBitsQuantizer(onnx.load(fp), block_size=32, is_symmetric=True)
            q.process(); q.model.save_model_to_file(os.path.join(out, "shenavasanj_int4.onnx"), False)
        except Exception as ex:
            summ["int4_error"] = repr(ex)
    # ORT parity for every exported variant
    try:
        import onnxruntime as ort, numpy as np
        par = {}
        for v in ("fp32", "int8", "int4"):
            p = os.path.join(out, f"shenavasanj_{v}.onnx")
            if not os.path.exists(p): continue
            so = ort.SessionOptions(); so.intra_op_num_threads = 2
            t1 = time.perf_counter(); s = ort.InferenceSession(p, so, providers=["CPUExecutionProvider"]); ld = time.perf_counter() - t1
            md = []; ls = []
            for x in recs:
                ids = np.array([x["input_ids"]], dtype=np.int64)
                t2 = time.perf_counter()
                o = s.run(None, {"input_ids": ids, "attention_mask": np.ones_like(ids), "token_type_ids": np.zeros_like(ids)})[0][0]
                ls.append((time.perf_counter() - t2) * 1000)
                md.append(float(np.max(np.abs(o - np.array(x["token_scores"])))))
            par[v] = {"bytes": os.path.getsize(p), "load_s": round(ld, 3), "lat_ms_median": round(statistics.median(ls), 2),
                      "max_abs_diff_token_vs_torch": round(max(md), 5), "mean_max_abs_diff": round(statistics.mean(md), 5)}
        summ["ort_parity"] = par; summ["onnxruntime"] = ort.__version__
    except Exception as ex:
        summ["ort_error"] = repr(ex)
    json.dump(summ, open(os.path.join(out, "reference_summary.json"), "w"), ensure_ascii=False, indent=1)
    print(json.dumps(summ, ensure_ascii=False, indent=1))

if __name__ == "__main__":
    main()
