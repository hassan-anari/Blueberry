#!/usr/bin/env python3
"""Reference model of transcript_ref verification and reassembly (blueberry.subtitle_project.v1).

BB-PRODUCT-ADMISSION02 B, closed by BB-PRODUCT-ADMISSION03 (B-1: exact R11/R12 sub-check precedence, words bound to a
segment of their own part, completeness commitment R13 and the stored-set check R14, Media P1-P3).

Normative text: docs/development/phase03/contracts/transcript-1.0/TRANSCRIPT_REF.md. Shared by Media (producer: range-part
writer) and Subtitle (consumer: project open / compose / export) through contracts/v1/fixtures/transcript/. This file is
the executable statement of the rules; every implementation (the Media and Subtitle C readers, the independent model
tools/contracts/transcript_ref_independent.py, the C model in tests/interop/test_transcript_conformance.c TC-06) must
reproduce every outcome in contracts/v1/fixtures/transcript/cases.json: status AND reason (and the rule id).

Digests (never interchangeable):
  body_sha256      = SHA-256(JCS(data.body))   source-body digest of one transcript part (blueberry.transcript.v1)
  revision_sha256  = SHA-256(JCS(data))        exact storage-revision digest (SPEC section 4, RevisionRef.sha256)
  transcript_sha256 (compose) = SHA-256(JCS(reassemble(parts)))  computed, never stored in the ref

Precedence (normative, TRANSCRIPT_REF.md section 3): R0a..R0d, R1, then R2..R10 part-major (all of part 0's rules
before part 1's), R11a..c pair by pair, R12a..d part-major (a part's segments in array order, then its words in array
order), R13a..d, R14. The first failing check decides status and reason; nothing after it is evaluated.
"""
import hashlib
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from contractlib import canonical  # noqa: E402

BASIS = "sha256-jcs-rfc8785"
MAX_PARTS = 64
SCOPES = ("whole_source", "requested_range")
SAME = ("transcript_id", "content_id", "language", "direction", "engine", "low_confidence_threshold", "created_at")
SAME_SOURCE = ("asset_id", "asset_sha256", "audio_stream")


def sha_jcs(v):
    return hashlib.sha256(canonical(v).encode("utf-8")).hexdigest()


class Refused(Exception):
    def __init__(self, status, reason, rule, detail=""):
        super().__init__(f"{status} {reason} [{rule}] {detail}")
        self.status, self.reason, self.rule, self.detail = status, reason, rule, detail


def _is_int(v):
    return isinstance(v, int) and not isinstance(v, bool)


def _range_ok(r):
    return isinstance(r, dict) and set(r) == {"start_us", "end_us"} and _is_int(r["start_us"]) and _is_int(r["end_us"]) \
        and 0 <= r["start_us"] < r["end_us"]


def _commitment_ok(c):
    if not isinstance(c, dict) or set(c) != {"scope", "extent_us", "part_count"}:
        return False
    if c["scope"] not in SCOPES or not _is_int(c["part_count"]) or not 1 <= c["part_count"] <= MAX_PARTS:
        return False
    e = c["extent_us"]
    if e is None:
        return True
    if not _range_ok(e):
        return False
    return c["scope"] != "whole_source" or e["start_us"] == 0


def stored_set(store, content_id, transcript_id):
    """document ids of every stored transcript document (revision 1) of (content_id, transcript_id)"""
    out = set()
    for (doc, rev), row in store.items():
        d = row["data"]
        b = d.get("body") if isinstance(d.get("body"), dict) else {}
        if rev == 1 and d.get("doc_kind") == "transcript" and d.get("schema") == "blueberry.transcript.v1" \
                and d.get("content_id") == content_id and b.get("transcript_id") == transcript_id:
            out.add(doc)
    return out


