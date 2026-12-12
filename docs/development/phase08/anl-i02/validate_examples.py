#!/usr/bin/env python3
"""PH08-ANL-I02 validation fixtures for the ANL-CR-01/02 proposals (JSON Schema 2020-12 layer).

valid/*.json must validate. invalid/<name>.<reason>.json must fail the schema, except for reason
analytics_identity, which needs stored state that a schema cannot see; storage refuses those
(tests/storage/test_storage_anl.c AS-09 runs every example through the real storage policy).
Exit 0 when every expectation holds. Needs: jsonschema >= 4.18."""
import json, pathlib, sys
from jsonschema import Draft202012Validator

here = pathlib.Path(__file__).resolve().parent
rec = Draft202012Validator(json.loads((here / "schemas/performance_record.v1.schema.json").read_text(encoding="utf-8")))
fnd = Draft202012Validator(json.loads((here / "schemas/analytics_findings.v1.schema.json").read_text(encoding="utf-8")))
Draft202012Validator.check_schema(rec.schema)
Draft202012Validator.check_schema(fnd.schema)
STORAGE_ONLY = {"analytics_identity"}
bad = 0
for p in sorted((here / "examples/valid").glob("*.json")):
    doc = json.loads(p.read_text(encoding="utf-8"))
    v = fnd if doc.get("schema") == "blueberry.analytics_findings.v1" else rec
    errs = list(v.iter_errors(doc))
    print(("PASS" if not errs else "FAIL"), "valid", p.name, *(e.message for e in errs[:2]))
    bad += bool(errs)
for p in sorted((here / "examples/invalid").glob("*.json")):
    reason = p.name.split(".")[1]
    errs = list(rec.iter_errors(json.loads(p.read_text(encoding="utf-8"))))
    ok = (not errs) if reason in STORAGE_ONLY else bool(errs)
    print(("PASS" if ok else "FAIL"), "invalid", p.name, "(storage-only rule)" if reason in STORAGE_ONLY else f"({len(errs)} schema errors)")
    bad += not ok
print("validate_examples:", "FAIL" if bad else "PASS")
sys.exit(1 if bad else 0)
