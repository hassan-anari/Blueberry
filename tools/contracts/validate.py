#!/usr/bin/env python3
"""Blueberry contract v1 validator. Usage:
    python tools/contracts/validate.py [--native-abi abi.json] [--report report.json]

Checks (each prints PASS/FAIL with counts; exit status 1 on any failure):
  schemas      every JSON Schema is valid 2020-12, every $ref resolves, primitives are defined only in common.v1.json
  openapi      OpenAPI 3.1 document is valid; operation ids unique; mutations carry Idempotency-Key or If-Match;
               every error response is application/problem+json
  catalogue    error codes / native statuses / limits / role and merge tables agree with schemas and Phase 02 headers
  local-compat SQLite migration constraints (ids, title/name lengths, idempotency key, outbox states) agree with schemas
  examples     contracts/v1/examples: valid examples pass, invalid examples fail (schema or declared semantic rule)
  compat       generated reader profile vs writer schemas: unknown members/enum values, required/type preservation,
               enum classification, named compat cases and reader decisions, emission rule
  states       state machines match schema enums, are well formed, and fixture sequences behave as declared
  isolation    authorisation matrix fixtures against the reference oracle
  sync         offline sync scenarios (ACK, idempotency, conflicts, merge, tombstones, reconcile) against the reference model
  sse          SSE parsing, replay, duplicate/gap/malformed/unknown-type fixtures and scope-stream recovery scenarios
  ci           contracts-v1 workflow trigger coverage (no path filter, every PR, integration/phase branches)
  native       native interchange and per-operation engine fixtures, dispatch, manifests, plus C-side tables and
               table minimum sizes when --native-abi is given
  qa-regression corrected replay of the Phase 02.5 QA probes Q0-Q5
These are contract validation tests only; they prove no production endpoint, client or engine exists."""
import argparse
import hashlib
import json
import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from contractlib import CONTRACT, OPENAPI, ROOT, SCHEMAS, Contract, load_json, semantic_errors, sha256_of  # noqa: E402
from jsonschema import Draft202012Validator  # noqa: E402
from openapi_spec_validator import validate as openapi_validate  # noqa: E402
from openapi_spec_validator.readers import read_from_filename  # noqa: E402
import refmodel  # noqa: E402

RESULTS = []


class Check:
    def __init__(self, name):
        self.name, self.passed, self.failures = name, 0, []

    def ok(self, cond, msg):
        if cond:
            self.passed += 1
        else:
            self.failures.append(msg)
        return cond

    def __enter__(self):
        return self

    def __exit__(self, et, ev, tb):
        if et is not None:
            self.failures.append(f"exception: {et.__name__}: {ev}")
        RESULTS.append(self)
        status = "PASS" if not self.failures else "FAIL"
        print(f"[{status}] {self.name}: {self.passed} assertions passed, {len(self.failures)} failed")
        for f in self.failures[:40]:
            print(f"        - {f}")
        return True


def walk_refs(node, path=""):
    if isinstance(node, dict):
        for k, v in node.items():
            if k == "$ref" and isinstance(v, str):
                yield path, v
            else:
                yield from walk_refs(v, f"{path}/{k}")
    elif isinstance(node, list):
        for i, v in enumerate(node):
            yield from walk_refs(v, f"{path}/{i}")


def enum_at(contract, target):
    file, _, frag = target.partition("#")
    node = contract.docs[(SCHEMAS / file).resolve().as_uri()]
    for part in frag.strip("/").split("/"):
        node = node[part]
    return node["enum"] if "enum" in node else [node["const"]]


def check_schemas(c):
    with Check("schemas") as ck:
        uuid_re = None
        for uri, doc in c.docs.items():
            name = uri.rsplit("/", 2)[-2:]
            try:
                Draft202012Validator.check_schema(doc)
                ck.ok(True, "")
            except Exception as e:  # noqa: BLE001
                ck.ok(False, f"{name}: {e}")
            ck.ok("x-contract" in doc and re.match(r"^\d+\.\d+\.\d+$", doc["x-contract"]["version"]), f"{name}: x-contract version")
            resolver = c.registry.resolver(base_uri=uri)
            for path, ref in walk_refs(doc):
                try:
                    resolver.lookup(ref)
                    ck.ok(True, "")
                except Exception:  # noqa: BLE001
                    ck.ok(False, f"{name}{path}: unresolved $ref {ref}")
            if uri.endswith("common.v1.json"):
                uuid_re = doc["$defs"]["Uuid"]["pattern"]
        for uri, doc in c.docs.items():
            if uri.endswith("common.v1.json"):
                continue
            text = json.dumps(doc)
            ck.ok(json.dumps(uuid_re)[1:-1] not in text, f"{uri}: redefines the Uuid pattern instead of $ref")
            ck.ok('"format": "date-time"' not in text, f"{uri}: uses format date-time instead of UtcTimestamp")


def check_openapi(c):
    with Check("openapi") as ck:
        doc, base = read_from_filename(str(OPENAPI))
        try:
            openapi_validate(doc, base_uri=base)
            ck.ok(True, "")
        except Exception as e:  # noqa: BLE001
            ck.ok(False, f"openapi invalid: {str(e)[:400]}")
        ck.ok(doc["openapi"].startswith("3.1"), "OpenAPI 3.1")
        ids = []
        exempt_idem = {"login", "refresh", "logout", "verifyEmail", "startRecovery", "completeRecovery", "changePassword",
                       "syncReconcile", "revokeSession", "cancelAccountDeletion", "createDownloadIntent", "createAccountExportDownloadIntent", "createArtifactDownloadIntent", "patchConversation", "patchMemory", "deleteMemory"}
        for path, item in doc["paths"].items():
            for method, op in item.items():
                ids.append(op["operationId"])
                params = [p["$ref"].split("/")[-1] if "$ref" in p else p["name"] for p in op.get("parameters", [])]
                if method in ("post", "put", "patch", "delete") and op["operationId"] not in exempt_idem:
                    ck.ok("IdempotencyKey" in params or "IfMatch" in params, f"{op['operationId']}: mutation without Idempotency-Key/If-Match")
                if method in ("patch",) or (method == "delete" and path.startswith("/entities")):
                    ck.ok("IfMatch" in params, f"{op['operationId']}: needs If-Match")
                for name in re.findall(r"{([a-z_]+)}", path):
                    declared = {doc["components"]["parameters"][p]["name"] if p in doc["components"]["parameters"] else p for p in params}
                    ck.ok(name in declared, f"{op['operationId']}: path parameter {name} undeclared")
                for status, resp in op["responses"].items():
                    if status[0] in "45":
                        r = doc["components"]["responses"][resp["$ref"].split("/")[-1]] if "$ref" in resp else resp
                        ck.ok(list(r["content"]) == ["application/problem+json"], f"{op['operationId']} {status}: not problem+json")
        ck.ok(len(ids) == len(set(ids)), "duplicate operationId")
        spec = (CONTRACT / "SPEC.md").read_text()
        m = re.search(r"(\d+) paths, (\d+) HTTP operations", spec)
        ck.ok(m is not None and (int(m.group(1)), int(m.group(2))) == (len(doc["paths"]), len(ids)),
              f"SPEC.md must state '{len(doc['paths'])} paths, {len(ids)} HTTP operations'")
        for path, ref in walk_refs(doc):
            if ref.startswith("../schemas/"):
                file, _, frag = ref[len("../schemas/"):].partition("#")
                try:
                    c.registry.resolver(base_uri=(SCHEMAS / file).resolve().as_uri()).lookup(f"#{frag}")
                    ck.ok(True, "")
                except Exception:  # noqa: BLE001
                    ck.ok(False, f"openapi{path}: unresolved {ref}")
        ck.ok(doc["components"]["parameters"]["Limit"]["schema"]["maximum"] == refmodel.load_json(CONTRACT / "policy" / "limits.v1.json")["limits"]["page.limit_default"]["ceiling"], "page limit maximum equals limits ceiling")


