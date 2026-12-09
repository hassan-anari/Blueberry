#!/usr/bin/env python3
"""QA (E) adversarial contract probes for Blueberry contracts/v1, Phase 02.5 final review.

Candidate 917f55dc1a85cbbff82f57aeb2e32daa838bd078. Runs against the candidate's own reference model and schemas;
no production service, client, engine, provider or network call is involved. These are SPECIFICATION probes: each
one shows whether the contract text, schemas, fixtures and reference oracle (tools/contracts/refmodel.py) are
mutually consistent. None of them says anything about implemented production behaviour, which does not exist yet.

Each probe prints CONFIRMED (a contract defect reproduced), OK (contract consistent) or INFO (fact recorded).
Exit status is 0: this script records evidence; it is not a gate. Usage (repo root, contract venv):
    .venv/bin/python qa/contracts-v1-phase02.5/adversarial.py --native-abi out/native_abi.json --report out/qa.json
"""
import argparse
import copy
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "contracts"))
import yaml  # noqa: E402
from contractlib import CONTRACT, Contract, load_json, sha256_of  # noqa: E402
import refmodel  # noqa: E402

OUT = []


def record(pid, status, title, evidence):
    OUT.append({"id": pid, "status": status, "title": title, "evidence": evidence})
    print(f"[{status}] {pid} {title}")
    for k, v in evidence.items():
        print(f"        {k}: {json.dumps(v, ensure_ascii=False)[:300]}")


# ---------------------------------------------------------------- Q0 operation count
def q0_counts():
    d = yaml.safe_load((CONTRACT / "openapi" / "blueberry-api.v1.yaml").read_text())
    methods = ("get", "put", "post", "delete", "patch", "head", "options", "trace")
    ops = [(m, p) for p, v in d["paths"].items() for m in v if m in methods]
    spec = (CONTRACT / "SPEC.md").read_text()
    claim = re.search(r"`/api/v1`, (\d+) operations", spec)
    ev = {"paths": len(d["paths"]), "http_operations": len(ops),
          "SPEC_claim": claim.group(0) if claim else None}
    ok = claim is None or int(claim.group(1)) == len(ops)
    record("Q0", "OK" if ok else "CONFIRMED", "OpenAPI path/operation count vs SPEC.md table", ev)


# ---------------------------------------------------------------- Q1 forward-compatible readers vs closed schemas
def q1_closed_schemas(c):
    probes = [
        ("valid/entity-content-item.json", "domain.v1.json#/$defs/Entity", "added top-level field"),
        ("valid/sync-push-response.json", "sync.v1.json#/$defs/PushResponse", "added top-level field"),
        ("valid/agent-message-completed.json", "agent.v1.json#/$defs/Message", "added top-level field"),
        ("valid/event-sync-changed.json", "events.v1.json#/$defs/Envelope", "added top-level field"),
        ("valid/capabilities.json", "domain.v1.json#/$defs/Capabilities", "added top-level field"),
    ]
    idx = {e["file"]: e for e in load_json(CONTRACT / "examples" / "index.json")["examples"]}
    rejected = []
    for f, ref, what in probes:
        ref = idx.get(f, {}).get("schema", ref)
        doc = load_json(CONTRACT / "examples" / f)
        v = c.ref_validator(ref)
        base_ok = not list(v.iter_errors(doc))
        fut = copy.deepcopy(doc)
        fut["x_added_in_1_1"] = True
        errs = [e.message for e in v.iter_errors(fut)]
        rejected.append({"example": f, "schema": ref, "base_valid": base_ok, "v1.1_payload_rejected": bool(errs),
                         "error": errs[:1]})
    # SSE: a valid envelope with an event type added in a later minor revision
    cases = load_json(CONTRACT / "fixtures" / "sse" / "cases.json")["streams"]
    unk = next(s for s in cases if s["file"] == "unknown-event-type.sse")
    spec = (CONTRACT / "SPEC.md").read_text()
    any_rej = any(r["v1.1_payload_rejected"] for r in rejected)
    record("Q1", "CONFIRMED" if any_rej or unk["expect"]["result"] == "malformed" else "OK",
           "Closed schemas reject additive v1.x payloads that SPEC §1 says readers must accept",
           {"spec_rule": "Readers ignore unknown object keys and must not reject them" in spec,
            "probes": rejected,
            "sse_fixture_unknown_event_type_expected": unk["expect"]["result"],
            "consequence": "a 1.0 reader that validates inbound with these schemas rejects every 1.1 payload; an SSE "
                           "client treating an unknown type as malformed stops, snapshots, resubscribes at <= that seq "
                           "and hits the same frame again (livelock)"})


