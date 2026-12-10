"""Typed tool registry and execution (BB-AGT-003/008/009; reuses the Phase 01C ToolSpec/ToolRegistry shape and its
validate -> authorise -> approval gate -> execute -> validate-output order, PR #3 @ 520adf1).

Every tool declares: typed input and output (Pydantic, extra=forbid), the role action it needs, sensitivity,
side-effect class, whether approval is required, timeout and result bounds, and whether the model may call it.
Execution of one call:
  1. reject unknown, non-model-callable and scope-injecting calls (tenant/workspace/brand/account ids are never
     model-controllable) and over-limit calls — recorded `rejected`, no mutation;
  2. record the execution `started` (idempotency key = run id + call id; unique) with tool.started + a tool_status block;
  3. ONE fenced transaction: re-check authorisation of the run owner, validate input, run the handler (internal
     effects only: proposed memory, pending proposals, artifacts), validate output, mark `succeeded`, complete the
     tool_status block, append tool.completed and the result blocks. Internal effects therefore commit atomically
     with their record: a crash leaves `started` and provably no effect;
  4. on any handler error: rolled back, recorded `failed`.
The model receives the tool output as untrusted data. No tool publishes, deletes, messages or automates externally:
those capabilities are registered as not model-callable and answer `rejected`."""
from __future__ import annotations

import datetime as dt
import json
from dataclasses import dataclass
from typing import Any, Callable, Literal, Optional, Type

from pydantic import BaseModel, ConfigDict, Field, ValidationError

from .. import authz, db
from ..contract import sha256_of
from ..http import validate_ref
from ..identity import Actor
from ..problems import utcnow
from . import artifacts, memory, proposals, runs, store
from .context import wrap_untrusted
from .core import new_id, tx

SCOPE_KEYS = {"tenant_id", "workspace_id", "brand_id", "account_id", "owner_account_id", "scope"}


class Strict(BaseModel):
    model_config = ConfigDict(extra="forbid", str_strip_whitespace=True)


# ------------------------------------------------------------------ typed inputs / outputs
class Empty(Strict):
    pass


class SearchIn(Strict):
    query: str = Field(min_length=1, max_length=200)
    limit: int = Field(default=10, ge=1, le=20)


class ProposeFactIn(Strict):
    category: str = Field(pattern=r"^[a-z][a-z0-9_]{0,31}$")
    text: str = Field(min_length=1, max_length=2000)


class ContentOp(Strict):
    op: Literal["create", "update"]
    kind: Literal["content_item", "plan", "brief", "calendar_entry", "document"]
    id: Optional[str] = Field(default=None, pattern=r"^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$")
    data: dict


class ProposeChangesIn(Strict):
    summary: str = Field(min_length=1, max_length=500)
    ops: list[ContentOp] = Field(min_length=1, max_length=20)


class ArtifactIn(Strict):
    kind: Literal["content_plan", "script", "shot_list", "calendar_proposal", "generated_file"]
    title: str = Field(min_length=1, max_length=200)
    data: dict
    export_format: Optional[Literal["markdown", "json", "csv"]] = None


class RevertIn(Strict):
    proposal_id: str = Field(pattern=r"^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$")


class ReferenceIn(Strict):
    url: str = Field(pattern=r"^https://", max_length=2048)
    title: str = Field(min_length=1, max_length=300)


class NavParams(Strict):
    id: Optional[str] = Field(default=None, pattern=r"^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$")
    rev: Optional[int] = Field(default=None, ge=1)
    scene: Optional[str] = Field(default=None, pattern=r"^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$")
    panel: Optional[str] = Field(default=None, pattern=r"^[a-z][a-z0-9_]{0,31}$")


class NavigateIn(Strict):
    route_id: str = Field(pattern=r"^(?:[A-Z]{2,6}-[0-9]{2}|OV-[0-9]{2})$")
    params: NavParams = Field(default_factory=NavParams)
    focus_anchor: Optional[str] = Field(default=None, pattern=r"^[A-Z]{2,6}-[0-9]{2}\.[a-z][a-z0-9_]{0,47}$")


class Out(Strict):
    model_config = ConfigDict(extra="allow")
    status: str