def check_catalogue(c):
    with Check("catalogue") as ck:
        errors = load_json(CONTRACT / "policy" / "errors.v1.json")["errors"]
        codes = [e["code"] for e in errors]
        ck.ok(codes == enum_at(c, "common.v1.json#/$defs/ErrorCode"), "errors.v1.json codes != Problem ErrorCode enum (order and content)")
        core = (ROOT / "include" / "bbf" / "bbf_core.h").read_text()
        native = set(re.findall(r"\b(BBF_(?:OK|CANCELLED|E_[A-Z_]+))\s*=", core))
        for e in errors:
            ck.ok(e["native"] in native, f"{e['code']}: native status {e['native']} not in bbf_core.h")
            ck.ok(400 <= e["status"] <= 599, f"{e['code']}: status")
            ck.ok(not (e["status"] == 404 and e["code"] != "not_found"), f"{e['code']}: 404 reserved for not_found")
        limits = load_json(CONTRACT / "policy" / "limits.v1.json")["limits"]
        for k, v in limits.items():
            ck.ok(0 < v["default"] <= v["ceiling"], f"limit {k}: default must be in (0, ceiling]")
        ck.ok(limits["agent.tool_calls_per_turn"]["default"] == 6, "BE-011 six tool calls per turn")
        approved = {"retention.account_deletion_grace_days": 14, "retention.tombstone_payload_days": 30,
                    "retention.unreferenced_object_days": 7, "retention.backup_days": 35}
        for k, v in approved.items():
            ck.ok(limits.get(k, {}).get("default") == v, f"approved retention default {k} = {v}")
        rp = load_json(CONTRACT / "policy" / "limits.v1.json")["retention_policy"]
        ck.ok({"conversation_history", "approved_memory", "derived_retrieval_data", "revision_evidence", "export"} <= set(rp), "retention policy statements")
        ck.ok(not re.search(r"\b(14|35)[ -]day", (CONTRACT / "SPEC.md").read_text()), "SPEC.md repeats retention numbers instead of naming retention.* keys")
        ck.ok(limits["agent.generating_runs_per_branch"]["ceiling"] == 1, "one generating run per branch")
        kinds = enum_at(c, "common.v1.json#/$defs/EntityKind")
        server = enum_at(c, "common.v1.json#/$defs/ServerEntityKind")
        merge = load_json(CONTRACT / "policy" / "merge.v1.json")
        ck.ok(not set(kinds) & set(server), "sync and server-only kinds overlap")
        ck.ok(set(merge["independent_fields"]) == set(kinds) == set(merge["immutable_fields"]) == set(refmodel.DATA_DEF), "merge tables / DATA_DEF cover exactly EntityKind")
        ck.ok(all(len(k) <= 31 for k in kinds), "entity kind longer than local pending_operation.entity (31)")
        for kind, fields in merge["independent_fields"].items():
            ck.ok(not set(fields) & set(merge["never_merged"].get(kind, [])) and not set(fields) & set(merge["immutable_fields"][kind]),
                  f"{kind}: field both mergeable and never-merged/immutable")
            props = c.docs[(SCHEMAS / "domain.v1.json").as_uri()]["$defs"][refmodel.DATA_DEF[kind]]["properties"]
            for f in fields + merge["never_merged"].get(kind, []) + merge["immutable_fields"][kind]:
                ck.ok(f[1:] in props, f"{kind}: merge table names unknown field {f}")
        roles = load_json(CONTRACT / "policy" / "roles.v1.json")
        ck.ok(list(roles["roles"]) == enum_at(c, "domain.v1.json#/$defs/Role"), "roles.v1.json roles != Role enum")
        for r, acts in roles["roles"].items():
            ck.ok(set(acts) <= set(roles["actions"]), f"role {r}: unknown action")
        ck.ok(set(roles["roles"]["viewer"]) == {"read"}, "viewer is read-only")


def check_local_compat(c):
    with Check("local-compat") as ck:
        mig = "".join((ROOT / "src" / "storage" / "migrations" / f).read_text() for f in ("m0001_identity.h", "m0002_operations.h"))
        common = c.docs[(SCHEMAS / "common.v1.json").as_uri()]["$defs"]
        ck.ok("length(id) = 36" in mig and common["Uuid"]["pattern"].count("[0-9a-f]") == 5, "local ids are 36-char canonical UUIDs")
        ck.ok("length(title) BETWEEN 1 AND 500" in mig and common["Title"]["maxLength"] == 500 and common["Title"]["minLength"] == 1, "title 1..500")
        ck.ok("length(name) BETWEEN 1 AND 200" in mig and common["Name"]["maxLength"] == 200, "name 1..200")
        ck.ok("length(idempotency_key) BETWEEN 1 AND 191" in mig and "{1,191}" in common["IdempotencyKey"]["pattern"], "idempotency key 1..191")
        ck.ok("locale IN ('fa','en')" in mig and common["Locale"]["enum"] == ["fa", "en"], "brand locale fa|en")
        states = re.search(r"state IN \(([^)]*)\)", mig.split("CREATE TABLE pending_operation")[1]).group(1)
        local_states = [s.strip().strip("'") for s in states.split(",")]
        ck.ok(local_states == enum_at(c, "sync.v1.json#/$defs/OutboxState"), "outbox states differ from pending_operation CHECK")
        ck.ok("acked_rev IS NULL OR acked_rev = entity_rev" in mig, "exact-ACK constraint present locally")
        ck.ok("'draft'" in mig and "draft" in enum_at(c, "domain.v1.json#/$defs/ContentStage"), "Phase 02 default status 'draft' is a stage")
        ck.ok("ref_kind IN ('transcript','template','export','publication','asset')" in mig, "content_ref kinds unchanged")
        outbox_c = (ROOT / "src" / "storage" / "bb_stg_outbox.c").read_text()
        ck.ok('"%s:%s:%s:%lld", kind, entity, entity_id' in outbox_c, "local idempotency key scheme kind:entity:id:rev")
        sample = "content.update:content_item:9c8b7a6d-5e4f-4d3c-8b2a-1f0e9d8c7b6a:12"
        ck.ok(re.fullmatch(common["IdempotencyKey"]["pattern"], sample) is not None, "local key accepted by API pattern")


def check_examples(c):
    with Check("examples") as ck:
        idx = load_json(CONTRACT / "examples" / "index.json")["examples"]
        files = {str(p.relative_to(CONTRACT / "examples")) for p in (CONTRACT / "examples").rglob("*.json") if p.name != "index.json"}
        ck.ok(files == {e["file"] for e in idx}, "examples/index.json does not list exactly the example files")
        nv = sum(e["valid"] for e in idx)
        ck.ok(nv >= 30 and len(idx) - nv >= 25, "at least 30 valid and 25 invalid examples")
        for e in idx:
            doc = load_json(CONTRACT / "examples" / e["file"])
            errs = [f"{'/'.join(map(str, x.absolute_path))}: {x.message[:120]}" for x in c.validator_for(e).iter_errors(doc)]
            if not errs and e.get("semantic"):
                errs = semantic_errors(e["semantic"], doc)
            if e["valid"]:
                ck.ok(not errs, f"{e['file']} should be valid: {errs[:3]}")
            else:
                ck.ok(bool(errs), f"{e['file']} should be invalid ({e.get('why')})")


