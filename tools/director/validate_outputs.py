#!/usr/bin/env python3
"""Validate every JSON the Director engine produced in a test run against the frozen contract schemas (PH05-M01).

usage: validate_outputs.py <dir_tests out_dir> [--report report.json]
  results/*.json with schema blueberry.engine_result.v1  -> native/engine.v1.json#/$defs/EngineResult
                                                         + output vs operations.v1.json output schema (status BBF_OK)
  results/*manifest*.json                                -> native/engine.v1.json#/$defs/EngineManifest
  results/canonical_*.json                               -> native/director.v1.json#/$defs/Scene + contractlib "Scene"
Uses tools/contracts/contractlib.py (hash-pinned toolchain: tools/contracts/requirements.txt). Exit 1 on any failure.
"""
import json, pathlib, sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "contracts"))
from contractlib import Contract, semantic_errors  # noqa: E402

OUT_SCHEMA = {"validate_scene": "native/operations.v1.json#/$defs/DirectorValidateSceneOutput",
              "render_preview": "native/operations.v1.json#/$defs/PreviewOutput",
              "export_shot_list": "native/operations.v1.json#/$defs/DirectorShotListOutput"}


def main():
    out = pathlib.Path(sys.argv[1])
    report = sys.argv[sys.argv.index("--report") + 1] if "--report" in sys.argv else None
    c = Contract()
    v_res = c.ref_validator("native/engine.v1.json#/$defs/EngineResult")
    v_man = c.ref_validator("native/engine.v1.json#/$defs/EngineManifest")
    v_scene = c.ref_validator("native/director.v1.json#/$defs/Scene")
    v_out = {k: c.ref_validator(v) for k, v in OUT_SCHEMA.items()}
    rows, fails = [], 0
    for f in sorted((out / "results").glob("*.json")):
        doc = json.loads(f.read_text(encoding="utf-8"))
        errs = []
        if f.name.endswith("_manifest.json") or doc.get("schema") == "blueberry.engine_manifest.v1":
            errs = [e.message for e in v_man.iter_errors(doc)]
            kind = "EngineManifest"
        elif doc.get("schema") == "blueberry.engine_result.v1":
            kind = "EngineResult"
            errs = [e.message for e in v_res.iter_errors(doc)]
            if doc.get("capability") != "director@1":
                errs.append("capability is not director@1")
            if doc.get("status") == "BBF_OK":
                vo = v_out.get(doc.get("operation"))
                if vo is None:
                    errs.append("unknown operation")
                else:
                    errs += ["output: " + e.message for e in vo.iter_errors(doc["output"])]
            elif doc.get("output") is not None:
                errs.append("non-OK result must carry output null")
        elif doc.get("schema") == "blueberry.director_scene.v1":
            kind = "Scene"
            errs = [e.message for e in v_scene.iter_errors(doc)] or semantic_errors("Scene", doc)
        else:
            kind = "unknown"
            errs = ["unrecognised document"]
        ok = not errs
        fails += not ok
        rows.append({"file": f.name, "kind": kind, "ok": ok, "errors": errs[:5]})
        print(f"{'PASS' if ok else 'FAIL'} {kind:14s} {f.name} {'; '.join(errs[:3])}")
    print(f"SUMMARY validate_outputs pass={len(rows) - fails} fail={fails}")
    if report:
        pathlib.Path(report).write_text(json.dumps({"passed": len(rows) - fails, "failed": fails, "rows": rows}, indent=1), encoding="utf-8")
    return 1 if fails or not rows else 0


if __name__ == "__main__":
    sys.exit(main())
