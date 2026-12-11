#!/usr/bin/env python3
"""Shared transcript conformance fixtures (BB-PRODUCT-ADMISSION02 B): contracts/v1/fixtures/transcript/.

Writes, deterministically, from the reference model (tools/contracts/transcript_ref.py, contractlib.canonical):
  jcs.json       canonicalisation vectors: input text -> exact JCS text -> SHA-256 (+ the digest a non-canonical
                 serialiser would give, which a verifier must NOT accept)
  store.json     stored document revisions {document_id, rev, sha256 (as stored), data} incl. deliberately tampered rows
  cases.json     transcript_ref verification cases: expected status + reason, the verified reassembled transcript and
                 its compose transcript_sha256 for every accepted case
  projects.json  blueberry.subtitle_project.v1 bodies, schema-valid and schema-invalid, with expected outcome
Consumers: Media (writer of range parts) and Subtitle (project open/compose/export) C implementations, the core and
storage canonicalisers (tests/interop/test_transcript_conformance.c, tests/storage/test_storage_transcript_digest.c).
Usage: python tools/contracts/gen_transcript_conformance.py [--check]"""
import copy
import hashlib
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from contractlib import canonical  # noqa: E402
import transcript_ref as tr  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "contracts" / "v1" / "fixtures" / "transcript"
SEC = 1_000_000
C1 = "6f1c2a90-3b4d-4e5f-8a6b-7c8d9e0f1a01"   # content item of the project
C2 = "6f1c2a90-3b4d-4e5f-8a6b-7c8d9e0f1a02"   # another content item
A1 = "7a2b3c4d-5e6f-4a1b-9c2d-3e4f5a6b7c01"
T_LONG = "8b3c4d5e-6f70-4b2c-8d3e-4f5a6b7c8d01"
T_SHORT = "8b3c4d5e-6f70-4b2c-8d3e-4f5a6b7c8d02"
T_OTHER = "8b3c4d5e-6f70-4b2c-8d3e-4f5a6b7c8d03"
ASHA = "3f" * 32
CREATED = "2026-12-11T00:00:00Z"
WORDS_FA = ["سلام", "به", "بلوبری", "خوش", "آمدید", "امروز", "درباره", "زیرنویس", "حرف", "می‌زنیم", "و", "پایان"]


def did(n):
    return f"9c4d5e6f-7081-4c3d-9e4f-5a6b7c8d9e{n:02x}"


def body(tid, cid, rng, seg_from, nseg, word_from, words_per_seg=3, t0=None):
    """transcript.v1 body; segments of 3 words, 1 s per word, starting at t0 (absolute microseconds)"""
    segs, words = [], []
    t = rng["start_us"] if (t0 is None and rng) else (t0 or 0)
    wn = word_from
    for k in range(nseg):
        sid = f"s{seg_from + k:06d}"
        st = t
        texts = []
        for j in range(words_per_seg):
            text = WORDS_FA[(wn - 1) % len(WORDS_FA)]
            words.append({"id": f"w{wn:06d}", "text": text, "start_us": t, "end_us": t + SEC - 100_000,
                          "confidence": [0.5, 0.875, 1, 0.1][wn % 4], "segment_id": sid})
            texts.append(text)
            t += SEC
            wn += 1
        segs.append({"id": sid, "start_us": st, "end_us": t - 100_000, "text": " ".join(texts), "confidence": None})
    return {"schema": "blueberry.transcript.v1", "transcript_id": tid, "content_id": cid,
            "source": {"asset_id": A1, "asset_sha256": ASHA, "audio_stream": 0, "range_us": rng},
            "language": "fa", "direction": "rtl",
            "engine": {"id": "whisper.cpp", "version": "1.7.6", "package_id": "bb.asr.whisper", "package_version": "0.3.0",
                       "word_timing": "token"},
            "low_confidence_threshold": 0.6, "segments": segs, "words": words, "created_at": CREATED}


def data(cid, b, kind="transcript", schema="blueberry.transcript.v1"):
    return {"content_id": cid, "doc_kind": kind, "schema": schema, "title": None, "body": b}