def check_states(c):
    with Check("states") as ck:
        sm = load_json(CONTRACT / "policy" / "state-machines.v1.json")["machines"]
        for name, m in sm.items():
            states = enum_at(c, m["schema_ref"]) if m.get("schema_ref") else m["states"]
            used = {t["from"] for t in m["transitions"]} | {t["to"] for t in m["transitions"]} | set(m["initial"])
            ck.ok(used <= set(states), f"{name}: transition uses unknown state {used - set(states)}")
            reach, frontier = set(m["initial"]), list(m["initial"])
            while frontier:
                s = frontier.pop()
                for t in m["transitions"]:
                    if t["from"] == s and t["to"] not in reach:
                        reach.add(t["to"])
                        frontier.append(t["to"])
            ck.ok(reach == set(states), f"{name}: unreachable states {set(states) - reach}")
            for t in m["transitions"]:
                ck.ok(t["from"] not in m["terminal"], f"{name}: terminal state {t['from']} has an outgoing transition")
        fx = load_json(CONTRACT / "fixtures" / "state" / "sequences.json")["sequences"]
        ck.ok(len(fx) >= 15, "at least 15 state sequences")
        for s in fx:
            m = sm[s["machine"]]
            allowed = {(t["from"], t["to"]) for t in m["transitions"] if t.get("since_phase", 2) <= s.get("phase", 3)}
            seq = s["states"]
            valid = seq[0] in m["initial"] and all((a, b) in allowed for a, b in zip(seq, seq[1:]))
            ck.ok(valid == s["valid"], f"state sequence {s['name']}: expected valid={s['valid']}")
        # O-OD2 parity: the policy's obsoleted_by_resolution edges are exactly the reference model's, and the model
        # obsoletes only proven unsent/no-effect ops (never an uncertain or applied one)
        ob = sm["outbox_op"]
        edges = {(t["from"], t["to"]) for t in ob["transitions"] if t["on"] == "obsoleted_by_resolution"}
        ck.ok(edges == {(f, refmodel.OUTBOX_OBSOLETE_TO) for f in refmodel.OUTBOX_OBSOLETE_FROM},
              f"outbox_op obsoleted_by_resolution edges {sorted(edges)} != reference model")
        ck.ok(all(t.get("since_phase") == 3 and t.get("guard") for t in ob["transitions"] if t["on"] == "obsoleted_by_resolution"),
              "obsoleted_by_resolution edges are phase 3 and guarded")
        states = enum_at(c, ob["schema_ref"])
        for st in states:
            for eff in refmodel.OUTBOX_EFFECTS:
                to = refmodel.outbox_obsolete(st, eff)
                ck.ok((to is not None) == ((st, "failed") in edges and eff in ("unsent", "no_effect")),
                      f"outbox obsolete parity: state={st} effect={eff} -> {to}")
                if to is not None:
                    ck.ok((st, to) in edges, f"outbox obsolete {st}->{to} is not a policy edge")


def check_isolation(c):
    with Check("isolation") as ck:
        fx = load_json(CONTRACT / "fixtures" / "isolation" / "matrix.json")
        actors = fx["actors"]
        ck.ok(len(fx["cases"]) >= 20, "at least 20 isolation cases")
        for case in fx["cases"]:
            got = refmodel.authorize(actors.get(case["actor"]), case["action"], fx["resources"][case["resource"]])
            ck.ok(list(got) == [case["expect"]["status"], case["expect"]["code"]], f"{case['name']}: got {got}, expected {case['expect']}")
        ck.ok(all(case["expect"]["status"] != 403 or fx["resources"][case["resource"]]["tenant_id"] in
                  {m["tenant_id"] for m in actors[case["actor"]]["memberships"]} for case in fx["cases"]), "403 only for visible resources")


OUTBOX_AFTER_RECONCILE = {"applied": "succeeded", "superseded": "conflict", "indeterminate": "conflict", "not_applied": "pending", "in_progress": "unknown"}


def check_sync(c):
    with Check("sync") as ck:
        sm = load_json(CONTRACT / "policy" / "state-machines.v1.json")["machines"]["outbox_op"]
        outbox_moves = {(t["from"], t["to"]) for t in sm["transitions"]}
        ck.ok(set(OUTBOX_AFTER_RECONCILE) == set(refmodel._enum(c, "sync.v1.json", "ReconcileState")), "every reconcile state has an outbox action")
        files = sorted((CONTRACT / "fixtures" / "sync").glob("*.json"))
        ck.ok(len(files) >= 8, "at least 8 sync scenarios")
        resp_v = c.ref_validator("sync.v1.json#/$defs/PushResponse")
        req_v = c.ref_validator("sync.v1.json#/$defs/PushRequest")
        for f in files:
            sc = load_json(f)
            srv = refmodel.SyncServer(c, retention_floor=sc.get("retention_floor", 0))
            for ws, tenant in sc["links"].items():
                srv.link(ws, tenant)
            for i, step in enumerate(sc["steps"]):
                actor = sc["actors"].get(step.get("actor"))
                tag = f"{f.name} step {i} ({step['do']})"
                if step["do"] == "push":
                    errs = [e.message for e in req_v.iter_errors(step["request"])] + semantic_errors("PushRequest", step["request"])
                    ck.ok(not errs, f"{tag}: request invalid {errs[:2]}")
                    out = srv.push(actor, step["request"])
                    ck.ok(not list(resp_v.iter_errors(out)), f"{tag}: response does not match schema")
                    for want, got, op in zip(step["expect"], out["results"], step["request"]["ops"]):
                        for k, v in want.items():
                            if k == "problem_code":
                                ck.ok(got.get("problem", {}).get("code") == v, f"{tag}: op {op['seq']} problem {got.get('problem', {}).get('code')} != {v}")
                            elif k == "merge_possible":
                                ck.ok((got.get("merge") or {}).get("possible") == v, f"{tag}: op {op['seq']} merge possible != {v}")
                            else:
                                ck.ok(got.get(k) == v, f"{tag}: op {op['seq']} {k}={got.get(k)!r} expected {v!r}")
                        if got["status"] == "accepted":
                            ck.ok(got["acked_rev"] == op["entity_rev"] and got["acked_sha256"] == op["sha256"], f"{tag}: ACK not exact")
                    ck.ok(len(out["results"]) == len(step["request"]["ops"]), f"{tag}: one result per op")
                elif step["do"] == "changes":
                    st, body = srv.changes(actor, step["workspace_id"], step.get("brand_id"), step.get("cursor"))
                    ck.ok(st == step["expect"]["status"], f"{tag}: status {st}")
                    if st == 200:
                        got = [(e["kind"], e["id"], e["rev"], e["deleted_at"] is not None) for e in body["changes"]]
                        ck.ok(got == [tuple(x) for x in step["expect"]["changes"]], f"{tag}: changes {got}")
                        ck.ok(not list(c.ref_validator("sync.v1.json#/$defs/ChangesResponse").iter_errors(body)), f"{tag}: changes schema")
                    else:
                        ck.ok(body["code"] == step["expect"]["code"], f"{tag}: code {body['code']}")
                elif step["do"] == "reconcile":
                    rq = step["request"]
                    errs = [e.message for e in c.ref_validator("sync.v1.json#/$defs/ReconcileRequest").iter_errors(rq)]
                    ck.ok(not errs, f"{tag}: reconcile request invalid {errs[:2]}")
                    out = srv.reconcile(actor, rq["device_id"], rq["ops"], rq["workspace_id"])
                    ck.ok(not list(c.ref_validator("sync.v1.json#/$defs/ReconcileResponse").iter_errors(out)), f"{tag}: reconcile response schema")
                    ck.ok([r["state"] for r in out["results"]] == step["expect"], f"{tag}: reconcile {[r['state'] for r in out['results']]}")
                    for want, got in zip(step.get("expect_detail", []), out["results"]):
                        for k, v in want.items():
                            g = got.get(k)
                            if isinstance(v, dict) and isinstance(g, dict):
                                ck.ok(all(g.get(kk) == vv for kk, vv in v.items()), f"{tag}: {k}={g} expected {v}")
                            else:
                                ck.ok(g == v, f"{tag}: {k}={g!r} expected {v!r}")
                    for qry, got in zip(rq["ops"], out["results"]):
                        if got["state"] == "applied":
                            ck.ok(got["acked_rev"] == qry["entity_rev"] and got["acked_sha256"] == qry["sha256"], f"{tag}: reconcile ACK not exact")
                        frm, to = "unknown", OUTBOX_AFTER_RECONCILE[got["state"]]
                        ck.ok(to == "unknown" or (frm, to) in outbox_moves, f"{tag}: outbox {frm}->{to} not allowed")
                        ck.ok(to != "pending" or (got["state"] == "not_applied" and got["evidence"] == "revision_history"),
                              f"{tag}: an op may become pending again only on proven not_applied")
                elif step["do"] == "expire_idempotency":
                    srv.expire_idempotency(actor, step["device_id"], step.get("keys"))
                elif step["do"] == "purge_payloads":
                    srv.purge_payloads(step["entity"], step["entity_id"])
                elif step["do"] == "purge_entity":
                    srv.purge_entity(step["entity"], step["entity_id"])
                elif step["do"] == "begin":
                    srv.in_progress.add((actor["account_id"], step["device_id"], step["key"]))
                elif step["do"] == "link":
                    ck.ok(list(srv.link(step["workspace_id"], step["tenant_id"])) == step["expect"], f"{tag}: link")


