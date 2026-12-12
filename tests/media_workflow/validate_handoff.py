#!/usr/bin/env python3
"""PH06-MA-I01 MA-06: validate the producer-side Subtitle Studio handoff document (exported by bb_ma_transcript_export)
against the frozen contract contracts/v1/schemas/native/transcript.v1.json ($defs/Transcript), resolving its relative
references (../common.v1.json) from the repository. Also prints the identity facts the handoff must preserve."""
import json, os, sys
from jsonschema import Draft202012Validator
from referencing import Registry, Resource

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
SCH = os.path.join(ROOT, "contracts", "v1", "schemas")
BASE = "https://blueberry.invalid/contracts/v1/schemas/"

def load(rel):
    with open(os.path.join(SCH, rel), encoding="utf-8") as f:
        return json.load(f)

reg = Registry()
for rel in ("common.v1.json", "native/transcript.v1.json"):
    reg = reg.with_resource(BASE + rel, Resource.from_contents(load(rel)))
doc = json.load(open(sys.argv[1], encoding="utf-8"))
v = Draft202012Validator({"$ref": BASE + "native/transcript.v1.json#/$defs/Transcript"}, registry=reg)
errs = sorted(v.iter_errors(doc), key=lambda e: list(e.path))
for e in errs[:20]:
    print("INVALID", list(e.path), e.message)
w = doc.get("words", [])
print("words=%d segments=%d first_start_us=%s null_confidence=%d asset_sha256=%s model=%s@%s" % (
    len(w), len(doc.get("segments", [])), w[0]["start_us"] if w else None, sum(1 for x in w if x.get("confidence") is None),
    doc.get("source", {}).get("asset_sha256"), doc.get("engine", {}).get("package_id"), doc.get("engine", {}).get("package_version")))
print("PASS" if not errs else "FAIL", "blueberry.transcript.v1")
sys.exit(1 if errs else 0)
