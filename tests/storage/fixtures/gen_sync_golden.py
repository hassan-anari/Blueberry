#!/usr/bin/env python3
"""Generates tests/storage/fixtures/sync_golden.json from the accepted contract (contracts/v1) with the contract's own
reference server (tools/contracts/refmodel.py SyncServer), exactly as tools/contracts/validate.py check_sync drives it.

The C suite test_storage_contract replays every recorded push result, reconcile answer and change page through the
storage mapping (bb_sync_push_result, bb_sync_reconcile_result, bb_sync_apply_changes) and checks every (data, sha256)
pair with storage's RFC 8785 implementation. The file is data only; regenerate it deliberately when contracts/v1 changes:

    python3 -m venv .venv && .venv/bin/pip install --require-hashes -r tools/contracts/requirements.txt
    .venv/bin/python tests/storage/fixtures/gen_sync_golden.py

Output is deterministic (sorted keys, fixed generator id); CI never runs this script."""
import hashlib, json, pathlib, sys

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools" / "contracts"))
import contractlib, refmodel  # noqa: E402

CONTRACT = ROOT / "contracts" / "v1"


def walk_pairs(x, out):
    if isinstance(x, dict):
        if "sha256" in x and "data" in x and (x["data"] is None or isinstance(x["data"], dict)) and (x["sha256"] is None or isinstance(x["sha256"], str)):
            if x["sha256"] is not None:
                out.append({"data": x["data"], "sha256": x["sha256"]})
        if "merged_data" in x and isinstance(x.get("merged_data"), dict) and x.get("merged_sha256"):
            out.append({"data": x["merged_data"], "sha256": x["merged_sha256"]})
        for v in x.values():
            walk_pairs(v, out)
    elif isinstance(x, list):
        for v in x:
            walk_pairs(v, out)


def main():
    c = contractlib.Contract()
    golden = {"generator": "tests/storage/fixtures/gen_sync_golden.py v1", "inputs": {}, "push": [], "reconcile": [], "changes": [], "jcs": []}
    files = sorted((CONTRACT / "fixtures" / "sync").glob("*.json"))
    for f in files:
        golden["inputs"][str(f.relative_to(ROOT)).replace("\\", "/")] = hashlib.sha256(f.read_bytes()).hexdigest()
        sc = json.loads(f.read_text(encoding="utf-8"))
        srv = refmodel.SyncServer(c, retention_floor=sc.get("retention_floor", 0))
        for ws, tenant in sc["links"].items():
            srv.link(ws, tenant)
        for i, step in enumerate(sc["steps"]):
            actor = sc["actors"].get(step.get("actor"))
            tag = {"fixture": f.name, "step": i}
            if step["do"] == "push":
                out = srv.push(actor, step["request"])
                for op, res in zip(step["request"]["ops"], out["results"]):
                    golden["push"].append({**tag, "op": op, "result": res})
                walk_pairs(step["request"], golden["jcs"])
                walk_pairs(out, golden["jcs"])
            elif step["do"] == "changes":
                st, body = srv.changes(actor, step["workspace_id"], step.get("brand_id"), step.get("cursor"))
                if st == 200:
                    golden["changes"].append({**tag, "workspace_id": step["workspace_id"], "page": body})
                    walk_pairs(body, golden["jcs"])
            elif step["do"] == "reconcile":
                rq = step["request"]
                out = srv.reconcile(actor, rq["device_id"], rq["ops"], rq["workspace_id"])
                for q, a in zip(rq["ops"], out["results"]):
                    golden["reconcile"].append({**tag, "query": q, "answer": a})
            elif step["do"] == "expire_idempotency":
                srv.expire_idempotency(actor, step["device_id"], step.get("keys"))
            elif step["do"] == "purge_payloads":
                srv.purge_payloads(step["entity"], step["entity_id"])
            elif step["do"] == "purge_entity":
                srv.purge_entity(step["entity"], step["entity_id"])
            elif step["do"] == "begin":
                srv.in_progress.add((actor["account_id"], step["device_id"], step["key"]))
            elif step["do"] == "link":
                srv.link(step["workspace_id"], step["tenant_id"])
    for f in sorted((CONTRACT / "examples" / "valid").rglob("*.json")):   # invalid examples carry wrong digests on purpose
        try:
            walk_pairs(json.loads(f.read_text(encoding="utf-8")), golden["jcs"])
        except ValueError:
            pass
    # canonicalisation edge cases (contractlib.canonical is the contract's RFC 8785 reference)
    extra = [
        {"z": 1, "a": [True, False, None], "\u00e9": "x", "\u20ac": "y", "\U0001F600": "smile", "\ufb33": "hebrew"},
        {"n": [0, -0.0, 1.0, 1.5, -2.25, 1e21, 1e-7, 123456789012345680000, 0.1, 5e-324, 1.7976931348623157e308, 9007199254740991]},
        {"s": "quote \" backslash \\ ctrl \u0001 \u001f tab\t nl\n del\u007f slash /"},
        {"persian": "\u06a9\u0627\u0641\u0647 \u0628\u0644\u0648\u0628\u0631\u06cc", "nested": {"b": {"d": 1, "c": 2}, "a": []}},
        {"big": 18446744073709551616, "neg": -12345678901234567890},
    ]
    for d in extra:
        golden["jcs"].append({"data": d, "sha256": refmodel.sha256_of(d) if hasattr(refmodel, "sha256_of") else contractlib.sha256_of(d)})
    seen, uniq = set(), []
    for p in golden["jcs"]:
        k = json.dumps(p, sort_keys=True, ensure_ascii=False)
        if k not in seen:
            seen.add(k)
            uniq.append(p)
    golden["jcs"] = uniq
    out = ROOT / "tests" / "storage" / "fixtures" / "sync_golden.json"
    out.write_text(json.dumps(golden, ensure_ascii=False, indent=1, sort_keys=True) + "\n", encoding="utf-8")
    print(f"{out.relative_to(ROOT)}: push {len(golden['push'])}, reconcile {len(golden['reconcile'])}, changes {len(golden['changes'])}, jcs {len(golden['jcs'])}")


if __name__ == "__main__":
    main()
