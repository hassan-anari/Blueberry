#!/usr/bin/env python3
"""Reference model of transcript_ref verification and reassembly (blueberry.subtitle_project.v1, BB-PRODUCT-ADMISSION02 B).

Normative text: docs/development/phase03/contracts/transcript-1.0/TRANSCRIPT_REF.md. Shared by Media (producer: range-part
writer) and Subtitle (consumer: project open / compose / export) through contracts/v1/fixtures/transcript/. This file is
the executable statement of the rules; the C implementations in the Media and Subtitle engines must reproduce every
outcome in contracts/v1/fixtures/transcript/cases.json (status AND reason).

Digests (never interchangeable):
  body_sha256      = SHA-256(JCS(data.body))   source-body digest of one transcript part (blueberry.transcript.v1)
  revision_sha256  = SHA-256(JCS(data))        exact storage-revision digest (SPEC section 4, RevisionRef.sha256)
  transcript_sha256 (compose) = SHA-256(JCS(reassemble(parts)))  computed, never stored in the ref
"""
import hashlib
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from contractlib import canonical  # noqa: E402

BASIS = "sha256-jcs-rfc8785"
MAX_PARTS = 64
SAME = ("transcript_id", "content_id", "language", "direction", "engine", "low_confidence_threshold", "created_at")
SAME_SOURCE = ("asset_id", "asset_sha256", "audio_stream")


def sha_jcs(v):
    return hashlib.sha256(canonical(v).encode("utf-8")).hexdigest()


class Refused(Exception):
    def __init__(self, status, reason, detail=""):
        super().__init__(f"{status} {reason} {detail}")
        self.status, self.reason, self.detail = status, reason, detail


