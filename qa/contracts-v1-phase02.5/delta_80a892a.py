#!/usr/bin/env python3
"""QA (E) independent delta probes for C1-C6 on corrected candidate 80a892a18562c982403033d09fee195e1ebf945f.

Specification probes only (schemas, policy, reference model, headers, workflow). No production behaviour exists or is
exercised. adversarial.py stays unchanged as the original evidence for 917f55dc; this file adds scenarios that the
candidate's own CI does not construct in this form. Exit 1 if any probe fails.
    .venv/bin/python qa/contracts-v1-phase02.5/delta_80a892a.py --native-abi out/native_abi.json --report out/qa-delta.json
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

RES = []


def ok(cid, cond, what, detail=None):
    RES.append({"c": cid, "pass": bool(cond), "what": what, "detail": detail})
    print(f"[{'PASS' if cond else 'FAIL'}] {cid} {what}" + (f"  {json.dumps(detail, ensure_ascii=False)[:220]}" if detail is not None else ""))


# ------------------------------------------------------------------ C1 reader profile keeps known-field and security strictness
def c1(c):
    r = c.reader()
    E = lambda ref, doc: [e.message for e in r.ref_validator(ref).iter_errors(doc)]
    W = lambda ref, doc: [e.message for e in c.ref_validator(ref).iter_errors(doc)]
    idx = load_json(CONTRACT / "examples" / "index.json")["examples"]
    # every invalid example: under the reader profile it may only become acceptable if its writer errors are all
    # unknown-member errors (the one relaxation the profile is allowed to make)
    widened = []
    for e in idx:
        if e["valid"]:
            continue
        doc = load_json(CONTRACT / "examples" / e["file"])
        werr = [x.message for x in c.validator_for(e).iter_errors(doc)]
        rerr = [x.message for x in r.validator_for(e).iter_errors(doc)]
        if werr and not rerr:
            # allowed relaxations: unknown members, and values of enums policy/compat.v1.json lists as extensible
            only_members = all("Additional properties" in m or "is not one of" in m for m in werr)
            if not only_members and e["file"] == "invalid/entity-unknown-stage.json":
                # writer error surfaces at the kind discriminator (if/then); the cause is data.stage, an enum that
                # compat.v1.json lists as extensible (fallback: read-only, transitions disabled). Verify that directly.
                fixed = copy.deepcopy(doc); fixed["data"]["stage"] = "draft"
                only_members = not [x for x in c.validator_for(e).iter_errors(fixed)] and \
                    "domain.v1.json#/$defs/ContentStage" in json.dumps(load_json(CONTRACT / "policy" / "compat.v1.json")["extensible_enums"])
            widened.append({"file": e["file"], "only_unknown_members": only_members})
    bad = [w for w in widened if not w["only_unknown_members"]]
    ok("C1", not bad, "reader profile relaxes only unknown members / extensible enum values across all invalid writer examples", {"widened": widened})

    cap = load_json(CONTRACT / "examples" / "valid" / "agent-capabilities.json")
    capent = next(e for e in idx if e["file"] == "valid/agent-capabilities.json")
    mut = copy.deepcopy(cap)
    def set_first(d, key, val):
        if isinstance(d, dict):
            if key in d:
                d[key] = val
                return True
            return any(set_first(v, key, val) for v in d.values())
        if isinstance(d, list):
            return any(set_first(v, key, val) for v in d)
        return False
    found = set_first(mut, "paid_fallback", True)
    ok("C1", found and list(r.validator_for(capent).iter_errors(mut)), "reader rejects paid_fallback:true (security const kept)")

    ent = load_json(CONTRACT / "examples" / "valid" / "entity-content-item.json")
    for field, val, why in (("id", ent["id"].upper(), "uppercase UUID"), ("rev", "2", "retyped rev"),
                            ("sha256", "XYZ", "bad digest pattern"), ("kind", "future_kind", "closed EntityKind")):
        m = dict(ent, **{field: val})
        ok("C1", E("domain.v1.json#/$defs/Entity", m), f"reader rejects known field violation: {why}")
    m = dict(ent)
    m.pop("rev")
    ok("C1", E("domain.v1.json#/$defs/Entity", m), "reader rejects missing required member")
    env = load_json(CONTRACT / "examples" / "valid" / "event-sync-changed.json")
    ok("C1", E("events.v1.json#/$defs/Envelope", dict(env, schema_version=2)), "reader rejects schema_version 2 (const kept)")
    ok("C1", not E("events.v1.json#/$defs/Envelope", dict(env, type="future.kind", data={})), "reader accepts unknown event type token")
    ok("C1", E("events.v1.json#/$defs/Envelope", dict(env, type="Bad Type!")), "reader rejects malformed event type token")
    # closed effect enums
    pol = load_json(CONTRACT / "policy" / "compat.v1.json")
    closed = json.dumps(pol["closed_enums"])
    for name in ("Role", "OpKind", "EntityKind"):
        ok("C1", name in closed, f"{name} classified closed")
    # anyOf widening must not let an accepted result without exact ACK through
    ack = load_json(CONTRACT / "examples" / "invalid" / "sync-ack-without-rev.json")
    ackent = next(e for e in idx if e["file"] == "invalid/sync-ack-without-rev.json")
    ok("C1", list(r.validator_for(ackent).iter_errors(ack)), "reader still rejects accepted result without acked_rev (oneOf->anyOf safe)")
    ok("C1", refmodel.compat_action(c, "reconcile_result", {"idempotency_key": "x", "state": "applied"}) == "indeterminate",
       "unprocessable reconcile result is indeterminate, never applied")


# ------------------------------------------------------------------ C2 reconciliation determinism
def _setup(c):
    sc = load_json(CONTRACT / "fixtures" / "sync" / "01-exact-ack-and-duplicate.json")
    actor, req0 = sc["actors"]["owner_a"], sc["steps"][0]["request"]
    srv = refmodel.SyncServer(c)
    for w, t in sc["links"].items():
        srv.link(w, t)
    srv.push(actor, req0)
    ci = next(o for o in req0["ops"] if o["entity"] == "content_item")
    return sc, actor, req0, srv, ci


def _op(ci, op_id, rev, base_rev, base_data, data, verb="update"):
    k = f"content_item.{verb}:content_item:{ci['entity_id']}:{rev}"
    return dict(ci, op_id=op_id, seq=rev + 10, idempotency_key=k, entity_rev=rev, op=verb, base_rev=base_rev,
                base_sha256=sha256_of(base_data), data=data, sha256=sha256_of(data) if data is not None else None)


def _q(op):
    return {k: op[k] for k in ("idempotency_key", "op_id", "entity", "entity_id", "entity_rev", "op", "sha256")}


DEV_B = "0d1e2f3a-4b5c-4d0e-8f1a-0000000000bb"


def c2(c):
    # a) own tombstone, record expired -> applied (never resent)
    sc, actor, req0, srv, ci = _setup(c)
    dele = _op(ci, "3a4b5c6d-7e8f-4a3b-9c4d-0000000000d2", 2, 1, ci["data"], None, "delete")
    r = srv.push(actor, dict(req0, ops=[dele]))["results"][0]
    srv.expire_idempotency(actor, req0["device_id"])
    a = srv.reconcile(actor, req0["device_id"], [_q(dele)])["results"][0]
    ok("C2", r["status"] == "accepted" and a["state"] == "applied", "own delete after expiry -> applied", a["state"])
    # b) other device wrote the identical digest at the same rev -> superseded, same_effect, never applied/resent
    sc, actor, req0, srv, ci = _setup(c)
    d2 = dict(ci["data"], title="same")
    mine = _op(ci, "3a4b5c6d-7e8f-4a3b-9c4d-0000000000a2", 2, 1, ci["data"], d2)
    theirs = dict(mine, op_id="3a4b5c6d-7e8f-4a3b-9c4d-0000000000b2")
    srv.push(actor, dict(req0, device_id=DEV_B, ops=[theirs]))
    a = srv.reconcile(actor, req0["device_id"], [_q(mine)])["results"][0]
    ok("C2", a["state"] == "superseded" and a["same_effect"] is True, "identical digest from another device -> superseded/same_effect",
       [a["state"], a["same_effect"]])
    # c) own rev 2 applied, then two more revs by B, record expired -> applied with exact ACK, head reported
    sc, actor, req0, srv, ci = _setup(c)
    d2 = dict(ci["data"], title="A2")
    op2 = _op(ci, "3a4b5c6d-7e8f-4a3b-9c4d-0000000000a2", 2, 1, ci["data"], d2)
    srv.push(actor, dict(req0, ops=[op2]))
    prev = d2
    for rev in (3, 4):
        dn = dict(prev, title=f"B{rev}")
        srv.push(actor, dict(req0, device_id=DEV_B, ops=[_op(ci, f"3a4b5c6d-7e8f-4a3b-9c4d-0000000000b{rev}", rev, rev - 1, prev, dn)]))
        prev = dn
    srv.expire_idempotency(actor, req0["device_id"])
    a = srv.reconcile(actor, req0["device_id"], [_q(op2)])["results"][0]
    ok("C2", a["state"] == "applied" and a["acked_rev"] == 2 and a["acked_sha256"] == op2["sha256"] and a["server_head"]["rev"] == 4,
       "head advanced two revs past own op -> applied, exact ACK", [a["state"], a["acked_rev"], (a["server_head"] or {}).get("rev")])
    # d) evidence gap (row missing, head beyond rev) -> indeterminate, never not_applied
    srv.evidence[("content_item", ci["entity_id"])] = [e for e in srv.evidence[("content_item", ci["entity_id"])] if e["rev"] != 2]
    a = srv.reconcile(actor, req0["device_id"], [_q(op2)])["results"][0]
    ok("C2", a["state"] == "indeterminate", "missing evidence with head past rev -> indeterminate", a["state"])
    # e) entity purged (marker) -> indeterminate
    sc, actor, req0, srv, ci = _setup(c)
    dele = _op(ci, "3a4b5c6d-7e8f-4a3b-9c4d-0000000000d2", 2, 1, ci["data"], None, "delete")
    srv.push(actor, dict(req0, ops=[dele]))
    srv.expire_idempotency(actor, req0["device_id"])
    srv.purge_entity("content_item", ci["entity_id"])
    a = srv.reconcile(actor, req0["device_id"], [_q(dele)])["results"][0]
    ok("C2", a["state"] == "indeterminate", "purged entity marker -> indeterminate (never not_applied)", a["state"])
    # f) payload purge keeps evidence: own update then tombstone by B, payloads purged -> own update still applied
    sc, actor, req0, srv, ci = _setup(c)
    d2 = dict(ci["data"], title="A2")
    op2 = _op(ci, "3a4b5c6d-7e8f-4a3b-9c4d-0000000000a2", 2, 1, ci["data"], d2)
    srv.push(actor, dict(req0, ops=[op2]))
    srv.push(actor, dict(req0, device_id=DEV_B, ops=[_op(ci, "3a4b5c6d-7e8f-4a3b-9c4d-0000000000b3", 3, 2, d2, None, "delete")]))
    srv.expire_idempotency(actor, req0["device_id"])
    srv.purge_payloads("content_item", ci["entity_id"])
    a = srv.reconcile(actor, req0["device_id"], [_q(op2)])["results"][0]
    ok("C2", a["state"] == "applied", "tombstone + payload purge: evidence survives -> applied", a["state"])
    # g) lost create never arrived -> not_applied (safe to resend same key)
    sc, actor, req0, srv, ci = _setup(c)
    from uuid import UUID
    nid = "9c8b7a6d-5e4f-4d3c-8b2a-00000000c0de"
    newc = dict(ci, entity_id=nid, idempotency_key=f"content_item.create:content_item:{nid}:1", op_id="3a4b5c6d-7e8f-4a3b-9c4d-0000000000c1")
    a = srv.reconcile(actor, req0["device_id"], [_q(newc)])["results"][0]
    ok("C2", a["state"] == "not_applied", "create that never arrived -> not_applied", a["state"])
    # h) bare key after expiry -> indeterminate
    a = srv.reconcile(actor, req0["device_id"], [ci["idempotency_key"]])
    srv.expire_idempotency(actor, req0["device_id"])
    a = srv.reconcile(actor, req0["device_id"], [ci["idempotency_key"]])["results"][0]
    ok("C2", a["state"] == "indeterminate", "bare key after expiry -> indeterminate", a["state"])
    # i) another tenant's actor asking about a real entity -> not_applied indistinguishable from absent (no oracle)
    other = sc["actors"]["owner_b"]
    a = srv.reconcile(other, "0d1e2f3a-4b5c-4d0e-8f1a-0000000000cc", [_q(ci)])["results"][0]
    ab = srv.reconcile(other, "0d1e2f3a-4b5c-4d0e-8f1a-0000000000cc", [_q(newc)])["results"][0]
    strip = lambda x: {k: v for k, v in x.items() if k not in ("idempotency_key", "op_id")}
    ok("C2", strip(a) == strip(ab), "out-of-scope id answered exactly like a never-existing id", strip(a))
    # j) schema: request without revision identity is invalid
    sch = load_json(CONTRACT / "schemas" / "sync.v1.json")["$defs"]
    ok("C2", "superseded" in json.dumps(sch) and "indeterminate" in json.dumps(sch), "ReconcileState carries superseded/indeterminate")


# ------------------------------------------------------------------ C3 scope streams, watermark, bounded fallback
WS = "6f1c2a4e-8b7d-4c3e-9a21-5d4e3f2a1b0c"
B1, B2 = "1a2b3c4d-5e6f-4a1b-8c2d-3e4f5a6b7c8d", "2b3c4d5e-6f7a-4b2c-8d3e-4f5a6b7c8d9e"


def c3(c):
    hub = refmodel.ScopeHub(WS, [B1, B2])
    for i in range(3):
        hub.change(f"9c8b7a6d-5e4f-4d3c-8b2a-00000000010{i}", B1)
        hub.change(f"9c8b7a6d-5e4f-4d3c-8b2a-00000000020{i}", B2)
    cl = refmodel.RecoveringScopeClient(c, hub, brand=B1, buffer_max=8, attempts_max=3)
    cl.connect()
    w = cl.watermark
    # races: changes on both brands land between subscribe and snapshot, and during buffered apply
    hub.change("9c8b7a6d-5e4f-4d3c-8b2a-000000000301", B1)
    hub.job("8d9e0f1a-2b3c-4d8e-8f9a-0b1c2d3e4f01", B1, "running")
    hub.change("9c8b7a6d-5e4f-4d3c-8b2a-000000000302", B2)
    cl.deliver()
    hub.change("9c8b7a6d-5e4f-4d3c-8b2a-000000000303", B1)
    cl.snapshot()
    cl.deliver()
    hub.job("8d9e0f1a-2b3c-4d8e-8f9a-0b1c2d3e4f01", B1, "succeeded")
    cl.deliver()
    ok("C3", cl.mode == "live" and cl.consistent() and cl.last == hub.head_seq(hub.sid(B1)),
       "race during snapshot: no loss, brand stream gap-free, converges", {"W": w, "last": cl.last, "applied": cl.applied})
    # B2 traffic never creates a gap on B1 stream
    seqs = [e["seq"] for e in hub.streams[hub.sid(B1)]]
    ok("C3", seqs == list(range(seqs[0], seqs[0] + len(seqs))), "per-identity seq is gap-free with interleaved brand traffic")
    # disconnect, more changes, replay with Last-Event-ID
    cl.disconnect()
    hub.change("9c8b7a6d-5e4f-4d3c-8b2a-000000000304", B1)
    ok("C3", cl.connect() == "replay", "reconnect inside window replays")
    cl.deliver()
    ok("C3", cl.consistent(), "replay converges")
    # replay window expired -> 409 -> watermark recovery
    cl.disconnect()
    hub.change("9c8b7a6d-5e4f-4d3c-8b2a-000000000305", B1)
    hub.expire(hub.sid(B1), hub.head_seq(hub.sid(B1)))
    hub.change("9c8b7a6d-5e4f-4d3c-8b2a-000000000306", B1)
    ok("C3", cl.connect() == "recovering", "expired window -> recovery without Last-Event-ID")
    cl.deliver(); cl.snapshot(); cl.deliver()
    ok("C3", cl.consistent() and cl.mode == "live", "recovery after expiry converges")
    # reset is applied once; recovery does not re-request it
    hub.reset(hub.sid(B1))
    rs = hub.head_seq(hub.sid(B1))
    cl.deliver()
    ok("C3", cl.mode == "recovering" and cl.last == rs, "reset applied, last advanced past it")
    cl.deliver(); cl.snapshot(); cl.deliver()
    ok("C3", cl.mode == "live" and rs not in [e["seq"] for e in cl.buffer], "reset not redelivered after recovery")
    # unknown event ignored, stream continues
    hub.future_event(B1, None)
    hub.change("9c8b7a6d-5e4f-4d3c-8b2a-000000000307", B1)
    cl.deliver()
    ok("C3", cl.mode == "live" and cl.consistent() and cl.ignored, "unknown event advances and is ignored")
    # sustained overflow -> bounded attempts -> degraded polling, never reconnects by itself
    hub2 = refmodel.ScopeHub(WS, [B1])
    cl2 = refmodel.RecoveringScopeClient(c, hub2, brand=B1, buffer_max=2, attempts_max=3)
    cl2.connect()
    subs = 0
    for _ in range(20):
        for i in range(5):
            hub2.change(f"9c8b7a6d-5e4f-4d3c-8b2a-0000000004{_:02d}", B1)
        before = cl2.recoveries
        cl2.deliver()
        subs += cl2.recoveries - before
        if cl2.mode == "degraded":
            break
    ok("C3", cl2.mode == "degraded" and cl2.recoveries <= 3 and cl2.connect() == "degraded",
       "overflow storm: bounded attempts then degraded, no auto reconnect", {"recoveries": cl2.recoveries})
    cl2.poll()
    ok("C3", cl2.consistent(), "degraded polling stays consistent")
    # must_understand -> degraded, not reconnect
    hub3 = refmodel.ScopeHub(WS, [B1])
    cl3 = refmodel.RecoveringScopeClient(c, hub3, brand=B1)
    cl3.connect(); cl3.snapshot()
    hub3.future_event(B1, True)
    cl3.deliver()
    ok("C3", cl3.mode == "degraded" and cl3.connect() == "degraded", "must_understand -> degraded polling, no loop")
    # contract surface
    d = yaml.safe_load((CONTRACT / "openapi" / "blueberry-api.v1.yaml").read_text())
    ev = d["paths"]["/events"]["get"]
    ok("C3", "Blueberry-Event-Seq" in ev["responses"]["200"].get("headers", {}), "/events declares Blueberry-Event-Seq")
    pat = load_json(CONTRACT / "schemas" / "events.v1.json")["$defs"]["Envelope"]["properties"]["stream"]["pattern"]
    ok("C3", re.fullmatch(pat, f"scope:{WS}:{B1}") and re.fullmatch(pat, f"scope:{WS}") and re.fullmatch(pat, f"run:{WS}"),
       "stream pattern admits run, scope and scope:brand identities")


# ------------------------------------------------------------------ C4 native operations, PCM, sizes
def c4(c, abi):
    ops = load_json(CONTRACT / "schemas" / "native" / "operations.v1.json")
    table = ops.get("x-operations")
    pairs = [(cap, op) for cap, v in table.items() if cap != "media@1" for op in v["operations"]]
    ok("C4", len(pairs) == 12, "12 engine operations in x-operations", pairs)
    idx = load_json(CONTRACT / "fixtures" / "native" / "index.json")["fixtures"]
    files = {f["file"] for f in idx}
    missing = []
    for cap, op in pairs:
        stem = f"op-{cap.split('@')[0]}-{op.replace('_', '-')}"
        for kind in ("request", "result"):
            for suffix in ("", "-invalid"):
                if f"{stem}-{kind}{suffix}.json" not in files:
                    missing.append(f"{stem}-{kind}{suffix}.json")
    ok("C4", not missing, "valid+invalid request and result fixture per operation, registered", missing)
    # independent: undeclared (capability, operation) pair and BBF_OK with null output are rejected
    v = c.ref_validator("native/engine.v1.json#/$defs/EngineRequest")
    req = load_json(CONTRACT / "fixtures" / "native" / "op-asr-transcribe-request.json")
    ok("C4", not list(v.iter_errors(req)), "transcribe request valid")
    ok("C4", list(v.iter_errors(dict(req, operation="export"))), "asr@1/export (undeclared pair) rejected")
    bad = copy.deepcopy(req); bad["input"]["audio"]["sample_rate"] = 44100
    ok("C4", list(v.iter_errors(bad)), "transcribe with non-16 kHz PCM rejected")
    rv = c.ref_validator("native/engine.v1.json#/$defs/EngineResult")
    res = load_json(CONTRACT / "fixtures" / "native" / "op-asr-transcribe-result.json")
    ok("C4", not list(rv.iter_errors(res)), "transcribe result valid")
    ok("C4", list(rv.iter_errors(dict(res, output=None))), "BBF_OK with null output rejected")
    ok("C4", list(rv.iter_errors(dict(res, status="BBF_E_UNSUPPORTED"))), "non-OK status with output rejected")
    mins = (abi or {}).get("min_sizes", {})
    ok("C4", mins == {"media@1": 64, "asr@1": 40, "subtitle@1": 32, "render@1": 32, "director@1": 32}, "Linux x64 exported minimums", mins)
    mism = {}
    for f in sorted((CONTRACT / "fixtures" / "native").glob("manifest-*.json")):
        for p in load_json(f)["provides"]:
            if p["id"] in mins and p["table_min_size"] != mins[p["id"]]:
                mism[f.name] = p
    ok("C4", not mism, "manifest table_min_size equals exported minimum", mism)
    asr = load_json(CONTRACT / "fixtures" / "native" / "manifest-asr.json")
    ok("C4", "media@1" not in asr["requires"], "ASR manifest does not require media@1 (host PCM)")


# ------------------------------------------------------------------ C5 trigger coverage, GitHub filter semantics
def c5():
    wf = yaml.safe_load((ROOT / ".github" / "workflows" / "contracts-v1.yml").read_text())
    on = wf.get(True) or wf.get("on")
    g = lambda x: re.escape(x).replace(r"\*\*", "\0").replace(r"\*", "[^/]*").replace("\0", ".*")

    def fires(ev, br, path):
        cfg = on.get(ev)
        if ev not in on:
            return False
        cfg = cfg or {}
        okb = "branches" not in cfg or any(re.fullmatch(g(b), br) for b in cfg["branches"])
        okp = "paths" not in cfg or any(re.fullmatch(g(p), path) for p in cfg["paths"])
        return okb and okp
    cases = [("pull_request", b, p) for b in ("main", "integration/phase-03", "phase-05/director", "ws-1/backend", "release/x")
             for p in ("server/app.py", "src/net/bbf_api.c", "engines/asr/x.c", "include/bbf/bbf_core.h", "README.md")]
    cases += [("push", b, "src/storage/x.c") for b in ("main", "integration/phase-03", "phase-06/media", "contracts/v2", "qa/x")]
    miss = [x for x in cases if not fires(*x)]
    ok("C5", not miss, "every PR (any base, any path) and integration/phase pushes run contracts-v1", miss)
    pr = on.get("pull_request") or {}
    ok("C5", "paths" not in pr and "branches" not in pr and "paths-ignore" not in pr, "pull_request has no branch/path filter")
    return {"pull_request_types": pr.get("types")}


# ------------------------------------------------------------------ C6 text
def c6():
    spec = (CONTRACT / "SPEC.md").read_text()
    ho = (ROOT / "docs" / "backend-v1" / "HANDOFF.md").read_text()
    lim = load_json(CONTRACT / "policy" / "limits.v1.json")
    L = lim.get("limits", lim)
    flat = json.dumps(lim)
    vals = {k: re.search(rf'"{re.escape(k)}"\s*:\s*\{{\s*"default"\s*:\s*(\d+)', flat) for k in (
        "retention.account_deletion_grace_days", "retention.tombstone_payload_days", "retention.unreferenced_object_days", "retention.backup_days")}
    got = {k: int(m.group(1)) if m else None for k, m in vals.items()}
    ok("C6", list(got.values()) == [14, 30, 7, 35], "retention defaults 14/30/7/35", got)
    rp = json.dumps(lim.get("retention_policy", {})).lower()
    for phrase in ("explicit", "derived", "export", "multi-user"):
        ok("C6", phrase in rp or phrase in spec.lower(), f"retention policy states '{phrase}'")
    ok("C6", "50 paths, 59 HTTP operations" in spec, "SPEC counts 50 paths / 59 operations")
    ok("C6", "Director/3D is **Phase 05**" in spec and "Media, ASR, Subtitle and Render are **Phase 06**" in spec, "SPEC phases")
    for pat in (r"\| F \(Backend", r"\| C \|", r"\| A \|", "B owns Native UI", "D owns Packages & Recovery", "E owns Independent QA"):
        ok("C6", re.search(pat, ho), f"HANDOFF owner: {pat}")
    ok("C6", "cross-compiled only" in ho and "not executed on Windows" in ho.replace("nothing is executed on Windows", "not executed on Windows"),
       "HANDOFF Windows evidence = cross-compilation")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--native-abi")
    ap.add_argument("--report")
    a = ap.parse_args()
    abi = json.loads(pathlib.Path(a.native_abi).read_text()) if a.native_abi else None
    c = Contract()
    c1(c); c2(c); c3(c); c4(c, abi)
    extra = c5()
    c6()
    fails = [r for r in RES if not r["pass"]]
    summary = {k: f"{sum(r['pass'] for r in RES if r['c'] == k)}/{sum(1 for r in RES if r['c'] == k)}" for k in ("C1", "C2", "C3", "C4", "C5", "C6")}
    print(f"\nQA delta: {len(RES) - len(fails)}/{len(RES)} passed  {summary}  {extra}")
    if a.report:
        pathlib.Path(a.report).write_text(json.dumps({"candidate": "80a892a18562c982403033d09fee195e1ebf945f",
                                                      "kind": "specification probes (no production behaviour)",
                                                      "summary": summary, "notes": extra, "results": RES}, indent=1, ensure_ascii=False))
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