def row(doc_id, d, rev=1, stored_sha=None):
    return {"document_id": doc_id, "rev": rev, "sha256": stored_sha or tr.sha_jcs(d), "data": d}


def pref(r):
    """exact part reference built from a stored row"""
    return {"document_id": r["document_id"], "rev": r["rev"], "revision_sha256": tr.sha_jcs(r["data"]),
            "body_sha256": tr.sha_jcs(r["data"]["body"]),
            "range_us": r["data"]["body"].get("source", {}).get("range_us", {"start_us": 6 * SEC, "end_us": 12 * SEC})}


def build():
    R = lambda a, b: {"start_us": a * SEC, "end_us": b * SEC}
    p1 = row(did(1), data(C1, body(T_LONG, C1, R(0, 6), 1, 2, 1)))
    p2 = row(did(2), data(C1, body(T_LONG, C1, R(6, 12), 3, 2, 7)))
    p3 = row(did(3), data(C1, body(T_LONG, C1, R(12, 18), 5, 2, 13)))
    short = row(did(4), data(C1, body(T_SHORT, C1, None, 1, 2, 1, t0=0)))
    cross_c = row(did(5), data(C2, body(T_LONG, C2, R(6, 12), 3, 2, 7)))           # same transcript id, other content
    cross_t = row(did(6), data(C1, body(T_OTHER, C1, R(6, 12), 3, 2, 7)))          # other transcript, same content
    b_lang = body(T_LONG, C1, R(6, 12), 3, 2, 7); b_lang["language"] = "en"
    hdr_diff = row(did(7), data(C1, b_lang))                                         # same id, header differs
    overlap = row(did(8), data(C1, body(T_LONG, C1, R(5, 11), 3, 2, 7, t0=5 * SEC)))
    gap = row(did(9), data(C1, body(T_LONG, C1, R(7, 13), 3, 2, 7, t0=7 * SEC)))
    split_b = body(T_LONG, C1, R(6, 12), 3, 2, 7); split_b["segments"][1]["end_us"] = 13 * SEC  # crosses the range end
    split = row(did(10), data(C1, split_b))
    dupseg_b = body(T_LONG, C1, R(6, 12), 1, 2, 7)                                   # reuses s000001/s000002 of part 1
    dupseg = row(did(11), data(C1, dupseg_b))
    sub = row(did(12), data(C1, {"schema": "blueberry.subtitle.v1"}, kind="subtitle_doc", schema="blueberry.subtitle.v1"))
    # tampered rows: data changed after the stored digest was written (storage-level tamper / corruption)
    t_rev = copy.deepcopy(p2); t_rev["document_id"] = did(13)
    t_rev["sha256"] = tr.sha_jcs(p2["data"]); t_rev["data"]["body"]["words"][0]["text"] = "دستکاری"
    # mutated transcript: a rev 2 exists (a writer violated immutability)
    p2r2_d = copy.deepcopy(p2["data"]); p2r2_d["body"]["words"][0]["text"] = "ویرایش"
    p2r2 = row(did(2), p2r2_d, rev=2)
    store = [p1, p2, p3, short, cross_c, cross_t, hdr_diff, overlap, gap, split, dupseg, sub, t_rev, p2r2]
    sdict = {(r["document_id"], r["rev"]): r for r in store}

    def ref(*parts, tid=T_LONG, cid=C1, basis=tr.BASIS):
        return {"transcript_id": tid, "content_id": cid, "digest_basis": basis, "parts": [pref(x) if "data" in x else x for x in parts]}

    ok3 = ref(p1, p2, p3)
    body_tamper = ref(p1, p2, p3); body_tamper["parts"][1]["body_sha256"] = tr.sha_jcs(p3["data"]["body"])
    swapped = ref(p1, p2, p3)
    swapped["parts"][1]["revision_sha256"], swapped["parts"][1]["body_sha256"] = swapped["parts"][1]["body_sha256"], swapped["parts"][1]["revision_sha256"]
    stale = ref(p1, p2, p3); stale["parts"][1]["revision_sha256"] = tr.sha_jcs(p2r2["data"])
    missing_doc = ref(p1, p2, p3); missing_doc["parts"][2]["document_id"] = did(99)
    noncanon = ref(p1, p2, p3)
    noncanon["parts"][0]["body_sha256"] = hashlib.sha256(json.dumps(p1["data"]["body"], ensure_ascii=False, separators=(",", ":")).encode()).hexdigest()
    rev2 = ref(p1, p2, p3); rev2["parts"][1] = pref(p2r2)
    t_ref = pref(p2); t_ref["document_id"] = did(13)
    cases = [
        ("ok_three_parts", ok3, None, "BBF_OK", None, "three contiguous immutable parts, exact references"),
        ("ok_single_part_whole", ref(short, tid=T_SHORT), None, "BBF_OK", None, "short transcript: one part, range_us null"),
        ("missing_document", missing_doc, None, "BBF_E_NOT_FOUND", "missing_part", "a referenced document does not exist"),
        ("missing_part_in_ref", ref(p1, p3), None, "BBF_E_VERIFY", "range_gap", "the ref omits the middle part"),
        ("missing_last_part_is_undetectable_without_end", ref(p1, p2), None, "BBF_OK", None,
         "a prefix of contiguous parts verifies: the ref, not the store, defines the transcript; Media writes the ref and the parts in one transaction"),
        ("reordered", ref(p2, p1, p3), None, "BBF_E_VERIFY", "part_order", "parts out of time order"),
        ("duplicated", ref(p1, p2, p2, p3), None, "BBF_E_VERIFY", "duplicate_part", "one document referenced twice"),
        ("duplicate_segment_ids", ref(p1, dupseg, p3), None, "BBF_E_VERIFY", "segment_order", "segment ids repeat across parts"),
        ("body_tampered_digest", body_tamper, None, "BBF_E_VERIFY", "body_digest", "body_sha256 does not match the stored body"),
        ("revision_tampered_row", ref(p1, t_ref, p3), None, "BBF_E_VERIFY", "revision_tampered", "stored row data changed after its digest was written"),
        ("stale_revision_digest", stale, None, "BBF_E_VERIFY", "revision_digest", "ref names a revision digest the stored revision does not have"),
        ("digests_swapped", swapped, None, "BBF_E_VERIFY", "revision_digest", "body and revision digests are not interchangeable"),
        ("non_canonical_body_digest", noncanon, None, "BBF_E_VERIFY", "body_digest", "a compact non-JCS serialisation digest is refused"),
        ("cross_content_part", ref(p1, cross_c, p3), None, "BBF_E_VERIFY", "cross_content", "a part belongs to another content item"),
        ("cross_content_project", ok3, C2, "BBF_E_VERIFY", "cross_content", "project content_id differs from the transcript_ref content_id"),
        ("cross_transcript_part", ref(p1, cross_t, p3), None, "BBF_E_VERIFY", "cross_transcript", "a part of another transcript"),
        ("header_differs", ref(p1, hdr_diff, p3), None, "BBF_E_VERIFY", "cross_transcript", "same transcript_id, different language"),
        ("range_overlap", ref(p1, overlap), None, "BBF_E_VERIFY", "range_overlap", "ranges overlap"),
        ("range_gap", ref(p1, gap), None, "BBF_E_VERIFY", "range_gap", "ranges leave a gap"),
        ("segment_crosses_part_end", ref(p1, split, p3), None, "BBF_E_VERIFY", "segment_split", "a segment is not whole inside its part"),
        ("not_a_transcript", ref(p1, sub), None, "BBF_E_VERIFY", "not_a_transcript", "a subtitle_doc referenced as a part"),
        ("transcript_mutated_rev2", rev2, None, "BBF_E_VERIFY", "transcript_mutated", "transcripts are immutable: rev 2 is refused"),
        ("wrong_basis", ref(p1, p2, p3, basis="sha256-cjson-unformatted"), None, "BBF_E_FORMAT", "digest_basis", "only SHA-256(JCS) is admitted"),
        ("too_many_parts", {**ok3, "parts": [pref(p1)] * 65}, None, "BBF_E_FORMAT", "part_count", "more than 64 parts"),
        ("ref_range_mismatch", None, None, "BBF_E_VERIFY", "range_mismatch", "ref range differs from the body range"),
    ]
    rm = ref(p1, p2, p3); rm["parts"][1]["range_us"] = R(6, 11)
    out = []
    for name, rf, proj_cid, status, reason, why in cases:
        rf = rm if rf is None else rf
        got_status, got_reason, whole = "BBF_OK", None, None
        try:
            bodies = tr.verify(rf, sdict, proj_cid)
            whole = tr.reassemble(rf, bodies)
        except tr.Refused as e:
            got_status, got_reason = e.status, e.reason
        if (got_status, got_reason) != (status, reason):
            raise SystemExit(f"reference model disagrees on {name}: {got_status} {got_reason} != {status} {reason}")
        c = {"name": name, "why": why, "project_content_id": proj_cid or C1, "transcript_ref": rf,
             "expect": {"status": status, "reason": reason}}
        if whole is not None:
            c["expect"]["transcript_sha256"] = tr.sha_jcs(whole)
            c["expect"]["words"] = len(whole["words"])
            c["expect"]["segments"] = len(whole["segments"])
            c["expect"]["range_us"] = whole["source"]["range_us"]
            if name == "ok_three_parts":
                c["expect"]["reassembled"] = whole
        out.append(c)
    return store, out, ok3