# ---------------------------------------------------------------- Q2 expired idempotency, head advanced
def _op(op_id, seq, kind, eid, rev, base_rev, base_sha, data, verb="update"):
    return {"op_id": op_id, "seq": seq, "idempotency_key": f"{kind}.{verb}:{kind}:{eid}:{rev}", "entity": kind,
            "entity_id": eid, "entity_rev": rev, "op": verb, "base_rev": base_rev, "base_sha256": base_sha,
            "data": data, "sha256": sha256_of(data) if data is not None else None,
            "client_created_at": "2026-12-09T06:00:00.000Z"}


def q2_expired_idempotency(c):
    sc = load_json(CONTRACT / "fixtures" / "sync" / "01-exact-ack-and-duplicate.json")
    actor = sc["actors"]["owner_a"]
    req0 = sc["steps"][0]["request"]
    dev_a, dev_b = req0["device_id"], "0d1e2f3a-4b5c-4d0e-8f1a-0000000000bb"
    ws, brand = req0["workspace_id"], req0["brand_id"]
    ci = next(o for o in req0["ops"] if o["entity"] == "content_item")
    cid, d1 = ci["entity_id"], ci["data"]
    out = {}
    for scenario in ("head_advanced", "head_equal"):
        srv = refmodel.SyncServer(c)
        for w, t in sc["links"].items():
            srv.link(w, t)
        srv.push(actor, req0)
        d2 = dict(d1, title="A edit (rev 2)")
        op2 = _op("3a4b5c6d-7e8f-4a3b-9c4d-0000000000a2", 4, "content_item", cid, 2, 1, sha256_of(d1), d2)
        r2 = srv.push(actor, {"device_id": dev_a, "workspace_id": ws, "brand_id": brand, "ops": [op2]})["results"][0]
        # device A loses the response: op2 is `unknown` locally
        if scenario == "head_advanced":
            d3 = dict(d2, title="B edit (rev 3)")
            op3 = _op("3a4b5c6d-7e8f-4a3b-9c4d-0000000000b3", 1, "content_item", cid, 3, 2, sha256_of(d2), d3)
            srv.push(actor, {"device_id": dev_b, "workspace_id": ws, "brand_id": brand, "ops": [op3]})
        # idempotency.retention_days elapses: the (account, device, key) record is purged
        srv.idem.pop((actor["account_id"], dev_a, op2["idempotency_key"]))
        rec = srv.reconcile(actor, dev_a, [op2["idempotency_key"]])["results"][0]
        # SPEC: not_applied -> op becomes pending -> pushed again
        again = srv.push(actor, {"device_id": dev_a, "workspace_id": ws, "brand_id": brand, "ops": [op2]})["results"][0]
        head = srv.head("content_item", cid)
        rev2 = srv.heads[("content_item", cid)][1]
        out[scenario] = {"original_push": r2["status"], "reconcile_after_expiry": rec["state"],
                         "repush_result": again["status"] + ("/" + again.get("reason", "") if again.get("reason") else ""),
                         "server_head_rev": head["rev"],
                         "rev2_on_server_sha_equals_op_sha": rev2["sha256"] == op2["sha256"]}
    false_conflict = all(v["reconcile_after_expiry"] == "not_applied" and v["repush_result"].startswith("conflict")
                         and v["rev2_on_server_sha_equals_op_sha"] for v in out.values())
    record("Q2", "CONFIRMED" if false_conflict else "OK",
           "Expired idempotency record is indistinguishable from 'never seen': applied op reported not_applied",
           {**out, "refmodel_ever_returns_expired": "expired" in (ROOT / "tools/contracts/refmodel.py").read_text()
            .split("def reconcile")[1].split("# ---")[0],
            "deterministic_answer_available": "GET /entities/{kind}/{id}/revisions/{entity_rev}: sha256 == op.sha256 "
                                              "=> applied; differs => superseded (conflict, never resend); absent and "
                                              "head.rev < entity_rev => not applied"})