@dataclass(frozen=True)
class ToolSpec:
    name: str
    display: dict
    description: str
    input_model: Type[BaseModel]
    action: str                 # roles.v1.json action the run owner must hold
    sensitivity: str            # read | propose | sensitive
    side_effect: str            # none | internal_draft | internal_proposal | external
    approval: str               # none | proposal (the model's call only creates a pending proposal)
    handler: Callable[..., dict]
    timeout_s: int = 10
    max_result_bytes: int = 16384
    model_callable: bool = True
    modes: tuple = ("auto", "plan", "answer_only")
    execution_location: str = "server"      # PH04-AB-M1: "local" = recorded as a local action, executed by the desktop

    def schema(self) -> dict:
        s = self.input_model.model_json_schema()
        return {"name": self.name, "description": self.description, "parameters": s}


# ------------------------------------------------------------------ handlers (run inside the fenced transaction)
def _h_profile(w, conn, a: Empty) -> dict:
    row = db.one(conn, "SELECT rev, data FROM entity_heads WHERE kind='brand_profile' AND id=:b AND deleted_at IS NULL",
                 b=w.run["brand_id"])
    return {"status": "ok", "profile": row["data"] if row else None, "rev": int(row["rev"]) if row else None}


def _h_content_search(w, conn, a: SearchIn) -> dict:
    from .text import normalize_for_match
    q = "%" + normalize_for_match(a.query).replace("%", "").replace("_", "") + "%"
    rows = db.all_(conn, """SELECT h.kind, h.id, h.rev, h.sha256, h.data->>'title' AS title, h.data->>'stage' AS stage
                              FROM entity_heads h WHERE h.brand_id=:b AND h.workspace_id=:w AND h.deleted_at IS NULL
                               AND h.kind IN ('content_item','plan','brief','document')
                               AND lower(coalesce(h.data->>'title','')) LIKE :q ORDER BY h.updated_at DESC LIMIT :n""",
                   b=w.run["brand_id"], w=w.run["workspace_id"], q=q.lower(), n=a.limit)
    return {"status": "ok", "items": [{"kind": r["kind"], "id": str(r["id"]), "rev": int(r["rev"]),
                                       "sha256": r["sha256"], "title": r["title"], "stage": r["stage"]} for r in rows]}


def _h_memory_search(w, conn, a: SearchIn) -> dict:
    rows = memory.retrieve(conn, str(w.run["brand_id"]), a.query, a.limit)
    return {"status": "ok", "facts": [{"id": str(r["id"]), "category": r["category"], "text": r["value_text"]}
                                      for r in rows]}


def _h_propose_fact(w, conn, a: ProposeFactIn) -> dict:
    scope = {"tenant_id": str(w.run["tenant_id"]), "workspace_id": str(w.run["workspace_id"]),
             "brand_id": str(w.run["brand_id"])}
    src = {"kind": "message", "id": str(w.run["input_message_id"]), "rev": 1}
    row = memory.insert_fact(conn, scope, category=a.category, value={"text": a.text}, origin="model_inferred",
                             status="proposed", author=None, source=src,
                             source_conversation_id=str(w.run["conversation_id"]))
    return {"status": "proposed", "fact_id": str(row["id"]), "note": "requires user approval before use"}


def _h_propose_changes(w, conn, a: ProposeChangesIn) -> dict:
    from ..contract import DATA_DEF
    from . import numbers
    ops = []
    for i, op in enumerate(a.ops):
        if numbers.unsafe_number(op.data):   # R3 (QA-M1-F04): explicit refusal, never a divergent digest
            raise ToolInputError("unsafe_number")
        errs = validate_ref(f"domain.v1.json#/$defs/{DATA_DEF[op.kind]}", op.data, f"/ops/{i}/data")
        if errs:
            raise ToolInputError("invalid_entity_data")
        if op.op == "create":
            eid = new_id()
            ops.append({"op": "create", "target": {"kind": op.kind, "id": eid, "base_rev": None, "base_sha256": None},
                        "data": op.data, "sha256": sha256_of(op.data)})
        else:
            if not op.id:
                raise ToolInputError("id_required")
            head = db.one(conn, "SELECT rev, sha256, brand_id FROM entity_heads WHERE kind=:k AND id=:i AND "
                                "deleted_at IS NULL", k=op.kind, i=op.id)
            if head is None or str(head["brand_id"]) != str(w.run["brand_id"]):
                raise ToolInputError("target_not_found")      # other brand == absent
            ops.append({"op": "update", "target": {"kind": op.kind, "id": op.id, "base_rev": int(head["rev"]),
                                                   "base_sha256": head["sha256"]},
                        "data": op.data, "sha256": sha256_of(op.data)})
    try:
        p = proposals.create(conn, w.run, "content.propose_changes", a.summary, ops)
    except ValueError:
        raise ToolInputError("invalid_proposal")
    w.add_block(conn, "proposal_ref", {"proposal_id": str(p["id"]), "digest": p["digest"], "status": "pending"},
                f"Proposal: {a.summary}", required=True)
    runs.append(conn, w.run_id, "approval.required", {"proposal": proposals.proposal_json(p)}, token=w.token)
    return {"status": "pending_approval", "proposal_id": str(p["id"]),
            "note": "the user must approve; nothing has changed yet"}


