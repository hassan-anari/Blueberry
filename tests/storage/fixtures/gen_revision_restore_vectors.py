#!/usr/bin/env python3
"""PH03-W02-I01 shared restore vectors (C storage <-> Python server parity). Regenerate with:
    python3 tests/storage/fixtures/gen_revision_restore_vectors.py > tests/storage/fixtures/revision_restore_vectors.json
Each case: a stored `source` revision and the current `head` of one entity; `outcome` is what a manual restore of
source onto head must give (restored | no_change | immutable_differs); for restored, `result` is the exact new document
(stage-controlled members held from the head), `result_sha256` = SHA-256(RFC 8785 JCS(result)) and `kept_fields` the
JSON pointers that were not restored. Documents are contract-valid (domain.v1, additionalProperties false) so both the
native store and the server accept them. JCS here = sorted keys, no whitespace, UTF-8 (valid for the strings/ints used)."""
import hashlib, json

C = "c1c1c1c1-0000-4000-8000-000000000001"
KEEP = {"content_item": ["stage", "legacy_status"]}
IMM = {"document": ["content_id", "doc_kind"], "brief": ["content_id"], "calendar_entry": ["content_id"]}


def jcs(o):
    return json.dumps(o, sort_keys=True, separators=(",", ":"), ensure_ascii=False)


def sha(o):
    return hashlib.sha256(jcs(o).encode("utf-8")).hexdigest()


def restore(kind, src, head):
    for f in IMM.get(kind, []):
        if jcs(src.get(f)) != jcs(head.get(f)) or (f in src) != (f in head):
            return {"outcome": "immutable_differs", "field": "/" + f}
    out, kept = dict(src), []
    for f in KEEP.get(kind, []):
        if (f in src) == (f in head) and (f not in src or jcs(src[f]) == jcs(head[f])):
            continue
        if f in head:
            out[f] = head[f]
        else:
            out.pop(f, None)
        kept.append("/" + f)
    if jcs(out) == jcs(head):
        return {"outcome": "no_change"}
    return {"outcome": "restored", "result": out, "result_sha256": sha(out), "kept_fields": kept}


CASES = [
    ("V1_title_format_restored_stage_kept", "content_item",
     {"title": "پیش‌نویس اول", "stage": "draft", "format": "reel", "tags": ["launch"]},
     {"title": "Second take", "stage": "review", "format": "carousel", "tags": []}),
    ("V2_legacy_status_absent_in_head", "content_item",
     {"title": "A", "stage": "draft", "legacy_status": "idea"}, {"title": "B", "stage": "draft"}),
    ("V3_stage_and_legacy_status_from_head", "content_item",
     {"title": "A", "stage": "draft"}, {"title": "B", "stage": "scripting", "legacy_status": "wip"}),
    ("V4_only_stage_differs_no_change", "content_item",
     {"title": "Same", "stage": "draft"}, {"title": "Same", "stage": "review"}),
    ("V5_document_body_restored", "document",
     {"content_id": C, "doc_kind": "script", "schema": "blueberry.script.v1", "title": "v1", "body": {"lines": ["سلام", "hello"]}},
     {"content_id": C, "doc_kind": "script", "schema": "blueberry.script.v1", "title": "v2", "body": {"lines": ["changed"]}}),
    ("V6_document_doc_kind_differs", "document",
     {"content_id": C, "doc_kind": "note", "schema": "blueberry.note.v1", "title": "n", "body": {}},
     {"content_id": C, "doc_kind": "script", "schema": "blueberry.script.v1", "title": "s", "body": {}}),
    ("V7_brief_restored", "brief",
     {"content_id": C, "topic": "موضوع", "goal": "reach", "hook": "first hook"},
     {"content_id": C, "topic": "topic 2", "goal": "reach"}),
]

if __name__ == "__main__":
    cases = []
    for name, kind, src, head in CASES:
        c = {"name": name, "kind": kind, "source": src, "source_sha256": sha(src), "head": head, "head_sha256": sha(head)}
        c.update(restore(kind, src, head))
        cases.append(c)
    print(json.dumps({"generator": "tests/storage/fixtures/gen_revision_restore_vectors.py", "content_id": C,
                      "cases": cases}, ensure_ascii=False, indent=1))