def check_sse(c):
    with Check("sse") as ck:
        lim = refmodel.LIMITS
        cases = load_json(CONTRACT / "fixtures" / "sse" / "cases.json")
        ck.ok(len(cases["streams"]) >= 10, "at least 10 SSE stream cases")
        for case in cases["streams"]:
            raw = (CONTRACT / "fixtures" / "sse" / case["file"]).read_bytes()
            for chunk in case.get("chunk_sizes", [len(raw) or 1, 1, 7]):
                p = refmodel.SseParser(case.get("line_max", lim["sse.line_max_bytes"]), case.get("event_max", lim["sse.event_data_max_bytes"]))
                for i in range(0, len(raw), chunk):
                    p.feed(raw[i:i + chunk])
                p.close()
                cl = refmodel.SseClient(c, case["stream"], case["last_seq"])
                if p.error:
                    result = p.error
                else:
                    cl.consume(p.frames)
                    result = cl.result
                tag = f"{case['file']} chunk={chunk}"
                ck.ok(result == case["expect"]["result"], f"{tag}: result {result} != {case['expect']['result']}")
                if not p.error:
                    ck.ok(cl.applied == case["expect"]["applied"], f"{tag}: applied {cl.applied}")
                    ck.ok(cl.duplicates == case["expect"].get("duplicates", []), f"{tag}: duplicates {cl.duplicates}")
                    ck.ok(cl.ignored == case["expect"].get("ignored", []), f"{tag}: ignored {cl.ignored}")
                    ck.ok(p.comments == case["expect"].get("heartbeats", 0), f"{tag}: heartbeats {p.comments}")
        rec = load_json(CONTRACT / "fixtures" / "sse" / "recovery.json")["scenarios"]
        ck.ok(len(rec) >= 8, "at least 8 scope recovery scenarios")
        for sc in rec:
            hub = refmodel.ScopeHub(sc["workspace_id"], sc["brands"], sc["retention_events"])
            cl = refmodel.RecoveringScopeClient(c, hub, sc["subscribe_brand"], buffer_max=sc["expect"].get("buffer_max", refmodel.LIMITS["sse.recovery_buffer_max_events"]),
                                                attempts_max=refmodel.LIMITS["sse.recovery_attempts_max"])
            polled = None
            for st in sc["script"]:
                if "server" in st:
                    k = st["server"]
                    if k == "change":
                        hub.change(st["entity"], st["brand"])
                    elif k == "job":
                        hub.job(st["job"], st["brand"], st["state"])
                    elif k == "future":
                        hub.future_event(st["brand"], st["must_understand"])
                    elif k == "reset":
                        hub.reset(cl.stream)
                else:
                    k = st["client"]
                    if k == "poll_job":
                        polled = list(cl.poll_account_job(st["job"]))
                    else:
                        getattr(cl, k)()
            for env_list in hub.streams.values():
                seqs = [e["seq"] for e in env_list]
                ck.ok(seqs == list(range(seqs[0], seqs[0] + len(seqs))) if seqs else True, f"recovery {sc['name']}: stream seq not gap-free")
                for e in env_list:
                    ck.ok(not list(c.ref_validator("events.v1.json#/$defs/Envelope").iter_errors(e)) or e["type"] not in cl.known,
                          f"recovery {sc['name']}: server emitted an invalid envelope")
            ex = sc["expect"]
            ck.ok(cl.consistent() == ex["consistent"], f"recovery {sc['name']}: consistent={cl.consistent()}")
            ck.ok(cl.recoveries == ex["recoveries"], f"recovery {sc['name']}: recoveries={cl.recoveries}")
            ck.ok(cl.result == ex["result"] and cl.mode == ex["mode"], f"recovery {sc['name']}: result={cl.result} mode={cl.mode}")
            if "applied_live" in ex:
                ck.ok(cl.applied == ex["applied_live"], f"recovery {sc['name']}: applied {cl.applied}")
            if "ignored" in ex:
                ck.ok(cl.ignored == ex["ignored"], f"recovery {sc['name']}: ignored {cl.ignored}")
            if "polled" in ex:
                ck.ok(polled == ex["polled"], f"recovery {sc['name']}: polled {polled}")
            ck.ok(cl.recoveries <= refmodel.LIMITS["sse.recovery_attempts_max"], f"recovery {sc['name']}: unbounded recovery")
        for r in cases["replay"]:
            log = refmodel.EventLog(r["first_retained"], r["last"])
            mode, ids = log.replay_from(r["last_event_id"])
            ck.ok(mode == r["expect"]["mode"] and (ids == r["expect"].get("ids", ids)), f"replay {r['name']}: {mode} {ids}")