def verify(ref, store, project_content_id=None, snapshot_max_bytes=262144):
    """ref: TranscriptRef; store: {(document_id, rev): {"sha256": stored revision digest, "data": stored data}}.
    Returns the verified parts' bodies in order. Raises Refused(status, reason). Order of checks is normative: the first
    failing rule decides the reason."""
    parts = ref.get("parts")
    if ref.get("digest_basis") != BASIS:
        raise Refused("BBF_E_FORMAT", "digest_basis")
    if not isinstance(parts, list) or not 1 <= len(parts) <= MAX_PARTS:
        raise Refused("BBF_E_FORMAT", "part_count")
    if project_content_id is not None and ref.get("content_id") != project_content_id:
        raise Refused("BBF_E_VERIFY", "cross_content", "transcript_ref.content_id != project content_id")
    # R1 each document referenced once
    ids = [p["document_id"] for p in parts]
    if len(set(ids)) != len(ids):
        raise Refused("BBF_E_VERIFY", "duplicate_part")
    bodies = []
    for i, p in enumerate(parts):
        # R2 immutability: only revision 1 of a transcript document is admitted
        if p.get("rev") != 1:
            raise Refused("BBF_E_VERIFY", "transcript_mutated", f"part {i} rev {p.get('rev')}")
        # R3 exact stored revision present
        row = store.get((p["document_id"], p["rev"]))
        if row is None:
            raise Refused("BBF_E_NOT_FOUND", "missing_part", f"part {i}")
        data = row["data"]
        # R4 storage-revision digest: stored row digest == recomputed == referenced
        actual = sha_jcs(data)
        if row["sha256"] != actual:
            raise Refused("BBF_E_VERIFY", "revision_tampered", f"part {i}: stored row digest != SHA-256(JCS(data))")
        if p["revision_sha256"] != actual:
            raise Refused("BBF_E_VERIFY", "revision_digest", f"part {i}")
        # R5 kind/schema
        if data.get("doc_kind") != "transcript" or data.get("schema") != "blueberry.transcript.v1":
            raise Refused("BBF_E_VERIFY", "not_a_transcript", f"part {i}")
        body = data.get("body") or {}
        # R6 source-body digest
        if p["body_sha256"] != sha_jcs(body):
            raise Refused("BBF_E_VERIFY", "body_digest", f"part {i}")
        # R7 content identity: document data, body and ref agree
        if data.get("content_id") != ref["content_id"] or body.get("content_id") != ref["content_id"]:
            raise Refused("BBF_E_VERIFY", "cross_content", f"part {i}")
        # R8 same logical transcript: transcript_id and every shared header member equal to part 0
        if body.get("transcript_id") != ref["transcript_id"]:
            raise Refused("BBF_E_VERIFY", "cross_transcript", f"part {i}")
        if bodies:
            b0 = bodies[0]
            if any(canonical(body.get(k)) != canonical(b0.get(k)) for k in SAME) or \
               any(canonical(body["source"].get(k)) != canonical(b0["source"].get(k)) for k in SAME_SOURCE):
                raise Refused("BBF_E_VERIFY", "cross_transcript", f"part {i}: header differs from part 0")
        # R9 range: ref range == body range; null only for a single part
        if canonical(p.get("range_us")) != canonical(body["source"].get("range_us")):
            raise Refused("BBF_E_VERIFY", "range_mismatch", f"part {i}")
        if p.get("range_us") is None and len(parts) != 1:
            raise Refused("BBF_E_VERIFY", "range_mismatch", "null range in a multi-part set")
        # R10 part size within the existing entity limit (producer refuses earlier; a reader never accepts more)
        if len(canonical(data).encode("utf-8")) > snapshot_max_bytes:
            raise Refused("BBF_E_ARG", "part_size", f"part {i}")
        bodies.append(body)
    # R11 order and contiguity
    for i in range(1, len(parts)):
        a, b = parts[i - 1]["range_us"], parts[i]["range_us"]
        if b["start_us"] < a["start_us"]:
            raise Refused("BBF_E_VERIFY", "part_order", f"part {i}")
        if b["start_us"] > a["end_us"]:
            raise Refused("BBF_E_VERIFY", "range_gap", f"part {i}")
        if b["start_us"] < a["end_us"]:
            raise Refused("BBF_E_VERIFY", "range_overlap", f"part {i}")
    # R12 whole segments inside each part's range; segment and word ids unique and start-ordered across the set
    seen_s, seen_w, last_s, last_w = set(), set(), -1, -1
    for i, (p, body) in enumerate(zip(parts, bodies)):
        r = p["range_us"]
        for s in body["segments"]:
            if r is not None and not (r["start_us"] <= s["start_us"] and s["end_us"] <= r["end_us"]):
                raise Refused("BBF_E_VERIFY", "segment_split", f"part {i} {s['id']}")
            if s["id"] in seen_s or s["start_us"] < last_s:
                raise Refused("BBF_E_VERIFY", "segment_order", f"part {i} {s['id']}")
            seen_s.add(s["id"])
            last_s = s["start_us"]
        for w in body["words"]:
            if w["id"] in seen_w or w["start_us"] < last_w:
                raise Refused("BBF_E_VERIFY", "word_order", f"part {i} {w['id']}")
            if w["segment_id"] not in {s["id"] for s in body["segments"]}:
                raise Refused("BBF_E_VERIFY", "segment_split", f"part {i} {w['id']} outside its part's segments")
            seen_w.add(w["id"])
            last_w = w["start_us"]
    return bodies


def reassemble(ref, bodies):
    """The one logical transcript (blueberry.transcript.v1): part 0's header, segments and words concatenated in part
    order, source.range_us = null for a single part whose range is null, else {parts[0].start_us, parts[-1].end_us}."""
    whole = dict(bodies[0])
    whole["source"] = dict(bodies[0]["source"])
    r0, rn = ref["parts"][0]["range_us"], ref["parts"][-1]["range_us"]
    whole["source"]["range_us"] = None if r0 is None else {"start_us": r0["start_us"], "end_us": rn["end_us"]}
    whole["segments"] = [s for b in bodies for s in b["segments"]]
    whole["words"] = [w for b in bodies for w in b["words"]]
    return whole


def check_edits(edits, whole):
    ids = {w["id"] for w in whole["words"]}
    seen = set()
    for e in edits:
        k = e["word_id"]
        if k in seen:
            raise Refused("BBF_E_FORMAT", "duplicate_edit", k)
        seen.add(k)
        if k not in ids:
            raise Refused("BBF_E_VERIFY", "unknown_word", k)
        if ("start_us" in e) != ("end_us" in e) or ("start_us" in e and e["end_us"] < e["start_us"]):
            raise Refused("BBF_E_FORMAT", "edit_timing", k)
