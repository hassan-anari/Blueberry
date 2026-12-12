"""Shared helpers for the Blueberry contract v1 validators (stdlib + jsonschema/referencing/pyyaml only).

Contract-level reference code: canonical JSON, hashing, schema registry and semantic rules that JSON Schema cannot
express. It is NOT a server or client implementation."""
import copy
import hashlib
import json
import pathlib
import datetime
from zoneinfo import ZoneInfo

import yaml
from jsonschema import Draft202012Validator, FormatChecker
from referencing import Registry, Resource
from referencing.jsonschema import DRAFT202012

ROOT = pathlib.Path(__file__).resolve().parents[2]
CONTRACT = ROOT / "contracts" / "v1"
SCHEMAS = CONTRACT / "schemas"
OPENAPI = CONTRACT / "openapi" / "blueberry-api.v1.yaml"
COMPAT = CONTRACT / "policy" / "compat.v1.json"


def load_json(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f, object_pairs_hook=_no_duplicates)


def _no_duplicates(pairs):
    out = {}
    for k, v in pairs:
        if k in out:
            raise ValueError(f"duplicate JSON key {k!r}")
        out[k] = v
    return out


def canonical(value):
    """RFC 8785 (JCS) canonical form for the value domain the contract hashes: objects, arrays, strings, booleans, null,
    integers and finite floats (shortest round-trip repr; integral floats are written as integers)."""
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
        # JCS sorts by UTF-16 code units
        keys = sorted(value, key=lambda k: k.encode("utf-16-be"))
        return "{" + ",".join(json.dumps(k, ensure_ascii=False) + ":" + canonical(value[k]) for k in keys) + "}"
    raise TypeError(type(value))


def _es_number(x):
    """ECMAScript Number::toString (as required by RFC 8785) from Python's shortest round-trip digits."""
    from decimal import Decimal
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


def sha256_of(value):
    return hashlib.sha256(canonical(value).encode("utf-8")).hexdigest()


def schema_files():
    return sorted(SCHEMAS.rglob("*.json"))


def build_registry(profile="writer"):
    reg = Registry()
    docs = {}
    for p in schema_files():
        doc = load_json(p)
        if profile == "reader":
            doc = reader_profile(doc, p)
        uri = p.as_uri()
        docs[uri] = doc
        reg = reg.with_resource(uri, Resource.from_contents(doc, default_specification=DRAFT202012))
    return reg, docs


# ------------------------------------------------------------------ forward-compatible reader profile (SPEC §1)

def _pointer_get(doc, pointer):
    node = doc
    for part in pointer.strip("/").split("/"):
        part = part.replace("~1", "/").replace("~0", "~")
        node = node[int(part)] if isinstance(node, list) else node[part]
    return node


def reader_transform(node):
    """Generic rules of policy/compat.v1.json reader_profile: drop additionalProperties:false, oneOf -> anyOf."""
    if isinstance(node, dict):
        out = {}
        for k, v in node.items():
            if k == "additionalProperties" and v is False:
                continue
            out["anyOf" if k == "oneOf" else k] = reader_transform(v)
        return out
    if isinstance(node, list):
        return [reader_transform(v) for v in node]
    return node


def reader_profile(doc, path):
    """Reader profile of one writer schema, generated (never hand-maintained). Native schemas are capability-versioned
    and stay strict."""
    if "native" in pathlib.Path(path).parts:
        return doc
    pol = load_json(COMPAT)
    tok = pol["reader_profile"]["token_pattern"]
    d = copy.deepcopy(doc)
    for e in pol["extensible_enums"]:
        file, _, ptr = e["pointer"].partition("#")
        if file != pathlib.Path(path).name:
            continue
        node = _pointer_get(d, ptr)
        node.pop("enum")
        node["type"] = "string"
        node["pattern"] = tok
    return reader_transform(d)


def reader_pointer(target):
    return target.replace("/oneOf/", "/anyOf/")


def load_openapi():
    with open(OPENAPI, encoding="utf-8") as f:
        return yaml.safe_load(f)


