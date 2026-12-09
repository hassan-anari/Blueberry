"""Tenant-isolated in-memory stores: brand memory, audit trail, approvals.

Every read/write takes a Principal and is scoped by (tenant_id, workspace_id).
This mirrors the rule "backend enforces tenant and role on every query".
Production would use PostgreSQL with row-level security; this is a spike.
"""
from __future__ import annotations

import hashlib
import json
import uuid
from dataclasses import dataclass, field
from datetime import datetime, timezone
from typing import Any, Callable, Optional

from .models import (BrandFact, BrandProfile, ContentItem, FactSource, FactStatus,
                     Principal, ROLE_RANK)


class AuthorizationError(PermissionError):
    pass


class IsolationError(PermissionError):
    pass


def _now(clock: Optional[Callable[[], datetime]] = None) -> datetime:
    return (clock or (lambda: datetime(2026, 12, 4, 12, 0, tzinfo=timezone.utc)))()


def require_role(p: Principal, minimum: str) -> None:
    if ROLE_RANK[p.role] < ROLE_RANK[minimum]:
        raise AuthorizationError(f"role {p.role} < required {minimum}")


# ------------------------------------------------------------------ audit
@dataclass
class AuditEvent:
    seq: int
    at: str
    tenant_id: str
    workspace_id: str
    actor: str
    action: str
    detail: dict
    prev_hash: str
    hash: str


class AuditLog:
    """Append-only, hash-chained audit trail (tamper-evident, not tamper-proof)."""

    def __init__(self, clock: Optional[Callable[[], datetime]] = None):
        self._events: list[AuditEvent] = []
        self._clock = clock

    def append(self, p: Principal, action: str, detail: dict) -> AuditEvent:
        prev = self._events[-1].hash if self._events else "0" * 64
        seq = len(self._events) + 1
        at = _now(self._clock).isoformat()
        payload = json.dumps({"seq": seq, "at": at, "t": p.tenant_id, "w": p.workspace_id,
                              "a": p.user_id, "action": action, "d": detail, "prev": prev},
                             sort_keys=True, ensure_ascii=False, default=str)
        h = hashlib.sha256(payload.encode()).hexdigest()
        ev = AuditEvent(seq, at, p.tenant_id, p.workspace_id, p.user_id, action, detail, prev, h)
        self._events.append(ev)
        return ev

    def events_for(self, p: Principal) -> list[AuditEvent]:
        return [e for e in self._events if (e.tenant_id, e.workspace_id) == (p.tenant_id, p.workspace_id)]

    def verify_chain(self) -> bool:
        prev = "0" * 64
        for e in self._events:
            payload = json.dumps({"seq": e.seq, "at": e.at, "t": e.tenant_id, "w": e.workspace_id,
                                  "a": e.actor, "action": e.action, "d": e.detail, "prev": prev},
                                 sort_keys=True, ensure_ascii=False, default=str)
            if e.prev_hash != prev or hashlib.sha256(payload.encode()).hexdigest() != e.hash:
                return False
            prev = e.hash
        return True


