"""Restricted tool registry (BB-AGT-003, BB-AGT-008).

Each tool declares: typed input model, typed output model, minimum role,
sensitivity, and whether it mutates state. The orchestrator validates input
BEFORE authorization and execution, and validates output AFTER execution.
A malformed call therefore causes no mutation.
"""
from __future__ import annotations

from dataclasses import dataclass
from enum import Enum
from typing import Any, Callable, Type

from pydantic import BaseModel


class Sensitivity(str, Enum):
    READ = "read"                    # no state change
    PROPOSE = "propose"              # creates a proposal/draft only
    SENSITIVE = "sensitive"          # changes approved/scheduled content, external effect, destructive


@dataclass(frozen=True)
class ToolSpec:
    name: str
    description: str
    input_model: Type[BaseModel]
    output_model: Type[BaseModel]
    min_role: str
    sensitivity: Sensitivity
    handler: Callable[..., BaseModel]
    # Returns True when this particular invocation needs approval (e.g. touches approved content).
    needs_approval: Callable[[Any, BaseModel], bool] | None = None
    # False = only the user's UI action can invoke it; never offered to or accepted from the model.
    model_callable: bool = True

    def json_schema(self) -> dict:
        return {"name": self.name, "description": self.description,
                "parameters": self.input_model.model_json_schema()}


class ToolRegistry:
    def __init__(self) -> None:
        self._tools: dict[str, ToolSpec] = {}

    def register(self, spec: ToolSpec) -> None:
        if spec.name in self._tools:
            raise ValueError(f"duplicate tool {spec.name}")
        self._tools[spec.name] = spec

    def get(self, name: str) -> ToolSpec:
        if name not in self._tools:
            raise KeyError(name)
        return self._tools[name]

    def names(self) -> list[str]:
        return sorted(self._tools)

    def schemas(self) -> list[dict]:
        return [t.json_schema() for t in self._tools.values() if t.model_callable]
