"""Access to the accepted contract (contracts/v1, read-only): writer-schema validators for requests, the reader
profile for tests, policy tables, RFC 8785 canonical JSON and SHA-256 digests.

The server validates every request body with the strict writer schemas (SPEC §1). Responses are built to the writer
schemas and checked in the test-suite."""
from __future__ import annotations

import copy
import functools
import hashlib
import json
import pathlib
from decimal import Decimal

import yaml
from jsonschema import Draft202012Validator, FormatChecker
from referencing import Registry, Resource
from referencing.jsonschema import DRAFT202012

from .config import settings


def _dir() -> pathlib.Path:
    return settings().contract_dir


def load_json(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


# ------------------------------------------------------------------ canonical JSON (RFC 8785) and digests

def canonical(value) -> str:
    if isinstance(value, bool) or value is None:
        return json.dumps(value)
    if isinstance(value, int):
        return str(value)
    if isinstance(value, float):
        if value != value or value in (float("inf"), float("-inf")):
            raise ValueError("non-finite number")
        return _es_number(value)
    if isinstance(value, str):
        return json.dumps(value, ensure_ascii=False)
    if isinstance(value, list):
        return "[" + ",".join(canonical(v) for v in value) + "]"
    if isinstance(value, dict):
        keys = sorted(value, key=lambda k: k.encode("utf-16-be"))
        return "{" + ",".join(json.dumps(k, ensure_ascii=False) + ":" + canonical(value[k]) for k in keys) + "}"
    raise TypeError(type(value))


def _es_number(x: float) -> str:
    if x == 0:
        return "0"
    sign = "-" if x < 0 else ""
    _, digits, exp = Decimal(repr(abs(x))).as_tuple()
    ds = "".join(map(str, digits)).rstrip("0") or "0"
    k = len(ds)
    n = exp + len(digits)
    if k <= n <= 21:
        out = ds + "0" * (n - k)
    elif 0 < n <= 21:
        out = ds[:n] + "." + ds[n:]
    elif -6 < n <= 0:
        out = "0." + "0" * (-n) + ds
    else:
        e = n - 1
        out = ds[0] + ("." + ds[1:] if k > 1 else "") + "e" + ("+" if e >= 0 else "-") + str(abs(e))
    return sign + out


def sha256_of(value) -> str:
    return hashlib.sha256(canonical(value).encode("utf-8")).hexdigest()


TOMBSTONE_SHA256 = hashlib.sha256(b"null").hexdigest()   # SHA-256 of JCS null (SPEC §4.5)


# ------------------------------------------------------------------ policy tables

@functools.lru_cache
def errors() -> dict:
    return {e["code"]: e for e in load_json(_dir() / "policy" / "errors.v1.json")["errors"]}


@functools.lru_cache
def roles() -> dict:
    return load_json(_dir() / "policy" / "roles.v1.json")["roles"]


@functools.lru_cache
def merge_policy() -> dict:
    return load_json(_dir() / "policy" / "merge.v1.json")


@functools.lru_cache
def compat_policy() -> dict:
    return load_json(_dir() / "policy" / "compat.v1.json")


DATA_DEF = {"workspace": "WorkspaceData", "brand": "BrandData", "brand_profile": "BrandProfileData",
            "content_item": "ContentItemData", "plan": "PlanData", "brief": "BriefData",
            "calendar_entry": "CalendarEntryData", "document": "DocumentData", "asset": "AssetData",
            "approval": "ApprovalData"}
ENTITY_KINDS = tuple(DATA_DEF)


# ------------------------------------------------------------------ schema registry

def _schema_files():
    return sorted((_dir() / "schemas").rglob("*.json"))


def _reader_transform(node):
    if isinstance(node, dict):
        out = {}
        for k, v in node.items():
            if k == "additionalProperties" and v is False:
                continue
            out["anyOf" if k == "oneOf" else k] = _reader_transform(v)
        return out
    if isinstance(node, list):
        return [_reader_transform(v) for v in node]
    return node


def _pointer_get(doc, pointer):
    node = doc
    for part in pointer.strip("/").split("/"):
        part = part.replace("~1", "/").replace("~0", "~")
        node = node[int(part)] if isinstance(node, list) else node[part]
    return node


def _reader_doc(doc, path: pathlib.Path):
    if "native" in path.parts:
        return doc
    pol = compat_policy()
    tok = pol["reader_profile"]["token_pattern"]
    d = copy.deepcopy(doc)
    for e in pol["extensible_enums"]:
        file, _, ptr = e["pointer"].partition("#")
        if file != path.name:
            continue
        node = _pointer_get(d, ptr)
        node.pop("enum")
        node["type"] = "string"
        node["pattern"] = tok
    return _reader_transform(d)


class Contract:
    def __init__(self, profile: str = "writer"):
        self.profile = profile
        reg = Registry()
        for p in _schema_files():
            doc = load_json(p)
            if profile == "reader":
                doc = _reader_doc(doc, p)
            reg = reg.with_resource(p.resolve().as_uri(), Resource.from_contents(doc, default_specification=DRAFT202012))
        self.registry = reg
        with open(_dir() / "openapi" / "blueberry-api.v1.yaml", encoding="utf-8") as f:
            self.openapi = yaml.safe_load(f)
        self.format_checker = FormatChecker()
        self._cache: dict = {}

    def ref_validator(self, target: str) -> Draft202012Validator:
        """target: 'domain.v1.json#/$defs/Entity' relative to schemas/."""
        key = ("ref", target)
        if key not in self._cache:
            t = target.replace("/oneOf/", "/anyOf/") if self.profile == "reader" else target
            file, _, frag = t.partition("#")
            uri = (_dir() / "schemas" / file).resolve().as_uri()
            self._cache[key] = Draft202012Validator({"$ref": f"{uri}#{frag}"}, registry=self.registry,
                                                    format_checker=self.format_checker)
        return self._cache[key]

    def schema_validator(self, schema: dict) -> Draft202012Validator:
        s = dict(_reader_transform(schema) if self.profile == "reader" else schema)
        s["$id"] = (_dir() / "openapi" / "blueberry-api.v1.yaml").resolve().as_uri()
        return Draft202012Validator(s, registry=self.registry, format_checker=self.format_checker)

    def operation(self, operation_id: str):
        for path, item in self.openapi["paths"].items():
            for method, op in item.items():
                if isinstance(op, dict) and op.get("operationId") == operation_id:
                    return path, method, op
        raise KeyError(operation_id)

    def operations(self):
        for path, item in self.openapi["paths"].items():
            for method, op in item.items():
                if method in ("get", "post", "put", "patch", "delete"):
                    yield path, method, op

    def request_validator(self, operation_id: str) -> Draft202012Validator:
        key = ("req", operation_id)
        if key not in self._cache:
            _, _, op = self.operation(operation_id)
            media = next(iter(op["requestBody"]["content"].values()))
            self._cache[key] = self.schema_validator(media["schema"])
        return self._cache[key]

    def response_validator(self, operation_id: str, status: int) -> Draft202012Validator:
        key = ("resp", operation_id, status)
        if key not in self._cache:
            _, _, op = self.operation(operation_id)
            resp = op["responses"][str(status)]
            if "$ref" in resp:
                resp = self.openapi["components"]["responses"][resp["$ref"].split("/")[-1]]
            media = next(iter(resp["content"].values()))
            self._cache[key] = self.schema_validator(media["schema"])
        return self._cache[key]


@functools.lru_cache
def writer() -> Contract:
    return Contract("writer")


@functools.lru_cache
def reader() -> Contract:
    return Contract("reader")


def schema_versions() -> dict[str, str]:
    out = {}
    for p in _schema_files():
        doc = load_json(p)
        xc = doc.get("x-contract") or {}
        if xc.get("name") and xc.get("version"):
            out[xc["name"]] = xc["version"]
    return out