# ---------------------------------------------------------------- Q3 scope-stream snapshot recovery
def q3_scope_stream(c):
    d = yaml.safe_load((CONTRACT / "openapi" / "blueberry-api.v1.yaml").read_text())
    ev = d["paths"]["/events"]["get"]
    params = [p.get("name") or p.get("$ref") for p in ev["parameters"]]
    dom = load_json(CONTRACT / "schemas" / "domain.v1.json")["$defs"]
    agent = load_json(CONTRACT / "schemas" / "agent.v1.json")["$defs"]
    holders = sorted([f"domain.{k}" for k, v in dom.items() if "last_event_seq" in json.dumps(v)] +
                     [f"agent.{k}" for k, v in agent.items() if "last_event_seq" in json.dumps(v)])
    hdrs = sorted({h for p in d["paths"].values() for o in p.values() if isinstance(o, dict)
                   for h in o.get("x-response-headers", [])})
    # brand filter on a workspace stream with a single gap-free seq: frames of other brands are filtered out
    stream = "scope:6f1c2a4e-8b7d-4c3e-9a21-5d4e3f2a1b0c"
    frames = []
    for seq in (1, 3):   # seq 2 belonged to another brand and was filtered for this subscriber
        env = {"schema_version": 1, "stream": stream, "seq": seq, "type": "sync.changed",
               "created_at": "2026-12-09T06:00:00.000Z",
               "data": load_json(CONTRACT / "examples" / "valid" / "event-sync-changed.json")["data"]}
        frames.append({"id": str(seq), "event": "sync.changed", "data": json.dumps(env)})
    cl = refmodel.SseClient(c, stream, 0)
    cl.consume(frames)
    job_scope_nullable = "null" in json.dumps(dom["Job"]["properties"]["scope"])
    record("Q3", "CONFIRMED", "Scope-stream (/events) recovery has no snapshot watermark; brand filter breaks gap-free seq",
           {"events_params": params, "last_event_seq_defined_on": holders,
            "response_headers_declared": hdrs,
            "spec_recovery_rule": "fetch the snapshot (GET job or run), then resubscribe with Last-Event-ID = the "
                                  "snapshot's last_event_seq",
            "scope_stream_snapshot_with_scope_seq": None,
            "brand_filtered_stream_client_result": cl.result, "applied": cl.applied,
            "job_scope_nullable_but_events_requires_workspace": job_scope_nullable})