def jcs_vectors():
    E = [
        '{"b":1,"a":2}', '{"\\u00e9":1,"e":2,"E":3,"\\ue000":4,"\\ud83d\\ude00":5}', '[1.0, 0.875, 1e-7, 1e21, 0.1, -0, 100]',
        '{"text":"\\u0645\\u06cc\\u200c\\u0632\\u0646\\u06cc\\u0645","dir":"rtl"}', '"\\u0001\\b\\t\\n\\f\\r\\"\\\\/\\u007f\\u2028"',
        '{"confidence":null,"start_us":9007199254740991,"end_us":0}', '{"z":{"b":[],"a":{}},"y":[{},[],null,true,false]}',
    ]
    vec = []
    for i, t in enumerate(E):
        v = json.loads(t)
        c = canonical(v)
        compact = json.dumps(v, ensure_ascii=False, separators=(",", ":"))
        vec.append({"name": f"edge-{i:02d}", "input": t, "jcs": c, "sha256": hashlib.sha256(c.encode()).hexdigest(),
                    "noncanonical_sha256": hashlib.sha256(compact.encode()).hexdigest() if compact != c else None})
    return vec


def projects(ok3, cases):
    comp = json.loads((ROOT / "contracts" / "v1" / "fixtures" / "native" / "op-subtitle-compose-request.json").read_text(encoding="utf-8"))["input"]
    base = {"schema": "blueberry.subtitle_project.v1", "document_id": "ad5e6f70-8192-4d4e-8f50-6b7c8d9e0f01", "content_id": C1,
            "transcript_ref": ok3,
            "edits": [{"word_id": "w000002", "text": "با"}, {"word_id": "w000005", "start_us": 4000000, "end_us": 4800000},
                      {"word_id": "w000016", "deleted": True}],
            "media": comp["media"], "language": "fa", "style_ref": comp["style_ref"], "style": comp["style"], "rules": comp["rules"],
            "semantic": {"provider": "rules", "model_pin": None},
            "overrides": [{"word_id": "w000003", "field": "emphasis", "value": 0.8, "approved": True}]}
    return base


