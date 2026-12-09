"""Executable reference semantics for contract v1 fixtures: sync server model, authorisation oracle, SSE replay log
and SSE client parser. Deterministic, in-memory, contract-test only. It demonstrates that the written rules are
complete and consistent; it is NOT the Phase 03 server or the desktop client."""
import copy
import json

from contractlib import CONTRACT, Contract, canonical, load_json, sha256_of

ROLES = load_json(CONTRACT / "policy" / "roles.v1.json")
MERGE = load_json(CONTRACT / "policy" / "merge.v1.json")
LIMITS = {k: v["default"] for k, v in load_json(CONTRACT / "policy" / "limits.v1.json")["limits"].items()}
ERRORS = {e["code"]: e for e in load_json(CONTRACT / "policy" / "errors.v1.json")["errors"]}
DATA_DEF = {"workspace": "WorkspaceData", "brand": "BrandData", "brand_profile": "BrandProfileData", "content_item": "ContentItemData",
            "plan": "PlanData", "brief": "BriefData", "calendar_entry": "CalendarEntryData", "document": "DocumentData",
            "asset": "AssetData", "approval": "ApprovalData"}


def problem(code, **extra):
    e = ERRORS[code]
    p = {"type": f"urn:blueberry:problem:{code}", "title": code.replace("_", " "), "status": e["status"], "code": code,
         "trace_id": "0" * 32, "retryable": e["retryable"]}
    p.update(extra)
    return p


# ------------------------------------------------------------------ authorisation oracle

def authorize(actor, action, resource):
    """actor: {account_id|None, memberships:[{tenant_id, role, brand_ids|None}]}
    resource: {tenant_id, workspace_id, brand_id|None, kind, owner_account_id|None, deleted: bool}
    returns (http_status, code|None). Order: authn, scope (404, no existence oracle), owner-only, role (403), tombstone."""
    if not actor or not actor.get("account_id"):
        return 401, "unauthenticated"
    m = next((m for m in actor["memberships"] if m["tenant_id"] == resource["tenant_id"]), None)
    if m is None:
        return 404, "not_found"
    if m.get("brand_ids") is not None and resource.get("brand_id") is not None and resource["brand_id"] not in m["brand_ids"]:
        return 404, "not_found"
    if resource["kind"] in ("conversation", "message", "agent_run") and resource.get("owner_account_id") != actor["account_id"]:
        return 404, "not_found"
    if action not in ROLES["roles"][m["role"]]:
        return 403, "forbidden"
    if resource.get("deleted") and action == "read":
        return 410, "entity_deleted"
    return 200, None


# ------------------------------------------------------------------ sync server model

def _top_changes(a, b):
    a, b = a or {}, b or {}
    return {"/" + k for k in set(a) | set(b) if canonical(a.get(k)) != canonical(b.get(k))}