def verify(ref, store, project_content_id=None, snapshot_max_bytes=262144):
    """ref: TranscriptRef; store: {(document_id, rev): {"sha256": stored revision digest, "data": stored data}} = the whole
    store the reader can see. Returns the verified parts' bodies in order. Raises Refused(status, reason, rule)."""
    parts = ref.get("parts")
    # R0 reference structure (no store access)
    if ref.get("digest_basis") != BASIS:
        raise Refused("BBF_E_FORMAT", "digest_basis", "R0a")
    if not isinstance(parts, list) or not 1 <= len(parts) <= MAX_PARTS:
        raise Refused("BBF_E_FORMAT", "part_count", "R0b")
    com = ref.get("commitment")
    if not _commitment_ok(com):
        raise Refused("BBF_E_FORMAT", "commitment", "R0c")
    if project_content_id is not None and ref.get("content_id") != project_content_id:
        raise Refused("BBF_E_VERIFY", "cross_content", "R0d", "transcript_ref.content_id != project content_id")
    # R1 each document referenced once
    ids = [p["document_id"] for p in parts]
    if len(set(ids)) != len(ids):
        raise Refused("BBF_E_VERIFY", "duplicate_part", "R1")
    bodies = []
    for i, p in enumerate(parts):   # R2..R10, part-major
        if p.get("rev") != 1:
            raise Refused("BBF_E_VERIFY", "transcript_mutated", "R2", f"part {i} rev {p.get('rev')}")
        row = store.get((p["document_id"], p["rev"]))
        if row is None:
            raise Refused("BBF_E_NOT_FOUND", "missing_part", "R3", f"part {i}")
        data = row["data"]
        actual = sha_jcs(data)
        if row["sha256"] != actual:
            raise Refused("BBF_E_VERIFY", "revision_tampered", "R4", f"part {i}: stored row digest != SHA-256(JCS(data))")
        if p["revision_sha256"] != actual:
            raise Refused("BBF_E_VERIFY", "revision_digest", "R4", f"part {i}")
        if data.get("doc_kind") != "transcript" or data.get("schema") != "blueberry.transcript.v1":
            raise Refused("BBF_E_VERIFY", "not_a_transcript", "R5", f"part {i}")
        body = data.get("body") or {}
        if p["body_sha256"] != sha_jcs(body):
            raise Refused("BBF_E_VERIFY", "body_digest", "R6", f"part {i}")
        if data.get("content_id") != ref["content_id"] or body.get("content_id") != ref["content_id"]:
            raise Refused("BBF_E_VERIFY", "cross_content", "R7", f"part {i}")
        if body.get("transcript_id") != ref["transcript_id"]:
            raise Refused("BBF_E_VERIFY", "cross_transcript", "R8", f"part {i}")
        if bodies:
            b0 = bodies[0]
            if any(canonical(body.get(k)) != canonical(b0.get(k)) for k in SAME) or \
               any(canonical(body["source"].get(k)) != canonical(b0["source"].get(k)) for k in SAME_SOURCE):
                raise Refused("BBF_E_VERIFY", "cross_transcript", "R8", f"part {i}: header differs from part 0")
        if canonical(p.get("range_us")) != canonical(body["source"].get("range_us")):
            raise Refused("BBF_E_VERIFY", "range_mismatch", "R9", f"part {i}")
        if p.get("range_us") is None and len(parts) != 1:
            raise Refused("BBF_E_VERIFY", "range_mismatch", "R9", "null range in a multi-part set")
        if len(canonical(data).encode("utf-8")) > snapshot_max_bytes:
            raise Refused("BBF_E_ARG", "part_size", "R10", f"part {i}")
        bodies.append(body)
    # R11 pair by pair (i-1, i): a order, b gap, c overlap
    for i in range(1, len(parts)):
        a, b = parts[i - 1]["range_us"], parts[i]["range_us"]
        if b["start_us"] < a["start_us"]:
            raise Refused("BBF_E_VERIFY", "part_order", "R11a", f"part {i}")
        if b["start_us"] > a["end_us"]:
            raise Refused("BBF_E_VERIFY", "range_gap", "R11b", f"part {i}")
        if b["start_us"] < a["end_us"]:
            raise Refused("BBF_E_VERIFY", "range_overlap", "R11c", f"part {i}")
    # R12 part-major: the part's segments in array order (a whole, b unique/ordered), then its words (c, d)
    seen_s, seen_w, last_s, last_w = set(), set(), None, None
    for i, (p, body) in enumerate(zip(parts, bodies)):
        r = p["range_us"]
        own = set()
        for s in body["segments"]:
            if r is not None and not (r["start_us"] <= s["start_us"] and s["end_us"] <= r["end_us"]):
                raise Refused("BBF_E_VERIFY", "segment_split", "R12a", f"part {i} {s['id']}")
            if s["id"] in seen_s or (last_s is not None and s["start_us"] < last_s):
                raise Refused("BBF_E_VERIFY", "segment_order", "R12b", f"part {i} {s['id']}")
            seen_s.add(s["id"])
            own.add(s["id"])
            last_s = s["start_us"]
        for w in body["words"]:
            if w["id"] in seen_w or (last_w is not None and w["start_us"] < last_w):
                raise Refused("BBF_E_VERIFY", "word_order", "R12c", f"part {i} {w['id']}")
            if w["segment_id"] not in own:
                raise Refused("BBF_E_VERIFY", "word_segment", "R12d", f"part {i} {w['id']} -> {w['segment_id']}")
            seen_w.add(w["id"])
            last_w = w["start_us"]
    # R13 completeness commitment against the referenced parts
    n, ext = len(parts), com["extent_us"]
    if com["part_count"] > n:
        raise Refused("BBF_E_VERIFY", "incomplete_set", "R13a", f"commitment names {com['part_count']} parts, ref has {n}")
    if com["part_count"] < n:
        raise Refused("BBF_E_VERIFY", "extent_mismatch", "R13a", f"commitment names {com['part_count']} parts, ref has {n}")
    first, last = parts[0]["range_us"], parts[-1]["range_us"]
    if ext is None or first is None:
        if not (ext is None and first is None and n == 1 and com["scope"] == "whole_source"):
            raise Refused("BBF_E_VERIFY", "extent_mismatch", "R13b", "null extent only for one whole-source part with a null range")
    else:
        if first["start_us"] > ext["start_us"]:
            raise Refused("BBF_E_VERIFY", "incomplete_set", "R13c", "parts start after the committed extent")
        if first["start_us"] < ext["start_us"]:
            raise Refused("BBF_E_VERIFY", "extent_mismatch", "R13c", "parts start before the committed extent")
        if last["end_us"] < ext["end_us"]:
            raise Refused("BBF_E_VERIFY", "incomplete_set", "R13d", "parts end before the committed extent")
        if last["end_us"] > ext["end_us"]:
            raise Refused("BBF_E_VERIFY", "extent_mismatch", "R13d", "parts end after the committed extent")
    # R14 the stored part set of (content_id, transcript_id) is exactly the referenced set
    extra = stored_set(store, ref["content_id"], ref["transcript_id"]) - set(ids)
    if extra:
        raise Refused("BBF_E_VERIFY", "unreferenced_part", "R14", f"{len(extra)} stored part(s) not referenced")
    return bodies