def _h_revert(w, conn, a: RevertIn) -> dict:
    src = db.one(conn, "SELECT * FROM agent_proposals WHERE id=:i AND brand_id=:b AND account_id=:a",
                 i=a.proposal_id, b=w.run["brand_id"], a=w.run["account_id"])
    if src is None or src["state"] != "applied":
        raise ToolInputError("not_revertible")
    try:
        ops = proposals.revert_ops(conn, src)
        p = proposals.create(conn, w.run, "proposal.revert", f"Undo: {src['summary']}"[:500], ops, reverts=src["id"])
    except ValueError:
        raise ToolInputError("not_revertible")
    w.add_block(conn, "proposal_ref", {"proposal_id": str(p["id"]), "digest": p["digest"], "status": "pending"},
                "Undo proposal", required=True)
    runs.append(conn, w.run_id, "approval.required", {"proposal": proposals.proposal_json(p)}, token=w.token)
    return {"status": "pending_approval", "proposal_id": str(p["id"])}


def _h_artifact(w, conn, a: ArtifactIn) -> dict:
    if len(json.dumps(a.data, ensure_ascii=False).encode()) > 256 * 1024:
        raise ToolInputError("artifact_too_large")
    art = artifacts.create(conn, w.run, kind=a.kind, title=a.title, data=a.data, fmt=a.export_format,
                           inputs=[r for r in (w.run["context_refs"] or {}).get("refs", [])
                                   if r.get("kind") in ("content_item", "plan", "brief", "document", "brand_profile")
                                   and r.get("rev")][:50], token=w.token)
    ref = {"kind": "artifact", "id": art["id"], "rev": art["revision"]}
    w.add_block(conn, "artifact_ref", {"ref": ref, "artifact_kind": a.kind, "summary": a.title}, a.title)
    if art["file"]:
        f = art["file"]
        w.add_block(conn, "file_ref", {"ref": ref, "display_name": f["display_name"], "mime": f["mime"],
                                       "size": f["size"], "sha256": f["sha256"], "status": "ready"}, f["display_name"])
    runs.append(conn, w.run_id, "artifact.ready", {"artifact": ref}, token=w.token)
    return {"status": "ok", "artifact_id": art["id"], "revision": art["revision"]}


def _h_discovery_search(w, conn, a: SearchIn) -> dict:
    # G01 open: no lawful eligible platform-wide Instagram search source; never scrape or fabricate results.
    return {"status": "unavailable", "reason": "discovery_source_unavailable",
            "alternative": "ask the user for reference links or accounts they want analysed (manual reference)"}


def _h_reference(w, conn, a: ReferenceIn) -> dict:
    # A citation may only name a URL the user actually supplied in this request (no fabricated sources).
    inp = db.one(conn, "SELECT search_text FROM agent_messages WHERE id=:m", m=w.run["input_message_id"])
    text = store_text(conn, w.run["input_message_id"])
    if a.url not in text:
        raise ToolInputError("url_not_supplied_by_user")
    del inp
    w.add_block(conn, "citation", {"source_id": new_id(), "title": a.title, "url": a.url, "excerpt": None,
                                   "retrieved_at": _now_s(), "provenance": "discovery_source"}, a.title)
    return {"status": "ok", "note": "reference recorded; content not fetched"}


def store_text(conn, message_id) -> str:
    rows = db.all_(conn, "SELECT payload FROM agent_blocks WHERE message_id=:m AND kind='markdown'", m=message_id)
    return "\n".join(r["payload"].get("text", "") for r in rows)