def check_native(c, abi_path):
    with Check("native") as ck:
        idx = load_json(CONTRACT / "fixtures" / "native" / "index.json")["fixtures"]
        ck.ok(len(idx) >= 16, "at least 16 native fixtures")
        for e in idx:
            doc = load_json(CONTRACT / "fixtures" / "native" / e["file"])
            errs = [f"{'/'.join(map(str, x.absolute_path))}: {x.message[:100]}" for x in c.ref_validator(e["schema"]).iter_errors(doc)]
            if not errs and e.get("semantic"):
                errs = semantic_errors(e["semantic"], doc)
            if not errs and e.get("cross"):
                errs = cross_native(e["cross"], doc)
            ck.ok(bool(errs) != e["valid"], f"{e['file']}: expected valid={e['valid']} ({e.get('why', '')}) {errs[:2]}")
        # ---- per-operation contracts (C4)
        opdoc = load_json(SCHEMAS / "native" / "operations.v1.json")
        table = opdoc["x-operations"]
        # struct tables (no EngineRequest/operations): media@1 and, in the native 1.6.0 candidate, director_view@1
        struct_caps = [k for k in table if table[k]["table"] not in ("bbf_engine_v1", "bbf_asr_v1")]
        engine_caps = [k for k in table if k not in struct_caps]
        by_op = {}
        for e in idx:
            if "op" in e:
                by_op.setdefault(e["op"], set()).add((e["role"], e["valid"]))
        for cap in engine_caps:
            for op, d in table[cap]["operations"].items():
                key = f"{cap}/{op}"
                ck.ok(by_op.get(key, set()) >= {("request", True), ("request", False), ("result", True), ("result", False)},
                      f"{key}: needs a valid and an invalid request and result fixture")
                # the envelope dispatches: an empty input for this pair must be rejected
                probe = {"schema": "blueberry.engine_request.v1", "request_id": "8d9e0f1a-2b3c-4d8e-8f9a-0b1c2d3e4f60",
                         "capability": cap, "operation": op, "input": {}, "deadline_ms": None}
                ck.ok(bool(list(c.ref_validator("native/engine.v1.json#/$defs/EngineRequest").iter_errors(probe))), f"{key}: EngineRequest does not dispatch input")
                ck.ok(d["call"].split(".")[0] in ("bbf_engine_v1", "bbf_asr_v1"), f"{key}: unknown call table")
        bad_pair = {"schema": "blueberry.engine_request.v1", "request_id": "8d9e0f1a-2b3c-4d8e-8f9a-0b1c2d3e4f60",
                    "capability": "render@1", "operation": "compose", "input": {}, "deadline_ms": None}
        ck.ok(bool(list(c.ref_validator("native/engine.v1.json#/$defs/EngineRequest").iter_errors(bad_pair))), "undeclared (capability, operation) pair accepted")
        manifests = {f.name: load_json(f) for f in sorted((CONTRACT / "fixtures" / "native").glob("manifest-*.json"))}
        valid_manifests = {e["file"] for e in idx if e["file"].startswith("manifest-") and e["valid"]}
        for name, m in manifests.items():
            if name not in valid_manifests:
                continue
            for pr in m["provides"]:
                cap = pr["id"]
                ck.ok(cap in table, f"{name}: unknown capability {cap}")
                if cap not in table:
                    continue
                ck.ok(set(pr["features"]) <= set(table[cap]["features"]), f"{name}: features outside {cap} vocabulary")
                ck.ok(set(pr["operations"]) <= set(table[cap]["operations"]) and (cap in struct_caps or pr["operations"]),
                      f"{name}: operations must be a non-empty subset of {cap}")
            ck.ok(m["module_id"] != "bb.asr" or "media@1" not in m["requires"], f"{name}: ASR consumes host PCM and must not require media@1")
        if abi_path:
            abi = load_json(abi_path)
            ck.ok(abi["pixel_formats"] == enum_at(c, "native/media.v1.json#/$defs/PixelFormat"), "C pixel formats != schema")
            ck.ok(abi["sample_formats"] == enum_at(c, "native/media.v1.json#/$defs/SampleFormat"), "C sample formats != schema")
            ck.ok(abi["outbox_states"] == enum_at(c, "sync.v1.json#/$defs/OutboxState"), "bbf_storage.h BBF_OP_* != OutboxState")
            ck.ok(abi["uuid_buffer"] == 37, "UUID buffers are char[37]")
            ck.ok(abi["contract_version"] == "1.6.0", "native contract is the 1.6.0 admission candidate (1.5.0 + N-1..N-13 + director_view@1/A1, BB-PRODUCT-ADMISSION02)")
            # G-2 / R-3 (PH03-INT03): authoritative 1.5.0 layouts, asserted at compile time by tools/contracts/native_abi_1_5.c
            # and re-checked here exactly (x64). Any difference is a contract change needing independent review.
            if abi.get("pointer_bits") == 64:
                lay = abi.get("layout_1_5") or {}
                want = {"host_api": [56, 56, 64, 72], "media_v1_1": [64, 64, 72], "services_v1": [96, 8, 88],
                        "trust_gate": [32, 56, 112, 56, 64, 72, 80, 88, 96, 104, 112],
                        "account_ops": [72, 72, 80, 88, 96, 104, 112, 120], "ui_context": [224, 224, 232, 240, 248]}
                for k, v in want.items():
                    ck.ok(lay.get(k) == v, f"1.5.0 layout {k} = {lay.get(k)} (required {v})")
            ck.ok(abi["api_contract"] == c.openapi["info"]["version"], "C API contract version != OpenAPI info.version")
            ck.ok(sorted(abi["capabilities"]) == sorted(table), f"header capabilities {abi['capabilities']} != operations table {list(table)}")
            for cap in engine_caps:
                hdr = abi[cap.split("@")[0] + "_ops"]
                ck.ok(hdr == list(table[cap]["operations"]), f"{cap}: header ops {hdr} != operations table")
            ck.ok(abi["asr_pcm"] == {"sample_rate": 16000, "channels": 1, "sample_format": "f32", "max_pull_frames": 480000},
                  f"asr@1 PCM transport {abi['asr_pcm']}")
            hp = opdoc["$defs"]["HostPcm"]["properties"]
            ck.ok((hp["sample_rate"]["const"], hp["channels"]["const"], hp["sample_format"]["const"]) ==
                  (abi["asr_pcm"]["sample_rate"], abi["asr_pcm"]["channels"], abi["asr_pcm"]["sample_format"]), "HostPcm schema != C PCM constants")
            ck.ok(abi["pointer_bits"] == 64, "manifest minimum sizes are for the x64 target (Win11 x64 primary)")
            for cap in struct_caps:   # struct tables: no operations; the minor size symbol, when declared, is in the header
                ck.ok(table[cap]["operations"] == {} or cap == "media@1", f"{cap}: struct table declares operations")
                if "minor_size_symbol" in table[cap]:
                    ck.ok(cap in abi.get("minor_sizes", {}), f"{cap}: minor size {table[cap]['minor_size_symbol']} not in the executed header")
            ck.ok(abi.get("minor_sizes", {}).get("director_view@1") == abi["min_sizes"].get("director_view@1", 0) + 8,
                  "director_view@1 A1 minor = base + one pointer (x64 64 -> 72)")
            provided = []
            for name, m in manifests.items():
                for pr in m["provides"]:
                    if pr["id"] in abi["min_sizes"]:
                        ok_sizes = {abi["min_sizes"][pr["id"]], abi.get("minor_sizes", {}).get(pr["id"])}
                        ck.ok(pr["table_min_size"] in ok_sizes,
                              f"{name}: table_min_size {pr['table_min_size']} not in {pr['id']} sizes {sorted(x for x in ok_sizes if x)}")
                        if name in valid_manifests:
                            provided.append(pr["id"])
            ck.ok(sorted(set(provided)) == sorted(abi["capabilities"]), f"fixture manifests provide {provided}, header declares {abi['capabilities']}")
        else:
            print("        (C ABI table comparison NOT RUN: pass --native-abi from tools/contracts/native_abi_test)")


def cross_native(rule, doc):
    """cross-document rules between native fixtures"""
    nd = CONTRACT / "fixtures" / "native"
    if rule == "subtitle_words_in_transcript":
        tr = load_json(nd / "transcript-fa.json")
        words = {w["id"] for w in tr["words"]}
        if doc["transcript"]["sha256"] != sha256_of(tr):
            return ["subtitle: transcript sha256 does not match the transcript fixture"]
        return [f"subtitle: word {w['word_id']} not in transcript" for c in doc["cues"] for w in c["words"] if w["origin"] != "insert" and w["word_id"] not in words]
    if rule == "render_refs":
        sub = load_json(nd / "subtitle-fa.json")
        if doc["subtitle"] and doc["subtitle"]["document_id"] != sub["document_id"]:
            return ["render: unknown subtitle document"]
        return []
    if rule == "engine_op":
        errs = []
        if doc.get("schema") == "blueberry.engine_request.v1" and doc["operation"] == "compose":
            if doc["input"]["transcript_sha256"] != sha256_of(doc["input"]["transcript"]):
                errs.append("compose: transcript_sha256 != SHA-256(JCS(transcript))")
        if doc.get("schema") == "blueberry.engine_request.v1" and doc["operation"] == "export":
            errs += cross_native("render_refs", doc["input"])
        if doc.get("schema") == "blueberry.engine_result.v1" and doc["status"] == "BBF_OK":
            out = doc["output"]
            if doc["operation"] == "transcribe":
                errs += semantic_errors("Transcript", out)
            if doc["operation"] == "compose":
                errs += semantic_errors("SubtitleDocument", out) + cross_native("subtitle_words_in_transcript", out)
            if doc["operation"] in ("validate_scene",) and out["valid"] != (not out["issues"]):
                errs.append("validate_scene: valid must equal issues == []")
            if doc["operation"] == "import_srt":
                errs += [f"import_srt: cue {i} ends before it starts" for i, q in enumerate(out["cues"]) if q["end_us"] < q["start_us"]]
        return errs
    return [f"unknown cross rule {rule}"]


