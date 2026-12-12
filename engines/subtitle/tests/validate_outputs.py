#!/usr/bin/env python3
"""Contract validation of real subtitle@1 module outputs (I-SUBTITLE, PH06-I01).

    python engines/subtitle/tests/validate_outputs.py <selftest-out> [--manifest engine_manifest.json] [--report r.json]

Validates, with the frozen contract v1 schemas and contractlib semantic rules (tools/contracts, unmodified):
  * the module's describe() manifest and the packaged engine_manifest.json  -> engine.v1 EngineManifest
  * every engine_result the harness captured                                -> engine.v1 EngineResult, and its output
    against the operation's declared output schema (operations.v1 x-operations["subtitle@1"])
  * every composed SubtitleDocument                                           -> subtitle.v1 SubtitleDocument + semantic
  * describe() == engine_manifest.json (the package must not advertise anything the module does not)
Every check prints PASS/FAIL; exit status 1 on any failure. This validates outputs of the native module produced in the
same run; it does not change or extend the contract."""
import argparse
import json
import pathlib
import sys

REPO = pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "tools" / "contracts"))
from contractlib import SCHEMAS, Contract, load_json, semantic_errors  # noqa: E402

OPS = load_json(SCHEMAS / "native" / "operations.v1.json")["x-operations"]["subtitle@1"]["operations"]
# result file stem (harness naming) -> operation
STEM_OP = {"compose": "compose", "render-preview": "render_preview", "import-srt": "import_srt",
           "export-srt": "export_srt", "export-ass": "export_ass", "export-vtt": "export_vtt"}
RESULTS = []


def check(ok, what):
    RESULTS.append({"check": what, "result": "PASS" if ok else "FAIL"})
    print(f"{'PASS' if ok else 'FAIL'} {what}")


def errs(v, doc):
    return [f"{'/'.join(map(str, e.absolute_path))}: {e.message[:120]}" for e in v.iter_errors(doc)]


def out_ref(op):
    ref = OPS[op]["output"]
    return ref.replace("#/$defs", "native/operations.v1.json#/$defs") if ref.startswith("#") else "native/" + ref


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--manifest")
    ap.add_argument("--report")
    a = ap.parse_args()
    out = pathlib.Path(a.out)
    c = Contract()
    v_man = c.ref_validator("native/engine.v1.json#/$defs/EngineManifest")
    v_res = c.ref_validator("native/engine.v1.json#/$defs/EngineResult")
    v_doc = c.ref_validator("native/subtitle.v1.json#/$defs/SubtitleDocument")

    desc = load_json(out / "contract" / "describe.json")
    e = errs(v_man, desc)
    check(not e, f"describe() manifest is a valid EngineManifest {e[:2]}")
    if a.manifest:
        pm = load_json(a.manifest)
        e = errs(v_man, pm)
        check(not e, f"packaged engine_manifest.json is a valid EngineManifest {e[:2]}")
        check(pm == desc, "packaged engine_manifest.json == module describe()")

    files = sorted((out / "contract").glob("result_*.json")) + sorted((out / "interchange").glob("import_*.json")) \
        + sorted((out / "preview").glob("*_result.json"))
    seen_ops = set()
    for f in files:
        doc = load_json(f)
        e = errs(v_res, doc)
        check(not e, f"{f.parent.name}/{f.name}: EngineResult {e[:2]}")
        if f.name.startswith("result_"):
            op = STEM_OP[f.stem[len("result_"):]]
        elif f.name.startswith("import_"):
            op = "import_srt"
        else:
            op = "render_preview"
        if doc.get("status") == "BBF_OK":
            seen_ops.add(op)
            ve = c.ref_validator(out_ref(op))
            e = errs(ve, doc.get("output"))
            if not e and op == "compose":
                e = semantic_errors("SubtitleDocument", doc["output"])
            check(not e, f"{f.parent.name}/{f.name}: output is {OPS[op]['output']} {e[:2]}")
    check(seen_ops == set(OPS), f"every subtitle@1 operation has a validated OK result (missing {sorted(set(OPS) - seen_ops)})")

    docs = sorted((out / "compose").glob("doc_*.json")) + sorted((out / "compose").glob("edited_document.json"))
    check(len(docs) >= 10, f"composed documents present ({len(docs)})")
    for f in docs:
        d = load_json(f)
        e = errs(v_doc, d) or semantic_errors("SubtitleDocument", d)
        check(not e, f"compose/{f.name}: SubtitleDocument (schema + semantic) {e[:2]}")

    n_fail = sum(r["result"] == "FAIL" for r in RESULTS)
    print(f"CONTRACT-OUTPUTS {len(RESULTS) - n_fail}/{len(RESULTS)} PASS")
    if a.report:
        pathlib.Path(a.report).write_text(json.dumps({"pass": len(RESULTS) - n_fail, "fail": n_fail, "checks": RESULTS},
                                                     ensure_ascii=False, indent=1), encoding="utf-8")
    return 1 if n_fail else 0


if __name__ == "__main__":
    sys.exit(main())