class Contract:
    def __init__(self, profile="writer"):
        self.profile = profile
        self.registry, self.docs = build_registry(profile)
        self.openapi = load_openapi()
        self.format_checker = FormatChecker()
        self._reader = self if profile == "reader" else None

    def reader(self):
        """The generated forward-compatible reader profile of this contract."""
        if self._reader is None:
            self._reader = Contract("reader")
        return self._reader

    def ref_validator(self, target):
        """target: 'domain.v1.json#/$defs/Entity' (relative to schemas/)"""
        if self.profile == "reader":
            target = reader_pointer(target)
        file, _, frag = target.partition("#")
        uri = (SCHEMAS / file).resolve().as_uri()
        return Draft202012Validator({"$ref": f"{uri}#{frag}"}, registry=self.registry, format_checker=self.format_checker)

    def inline_validator(self, schema):
        s = dict(reader_transform(schema) if self.profile == "reader" else schema)
        s["$id"] = OPENAPI.as_uri()
        return Draft202012Validator(s, registry=self.registry, format_checker=self.format_checker)

    def operation(self, operation_id):
        for path, item in self.openapi["paths"].items():
            for method, op in item.items():
                if isinstance(op, dict) and op.get("operationId") == operation_id:
                    return path, method, op
        raise KeyError(operation_id)

    def operation_schema(self, operation_id, direction, status=None):
        _, _, op = self.operation(operation_id)
        if direction == "request":
            content = op["requestBody"]["content"]
        else:
            resp = op["responses"][str(status)]
            if "$ref" in resp:
                resp = self.openapi["components"]["responses"][resp["$ref"].split("/")[-1]]
            content = resp["content"]
        media = next(iter(content.values()))
        return media.get("x-event-schema") or media["schema"]

    def validator_for(self, entry):
        if "schema" in entry:
            return self.ref_validator(entry["schema"])
        schema = self.operation_schema(entry["operation"], entry["direction"], entry.get("status"))
        return self.inline_validator(schema)


# ------------------------------------------------------------------ semantic rules (beyond JSON Schema)

def _utc(s):
    return datetime.datetime.strptime(s.rstrip("Z").split(".")[0], "%Y-%m-%dT%H:%M:%S").replace(tzinfo=datetime.timezone.utc)


def check_scheduled_time(st, where):
    errs = []
    try:
        tz = ZoneInfo(st["time_zone"])
    except Exception:
        return [f"{where}: unknown time zone {st['time_zone']!r}"]
    fmt = "%Y-%m-%dT%H:%M:%S" if st["local"].count(":") == 2 else "%Y-%m-%dT%H:%M"
    local = datetime.datetime.strptime(st["local"], fmt).replace(tzinfo=tz, fold=0)
    if local.astimezone(datetime.timezone.utc) != _utc(st["utc"]):
        errs.append(f"{where}: utc {st['utc']} is not local {st['local']} in {st['time_zone']}")
    return errs


PLAN_BLOCK_SPAN_MAX = 366


def plan_blocked_errors(data):
    """S-W06-1 rules the schema cannot express: each blocked range end_date >= start_date and spans at most 366 days
    (inclusive). Same rule as server/blueberry_server/domain.py plan_structural_errors."""
    import datetime
    errs = []
    for i, b in enumerate(data.get("blocked_dates") or []):
        try:
            a, z = datetime.date.fromisoformat(b["start_date"]), datetime.date.fromisoformat(b["end_date"])
        except (KeyError, TypeError, ValueError):
            continue   # the schema reports a missing or malformed date
        if z < a:
            errs.append(f"plan: blocked_dates[{i}] end_date before start_date")
        elif (z - a).days + 1 > PLAN_BLOCK_SPAN_MAX:
            errs.append(f"plan: blocked_dates[{i}] spans more than {PLAN_BLOCK_SPAN_MAX} days")
    return errs