class SyncServer:
    def __init__(self, contract=None, retention_floor=0):
        self.c = contract or Contract()
        self.heads = {}          # (kind, id) -> list of revisions (Entity dicts), index rev-1 (server-accepted history)
        self.idem = {}           # (account_id, device_id, key) -> (canonical op hash, result)
        self.seq = 0
        self.log = []            # (server_seq, kind, id, rev)
        self.retention_floor = retention_floor
        self.links = {}          # workspace_id -> tenant_id
        self.brands = {}         # brand_id -> workspace_id
        self.clock = "2026-12-09T08:00:00Z"

    def link(self, workspace_id, tenant_id):
        if workspace_id in self.links and self.links[workspace_id] != tenant_id:
            return 409, "id_collision"
        self.links[workspace_id] = tenant_id
        return 201, None

    def _scope_ok(self, actor, action, workspace_id, brand_id):
        tenant = self.links.get(workspace_id)
        if tenant is None:
            return 404, "not_found"
        if brand_id is not None and self.brands.get(brand_id) != workspace_id:
            return 404, "not_found"
        return authorize(actor, action, {"tenant_id": tenant, "workspace_id": workspace_id, "brand_id": brand_id, "kind": "entity"})

    def head(self, kind, eid):
        h = self.heads.get((kind, eid))
        return h[-1] if h else None

    def _validate_data(self, kind, data):
        v = self.c.ref_validator(f"domain.v1.json#/$defs/{DATA_DEF[kind]}")
        return [e.message for e in v.iter_errors(data)]

    def _merge(self, kind, op, head):
        hist = self.heads[(kind, op["entity_id"])]
        base = hist[op["base_rev"] - 1] if op["base_rev"] <= len(hist) else None
        none = {"possible": False, "fields": [], "merged_data": None, "merged_sha256": None}
        if op["op"] != "update" or head["deleted_at"] is not None or base is None or base["sha256"] != op["base_sha256"]:
            return none
        local = set(op.get("changed_fields") or _top_changes(base["data"], op["data"]))
        remote = _top_changes(base["data"], head["data"])
        indep = set(MERGE["independent_fields"].get(kind, []))
        if not local <= indep or not remote <= indep or local & remote:
            return none
        merged = copy.deepcopy(head["data"])
        for f in local:
            k = f[1:]
            if k in op["data"]:
                merged[k] = copy.deepcopy(op["data"][k])
            else:
                merged.pop(k, None)
        return {"possible": True, "fields": sorted(local), "merged_data": merged, "merged_sha256": sha256_of(merged)}

    def push(self, actor, req):
        results, unresolved = [], set()
        brand = req["brand_id"]
        for op in req["ops"]:
            key = (op["entity"], op["entity_id"])
            if key in unresolved:
                results.append({"op_id": op["op_id"], "status": "blocked", "reason": "earlier_op_unresolved", "blocked_by": None})
                continue
            r = self._apply(actor, req["device_id"], req["workspace_id"], brand, op)
            if r["status"] != "accepted":
                unresolved.add(key)
            results.append(r)
        return {"results": results}

    def _apply(self, actor, device, ws, brand, op):
        rej = lambda code, **x: {"op_id": op["op_id"], "status": "rejected", "problem": problem(code, **x)}
        kind = op["entity"]
        target_brand = None if kind == "workspace" else (op["entity_id"] if kind == "brand" else brand)
        if kind == "brand" and op["op"] == "create":
            st, code = self._scope_ok(actor, "manage_brand", ws, None)
        else:
            st, code = self._scope_ok(actor, "write" if op["op"] != "delete" else "delete", ws, target_brand)
        if st != 200:
            return rej(code)
        ikey = (actor["account_id"], device, op["idempotency_key"])
        fingerprint = sha256_of({k: v for k, v in op.items() if k not in ("seq", "client_created_at")})
        if ikey in self.idem:
            fp, res = self.idem[ikey]
            if fp != fingerprint:
                return rej("idempotency_key_reused")
            res = copy.deepcopy(res)
            res["duplicate"] = True
            return res
        if op["data"] is not None:
            if sha256_of(op["data"]) != op["sha256"]:
                return rej("validation_failed", errors=[{"pointer": "/sha256", "code": "hash_mismatch"}])
            msgs = self._validate_data(kind, op["data"])
            if msgs:
                return rej("validation_failed", errors=[{"pointer": "/data", "code": "schema"}])
            if len(canonical(op["data"]).encode()) > LIMITS["entity.snapshot_max_bytes"]:
                return rej("payload_too_large")
        head = self.head(kind, op["entity_id"])
        if op["op"] == "create":
            if head is not None:
                if self.links.get(head["workspace_id"]) != self.links.get(ws):
                    return rej("id_collision")
                return {"op_id": op["op_id"], "status": "conflict", "reason": "already_exists", "server_head": head, "merge": None}
        else:
            if head is None:
                return rej("not_found")
            if (head["workspace_id"], head["brand_id"]) != (ws, target_brand):
                return rej("not_found")
            if head["deleted_at"] is not None:
                return {"op_id": op["op_id"], "status": "conflict", "reason": "deleted", "server_head": head, "merge": None}
            if head["rev"] != op["base_rev"] or head["sha256"] != op["base_sha256"]:
                return {"op_id": op["op_id"], "status": "conflict", "reason": "stale_base", "server_head": head,
                        "merge": self._merge(kind, op, head)}
            for f in MERGE["immutable_fields"].get(kind, []):
                k = f[1:]
                if op["data"] is not None and canonical(op["data"].get(k)) != canonical(head["data"].get(k)):
                    return rej("validation_failed", errors=[{"pointer": "/data" + f, "code": "immutable"}])
        self.seq += 1
        ent = {"kind": kind, "id": op["entity_id"], "workspace_id": ws, "brand_id": target_brand, "rev": op["entity_rev"],
               "parent_rev": op["base_rev"], "sha256": sha256_of(op["data"]),
               "created_at": head["created_at"] if head else self.clock, "updated_at": self.clock,
               "deleted_at": self.clock if op["op"] == "delete" else None, "origin_device_id": device, "data": op["data"]}
        self.heads.setdefault((kind, op["entity_id"]), []).append(ent)
        if kind == "brand":
            self.brands[op["entity_id"]] = ws
        self.log.append((self.seq, kind, op["entity_id"], op["entity_rev"]))
        res = {"op_id": op["op_id"], "status": "accepted", "acked_rev": op["entity_rev"], "acked_sha256": op["sha256"],
               "server_seq": self.seq, "duplicate": False}
        self.idem[ikey] = (fingerprint, res)
        return res

    def changes(self, actor, workspace_id, brand_id, cursor):
        after = int(cursor[1:]) if cursor else 0
        if after < self.retention_floor:
            return 409, problem("snapshot_required")
        st, code = self._scope_ok(actor, "read", workspace_id, brand_id)
        if st != 200:
            return st, problem(code)
        latest = {}
        for s, kind, eid, rev in self.log:
            if s > after:
                latest[(kind, eid)] = s
        items = []
        for (kind, eid), s in sorted(latest.items(), key=lambda kv: kv[1]):
            h = self.head(kind, eid)
            if h["workspace_id"] == workspace_id and (brand_id is None or h["brand_id"] in (brand_id, None)):
                items.append(h)
        return 200, {"changes": items, "next_cursor": f"c{self.seq}", "has_more": False, "server_time": self.clock}

    def reconcile(self, actor, device, keys):
        out = []
        for k in keys:
            hit = self.idem.get((actor["account_id"], device, k))
            if hit:
                r = hit[1]
                out.append({"key": k, "state": "applied", "acked_rev": r["acked_rev"], "acked_sha256": r["acked_sha256"], "server_seq": r["server_seq"]})
            else:
                out.append({"key": k, "state": "not_applied", "acked_rev": None, "acked_sha256": None, "server_seq": None})
        return {"results": out}


