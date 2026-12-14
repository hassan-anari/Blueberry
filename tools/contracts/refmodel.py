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
    if resource["kind"] == "scope_stream" and resource.get("brand_id") is None and m.get("brand_ids") is not None:
        return 403, "forbidden"      # workspace-wide stream would carry other brands' events: brand-restricted members use scope:<ws>:<brand>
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
        self.evidence = {}       # (kind, id) -> [RevisionEvidence] (content-free, survives payload purge)
        self.purged = {}         # (kind, id) -> {"rev", "sha256"} content-free purge marker after tombstone purge
        self.in_progress = set() # (account_id, device_id, key) currently being applied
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
        self.evidence.setdefault((kind, op["entity_id"]), []).append({
            "kind": kind, "id": op["entity_id"], "rev": op["entity_rev"], "parent_rev": op["base_rev"], "sha256": ent["sha256"],
            "deleted": op["op"] == "delete", "origin_device_id": device, "origin_op_id": op["op_id"], "server_seq": self.seq,
            "created_at": self.clock, "payload_purged": False})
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

    # ---- retention (SPEC §4.6, §7)
    def expire_idempotency(self, actor, device, keys=None):
        for k in [k for k in self.idem if k[0] == actor["account_id"] and k[1] == device and (keys is None or k[2] in keys)]:
            del self.idem[k]

    def purge_payloads(self, kind, eid):
        """retention.tombstone_payload_days elapsed: revision payloads go, evidence stays."""
        for ent in self.heads.get((kind, eid), [])[:-1]:
            ent["data"] = None
        for ev in self.evidence.get((kind, eid), []):
            ev["payload_purged"] = True

    def purge_entity(self, kind, eid):
        """tombstone purged: evidence collapses to a content-free marker kept until account deletion."""
        last = self.evidence[(kind, eid)][-1]
        self.purged[(kind, eid)] = {"rev": last["rev"], "sha256": last["sha256"], "workspace_id": self.head(kind, eid)["workspace_id"],
                                    "brand_id": self.head(kind, eid)["brand_id"]}
        self.heads.pop((kind, eid))
        self.evidence.pop((kind, eid))

    def reconcile(self, actor, device, queries, workspace_id=None):
        """Revision-aware reconciliation (sync.v1.json ReconcileRequest). A bare key (legacy probe input) carries no
        revision identity: it is answered from the idempotency record only, and its absence is never not_applied."""
        out = []
        for q in queries:
            out.append(self._reconcile_one(actor, device, q, workspace_id))
        return {"results": out}

    def _reconcile_one(self, actor, device, q, workspace_id):
        acct = actor["account_id"]
        if isinstance(q, str):
            q = {"idempotency_key": q}
        key = q["idempotency_key"]
        base = {"idempotency_key": key, "op_id": q.get("op_id"), "state": "indeterminate", "evidence": "none", "acked_rev": None,
                "acked_sha256": None, "server_seq": None, "server_head": None, "same_effect": None}
        if (acct, device, key) in self.in_progress:
            return dict(base, state="in_progress")
        rec = self.idem.get((acct, device, key))
        if "entity" not in q:                     # no revision identity: record or nothing
            if rec:
                r = rec[1]
                return dict(base, state="applied", evidence="idempotency_record", acked_rev=r["acked_rev"], acked_sha256=r["acked_sha256"], server_seq=r["server_seq"])
            return base
        kind, eid, rev = q["entity"], q["entity_id"], q["entity_rev"]
        marker = self.purged.get((kind, eid))
        head = self.head(kind, eid)
        visible = None
        scope = head or marker
        if scope is not None:
            st, _ = self._scope_ok(actor, "read", scope["workspace_id"], scope["brand_id"])
            visible = st in (200, 410) and (workspace_id is None or scope["workspace_id"] == workspace_id)
        headref = (lambda h: {"rev": h["rev"], "sha256": h["sha256"], "deleted": h["deleted_at"] is not None})(head) if (head and visible) else None
        if rec and visible:
            r = rec[1]
            if r["acked_rev"] == rev and r["acked_sha256"] == q["sha256"]:
                return dict(base, state="applied", evidence="idempotency_record", acked_rev=rev, acked_sha256=q["sha256"],
                            server_seq=r["server_seq"], server_head=headref)
        if scope is not None and not visible:
            # out of scope: answered exactly as an id that never existed here (no existence oracle)
            return dict(base, state="not_applied", evidence="revision_history")
        if marker is not None:
            return dict(base, server_head={"rev": marker["rev"], "sha256": marker["sha256"], "deleted": True})
        if head is None:
            return dict(base, state="not_applied", evidence="revision_history")
        ev = self.evidence.get((kind, eid), [])
        row = next((e for e in ev if e["rev"] == rev), None)
        if row is None:
            if head["rev"] < rev:
                return dict(base, state="not_applied", evidence="revision_history", server_head=headref)
            return dict(base, server_head=headref)          # evidence gap: never assume not applied
        mine = row["origin_device_id"] == device and row["origin_op_id"] == q["op_id"]
        if q["op"] == "delete":
            same = row["deleted"]
        else:
            same = (not row["deleted"]) and row["sha256"] == q["sha256"]
        if mine and same:
            return dict(base, state="applied", evidence="revision_history", acked_rev=rev, acked_sha256=q["sha256"],
                        server_seq=row["server_seq"], server_head=headref)
        return dict(base, state="superseded", evidence="revision_history", server_head=headref, same_effect=same)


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
    """Blueberry layer: envelope validation with the generated READER profile and gap-free seq application. A structurally
    valid envelope of an unknown type advances last and is ignored; with must_understand it degrades the stream
    ('unsupported') without any replay of that event."""

    def __init__(self, contract, stream, last_seq):
        r = contract.reader() if hasattr(contract, "reader") else contract
        self.v = r.ref_validator("events.v1.json#/$defs/Envelope")
        w = contract if getattr(contract, "profile", "writer") == "writer" else Contract()
        self.known = set(_enum(w, "events.v1.json", "EventType"))
        self.stream, self.last = stream, last_seq
        self.applied, self.duplicates, self.ignored, self.result = [], [], [], "ok"

    def consume(self, frames):
        for f in frames:
            try:
                env = json.loads(f["data"])
            except ValueError:
                self.result = "malformed"
                return
            if (not isinstance(env, dict) or list(self.v.iter_errors(env)) or env["stream"] != self.stream
                    or f["id"] != str(env["seq"]) or f["event"] != env["type"]):
                self.result = "malformed"
                return
            if env["seq"] <= self.last:
                self.duplicates.append(env["seq"])
                continue
            if env["seq"] != self.last + 1:
                self.result = "gap"
                return
            self.last = env["seq"]
            if env["type"] not in self.known:
                self.ignored.append(env["seq"])
                if env.get("must_understand"):
                    self.result = "unsupported"
                    return
                continue
            self.applied.append(env["seq"])
            if env["type"] == "stream.reset":
                self.result = "reset"
                return


