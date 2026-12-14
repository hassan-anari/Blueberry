#!/usr/bin/env python3
"""Inputs of the product-host integration test (PH06-IJ-ADOPT01, bbsub_product_host).

Builds blueberry.engine_request.v1 requests from the accepted contract fixtures and the independent subtitle fixtures:
  compose_rules.json  transcript_synthetic_creator_fa (independent fixture) + transcript_sha256 computed with the
                      CONTRACT canonicaliser (tools/contracts/contractlib.sha256_of, not the engine's own code),
                      style_ref = bb.karaoke@1.0.0 pinned to the SHA-256 of its file in the template sources,
                      semantic {provider rules, one approved manual override}
  compose_model.json  same with semantic.provider "model" (must not succeed: Rules-only module)
  compose_plain.json  same without semantic (I01/I02 behaviour)
  preview.json / export_{srt,ass,vtt}.json / import_srt.json  operation envelopes from the contract fixtures; the test
                      puts the composed document into them
usage: make_inputs.py <repo> <subtitle-fixtures-dir> <out-dir>
"""
import hashlib
import json
import pathlib
import sys

repo, fixtures, out = map(pathlib.Path, sys.argv[1:4])
sys.path.insert(0, str(repo / "tools" / "contracts"))
import contractlib  # noqa: E402

nat = repo / "contracts" / "v1" / "fixtures" / "native"
out.mkdir(parents=True, exist_ok=True)


def fx(name):
    return json.loads((nat / name).read_text(encoding="utf-8"))


tr = json.loads((fixtures / "transcript_synthetic_creator_fa.json").read_text(encoding="utf-8"))
tpl = repo / "engines" / "subtitle" / "templates" / "core" / "bb.karaoke" / "1.0.0" / "template.json"
tsha = hashlib.sha256(tpl.read_bytes()).hexdigest()
base = fx("op-subtitle-compose-request.json")
inp = base["input"]
inp["transcript"] = tr
inp["transcript_sha256"] = contractlib.sha256_of(tr)
inp["language"] = tr["language"]
inp["style_ref"] = {"template_id": "bb.karaoke", "template_version": "1.0.0", "template_sha256": tsha, "params": {}}
w = tr["words"]
plain = json.loads(json.dumps(base))
rules = json.loads(json.dumps(base))
rules["input"]["semantic"] = {"provider": "rules", "overrides": [
    {"word_id": w[1]["id"], "field": "emphasis", "value": 0.9, "approved": True},
    {"word_id": w[1]["id"], "field": "highlight", "value": True, "approved": True}]}
model = json.loads(json.dumps(base))
model["input"]["semantic"] = {"provider": "model", "model_pin": None, "overrides": []}
for n, d in (("compose_plain", plain), ("compose_rules", rules), ("compose_model", model)):
    (out / f"{n}.json").write_text(json.dumps(d, ensure_ascii=False, indent=1), encoding="utf-8")
for n, f in (("preview", "op-subtitle-render-preview-request.json"), ("export_srt", "op-subtitle-export-srt-request.json"),
             ("export_ass", "op-subtitle-export-ass-request.json"), ("export_vtt", "op-subtitle-export-vtt-request.json"),
             ("import_srt", "op-subtitle-import-srt-request.json")):
    (out / f"{n}.json").write_text(json.dumps(fx(f), ensure_ascii=False, indent=1), encoding="utf-8")
(out / "inputs.txt").write_text(f"transcript_sha256 {inp['transcript_sha256']} (contractlib JCS)\nbb.karaoke@1.0.0 template_sha256 {tsha}\n", encoding="utf-8")
print(f"inputs written to {out}: transcript_sha256={inp['transcript_sha256']} karaoke={tsha}")