def _mutations(doc):
    """yield copies of doc with one unknown member added to every nested object (v1.x additions)"""
    import copy as _copy
    paths = []

    def walk(n, path):
        if isinstance(n, dict):
            paths.append(path)
            for k, v in n.items():
                walk(v, path + [k])
        elif isinstance(n, list):
            for i, v in enumerate(n):
                walk(v, path + [i])
    walk(doc, [])
    for path in paths:
        d = _copy.deepcopy(doc)
        node = d
        for k in path:
            node = node[k]
        vals = list(node.values())
        if vals and all(type(v) is type(vals[0]) and type(v) in (str, int) for v in vals):
            node["x_added_in_1_1"] = vals[0]          # map-shaped object (additionalProperties schema): same value shape
        else:
            node["x_added_in_1_1"] = {"note": "member added in a later minor"}
        yield path, d


def check_compat(c):
    with Check("compat") as ck:
        from contractlib import _pointer_get, reader_pointer
        r = c.reader()
        pol = load_json(CONTRACT / "policy" / "compat.v1.json")
        # 1. every enum in the wire schemas is classified exactly once (extensible or closed)
        found = []

        def walk(n, ptr, f):
            if isinstance(n, dict):
                if isinstance(n.get("enum"), list) and "/if/" not in ptr:
                    found.append(f"{f}#{ptr}")
                for k, v in n.items():
                    walk(v, ptr + "/" + k, f)
            elif isinstance(n, list):
                for i, v in enumerate(n):
                    walk(v, ptr + "/" + str(i), f)
        for f in sorted(SCHEMAS.glob("*.json")):
            walk(load_json(f), "", f.name)
        ext = [e["pointer"] for e in pol["extensible_enums"]]
        closed = [e["pointer"] for e in pol["closed_enums"]]
        ck.ok(sorted(found) == sorted(ext + closed) and not set(ext) & set(closed), f"unclassified or stale enums: {sorted(set(found) ^ set(ext + closed))[:5]}")
        # 2. the reader profile is generated: extensible enums accept a future token, closed ones do not, types still hold
        for ptr in ext + closed:
            v = r.ref_validator(ptr)
            fut = "x_future_value_1_1"
            ck.ok(bool(list(v.iter_errors(fut))) == (ptr in closed), f"{ptr}: reader acceptance of an unknown value is wrong")
            ck.ok(bool(list(v.iter_errors(42))), f"{ptr}: reader accepts a wrong type")
            ck.ok(bool(list(c.ref_validator(ptr).iter_errors(fut))), f"{ptr}: writer schema accepts an unknown value")
        # 3. every valid wire example: reader accepts it, plus an unknown member at every object level; writer rejects
        #    the root addition; removing a member the writer requires, or retyping a known member, fails the reader too
        idx = load_json(CONTRACT / "examples" / "index.json")["examples"]
        for e in idx:
            if not e["valid"]:
                continue
            doc = load_json(CONTRACT / "examples" / e["file"])
            if not isinstance(doc, dict):
                continue
            wv, rv = c.validator_for(e), r.validator_for(e)
            ck.ok(not list(rv.iter_errors(doc)), f"{e['file']}: reader rejects a valid writer example")
            for path, d in _mutations(doc):
                errs = list(rv.iter_errors(d))
                ck.ok(not errs, f"{e['file']} +member at /{'/'.join(map(str, path))}: reader rejects ({errs[0].message[:80] if errs else ''})")
                if not path:
                    ck.ok(bool(list(wv.iter_errors(d))), f"{e['file']}: writer accepts an unknown root member")
            for k in list(doc):
                d = {kk: vv for kk, vv in doc.items() if kk != k}
                if list(wv.iter_errors(d)):
                    ck.ok(bool(list(rv.iter_errors(d))), f"{e['file']}: reader accepts payload without required {k}")
                if isinstance(doc[k], (str, int)) and not isinstance(doc[k], bool):
                    d = dict(doc)
                    d[k] = {"retyped": True}
                    ck.ok(bool(list(rv.iter_errors(d))), f"{e['file']}: reader accepts a retyped known member {k}")
        # 4. named positive/negative cases and the reader decisions
        cases = load_json(CONTRACT / "fixtures" / "compat" / "cases.json")
        ck.ok(len(cases["cases"]) >= 12, "at least 12 compat cases")
        for cs in cases["cases"]:
            ck.ok((not list(r.ref_validator(cs["schema"]).iter_errors(cs["doc"]))) == cs["reader_valid"], f"compat {cs['name']}: reader_valid")
            ck.ok((not list(c.ref_validator(cs["schema"]).iter_errors(cs["doc"]))) == cs["writer_valid"], f"compat {cs['name']}: writer_valid")
            if cs.get("what"):
                got = refmodel.compat_action(c, cs["what"], cs["doc"])
                ck.ok(got == cs["action"], f"compat {cs['name']}: action {got} != {cs['action']}")
        for em in cases["emission"]:
            ck.ok(refmodel.may_emit(em["x_since"], em["advertised"]) == em["may_emit"], f"emission {em['name']}")
        # 5. x-since annotations never exceed their schema version
        for uri, doc in c.docs.items():
            ver = tuple(int(x) for x in doc["x-contract"]["version"].split("."))
            for m in re.findall(r'"x-since": "([0-9.]+)"', json.dumps(doc)):
                ck.ok(tuple(int(x) for x in m.split(".")) <= ver, f"{uri}: x-since {m} > schema version")


def check_ci(c):
    """C5: contracts-v1 trigger coverage, read from the workflow itself."""
    with Check("ci") as ck:
        import yaml
        wf = yaml.safe_load((ROOT / ".github" / "workflows" / "contracts-v1.yml").read_text())
        on = wf.get(True) or wf.get("on")
        pr = on.get("pull_request")
        ck.ok("pull_request" in on and "paths" not in (pr or {}) and "paths-ignore" not in (pr or {}), "pull_request must not be path-filtered (required check never stays pending)")
        ck.ok("branches" not in (pr or {}), "pull_request runs for every base branch (main, integration/**, phase branches)")
        push = on.get("push") or {}
        ck.ok("paths" not in push and "paths-ignore" not in push, "push not path-filtered")
        for b in ("main", "integration/**", "docs/backend-agent-contract-v1"):
            glob = lambda g: re.escape(g).replace(r"\*\*", "\0").replace(r"\*", "[^/]*").replace("\0", ".*")
            ck.ok(any(re.fullmatch(glob(p), b.replace("**", "x/y")) for p in push.get("branches", ["**"])), f"push covers {b}")
        ck.ok("workflow_dispatch" in on, "manual dispatch")
        ck.ok(wf.get("concurrency", {}).get("cancel-in-progress") is True, "superseded runs are cancelled")
        text = (ROOT / ".github" / "workflows" / "contracts-v1.yml").read_text()
        for needle in ("--require-hashes", "native_abi_test", "native_abi_1_5.c", "x86_64-w64-mingw32-gcc", "validate.py --native-abi"):
            ck.ok(needle in text, f"workflow step missing: {needle}")
        ck.ok(not re.search(r"uses: [^@\n]+@(?![0-9a-f]{40})", text), "actions pinned by full commit SHA")
        ck.ok("Windows runtime" not in text or "not" in text, "Windows evidence described as cross-compilation only")


