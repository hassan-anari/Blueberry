"""PH03-W02-I02 canonical content-stage policy (D-01/D-02), the Python twin of src/storage/bb_stg_policy.c.

The only source of edges is contracts/v1/policy/state-machines.v1.json#machines.content_stage. Both implementations are
run against the same generated vector file (tests/storage/fixtures/content_stage_vectors.json): every row of
gate(from, to, via, linked) and create_gate(stage) must agree (server/tests/test_w02_stage_policy.py,
tests/storage/test_storage_stage.c). No route, OpenAPI or contract change: refusals are `validation_failed` with
FieldError {pointer, code} (common.v1 FieldError allows any token code)."""
from __future__ import annotations

import functools

from .contract import _dir, load_json

SERVER_EVENTS = frozenset({"publication_scheduled", "publication_cancelled", "server_publication"})
PROTECTED = frozenset({"scheduled", "published"})      # changed only by the publication service (Phase 07)
CHILD_KINDS = frozenset({"brief", "document", "asset"})  # deliverable parts of a content item (OD-CD-04 amended)


@functools.lru_cache(maxsize=1)
def _machine():
    m = load_json(_dir() / "policy" / "state-machines.v1.json")["machines"]["content_stage"]
    stages = load_json(_dir() / "schemas" / "domain.v1.json")["$defs"]["ContentStage"]["enum"]
    edges = {(t["from"], t["to"]): t["on"] for t in m["transitions"]}
    return frozenset(stages), edges, frozenset(m["initial"])


def edge_event(frm, to):
    return _machine()[1].get((frm, to))


def gate(frm, to, via: str, linked: bool) -> str:
    """'ok' or the refusal code; via: stage_set | approve | direct | sync_op | demotion (see the vector generator)."""
    stages, edges, _ = _machine()
    if frm not in stages or to not in stages:
        return "unknown_stage"
    on = edges.get((frm, to))
    if frm == to or on is None:
        return "not_an_edge"
    if on in SERVER_EVENTS:
        return "event_not_client"
    if via == "direct":
        return "direct_stage_write"
    if on == "approval_granted":
        if linked:
            return "linked_approval_unavailable"
        return "ok" if via == "approve" else "approval_required"
    if via == "approve":
        return "not_an_edge"
    if on == "approval_revoked_or_edited":
        return "ok"
    return "not_an_edge" if via == "demotion" else "ok"


def resolution_gate(remote, local, resolved, linked: bool = True) -> str:
    """PH03-W02-I02-R01 B-1, twin of bb_stage_resolution_gate (src/storage/bb_stg_policy.c). A native conflict resolution
    is pushed as an ordinary update based on the remote revision, which check_content_op applies with
    gate(remote, resolved, "sync_op", True): the resolved stage is the remote stage, or a local revision's stage that is
    reachable from it by a client edge; anything else is refused natively before any write (no head or outbox change)."""
    stages = _machine()[0]
    if remote is not None and remote == resolved:
        return "ok"
    if resolved not in stages:
        return "unknown_stage"
    if resolved == "approved":
        return "approval_required"
    if resolved in PROTECTED:
        return "event_not_client"
    if local is None or local != resolved:
        return "not_an_edge"
    return gate(remote, resolved, "sync_op", linked)


def create_gate(stage) -> str:
    stages, _, initial = _machine()
    if stage not in stages:
        return "unknown_stage"
    return "ok" if stage in initial else "not_initial"


def check_content_op(op_kind: str, head_data: dict | None, data: dict | None) -> tuple[str, str] | None:
    """Server rule for one client op on a content_item (all server writers: push, PUT/DELETE, restore/undo).
    Returns (pointer, code) of the refusal or None. Every workspace on the server is linked: approval is unavailable
    until server-authoritative approval is admitted (OD-PL-04)."""
    if op_kind == "create":
        g = create_gate((data or {}).get("stage"))
        return None if g == "ok" else ("/data/stage", g)
    old = (head_data or {}).get("stage")
    if old in PROTECTED and not (op_kind == "update" and (data or {}).get("stage") == "archived"):
        return ("/data/stage", "publication_active" if old == "scheduled" else "published_content_protected")
    if op_kind != "update" or data is None:
        return None
    new = data.get("stage")
    stages = _machine()[0]
    if old == new:
        # an edit that keeps "approved" would claim an approval no one granted for the new content (D-03)
        return ("/data/stage", "approved_content_protected") if old == "approved" else None
    if old not in stages:
        return ("/data/stage", "unknown_stage") if new in stages else None   # unknown -> known: read-only (compat)
    if new not in stages:
        return None                                                        # schema validation refuses it
    g = gate(old, new, "sync_op", True)
    return None if g == "ok" else ("/data/stage", g)


def check_child_op(parent_stage) -> tuple[str, str] | None:
    """A change to a deliverable part (brief/document/asset) of approved/scheduled/published content is refused: the
    client demotes the content first (its op precedes the child's), the server never keeps a stale approval."""
    if parent_stage == "approved":
        return ("/data/content_id", "approved_content_protected")
    if parent_stage in PROTECTED:
        return ("/data/content_id", "publication_active" if parent_stage == "scheduled" else "published_content_protected")
    return None