def _enum(contract, file, name):
    return contract.docs[(CONTRACT / "schemas" / file).resolve().as_uri()]["$defs"][name]["enum"]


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


# ------------------------------------------------------------------ scope streams and race-safe recovery (SPEC §5.3)

class ScopeHub:
    """Server model of scope event streams. One gap-free seq per stream identity: scope:<ws> (all events of the
    workspace) and scope:<ws>:<brand> (that brand's events plus workspace-level events). Events are appended in the same
    transaction as the change they describe, so any change whose event seq <= W is visible to a snapshot taken after W
    was read. The sync sequence is separate and never used as an event seq."""

    def __init__(self, workspace_id, brands, retention_events=10000):
        self.ws, self.brands = workspace_id, list(brands)
        self.streams = {self.sid(None): []}
        for b in self.brands:
            self.streams[self.sid(b)] = []
        self.first = {k: 1 for k in self.streams}
        self.retention = retention_events
        self.entities, self.jobs, self.account_jobs = {}, {}, {}
        self.sync_seq = 0
        self.clock = "2026-12-09T08:00:00.000Z"

    def sid(self, brand):
        return f"scope:{self.ws}" if brand is None else f"scope:{self.ws}:{brand}"

    def _targets(self, brand):
        return [self.sid(None)] + ([self.sid(brand)] if brand is not None else [self.sid(b) for b in self.brands])

    def _append(self, brand, etype, data, must_understand=None):
        for st in self._targets(brand):
            seq = (self.streams[st][-1]["seq"] if self.streams[st] else self.first[st] - 1) + 1
            env = {"schema_version": 1, "stream": st, "seq": seq, "type": etype, "created_at": self.clock, "data": data}
            if must_understand is not None:
                env["must_understand"] = must_understand
            self.streams[st].append(env)
            while len(self.streams[st]) > self.retention:
                self.streams[st].pop(0)
                self.first[st] += 1

    def change(self, entity_id, brand):
        self.sync_seq += 1
        rev = self.entities.get(entity_id, (brand, 0))[1] + 1
        self.entities[entity_id] = (brand, rev)
        self._append(brand, "sync.changed", {"workspace_id": self.ws, "brand_id": brand, "server_seq": self.sync_seq})

    def job(self, job_id, brand, state):
        if brand == "account":
            v = self.account_jobs.get(job_id, (None, 0))[1] + 1
            self.account_jobs[job_id] = (state, v)       # scope null: no stream, polled
            return
        v = self.jobs.get(job_id, (brand, None, 0))[2] + 1
        self.jobs[job_id] = (brand, state, v)
        self._append(brand, "job.updated", {"job": {"id": job_id, "kind": "export", "scope": {"workspace_id": self.ws, "brand_id": brand},
                                                    "state": state, "progress": None, "stage": None, "attempt": 1, "created_at": self.clock,
                                                    "updated_at": self.clock, "finished_at": None, "result_ref": None, "error": None,
                                                    "version": v}})

    def future_event(self, brand, must_understand):
        self._append(brand, "future.event", {"note": "type added in a later minor"}, must_understand)

    def reset(self, stream, reason="permission_changed"):
        st = self.streams[stream]
        seq = (st[-1]["seq"] if st else self.first[stream] - 1)
        st.append({"schema_version": 1, "stream": stream, "seq": seq + 1, "type": "stream.reset", "created_at": self.clock,
                   "data": {"reason": reason, "snapshot_seq": seq}})

    def expire(self, stream, through_seq):
        self.streams[stream] = [e for e in self.streams[stream] if e["seq"] > through_seq]
        self.first[stream] = max(self.first[stream], through_seq + 1)

    def head_seq(self, stream):
        st = self.streams[stream]
        return st[-1]["seq"] if st else self.first[stream] - 1

    def subscribe(self, stream, last_event_id):
        """-> (status, watermark W or None, start position). 200 without Last-Event-ID: live from W+1, W in the
        Blueberry-Event-Seq header. With Last-Event-ID: replay from L+1 if retained, else 409 snapshot_required."""
        w = self.head_seq(stream)
        if last_event_id is None:
            return 200, w, w + 1
        n = int(last_event_id)
        if n > w or n + 1 < self.first[stream]:
            return 409, None, None
        return 200, w, n + 1

    def frames(self, stream, from_seq):
        return [e for e in self.streams[stream] if e["seq"] >= from_seq]

    def projection(self, brand):
        ents = {k: v[1] for k, v in self.entities.items() if brand is None or v[0] in (brand, None)}
        jobs = {k: (v[1], v[2]) for k, v in self.jobs.items() if brand is None or v[0] in (brand, None)}
        return ents, jobs