# ------------------------------------------------------------------ memory
class MemoryStore:
    """Brand profile + fact memory with provenance and review states (BB-BRAND-012, BB-AGT-007)."""

    def __init__(self, audit: AuditLog, clock: Optional[Callable[[], datetime]] = None):
        self._profiles: dict[tuple[str, str, str], BrandProfile] = {}
        self._facts: dict[str, BrandFact] = {}
        self._history: dict[str, list[BrandFact]] = {}
        self._audit = audit
        self._clock = clock

    @staticmethod
    def _scope(p: Principal, tenant_id: str, workspace_id: str) -> None:
        if (p.tenant_id, p.workspace_id) != (tenant_id, workspace_id):
            raise IsolationError("cross-tenant/workspace access denied")

    # profiles
    def put_profile(self, p: Principal, profile: BrandProfile) -> None:
        require_role(p, "editor")
        self._scope(p, profile.tenant_id, profile.workspace_id)
        self._profiles[(profile.tenant_id, profile.workspace_id, profile.brand_id)] = profile
        self._audit.append(p, "brand_profile.put", {"brand_id": profile.brand_id})

    def get_profile(self, p: Principal, brand_id: str) -> BrandProfile:
        key = (p.tenant_id, p.workspace_id, brand_id)
        if key not in self._profiles:
            # Do not reveal whether the brand exists in another tenant.
            raise IsolationError("brand not found in this workspace")
        return self._profiles[key]

    # facts
    def propose_fact(self, p: Principal, brand_id: str, key: str, value: str,
                     source: FactSource, source_ref: Optional[str] = None) -> BrandFact:
        require_role(p, "contributor")
        self.get_profile(p, brand_id)
        now = _now(self._clock)
        status = FactStatus.APPROVED if source == FactSource.USER_STATED else FactStatus.PROPOSED
        f = BrandFact(fact_id=str(uuid.uuid5(uuid.NAMESPACE_URL, f"{p.tenant_id}/{brand_id}/{key}/{len(self._facts)}")),
                      tenant_id=p.tenant_id, workspace_id=p.workspace_id, brand_id=brand_id,
                      key=key, value=value, source=source, source_ref=source_ref, status=status,
                      created_at=now, updated_at=now)
        self._facts[f.fact_id] = f
        self._history[f.fact_id] = [f.model_copy()]
        self._audit.append(p, "memory.propose", {"fact_id": f.fact_id, "source": source.value, "status": status.value})
        return f

    def _get_fact(self, p: Principal, fact_id: str) -> BrandFact:
        f = self._facts.get(fact_id)
        if f is None or (f.tenant_id, f.workspace_id) != (p.tenant_id, p.workspace_id):
            raise IsolationError("fact not found in this workspace")
        return f

    def set_status(self, p: Principal, fact_id: str, status: FactStatus) -> BrandFact:
        require_role(p, "editor")
        f = self._get_fact(p, fact_id)
        new = f.model_copy(update={"status": status, "revision": f.revision + 1,
                                   "updated_at": _now(self._clock)})
        if status == FactStatus.APPROVED and f.source == FactSource.AGENT_INFERENCE:
            new = new.model_copy(update={"source": FactSource.USER_APPROVED_INFERENCE})
        if status == FactStatus.DELETED:
            new = new.model_copy(update={"value": "[deleted]"})
            self._history[fact_id] = [h.model_copy(update={"value": "[deleted]"}) for h in self._history[fact_id]]
        self._facts[fact_id] = new
        self._history[fact_id].append(new.model_copy())
        self._audit.append(p, "memory.status", {"fact_id": fact_id, "status": status.value})
        return new

    def correct(self, p: Principal, fact_id: str, value: str) -> BrandFact:
        require_role(p, "editor")
        f = self._get_fact(p, fact_id)
        new = f.model_copy(update={"value": value, "revision": f.revision + 1, "source": FactSource.USER_STATED,
                                   "status": FactStatus.APPROVED, "updated_at": _now(self._clock)})
        self._facts[fact_id] = new
        self._history[fact_id].append(new.model_copy())
        self._audit.append(p, "memory.correct", {"fact_id": fact_id})
        return new

    def grounding_facts(self, p: Principal, brand_id: str) -> list[BrandFact]:
        """Only APPROVED facts of THIS brand in THIS workspace are ever used for grounding."""
        self.get_profile(p, brand_id)
        return [f for f in self._facts.values()
                if (f.tenant_id, f.workspace_id, f.brand_id) == (p.tenant_id, p.workspace_id, brand_id)
                and f.status == FactStatus.APPROVED]

    def list_facts(self, p: Principal, brand_id: str) -> list[BrandFact]:
        self.get_profile(p, brand_id)
        return [f for f in self._facts.values()
                if (f.tenant_id, f.workspace_id, f.brand_id) == (p.tenant_id, p.workspace_id, brand_id)
                and f.status != FactStatus.DELETED]

    def history(self, p: Principal, fact_id: str) -> list[BrandFact]:
        self._get_fact(p, fact_id)
        return list(self._history[fact_id])