def semantic_errors(kind, doc):
    """Returns a list of semantic rule violations for known document kinds."""
    errs = []
    if kind == "Entity":
        if doc.get("sha256") != sha256_of(doc.get("data")):
            errs.append("entity: sha256 is not SHA-256(JCS(data))")
        if doc.get("parent_rev") is not None and doc["parent_rev"] != doc["rev"] - 1:
            errs.append("entity: parent_rev must be rev - 1")
        data = doc.get("data") or {}
        if doc.get("kind") == "calendar_entry" and data:
            for k in ("start", "end"):
                if data.get(k):
                    errs += check_scheduled_time(data[k], f"calendar_entry.{k}")
            if data.get("start") and data.get("end") and _utc(data["end"]["utc"]) < _utc(data["start"]["utc"]):
                errs.append("calendar_entry: end before start")
            if data.get("start_date") and data.get("end_date") and data["end_date"] < data["start_date"]:
                errs.append("calendar_entry: end_date before start_date")
        if doc.get("kind") == "plan" and data and data["horizon"]["end_date"] < data["horizon"]["start_date"]:
            errs.append("plan: horizon end before start")
        if doc.get("kind") == "plan" and data:   # S-W06-1 (domain 1.2.0): mirrors the server's structural rule (domain.py)
            errs += plan_blocked_errors(data)
        if doc.get("kind") == "brief" and data and doc.get("deleted_at") is None and not data.get("content_id"):
            errs.append("brief: content_id required")
    elif kind == "EngineManifest":
        # interop minors (x64 sizes, SPEC §9 / CONTRACT_DELTA §4 and §12.14): the minor table size and its feature go
        # together; director_view@1 (native 1.6.0 candidate) is provided only together with director@1
        minors = {"media@1": ("reader_cancel", 72), "director_view@1": ("frame_info", 72)}
        ids = [p.get("id") for p in doc.get("provides", [])]
        for p in doc.get("provides", []):
            if p.get("id") in minors:
                feat, size = minors[p["id"]]
                if (feat in p.get("features", [])) != (p.get("table_min_size") == size):
                    errs.append(f"{p['id']}: feature {feat} iff table_min_size {size}")
        if "director_view@1" in ids and "director@1" not in ids:
            errs.append("director_view@1 is provided only together with director@1")
    elif kind == "PushOp":
        if doc.get("data") is not None and doc.get("sha256") != sha256_of(doc["data"]):
            errs.append("push op: sha256 is not SHA-256(JCS(data))")
        if doc.get("base_rev") is not None and doc["entity_rev"] != doc["base_rev"] + 1:
            errs.append("push op: entity_rev must be base_rev + 1")
    elif kind == "PushRequest":
        seqs = [o["seq"] for o in doc["ops"]]
        if seqs != sorted(seqs) or len(set(seqs)) != len(seqs):
            errs.append("push: ops not in strictly ascending local seq")
        for o in doc["ops"]:
            errs += semantic_errors("PushOp", o)
    elif kind == "Transcript":
        seg_ids = {s["id"] for s in doc["segments"]}
        prev = -1
        for w in doc["words"]:
            if w["end_us"] < w["start_us"]:
                errs.append(f"transcript: word {w['id']} ends before it starts")
            if w["start_us"] < prev:
                errs.append(f"transcript: word {w['id']} out of order")
            prev = w["start_us"]
            if w["segment_id"] not in seg_ids:
                errs.append(f"transcript: word {w['id']} references unknown segment")
        if len({w["id"] for w in doc["words"]}) != len(doc["words"]):
            errs.append("transcript: duplicate word id")
    elif kind == "SubtitleDocument":
        prev_end = -1
        for c in doc["cues"]:
            if c["end_us"] <= c["start_us"]:
                errs.append(f"subtitle: cue {c['id']} has no duration")
            if c["start_us"] < prev_end:
                errs.append(f"subtitle: cue {c['id']} overlaps the previous cue")
            prev_end = c["end_us"]
            for w in c["words"]:
                if not (c["start_us"] <= w["start_us"] <= w["end_us"] <= c["end_us"]):
                    errs.append(f"subtitle: word {w['word_id']} outside cue {c['id']}")
    elif kind == "Scene":
        ids = [o["id"] for o in doc["objects"]] + [s["id"] for s in doc["shots"]]
        if len(ids) != len(set(ids)):
            errs.append("scene: duplicate object/shot id")
        if doc["parent_revision"] is not None and doc["parent_revision"] != doc["revision"] - 1:
            errs.append("scene: parent_revision must be revision - 1")
    elif kind == "MediaInfo":
        for v in doc["video"]:
            w, h = (v["height"], v["width"]) if v["rotation"] in (90, 270) else (v["width"], v["height"])
            if v["sar"]["num"] == v["sar"]["den"] and (v["display_width"], v["display_height"]) != (w, h):
                errs.append("media: display size does not reflect rotation")
            if v["vfr"] != (v["frame_rate"] is None):
                errs.append("media: frame_rate must be null exactly when vfr")
    elif kind == "Proposal":
        expect = sha256_of({"scope": doc["scope"], "tool": doc["tool"], "ops": doc["ops"], "expires_at": doc["expires_at"]})
        if doc["digest"] != expect:
            errs.append("proposal: digest is not SHA-256(JCS({scope,tool,ops,expires_at}))")
    elif kind == "Message":
        ords = [b["ordinal"] for b in doc["blocks"]]
        if ords != list(range(len(ords))):
            errs.append("message: block ordinals must be 0..n-1 in order")
        if doc["status"] == "completed" and any(b["state"] != "complete" for b in doc["blocks"]):
            errs.append("message: a completed message has only complete blocks")
    return errs