def check_transcript(c):
    """native 1.6.0 / transcript admission candidate (BB-PRODUCT-ADMISSION02 B, B-1 closure BB-PRODUCT-ADMISSION03):
    blueberry.subtitle_project.v1 and the shared transcript_ref conformance fixtures (contracts/v1/fixtures/transcript).
    The reference model (tools/contracts/transcript_ref.py) and the independent model
    (tools/contracts/transcript_ref_independent.py, shares no code with it) must both reproduce status, reason AND rule
    of every case, each against the store the case's store_view selects."""
    import transcript_ref as tref
    import transcript_ref_independent as tind
    with Check("transcript") as ck:
        fx = CONTRACT / "fixtures" / "transcript"
        store = load_json(fx / "store.json")["rows"]
        cases = load_json(fx / "cases.json")
        sd = {(r["document_id"], r["rev"]): r for r in store}
        tv = c.ref_validator("native/transcript.v1.json#/$defs/Transcript")
        for r in store:
            if r["data"]["doc_kind"] == "transcript":
                ck.ok(not list(tv.iter_errors(r["data"]["body"])), f"store {r['document_id']} rev {r['rev']}: body is not a valid Transcript")
            ck.ok(not list(c.ref_validator("domain.v1.json#/$defs/DocumentData").iter_errors(r["data"])), f"store {r['document_id']}: DocumentData")
            ck.ok((r["sha256"] != tref.sha_jcs(r["data"])) == r["tampered"], f"store {r['document_id']} rev {r['rev']}: tampered flag")
        ck.ok(sum(1 for r in store if r["tampered"]) >= 1, "store: at least one tampered row")
        rv = c.ref_validator("native/subtitle_project.v1.json#/$defs/TranscriptRef")
        names, rules = set(), set()
        for k in cases["cases"]:
            ck.ok(k["name"] not in names, f"{k['name']}: case names unique")
            names.add(k["name"])
            view = {tuple(x): sd[tuple(x)] for x in k["store_view"]}
            schema_ok = not list(rv.iter_errors(k["transcript_ref"]))
            want = k["expect"]
            if want["status"] == "BBF_OK":
                ck.ok(schema_ok, f"{k['name']}: accepted ref must be schema-valid")
            try:
                whole = tref.reassemble(k["transcript_ref"], tref.verify(k["transcript_ref"], view, k["project_content_id"], cases["snapshot_max_bytes"]))
                got = ("BBF_OK", None, None)
                ck.ok(want.get("transcript_sha256") == tref.sha_jcs(whole), f"{k['name']}: reassembled transcript digest")
                ck.ok(not list(tv.iter_errors(whole)), f"{k['name']}: reassembled body is not a valid Transcript")
                sm = tref.summary(k["transcript_ref"], whole)
                ck.ok(want.get("confidence") == sm["confidence"] and want.get("provenance") == sm["provenance"], f"{k['name']}: confidence/provenance summary")
            except tref.Refused as e:
                got = (e.status, e.reason, e.rule)
            rules.add(got[2])
            ck.ok(got == (want["status"], want["reason"], want["rule"]), f"{k['name']}: reference {got} != fixture {want['status']} {want['reason']} {want['rule']}")
            ind, _ = tind.outcome(k["transcript_ref"], view, k["project_content_id"], cases["snapshot_max_bytes"])
            ck.ok(ind == got, f"{k['name']}: independent model {ind} != reference {got}")
        every = {"R0a", "R0b", "R0c", "R0d", "R1", "R2", "R3", "R4", "R5", "R6", "R7", "R8", "R9", "R10", "R11a", "R11b", "R11c",
                 "R12a", "R12b", "R12c", "R12d", "R13a", "R13b", "R13c", "R13d", "R14"}
        ck.ok(every <= rules, f"every rule decides at least one case (missing {sorted(every - rules)})")
        ok_view = {tuple(x): sd[tuple(x)] for x in next(k for k in cases["cases"] if k["name"] == "ok_three_parts")["store_view"]}
        pv = c.ref_validator("native/subtitle_project.v1.json#/$defs/SubtitleProject")
        for pj in load_json(fx / "projects.json")["projects"]:
            errs = list(pv.iter_errors(pj["body"]))
            ck.ok(bool(errs) != pj["valid"], f"project {pj['name']}: expected valid={pj['valid']} {[e.message[:80] for e in errs[:2]]}")
            if pj["valid"]:
                b = pj["body"]
                ok = b["transcript_ref"]["content_id"] == b["content_id"]
                whole = tref.reassemble(b["transcript_ref"], tref.verify(b["transcript_ref"], ok_view, b["content_id"]))
                tref.check_edits(b["edits"], whole)
                ck.ok(ok and all(o["word_id"] in {w["id"] for w in whole["words"]} for o in b["overrides"]), f"project {pj['name']}: references")
        whole3 = next(k for k in cases["cases"] if k["name"] == "ok_three_parts")["expect"]["reassembled"]
        for ec in load_json(fx / "projects.json")["edit_cases"]:
            try:
                tref.check_edits(ec["edits"], whole3)
                got = ("BBF_OK", None)
            except tref.Refused as e:
                got = (e.status, e.reason)
            ck.ok(got == (ec["expect"]["status"], ec["expect"]["reason"]), f"edit case {ec['name']}: {got}")
        for v in load_json(fx / "jcs.json")["vectors"]:
            from contractlib import canonical
            cv = canonical(json.loads(v["input"]))
            ck.ok(cv == v["jcs"] and hashlib.sha256(cv.encode("utf-8")).hexdigest() == v["sha256"], f"jcs {v['name']}")
            ck.ok(tind.jcs(json.loads(v["input"])) == v["jcs"], f"jcs {v['name']}: independent canonicaliser")
            ck.ok(v["noncanonical_sha256"] in (None,) or v["noncanonical_sha256"] != v["sha256"], f"jcs {v['name']}: non-canonical digest equals")