def reassemble(ref, bodies):
    """The one logical transcript (blueberry.transcript.v1): part 0's header, segments and words concatenated in part
    order, source.range_us = the committed extent (null only for one whole-source part with a null range)."""
    whole = dict(bodies[0])
    whole["source"] = dict(bodies[0]["source"])
    whole["source"]["range_us"] = ref["commitment"]["extent_us"]
    whole["segments"] = [s for b in bodies for s in b["segments"]]
    whole["words"] = [w for b in bodies for w in b["words"]]
    return whole


def summary(ref, whole):
    """What every consumer reports for a verified set (Media P1-P3): confidence with null kept unknown, the set-wide
    timing provenance and the complete-set provenance."""
    thr = whole["low_confidence_threshold"]
    conf = [w["confidence"] for w in whole["words"]]
    return {
        "confidence": {"unknown": sum(1 for c in conf if c is None),
                       "low": sum(1 for c in conf if c is not None and c < thr),
                       "threshold": thr},
        "provenance": {"engine": whole["engine"], "word_timing": whole["engine"]["word_timing"],
                       "asset_id": whole["source"]["asset_id"], "asset_sha256": whole["source"]["asset_sha256"],
                       "audio_stream": whole["source"]["audio_stream"], "language": whole["language"],
                       "created_at": whole["created_at"], "scope": ref["commitment"]["scope"],
                       "extent_us": ref["commitment"]["extent_us"], "part_count": ref["commitment"]["part_count"]},
    }


def check_edits(edits, whole):
    ids = {w["id"] for w in whole["words"]}
    seen = set()
    for e in edits:
        k = e["word_id"]
        if k in seen:
            raise Refused("BBF_E_FORMAT", "duplicate_edit", "E1", k)
        seen.add(k)
        if k not in ids:
            raise Refused("BBF_E_VERIFY", "unknown_word", "E2", k)
        if ("start_us" in e) != ("end_us" in e) or ("start_us" in e and e["end_us"] < e["start_us"]):
            raise Refused("BBF_E_FORMAT", "edit_timing", "E3", k)