class RecoveringScopeClient:
    """Desktop model of the race-safe scope-stream procedure (SPEC §5.3):
      1. subscribe WITHOUT Last-Event-ID, read W (Blueberry-Event-Seq), buffer frames > W (bounded);
      2. snapshot: /sync/changes from the stored cursor until has_more=false, GET /jobs for the scope;
      3. apply buffered frames W+1.. in order; every apply is idempotent against the snapshot (sync.changed -> pull,
         job.updated -> only if version > held); then live.
    Reconnect uses Last-Event-ID = last; 409 / gap / malformed / reset -> procedure again. Attempts are bounded
    (sse.recovery_attempts_max) with backoff, then 'degraded' polling; no state ever re-requests an event it already
    advanced past, so a reset or unknown event cannot loop."""

    def __init__(self, contract, hub, brand=None, buffer_max=1024, attempts_max=5):
        self.hub, self.brand = hub, brand
        self.stream = hub.sid(brand)
        self.c = contract
        self.entities, self.jobs = {}, {}
        self.last = None
        self.mode = "disconnected"
        self.buffer, self.buffer_max = [], buffer_max
        self.watermark = None
        self.attempts, self.attempts_max = 0, attempts_max
        self.recoveries, self.applied, self.ignored, self.pulls = 0, [], [], 0
        self.result = "ok"
        self.v = contract.reader().ref_validator("events.v1.json#/$defs/Envelope")
        self.known = set(_enum(contract, "events.v1.json", "EventType"))
        self.cursor_pos = 0

    # -- transport
    def connect(self):
        if self.mode == "degraded":
            return "degraded"          # needs a client update or an explicit user retry; never auto-reconnects
        if self.last is not None and self.mode in ("disconnected",):
            st, w, start = self.hub.subscribe(self.stream, str(self.last))
            if st == 200:
                self.mode, self.pos = "live", start
                return "replay"
        return self._start_recovery()

    def _start_recovery(self):
        self.attempts += 1
        if self.attempts > self.attempts_max:
            self.mode = "degraded"
            return "degraded"
        st, w, start = self.hub.subscribe(self.stream, None)
        self.mode, self.watermark, self.pos, self.buffer = "recovering", w, start, []
        self.recoveries += 1
        return "recovering"

    def disconnect(self):
        if self.mode != "degraded":
            self.mode = "disconnected" if self.last is not None else "disconnected_fresh"

    def deliver(self):
        """Server writes every frame available since the client's position to the socket."""
        if self.mode not in ("live", "recovering"):
            return
        for env in self.hub.frames(self.stream, self.pos):
            self.pos = env["seq"] + 1
            if self.mode == "recovering":
                if len(self.buffer) >= self.buffer_max:
                    self._start_recovery()     # overflow: drop buffer, new watermark (bounded attempts)
                    return
                self.buffer.append(env)
                continue
            if not self._apply(env):
                return

    def snapshot(self):
        if self.mode != "recovering":
            return
        ents, jobs = self.hub.projection(self.brand)
        self.entities = dict(ents)
        for j, (state, v) in jobs.items():
            if v > self.jobs.get(j, (None, 0))[1]:
                self.jobs[j] = (state, v)
        self.last = self.watermark
        self.mode = "live"
        buf, self.buffer = self.buffer, []
        for env in buf:
            if not self._apply(env):
                return
        self.attempts = 0

    def poll(self):
        """degraded mode: periodic snapshot polling (no stream)"""
        ents, jobs = self.hub.projection(self.brand)
        self.entities = dict(ents)
        self.jobs = dict(jobs)

    def poll_account_job(self, job_id):
        return self.hub.account_jobs.get(job_id)

    # -- envelope handling
    def _apply(self, env):
        frame = {"id": str(env["seq"]), "event": env["type"], "data": json.dumps(env)}
        try:
            e = json.loads(frame["data"])
        except ValueError:
            return self._fail("malformed")
        if list(self.v.iter_errors(e)) or e["stream"] != self.stream:
            return self._fail("malformed")
        if e["seq"] <= self.last:
            return True
        if e["seq"] != self.last + 1:
            return self._fail("gap")
        self.last = e["seq"]
        if e["type"] not in self.known:
            self.ignored.append(e["seq"])
            if e.get("must_understand"):
                self.mode, self.result = "degraded", "unsupported"
                return False
            return True
        if e["type"] == "sync.changed":
            self.pulls += 1
            self.entities = dict(self.hub.projection(self.brand)[0])      # GET /sync/changes from cursor: idempotent
        elif e["type"] == "job.updated":
            j = e["data"]["job"]
            if j["version"] > self.jobs.get(j["id"], (None, 0))[1]:
                self.jobs[j["id"]] = (j["state"], j["version"])
        elif e["type"] == "stream.reset":
            self.applied.append(e["seq"])
            self._start_recovery()
            return False
        self.applied.append(e["seq"])
        return True

    def _fail(self, why):
        self.result = why
        self._start_recovery()
        return False

    def consistent(self):
        ents, jobs = self.hub.projection(self.brand)
        return self.entities == ents and self.jobs == {k: v for k, v in jobs.items()}