def check_qa_regression(c, abi_path):
    """Corrected regression of the Phase 02.5 QA probes Q0-Q5 (qa/contracts-v1-phase02.5/adversarial.py, kept unchanged
    as original evidence). Each probe's scenario is replayed against the corrected contract with the corrected expectation."""
    with Check("qa-regression") as ck:
        import yaml
        d = yaml.safe_load(OPENAPI.read_text())
        methods = ("get", "put", "post", "delete", "patch", "head", "options", "trace")
        nops = sum(1 for v in d["paths"].values() for m in v if m in methods)
        spec = (CONTRACT / "SPEC.md").read_text()
        ck.ok(f"{len(d['paths'])} paths, {nops} HTTP operations" in spec and not re.search(r"`/api/v1`, \d+ operations", spec), "Q0: SPEC counts paths and HTTP operations")
        # Q1: the same five payloads + a v1.1 member pass the generated reader profile; writers stay strict
        r = c.reader()
        for f, ref in (("valid/entity-content-item.json", "domain.v1.json#/$defs/Entity"), ("valid/sync-push-response.json", "sync.v1.json#/$defs/PushResponse"),
                       ("valid/agent-message-completed.json", "agent.v1.json#/$defs/Message"), ("valid/event-sync-changed.json", "events.v1.json#/$defs/Envelope"),
                       ("valid/capabilities.json", "domain.v1.json#/$defs/Capabilities")):
            doc = dict(load_json(CONTRACT / "examples" / f), x_added_in_1_1=True)
            ck.ok(not list(r.ref_validator(ref).iter_errors(doc)), f"Q1: reader rejects {f} + v1.1 member")
            ck.ok(bool(list(c.ref_validator(ref).iter_errors(doc))), f"Q1: writer accepts {f} + unknown member")
        unk = next(x for x in load_json(CONTRACT / "fixtures" / "sse" / "cases.json")["streams"] if x["file"] == "unknown-event-type.sse")
        ck.ok(unk["expect"] == {"result": "ok", "applied": [], "ignored": [1]}, "Q1: unknown event type advances and is ignored")
        # Q2: the probe's two scenarios with revision-identity queries -> applied; key alone -> never not_applied
        sc = load_json(CONTRACT / "fixtures" / "sync" / "01-exact-ack-and-duplicate.json")
        actor, req0 = sc["actors"]["owner_a"], sc["steps"][0]["request"]
        ci = next(o for o in req0["ops"] if o["entity"] == "content_item")
        for scenario in ("head_advanced", "head_equal"):
            srv = refmodel.SyncServer(c)
            for w, t in sc["links"].items():
                srv.link(w, t)
            srv.push(actor, req0)
            d2 = dict(ci["data"], title="A edit (rev 2)")
            op2 = dict(ci, op_id="3a4b5c6d-7e8f-4a3b-9c4d-0000000000a2", seq=4, idempotency_key=f"content_item.update:content_item:{ci['entity_id']}:2",
                       entity_rev=2, op="update", base_rev=1, base_sha256=sha256_of(ci["data"]), data=d2, sha256=sha256_of(d2))
            srv.push(actor, dict(req0, ops=[op2]))
            if scenario == "head_advanced":
                d3 = dict(d2, title="B edit (rev 3)")
                op3 = dict(op2, op_id="3a4b5c6d-7e8f-4a3b-9c4d-0000000000b3", seq=1, idempotency_key=op2["idempotency_key"][:-1] + "3", entity_rev=3,
                           base_rev=2, base_sha256=sha256_of(d2), data=d3, sha256=sha256_of(d3))
                srv.push(actor, dict(req0, device_id="0d1e2f3a-4b5c-4d0e-8f1a-0000000000bb", ops=[op3]))
            srv.expire_idempotency(actor, req0["device_id"])
            q = {k: op2[k] for k in ("idempotency_key", "op_id", "entity", "entity_id", "entity_rev", "op", "sha256")}
            res = srv.reconcile(actor, req0["device_id"], [q])["results"][0]
            ck.ok(res["state"] == "applied" and res["acked_rev"] == 2 and res["acked_sha256"] == op2["sha256"], f"Q2 {scenario}: {res['state']}")
            ck.ok(srv.reconcile(actor, req0["device_id"], [op2["idempotency_key"]])["results"][0]["state"] == "indeterminate", f"Q2 {scenario}: bare expired key must not be not_applied")
        # Q3: scope watermark header, per-filter stream identity, Job has no ambiguous last_event_seq, null-scope jobs polled
        ev = d["paths"]["/events"]["get"]
        ck.ok("Blueberry-Event-Seq" in ev.get("x-response-headers", []) and "Blueberry-Event-Seq" in ev["responses"]["200"].get("headers", {}), "Q3: /events watermark header")
        job = c.docs[(SCHEMAS / "domain.v1.json").as_uri()]["$defs"]["Job"]
        ck.ok("last_event_seq" not in job["properties"] and "version" in job["required"], "Q3: Job carries version, not a stream position")
        ws, br = "6f1c2a4e-8b7d-4c3e-9a21-5d4e3f2a1b0c", "1a2b3c4d-5e6f-4a1b-8c2d-3e4f5a6b7c8d"
        hub = refmodel.ScopeHub(ws, [br, "2b3c4d5e-6f7a-4b2c-8d3e-4f5a6b7c8d9e"])
        hub.change("9c8b7a6d-5e4f-4d3c-8b2a-000000000901", br)
        hub.change("9c8b7a6d-5e4f-4d3c-8b2a-000000000902", "2b3c4d5e-6f7a-4b2c-8d3e-4f5a6b7c8d9e")
        hub.change("9c8b7a6d-5e4f-4d3c-8b2a-000000000903", br)
        frames = [{"id": str(e["seq"]), "event": e["type"], "data": json.dumps(e)} for e in hub.streams[hub.sid(br)]]
        cl = refmodel.SseClient(c, hub.sid(br), 0)
        cl.consume(frames)
        ck.ok(cl.result == "ok" and cl.applied == [1, 2], f"Q3: brand-filtered stream {cl.result} {cl.applied}")
        ck.ok("polling GET /jobs/{job_id}" in json.dumps(job["properties"]["scope"]), "Q3: scope-null jobs are polled")
        # Q4: every declared op has schema mapping and request fixtures; manifests carry the exported minimums
        hdr = (CONTRACT / "native" / "bbf_interop_v1.h").read_text()
        fx_text = " ".join(p.read_text() for p in (CONTRACT / "fixtures" / "native").glob("*.json"))
        sch_text = " ".join(p.read_text() for p in (SCHEMAS / "native").glob("*.json"))
        for cap in ("ASR", "SUBTITLE", "RENDER", "DIRECTOR"):
            for n in re.findall(r'"([a-z_]+)"', re.search(rf"#define BBF_{cap}_OPS\s*\{{([^}}]*)\}}", hdr).group(1)):
                ck.ok(re.search(rf'"{n}"\s*:\s*\{{', sch_text) is not None and f'"operation": "{n}"' in fx_text, f"Q4: {cap.lower()}.{n} mapping/fixture")
        if abi_path:
            mins = load_json(abi_path)["min_sizes"]
            minors = load_json(abi_path).get("minor_sizes", {})   # native 1.6.0 candidate: the signed interop minor is exported too
            for f in sorted((CONTRACT / "fixtures" / "native").glob("manifest-*.json")):
                for pr in load_json(f)["provides"]:
                    if pr["id"] in mins:
                        ck.ok(pr["table_min_size"] in (mins[pr["id"]], minors.get(pr["id"])), f"Q4: {f.name} table_min_size")
        # Q5: the probe's trigger matrix, evaluated with GitHub filter semantics (no filter = everything; ** crosses '/').
        #     The original probe translates ** to a single path segment, so it cannot recognise an unfiltered trigger.
        wf = yaml.safe_load((ROOT / ".github" / "workflows" / "contracts-v1.yml").read_text())
        on = wf.get(True) or wf.get("on")

        def fires(event, branch, path):
            cfg = on.get(event)
            if cfg is None:
                return False
            g = lambda x: re.escape(x).replace(r"\*\*", "\0").replace(r"\*", "[^/]*").replace("\0", ".*")
            okb = "branches" not in cfg or any(re.fullmatch(g(b), branch) for b in cfg["branches"])
            okp = "paths" not in cfg or any(re.fullmatch(g(p), path) for p in cfg["paths"])
            return okb and okp
        for ev_, br_, path in (("push", "integration/phase-03", "contracts/v1/x"), ("pull_request", "integration/phase-03", "contracts/v1/x"),
                               ("pull_request", "main", "server/app.py"), ("pull_request", "main", "src/net/bbf_api.c"),
                               ("pull_request", "main", "engines/asr/x.c"), ("pull_request", "main", "contracts/v1/x"),
                               ("push", "qa/contracts-v1-phase02.5-review", "qa/x"), ("pull_request", "phase-05/director", "include/bbf/bbf_core.h"),
                               ("pull_request", "integration/phase-03", "src/storage/bb_stg_outbox.c")):
            ck.ok(fires(ev_, br_, path), f"Q5: {ev_} {br_} {path} does not run contracts-v1")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--native-abi")
    ap.add_argument("--report")
    a = ap.parse_args()
    c = Contract()
    for fn in (check_schemas, check_openapi, check_catalogue, check_local_compat, check_examples, check_compat, check_states, check_isolation, check_sync, check_sse, check_ci):
        fn(c)
    check_native(c, a.native_abi)
    check_transcript(c)
    check_qa_regression(c, a.native_abi)
    total_fail = sum(len(r.failures) for r in RESULTS)
    total_pass = sum(r.passed for r in RESULTS)
    print(f"\ncontract v1: {total_pass} assertions passed, {total_fail} failed, {len(RESULTS)} checks")
    if a.report:
        json.dump({"checks": [{"name": r.name, "passed": r.passed, "failures": r.failures} for r in RESULTS],
                   "passed": total_pass, "failed": total_fail, "native_abi": bool(a.native_abi)}, open(a.report, "w"), indent=1)
    return 1 if total_fail else 0


if __name__ == "__main__":
    sys.exit(main())