def _now_s() -> str:
    from ..problems import ts
    return ts(utcnow())


def _h_navigate(w, conn, a: NavigateIn) -> dict:
    """ui.navigate (local): the server records a typed request for the bound desktop; nothing executes here."""
    from . import local_actions, numbers
    if numbers.unsafe_number(a.model_dump()):   # R3 (QA-M1-F04): refused before any lookup or digest
        raise ToolInputError("unsafe_number")
    args = a.model_dump(exclude_none=True)
    args.setdefault("params", {})
    inputs = []
    if a.params.id and a.params.rev:
        head = db.one(conn, "SELECT kind, sha256, brand_id FROM entity_revisions WHERE id=:i AND rev=:r",
                      i=a.params.id, r=a.params.rev)
        if head is None or str(head["brand_id"]) != str(w.run["brand_id"]):
            raise ToolInputError("target_not_found")
        inputs.append({"kind": head["kind"], "id": a.params.id, "rev": a.params.rev, "sha256": head["sha256"]})
    try:
        req = local_actions.create(conn, w, "ui.navigate", args, inputs)
    except local_actions.LocalRefusal as e:
        raise ToolInputError(e.code)
    disp = _d("باز کردن صفحه در برنامه", "Open in the app")
    w.add_block(conn, "local_action", {"request": req, "display_name": disp},
                f"Open {a.route_id} in the Blueberry desktop app (needs the desktop that sent this message).",
                required=True)
    return {"status": "requested_on_device", "action_id": req["action_id"],
            "note": "runs on the user's desktop after the user confirms; the outcome is not known yet"}


def _h_external(w, conn, a: Empty) -> dict:
    raise ToolInputError("not_model_callable")


class ToolInputError(Exception):
    def __init__(self, code: str):
        super().__init__(code)
        self.code = code


def _d(fa, en):
    return {"fa": fa, "en": en}


REGISTRY: dict[str, ToolSpec] = {t.name: t for t in [
    ToolSpec("brand.get_profile", _d("خواندن پروفایل برند", "Read brand profile"), "Read the active brand profile.",
             Empty, "read", "read", "none", "none", _h_profile),
    ToolSpec("content.search", _d("جست‌وجوی محتوا", "Search content"), "Search this brand's content titles.",
             SearchIn, "read", "read", "none", "none", _h_content_search),
    ToolSpec("memory.search", _d("جست‌وجوی حافظه برند", "Search brand memory"), "Search approved brand facts.",
             SearchIn, "read", "read", "none", "none", _h_memory_search),
    ToolSpec("memory.propose_fact", _d("پیشنهاد واقعیت برند", "Propose brand fact"),
             "Propose a brand fact inferred from the conversation; it stays proposed until a user approves it.",
             ProposeFactIn, "agent_use", "propose", "internal_draft", "none", _h_propose_fact, modes=("auto", "plan")),
    ToolSpec("content.propose_changes", _d("پیشنهاد تغییر محتوا", "Propose content changes"),
             "Propose creating or updating content items, plans, briefs, calendar entries or documents of this brand. "
             "Creates a pending proposal; nothing changes until the user approves it.",
             ProposeChangesIn, "write", "sensitive", "internal_proposal", "proposal", _h_propose_changes,
             modes=("auto", "plan")),
    ToolSpec("proposal.revert", _d("پیشنهاد بازگردانی", "Propose undo"),
             "Propose undoing an applied proposal (internal revisions only).", RevertIn, "write", "sensitive",
             "internal_proposal", "proposal", _h_revert, modes=("auto", "plan")),
    ToolSpec("artifact.create", _d("ساخت خروجی", "Create artifact"),
             "Create a typed artifact (content plan, script, shot list, calendar proposal) and optionally export it as "
             "Markdown, JSON or CSV.", ArtifactIn, "agent_use", "propose", "internal_draft", "none", _h_artifact,
             modes=("auto", "plan")),
    ToolSpec("discovery.search", _d("کشف محتوا", "Discovery search"),
             "Platform discovery search (currently unavailable; returns the manual alternative).", SearchIn, "read",
             "read", "none", "none", _h_discovery_search),
    ToolSpec("discovery.add_reference", _d("ثبت منبع", "Add reference"),
             "Record a reference URL the user supplied in this request as a citation (not fetched).", ReferenceIn,
             "read", "read", "none", "none", _h_reference),
    ToolSpec("ui.navigate", _d("باز کردن صفحه", "Open a screen"),
             "Ask the user's desktop app to open a Blueberry screen (route id from the product route table, optional "
             "entity id/revision and focus anchor). The user confirms on the desktop; the result is reported later.",
             NavigateIn, "read", "read", "local_request", "none", _h_navigate, modes=("auto", "plan", "answer_only"),
             execution_location="local"),
    # Registered so they are refused explicitly; never offered to the model (Phase 07 scope, policy gated).
    ToolSpec("instagram.publish", _d("انتشار", "Publish"), "", Empty, "publish", "sensitive", "external", "proposal",
             _h_external, model_callable=False),
    ToolSpec("instagram.delete", _d("حذف از اینستاگرام", "Delete on Instagram"), "", Empty, "publish", "sensitive",
             "external", "proposal", _h_external, model_callable=False),
    ToolSpec("instagram.send_message", _d("ارسال پیام", "Send message"), "", Empty, "publish", "sensitive", "external",
             "proposal", _h_external, model_callable=False),
    ToolSpec("automation.activate", _d("فعال‌سازی خودکارسازی", "Activate automation"), "", Empty, "publish",
             "sensitive", "external", "proposal", _h_external, model_callable=False),
]}


