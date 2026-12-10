# Copied unchanged from PR #8 @ 62cd866b592a4f49ebb7b83bdc9583dce03d8d0a spikes/subtitle_intelligence (reviewed feasibility source).
#!/usr/bin/env python3
"""Native WordPiece (libbbsi) vs the HF tokenizer ids recorded in the committed PyTorch FP32 reference (max_length 64).
  tokenizer_parity.py NATIVE.jsonl FP32_REFERENCE.jsonl     exit 1 on any mismatch"""
import json, sys
nat = {j["id"]: j for j in map(json.loads, open(sys.argv[1], encoding="utf-8"))}
ref = [json.loads(l) for l in open(sys.argv[2], encoding="utf-8") if l.strip()]
bad = [r["id"] for r in ref if nat.get(r["id"], {}).get("input_ids") != r["input_ids"] or nat.get(r["id"], {}).get("word_ids") != r["word_ids"]]
trunc = sum(1 for r in ref if r.get("truncated"))
print(json.dumps({"examples": len(ref), "identical_ids_and_word_map": len(ref) - len(bad), "mismatch": bad[:20], "reference_truncated_examples": trunc}))
sys.exit(1 if bad or len(nat) < len(ref) else 0)
