# Copied unchanged from PR #8 @ 62cd866b592a4f49ebb7b83bdc9583dce03d8d0a spikes/subtitle_intelligence (reviewed feasibility source).
#!/usr/bin/env python3
"""Counts ONNX initializer bytes by dtype and by role (embedding Gather tables vs MatMul weights) to explain artifact sizes.
  onnx_census.py MODEL.onnx [...]  -> JSON on stdout"""
import json, sys
import onnx
from onnx import numpy_helper
DT = {v: k for k, v in onnx.TensorProto.DataType.items()}
res = {}
for p in [x for x in sys.argv[1:] if __import__("os").path.exists(x)]:
    m = onnx.load(p, load_external_data=True); g = m.graph
    gather_in = {n.input[0] for n in g.node if n.op_type == "Gather"}
    byd, emb, ops = {}, {"bytes": 0, "dtypes": {}}, {}
    for n in g.node: ops[n.op_type] = ops.get(n.op_type, 0) + 1
    for t in g.initializer:
        a = numpy_helper.to_array(t); b = a.nbytes; d = DT.get(t.data_type, str(t.data_type))
        byd[d] = byd.get(d, 0) + b
        if t.name in gather_in or "embeddings" in t.name: emb["bytes"] += b; emb["dtypes"][d] = emb["dtypes"].get(d, 0) + b
    res[p.split("/")[-1]] = {"initializer_bytes_by_dtype": byd, "embedding_tables": emb,
        "quant_ops": {k: v for k, v in ops.items() if k in ("MatMulInteger", "DynamicQuantizeLinear", "DequantizeLinear", "QuantizeLinear", "MatMulNBits", "GatherBlockQuantized")},
        "MatMul_float": ops.get("MatMul", 0), "Gather": ops.get("Gather", 0)}
print(json.dumps(res, indent=1))