def _offered(t: ToolSpec, ctx: dict | None) -> bool:
    if t.execution_location != "local":
        return True
    from . import local_actions
    return local_actions.offerable(ctx or {}, t.name)


def model_schemas(agent_mode: str, ctx: dict | None = None) -> list[dict]:
    """ctx = the input message's SendMessage.context; local tools are offered only when that desktop advertised them
    ready/busy in its capability snapshot with a device binding (never an inactive tool)."""
    if agent_mode == "answer_only":
        return [t.schema() for t in REGISTRY.values() if t.model_callable and t.side_effect in ("none", "local_request")
                and _offered(t, ctx)]
    return [t.schema() for t in REGISTRY.values() if t.model_callable and agent_mode in t.modes and _offered(t, ctx)]


# ------------------------------------------------------------------ execution
def _result(payload: dict, spec: ToolSpec | None = None) -> str:
    body = json.dumps(payload, ensure_ascii=False, separators=(",", ":"))
    limit_b = spec.max_result_bytes if spec else 4096
    if len(body.encode()) > limit_b:
        body = json.dumps({"status": payload.get("status", "ok"), "truncated": True}, separators=(",", ":"))
    return wrap_untrusted("tool_result", body)


def _record(conn, w, call_id: str, tool: str, args, side_effect: str, status: str, reason: str | None = None,
            outcome: dict | None = None):
    args_json = args if isinstance(args, dict) else {"_raw": str(args)[:4096]}
    db.exec_(conn, """INSERT INTO agent_tool_executions (id, run_id, conversation_id, tool, idempotency_key, args,
                          args_sha256, side_effect, status, reason, outcome, started_at, finished_at, account_id,
                          tenant_id, workspace_id, brand_id)
                      VALUES (:i, :r, :c, :t, :k, CAST(:a AS jsonb), :h, :se, :s, :re, CAST(:o AS jsonb), :n, :f, :ac,
                              :te, :w, :b)""",
             i=call_id, r=w.run_id, c=w.run["conversation_id"], t=tool if _valid_name(tool) else "invalid",
             k=f"{w.run_id}:{call_id}", a=json.dumps(args_json) if status != "rejected" else None,
             h=sha256_of(args_json), se=side_effect, s=status, re=reason,
             o=json.dumps(outcome) if outcome is not None else None, n=utcnow(),
             f=utcnow() if status != "started" else None, ac=w.account_id, te=w.run["tenant_id"],
             w=w.run["workspace_id"], b=w.run["brand_id"])


def _valid_name(name) -> bool:
    import re
    return isinstance(name, str) and re.match(r"^[a-z][a-z0-9_.]{0,63}$", name) is not None


def reject(w, call, reason: str) -> str:
    with tx(w.account_id) as conn:
        w._fence(conn)
        _record(conn, w, new_id(), call.name if _valid_name(call.name) else "invalid", call.arguments, "none",
                "rejected", reason)
    return _result({"status": "rejected", "reason": reason})