# ------------------------------------------------------------------ reader-side compatibility decisions (SPEC §1)

def compat_action(contract, what, doc):
    """Deterministic reader decision for a payload that may carry v1.x additions."""
    r = contract.reader()
    if what == "block":
        known = _enum(contract, "agent.v1.json", "BlockKind")
        if doc.get("kind") in known and not list(r.ref_validator("agent.v1.json#/$defs/Block").iter_errors(doc)):
            return "render"
        if doc.get("fallback_text"):
            return "fallback_text"
        return "unavailable" if doc.get("required") else "skip"
    if what == "problem":
        if list(r.ref_validator("common.v1.json#/$defs/Problem").iter_errors(doc)):
            return "unprocessable"
        if doc["code"] in _enum(contract, "common.v1.json", "ErrorCode"):
            return "code:" + doc["code"]
        return ("retry_later" if doc.get("retryable") else "fail") + f":{doc['status'] // 100}xx"
    if what == "op_result":
        if list(r.ref_validator("sync.v1.json#/$defs/OpResult").iter_errors(doc)):
            return "reconcile"
        return doc["status"]
    if what == "reconcile_result":
        if list(r.ref_validator("sync.v1.json#/$defs/ReconcileResult").iter_errors(doc)):
            return "indeterminate"
        return doc["state"] if doc["state"] in _enum(contract, "sync.v1.json", "ReconcileState") else "indeterminate"
    if what == "job":
        if list(r.ref_validator("domain.v1.json#/$defs/Job").iter_errors(doc)):
            return "unprocessable"
        return doc["state"] if doc["state"] in _enum(contract, "domain.v1.json", "JobState") else "poll"
    if what == "change_item":
        if list(r.ref_validator("domain.v1.json#/$defs/Entity").iter_errors(doc)):
            return "quarantine"
        return "apply"
    raise ValueError(what)


