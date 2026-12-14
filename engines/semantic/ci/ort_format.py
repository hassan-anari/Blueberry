#!/usr/bin/env python3
"""PH06-J-MODEL01 memory diagnosis (INFORMATIONAL, CI/dev-time only): convert a pinned ONNX into the ONNX Runtime ORT
format so the probe can measure the 'verified bytes used directly' handoff (ci/ort_mem_probe.c mode ortfmt-direct).
An ORT-format file is a NEW model artefact identity; it is not adopted, pinned or proposed for activation here.
  ort_format.py IN.onnx OUT.ort        (graph optimisation level BASIC, as required for a portable ORT-format model)"""
import hashlib, os, sys
import onnxruntime as ort

def main():
    so = ort.SessionOptions()
    so.graph_optimization_level = ort.GraphOptimizationLevel.ORT_ENABLE_BASIC
    so.optimized_model_filepath = sys.argv[2]
    so.add_session_config_entry("session.save_model_format", "ORT")
    ort.InferenceSession(sys.argv[1], so, providers=["CPUExecutionProvider"])
    h = hashlib.sha256(open(sys.argv[2], "rb").read()).hexdigest()
    print(f"{h}  {os.path.basename(sys.argv[2])}  {os.path.getsize(sys.argv[2])} bytes (from {os.path.basename(sys.argv[1])}, onnxruntime {ort.__version__})")

if __name__ == "__main__":
    main()