# ------------------------------------------------------------------ content history (mock domain service)
class ContentRepo:
    """Mock content service implementing the explicit contract. Not the production Workspace module."""

    def __init__(self, audit: AuditLog):
        self._items: dict[str, ContentItem] = {}
        self._audit = audit
        self.plan_revision: dict[tuple[str, str, str], int] = {}

    def add(self, p: Principal, item: ContentItem) -> None:
        require_role(p, "contributor")
        if (item.tenant_id, item.workspace_id) != (p.tenant_id, p.workspace_id):
            raise IsolationError("cross-tenant write denied")
        self._items[item.content_id] = item
        self._audit.append(p, "content.add", {"content_id": item.content_id})

    def list(self, p: Principal, brand_id: str) -> list[ContentItem]:
        return [i for i in self._items.values()
                if (i.tenant_id, i.workspace_id, i.brand_id) == (p.tenant_id, p.workspace_id, brand_id)]

    def get(self, p: Principal, content_id: str) -> ContentItem:
        i = self._items.get(content_id)
        if i is None or (i.tenant_id, i.workspace_id) != (p.tenant_id, p.workspace_id):
            raise IsolationError("content not found in this workspace")
        return i

    def update(self, p: Principal, item: ContentItem) -> None:
        self.get(p, item.content_id)
        self._items[item.content_id] = item

    def revision(self, p: Principal, brand_id: str) -> int:
        return self.plan_revision.get((p.tenant_id, p.workspace_id, brand_id), 1)

    def bump_revision(self, p: Principal, brand_id: str) -> int:
        k = (p.tenant_id, p.workspace_id, brand_id)
        self.plan_revision[k] = self.plan_revision.get(k, 1) + 1
        return self.plan_revision[k]


# ------------------------------------------------------------------ approvals
@dataclass
class ApprovalRequest:
    approval_id: str
    tenant_id: str
    workspace_id: str
    tool: str
    args_digest: str
    summary: str
    status: str = "pending"  # pending | approved | rejected | consumed
    decided_by: Optional[str] = None


class ApprovalGateway:
    """Binds an approval to the exact tool + argument digest; single use (BB-AGT-008)."""

    def __init__(self, audit: AuditLog):
        self._reqs: dict[str, ApprovalRequest] = {}
        self._audit = audit

    @staticmethod
    def digest(tool: str, args: dict[str, Any]) -> str:
        return hashlib.sha256(json.dumps({"tool": tool, "args": args}, sort_keys=True,
                                         ensure_ascii=False, default=str).encode()).hexdigest()

    def request(self, p: Principal, tool: str, args: dict[str, Any], summary: str) -> ApprovalRequest:
        d = self.digest(tool, args)
        r = ApprovalRequest(str(uuid.uuid4()), p.tenant_id, p.workspace_id, tool, d, summary)
        self._reqs[r.approval_id] = r
        self._audit.append(p, "approval.requested", {"approval_id": r.approval_id, "tool": tool, "digest": d})
        return r

    def decide(self, p: Principal, approval_id: str, approve: bool) -> ApprovalRequest:
        require_role(p, "editor")
        r = self._reqs.get(approval_id)
        if r is None or (r.tenant_id, r.workspace_id) != (p.tenant_id, p.workspace_id):
            raise IsolationError("approval not found")
        if r.status != "pending":
            raise AuthorizationError(f"approval already {r.status}")
        r.status = "approved" if approve else "rejected"
        r.decided_by = p.user_id
        self._audit.append(p, "approval.decided", {"approval_id": approval_id, "status": r.status})
        return r

    def consume(self, p: Principal, approval_id: Optional[str], tool: str, args: dict[str, Any]) -> bool:
        if not approval_id:
            return False
        r = self._reqs.get(approval_id)
        if r is None or (r.tenant_id, r.workspace_id) != (p.tenant_id, p.workspace_id):
            return False
        if r.status != "approved" or r.tool != tool or r.args_digest != self.digest(tool, args):
            return False
        r.status = "consumed"
        self._audit.append(p, "approval.consumed", {"approval_id": approval_id})
        return True