# ------------------------------------------------------------------ SSE

class SseParser:
    """WHATWG event-stream parsing over bytes with Blueberry's stricter bounds: invalid UTF-8, an over-long line or an
    over-large event is a stream error (the client closes, keeps nothing from the frame, and resyncs)."""

    def __init__(self, line_max, event_max):
        self.line_max, self.event_max = line_max, event_max
        self.buf = b""
        self.first = True
        self.data, self.event, self.id, self.retry = [], "", None, None
        self.frames, self.comments, self.error = [], 0, None

    def feed(self, chunk):
        if self.error:
            return
        self.buf += chunk
        while True:
            cut = None
            for i, b in enumerate(self.buf):
                if b == 0x0A:
                    cut, skip = i, 1
                    break
                if b == 0x0D:
                    if i + 1 == len(self.buf):
                        break          # wait: CR may be the first half of CRLF
                    cut, skip = i, 2 if self.buf[i + 1] == 0x0A else 1
                    break
            if cut is None:
                if len(self.buf) > self.line_max:
                    self.error = "oversized"
                return
            raw, self.buf = self.buf[:cut], self.buf[cut + skip:]
            if len(raw) > self.line_max:
                self.error = "oversized"
                return
            try:
                line = raw.decode("utf-8")
            except UnicodeDecodeError:
                self.error = "invalid_utf8"
                return
            if self.first:
                self.first = False
                line = line.lstrip("\ufeff")
            self._line(line)
            if self.error:
                return

    def close(self):
        """end of stream: a trailing CR is a complete line terminator; an unterminated line or event is discarded"""
        if not self.error and self.buf.endswith(b"\r"):
            self.buf += b"\n"
            self.feed(b"")

    def _line(self, line):
        if line == "":
            if self.data:
                self.frames.append({"id": self.id, "event": self.event or "message", "data": "\n".join(self.data)})
            self.data, self.event = [], ""
            return
        if line.startswith(":"):
            self.comments += 1
            return
        name, _, value = line.partition(":")
        if value.startswith(" "):
            value = value[1:]
        if name == "data":
            self.data.append(value)
            if sum(len(d.encode()) + 1 for d in self.data) > self.event_max:
                self.error = "oversized"
        elif name == "event":
            self.event = value
        elif name == "id":
            if "\x00" not in value:
                self.id = value
        elif name == "retry":
            if value.isdigit():
                self.retry = int(value)


class SseClient:
    """Blueberry layer: envelope validation and gap-free seq application."""

    def __init__(self, contract, stream, last_seq):
        self.v = contract.ref_validator("events.v1.json#/$defs/Envelope")
        self.stream, self.last = stream, last_seq
        self.applied, self.duplicates, self.result = [], [], "ok"

    def consume(self, frames):
        for f in frames:
            try:
                env = json.loads(f["data"])
            except ValueError:
                self.result = "malformed"
                return
            if list(self.v.iter_errors(env)) or env["stream"] != self.stream or f["id"] != str(env["seq"]) or f["event"] != env["type"]:
                self.result = "malformed"
                return
            if env["seq"] <= self.last:
                self.duplicates.append(env["seq"])
                continue
            if env["seq"] != self.last + 1:
                self.result = "gap"
                return
            self.last = env["seq"]
            self.applied.append(env["seq"])
            if env["type"] == "stream.reset":
                self.result = "reset"
                return


class EventLog:
    """Server replay semantics: retained window of (seq, frame); Last-Event-ID replay or snapshot_required."""

    def __init__(self, first_retained, last):
        self.first, self.last = first_retained, last

    def replay_from(self, last_event_id):
        if last_event_id is None:
            return "live", self.last
        n = int(last_event_id)
        if n > self.last:
            return "snapshot_required", None   # client ahead of server: never trusted
        if n + 1 < self.first:
            return "snapshot_required", None
        return "replay", list(range(n + 1, self.last + 1))