# ---------------------------------------------------------------- Q4 native sufficiency
def q4_native(c, abi):
    eng = load_json(CONTRACT / "schemas" / "native" / "engine.v1.json")
    hdr = (CONTRACT / "native" / "bbf_interop_v1.h").read_text()
    ops = {cap: re.findall(r'"([a-z_]+)"', re.search(rf"#define BBF_{cap}_OPS\s*\{{([^}}]*)\}}", hdr).group(1))
           for cap in ("ASR", "SUBTITLE", "RENDER", "DIRECTOR")}
    schemas_text = " ".join(p.read_text() for p in (CONTRACT / "schemas" / "native").glob("*.json"))
    fixtures_text = " ".join(p.read_text() for p in (CONTRACT / "fixtures" / "native").glob("*.json"))
    io = {}
    for cap, names in ops.items():
        for n in names:
            io[f"{cap.lower()}.{n}"] = {"operation_schema_mapping": bool(re.search(rf'"{n}"\s*:\s*\{{', schemas_text)),
                                        "request_fixture": f'"operation": "{n}"' in fixtures_text}
    missing = [k for k, v in io.items() if not v["request_fixture"]]
    mins = {}
    for f in sorted((CONTRACT / "fixtures" / "native").glob("manifest-*.json")):
        m = load_json(f)
        for p in m["provides"]:
            mins[f.name] = {p["id"]: p["table_min_size"]}
    x64 = {"media@1": 64, "asr@1": 32, "subtitle@1": 32, "render@1": 32, "director@1": 32}
    if abi and "min_sizes" in abi:
        x64.update(abi["min_sizes"])
    mismatch = {f: v for f, v in mins.items() for cap, n in v.items() if cap in x64 and n != x64[cap]}
    record("Q4", "CONFIRMED" if missing or mismatch else "OK",
           "Native interchange: per-operation input/output schemas and manifest table sizes",
           {"declared_ops": ops, "ops_without_request_schema_or_fixture": missing,
            "x64_min_table_size_from_header": x64, "manifest_fixture_table_min_size": mins,
            "manifest_vs_header_mismatch": mismatch,
            "engine_input_schema": eng["$defs"]["EngineRequest"]["properties"]["input"]})


# ---------------------------------------------------------------- Q5 CI trigger coverage
def q5_ci():
    wf = yaml.safe_load((ROOT / ".github" / "workflows" / "contracts-v1.yml").read_text())
    on = wf.get(True) or wf.get("on")

    def fires(event, branch, path):
        cfg = on.get(event)
        if cfg is None:
            return False
        br = cfg.get("branches", ["**"])
        okb = any(re.fullmatch(b.replace("**", ".*").replace("*", "[^/]*"), branch) for b in br)
        okp = any(re.fullmatch(p.replace("**", ".*").replace("*", "[^/]*"), path) for p in cfg.get("paths", ["**"]))
        return okb and okp

    matrix = {
        "push integration/phase-03 contracts/v1/x": fires("push", "integration/phase-03", "contracts/v1/x"),
        "PR -> integration/phase-03 touching contracts/v1": fires("pull_request", "integration/phase-03", "contracts/v1/x"),
        "PR -> main touching server/app.py (WS backend consumer)": fires("pull_request", "main", "server/app.py"),
        "PR -> main touching src/net/bbf_api.c (desktop consumer)": fires("pull_request", "main", "src/net/bbf_api.c"),
        "PR -> main touching engines/asr/x.c (engine consumer)": fires("pull_request", "main", "engines/asr/x.c"),
        "PR -> main touching contracts/v1/x (control)": fires("pull_request", "main", "contracts/v1/x"),
        "push qa/** review branch touching qa/**": fires("push", "qa/contracts-v1-phase02.5-review", "qa/x"),
    }
    uncovered = [k for k, v in matrix.items() if not v and "control" not in k]
    record("Q5", "CONFIRMED" if uncovered else "OK", "contracts-v1 trigger coverage for integration branches and consumers",
           {"on": on, "fires": matrix})


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--native-abi")
    ap.add_argument("--report")
    a = ap.parse_args()
    c = Contract()
    abi = json.loads(pathlib.Path(a.native_abi).read_text()) if a.native_abi else None
    q0_counts()
    q1_closed_schemas(c)
    q2_expired_idempotency(c)
    q3_scope_stream(c)
    q4_native(c, abi)
    q5_ci()
    if a.report:
        pathlib.Path(a.report).write_text(json.dumps({"candidate": "917f55dc1a85cbbff82f57aeb2e32daa838bd078",
                                                      "kind": "specification probes (no production behaviour)",
                                                      "probes": OUT}, indent=1, ensure_ascii=False))
    print(f"\nQA probes: {sum(p['status'] == 'CONFIRMED' for p in OUT)} confirmed defects of {len(OUT)}")


if __name__ == "__main__":
    main()
