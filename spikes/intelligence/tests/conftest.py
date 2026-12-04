import json
import pathlib
import sys
from datetime import date

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from blueberry_intel.models import BrandProfile, ContentItem, ContentStage, Principal  # noqa: E402
from blueberry_intel.orchestrator import Agent  # noqa: E402
from blueberry_intel.providers import (Capability, ModelRouter, RouteRule,  # noqa: E402
                                       ScriptedMockProvider)
from blueberry_intel.store import ApprovalGateway, AuditLog, ContentRepo, MemoryStore  # noqa: E402

FIX = ROOT / "fixtures"


def load(name):
    return json.loads((FIX / name).read_text(encoding="utf-8"))


class Env:
    def __init__(self):
        self.audit = AuditLog()
        self.memory = MemoryStore(self.audit)
        self.content = ContentRepo(self.audit)
        self.approvals = ApprovalGateway(self.audit)
        self.primary = ScriptedMockProvider("primary", "mock-primary", frozenset(Capability), 0.5, 2.0)
        self.fallback = ScriptedMockProvider("fallback", "mock-fallback",
                                             frozenset({Capability.TEXT, Capability.JSON_SCHEMA, Capability.TOOLS}), 0.1, 0.4)
        self.router = ModelRouter([self.primary, self.fallback], [
            RouteRule("location.", frozenset({Capability.VISION, Capability.JSON_SCHEMA}), ["primary"]),
            RouteRule("", frozenset({Capability.TEXT}), ["primary", "fallback"]),
        ])
        self.agent = Agent(self.router, self.memory, self.content, self.audit, self.approvals)
        brands = load("brands.json")["brands"]
        self.profiles = {b["brand_id"]: BrandProfile.model_validate(b) for b in brands}
        self.owner_a = Principal(user_id="u-a", tenant_id="t-narenj", workspace_id="w-narenj", role="owner")
        self.viewer_a = Principal(user_id="u-a2", tenant_id="t-narenj", workspace_id="w-narenj", role="viewer")
        self.contrib_a = Principal(user_id="u-a3", tenant_id="t-narenj", workspace_id="w-narenj", role="contributor")
        self.owner_b = Principal(user_id="u-b", tenant_id="t-zaban", workspace_id="w-zaban", role="owner")
        self.memory.put_profile(self.owner_a, self.profiles["b-narenj"])
        self.memory.put_profile(self.owner_b, self.profiles["b-zaban"])
        self.content.add(self.owner_a, ContentItem(
            content_id="c-001", tenant_id="t-narenj", workspace_id="w-narenj", brand_id="b-narenj",
            title="سه اشتباه رایج در دم‌آوری فرانسه", pillar="آموزش دم‌آوری", format="لیست سه‌تایی",
            objective="engagement", stage=ContentStage.BRIEF, planned_publish=date(2026, 12, 8)))
        self.content.add(self.owner_a, ContentItem(
            content_id="c-002", tenant_id="t-narenj", workspace_id="w-narenj", brand_id="b-narenj",
            title="معرفی کارگاه دی ماه", pillar="معرفی محصول", format="پرسش و پاسخ",
            objective="leads", stage=ContentStage.SCHEDULED, planned_publish=date(2026, 12, 10), approved=True))
        self.content.add(self.owner_b, ContentItem(
            content_id="c-b01", tenant_id="t-zaban", workspace_id="w-zaban", brand_id="b-zaban",
            title="SECRET-ZABAN-PLAN", pillar="نکته گرامری", format="آموزش", objective="leads",
            stage=ContentStage.BRIEF, planned_publish=date(2026, 12, 9)))


@pytest.fixture
def env():
    return Env()


@pytest.fixture
def mocks():
    return load("mock_outputs.json")
