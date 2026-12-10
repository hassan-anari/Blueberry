#!/usr/bin/env python3
"""PH06-J-MODEL01 F2: the two pre-declared alternative quantisations of the frozen ShenavaSanj-v1.0 FP32 ONNX
(DEVELOPMENT TIME ONLY; no training, no calibration data, no change to the FP32 reference or the 321-case corpus).

  f2_candidates.py FP32_ONNX OUT_DIR

Inputs: the FP32 ONNX produced by the unchanged PR #8 reference.py (frozen pin 189cd1a5...f6c2, verified here).
Outputs (deterministic; hashes recorded in OUT_DIR/f2_candidates.json and checked against the pins in CI):
  shenavasanj_int8w.onnx   C1 "int8w"  weight-only INT8: every MatMul weight -> com.microsoft MatMulNBits, bits=8,
                           block_size=32, symmetric, accuracy_level 0 (activations and accumulation stay FP32).
                           Embeddings/LayerNorm/head stay FP32.
  shenavasanj_int8pc.onnx  C2 "int8pc" dynamic INT8 with PER-CHANNEL weights (QInt8, per_channel=True), otherwise the
                           same settings as the current INT8 artefact (reference.py: QInt8, per-tensor) -> isolates the
                           effect of per-channel weight scales.
The candidate set is fixed before any measurement (bounded F2: at most two alternatives). Nothing here is a product
artefact; weights are never committed or uploaded (G11)."""
import hashlib, json, os, sys

PIN_FP32 = "189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2"

def sha(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""): h.update(b)
    return h.hexdigest()

def main():
    fp, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    if sha(fp) != PIN_FP32: sys.exit("FP32 ONNX is not the frozen pin")
    import onnx, onnxruntime
    from onnxruntime.quantization import quantize_dynamic, QuantType
    from onnxruntime.quantization.matmul_nbits_quantizer import MatMulNBitsQuantizer, DefaultWeightOnlyQuantConfig
    res = {"fp32_sha256": PIN_FP32, "onnxruntime": onnxruntime.__version__, "onnx": onnx.__version__, "candidates": {}}
    # C1 weight-only INT8
    p1 = os.path.join(out, "shenavasanj_int8w.onnx")
    cfg = DefaultWeightOnlyQuantConfig(block_size=32, is_symmetric=True, accuracy_level=0, bits=8)
    q = MatMulNBitsQuantizer(onnx.load(fp), algo_config=cfg)
    q.process(); q.model.save_model_to_file(p1, False)
    res["candidates"]["int8w"] = {"file": os.path.basename(p1), "method": "MatMulNBits bits=8 block_size=32 symmetric accuracy_level=0"}
    # C2 dynamic per-channel INT8
    p2 = os.path.join(out, "shenavasanj_int8pc.onnx")
    quantize_dynamic(fp, p2, weight_type=QuantType.QInt8, per_channel=True)
    res["candidates"]["int8pc"] = {"file": os.path.basename(p2), "method": "quantize_dynamic QInt8 per_channel=True"}
    for k, v in res["candidates"].items():
        p = os.path.join(out, v["file"]); v["bytes"] = os.path.getsize(p); v["sha256"] = sha(p)
        m = onnx.load(p); ops = {}
        for n in m.graph.node: ops[n.op_type] = ops.get(n.op_type, 0) + 1
        v["op_census"] = dict(sorted(ops.items()))
    json.dump(res, open(os.path.join(out, "f2_candidates.json"), "w"), indent=1)
    print(json.dumps(res, indent=1))

if __name__ == "__main__":
    main()
