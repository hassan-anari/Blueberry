#!/usr/bin/env python3
"""Generates tests/net/vectors/reconcile_v1.json: every (ReconcileQuery, ReconcileResult) pair the contract reference
model (tools/contracts/refmodel.py SyncServer) produces for contracts/v1/fixtures/sync/*.json, plus the SPEC §4.6 outbox
transition. The C test (tests/net/test_api_reconcile.c) checks bbf_api_reconcile_decide against every pair, so the
native boundary and the reference model cannot drift. Owner: A-CORE (PH03-CR-001). Deterministic; rerun after a
contract change: python tools/ci/gen_reconcile_vectors.py"""
import json, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "contracts"))
import contractlib, refmodel  # noqa: E402

OUTBOX = {"applied": "succeeded", "superseded": "conflict", "indeterminate": "conflict", "not_applied": "pending", "in_progress": "unknown"}


def main():
    c = contractlib.Contract()
    vectors = []
    for f in sorted((ROOT / "contracts" / "v1" / "fixtures" / "sync").glob("*.json")):
        sc = json.loads(f.read_text(encoding="utf-8"))
        srv = refmodel.SyncServer(c, retention_floor=sc.get("retention_floor", 0))
        for ws, tenant in sc["links"].items():
            srv.link(ws, tenant)
        for i, step in enumerate(sc["steps"]):
            actor = sc["actors"].get(step.get("actor"))
            d = step["do"]
            if d == "push":
                srv.push(actor, step["request"])
            elif d == "changes":
                srv.changes(actor, step["workspace_id"], step.get("brand_id"), step.get("cursor"))
            elif d == "reconcile":
                rq = step["request"]
                out = srv.reconcile(actor, rq["device_id"], rq["ops"], rq["workspace_id"])
                for q, r in zip(rq["ops"], out["results"]):
                    if isinstance(q, dict) and "entity" in q:
                        vectors.append({"fixture": f"{f.name}#{i}", "query": q, "result": r, "outbox": OUTBOX[r["state"]],
                                        "same_effect": r.get("same_effect") is True})
            elif d == "expire_idempotency":
                srv.expire_idempotency(actor, step["device_id"], step.get("keys"))
            elif d == "purge_payloads":
                srv.purge_payloads(step["entity"], step["entity_id"])
            elif d == "purge_entity":
                srv.purge_entity(step["entity"], step["entity_id"])
            elif d == "begin":
                srv.in_progress.add((actor["account_id"], step["device_id"], step["key"]))
            elif d == "link":
                srv.link(step["workspace_id"], step["tenant_id"])
    out = ROOT / "tests" / "net" / "vectors" / "reconcile_v1.json"
    out.write_text(json.dumps({"_note": __doc__.splitlines()[0], "vectors": vectors}, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
    print(f"{len(vectors)} vectors -> {out.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