def dispatch(w, call) -> str:
    spec = REGISTRY.get(call.name) if isinstance(call.name, str) else None
    if spec is None:
        return reject(w, call, "unknown_tool")
    if not spec.model_callable:
        return reject(w, call, "not_model_callable")
    if w.run["agent_mode"] not in spec.modes and not (w.run["agent_mode"] == "answer_only" and spec.side_effect == "none"):
        return reject(w, call, "not_allowed_in_mode")
    if not isinstance(call.arguments, dict):
        return reject(w, call, "invalid_json")
    if SCOPE_KEYS & set(call.arguments) or _nested_scope(call.arguments):
        return reject(w, call, "scope_override_attempt")
    call_id = new_id()
    blk_payload = {"tool_call_id": call_id, "tool": spec.name, "display_name": spec.display, "status": "started"}
    with tx(w.account_id) as conn:
        w._fence(conn)
        _record(conn, w, call_id, spec.name, call.arguments, spec.side_effect, "started")
        blk = w.add_block(conn, "tool_status", blk_payload, spec.display["en"], state="pending")
        runs.append(conn, w.run_id, "tool.started", blk_payload, token=w.token)
    try:
        with tx(w.account_id) as conn:
            w._fence(conn)
            db.exec_(conn, "SELECT set_config('statement_timeout', :t, true)", t=f"{spec.timeout_s}s")
            owner = _owner_actor(w)
            m = owner.membership(w.run["tenant_id"])
            if m is None or (m["brand_ids"] is not None and str(w.run["brand_id"]) not in {str(b) for b in m["brand_ids"]}):
                raise ToolInputError("forbidden")
            from ..contract import roles
            if spec.action not in roles()[m["role"]]:
                raise ToolInputError("forbidden")
            try:
                args = spec.input_model.model_validate(call.arguments)
            except ValidationError:
                raise ToolInputError("invalid_input")
            out = spec.handler(w, conn, args)
            Out.model_validate(out)
            final = {**blk_payload, "status": "succeeded"}
            _finish_tool(conn, w, call_id, blk, final, "succeeded", None, out)
            if spec.side_effect != "none":
                w.effects = True
        return _result(out, spec)
    except (ToolInputError, ValidationError) as e:
        code = e.code if isinstance(e, ToolInputError) else "invalid_output"
    except runs.Fenced:
        raise
    except Exception as e:  # noqa: BLE001
        code = "tool_error:" + type(e).__name__
    with tx(w.account_id) as conn:
        w._fence(conn)
        _finish_tool(conn, w, call_id, blk, {**blk_payload, "status": "failed"}, "failed", code[:200], None)
    return _result({"status": "failed", "error": code})


def _finish_tool(conn, w, call_id, blk, payload, status, reason, out) -> None:
    db.exec_(conn, "UPDATE agent_tool_executions SET status=:s, reason=:r, outcome=CAST(:o AS jsonb), finished_at=:n "
                   "WHERE id=:i AND status='started'", s=status, r=reason,
             o=json.dumps(out, ensure_ascii=False) if out is not None else None, n=utcnow(), i=call_id)
    db.exec_(conn, "UPDATE agent_blocks SET state='complete', payload=CAST(:p AS jsonb), sha256=:h WHERE block_id=:b",
             p=json.dumps(payload, ensure_ascii=False), h=sha256_of(payload), b=blk["block_id"])
    row = db.one(conn, "SELECT * FROM agent_blocks WHERE block_id=:b", b=blk["block_id"])
    runs.append(conn, w.run_id, "block.snapshot", {"message_id": w.output_id, "block": store.block_json(row)},
                token=w.token)
    runs.append(conn, w.run_id, "tool.completed", payload, token=w.token)


def _nested_scope(v, depth=0) -> bool:
    """Scope ids anywhere in the arguments (the model never names tenant, workspace, brand or account)."""
    if depth > 8:
        return True
    if isinstance(v, dict):
        return any(k in SCOPE_KEYS or _nested_scope(x, depth + 1) for k, x in v.items())
    if isinstance(v, list):
        return any(_nested_scope(x, depth + 1) for x in v)
    return False


def _owner_actor(w) -> Actor:
    from ..identity import load_memberships
    return Actor(account_id=w.account_id, session_id="", device_id="", status="active",
                 memberships=load_memberships(w.account_id))