def main():
    store, cases, ok3 = build()
    for r in store:   # what every canonicaliser must recompute (C core bbf_jcs, storage bb_jcs_sha256, Media, Subtitle)
        r["computed"] = {"revision_sha256": tr.sha_jcs(r["data"]), "body_sha256": tr.sha_jcs(r["data"]["body"]),
                         "jcs_bytes": len(canonical(r["data"]).encode("utf-8"))}
    files = {
        "jcs.json": {"_note": "RFC 8785 vectors: input -> jcs (exact UTF-8 text) -> sha256. noncanonical_sha256 is the digest of a compact insertion-order serialisation (cJSON_PrintUnformatted-like) and must never verify.",
                     "vectors": jcs_vectors()},
        "store.json": {"_note": "stored document revisions as a store returns them: sha256 = the stored RevisionRef digest (SHA-256(JCS(data))) except in deliberately tampered rows; computed = what a canonicaliser must produce (revision = SHA-256(JCS(data)), body = SHA-256(JCS(data.body)))",
                       "rows": store},
        "cases.json": {"_note": "transcript_ref verification (TRANSCRIPT_REF.md R1..R12, normative order). expect.status and expect.reason must both match; accepted cases also give the compose transcript_sha256 of the reassembled transcript",
                       "snapshot_max_bytes": 262144, "cases": cases},
    }
    proj = projects(ok3, cases)
    files["projects.json"] = {"_note": "blueberry.subtitle_project.v1 bodies (validate.py checks schema validity; valid ones also verify against store.json)",
                              "projects": [{"name": "valid-long", "valid": True, "body": proj}]}
    files["projects.json"]["projects"] += [
        {"name": "embedded-transcript-invalid", "valid": False, "body": {**proj, "transcript": {"schema": "blueberry.transcript.v1"}}, "why": "the project never embeds a transcript"},
        {"name": "set-sha256-invalid", "valid": False, "body": {**proj, "transcript_ref": {**ok3, "set_sha256": "00" * 32}}, "why": "no producer-private set digest"},
        {"name": "rev2-invalid", "valid": False, "body": {**proj, "transcript_ref": {**ok3, "parts": [{**ok3["parts"][0], "rev": 2}] + ok3["parts"][1:]}}, "why": "immutable transcripts: rev is 1"},
        {"name": "edit-key-invalid", "valid": False, "body": {**proj, "edits": [{"word_id": "s000001", "text": "x"}]}, "why": "edits name a word id"},
        {"name": "empty-edit-invalid", "valid": False, "body": {**proj, "edits": [{"word_id": "w000001"}]}, "why": "an edit changes something"},
        {"name": "no-parts-invalid", "valid": False, "body": {**proj, "transcript_ref": {**ok3, "parts": []}}, "why": "at least one part"},
    ]
    files["projects.json"]["edit_cases"] = []
    whole = next(c for c in cases if c["name"] == "ok_three_parts")["expect"]["reassembled"]
    for name, ed, st, rs in [("edits_ok", proj["edits"], "BBF_OK", None),
                             ("edit_unknown_word", [{"word_id": "w000099", "text": "x"}], "BBF_E_VERIFY", "unknown_word"),
                             ("edit_duplicate_word", [{"word_id": "w000002", "text": "x"}, {"word_id": "w000002", "deleted": True}], "BBF_E_FORMAT", "duplicate_edit"),
                             ("edit_half_timing", [{"word_id": "w000002", "start_us": 1}], "BBF_E_FORMAT", "edit_timing"),
                             ("edit_reversed_timing", [{"word_id": "w000002", "start_us": 9, "end_us": 1}], "BBF_E_FORMAT", "edit_timing")]:
        try:
            tr.check_edits(ed, whole)
            got = ("BBF_OK", None)
        except tr.Refused as e:
            got = (e.status, e.reason)
        if got != (st, rs):
            raise SystemExit(f"reference model disagrees on {name}: {got}")
        files["projects.json"]["edit_cases"].append({"name": name, "edits": ed, "expect": {"status": st, "reason": rs}})
    check = "--check" in sys.argv
    stale = []
    for name, obj in files.items():
        text = json.dumps(obj, ensure_ascii=False, indent=1) + "\n"
        p = OUT / name
        if check:
            if not p.exists() or p.read_text(encoding="utf-8") != text:
                stale.append(name)
        else:
            OUT.mkdir(parents=True, exist_ok=True)
            p.write_text(text, encoding="utf-8")
    if check:
        if stale:
            raise SystemExit(f"transcript fixtures stale: {stale} (run tools/contracts/gen_transcript_conformance.py)")
        print(f"transcript fixtures current ({len(cases)} cases, {len(store)} rows)")
    else:
        print(f"wrote {OUT} ({len(cases)} cases, {len(store)} rows)")


if __name__ == "__main__":
    main()