def may_emit(x_since, advertised):
    """A client emits a member/value only if its x-since (absent = 1.0.0) <= the server's advertised schema version."""
    t = lambda v: tuple(int(x) for x in v.split("."))
    return t(x_since or "1.0.0") <= t(advertised)


# ---------------------------------------------------------------- client outbox: obsoleted_by_resolution (O-OD2)
# Reference model of the guarded F-1 transition (state-machines.v1 outbox_op, since_phase 3; owner decision P03-D-15).
# A later local op whose revision a conflict resolution replaced may end `failed` only when its server effect is PROVEN
# absent: never handed to transport ("unsent") or answered without effect ("no_effect": conflict/rejected/blocked result,
# or reconcile not_applied with revision_history evidence). An op that may have been applied ("uncertain") is reconciled
# first; an applied op is never obsoleted. Identity and evidence are kept. Storage mirror: m0007 triggers.
OUTBOX_EFFECTS = ("unsent", "no_effect", "uncertain", "applied")
OUTBOX_OBSOLETE_FROM = ("pending", "blocked")
OUTBOX_OBSOLETE_TO = "failed"
OUTBOX_OBSOLETE_PROVEN = frozenset({"unsent", "no_effect"})


def outbox_obsolete(state, effect):
    """The state an op moves to when a resolution obsoletes it, or None when the move is refused."""
    if state in OUTBOX_OBSOLETE_FROM and effect in OUTBOX_OBSOLETE_PROVEN:
        return OUTBOX_OBSOLETE_TO
    return None
