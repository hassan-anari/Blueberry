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
T_SUB = "8b3c4d5e-6f70-4b2c-8d3e-4f5a6b7c8d04"     # a requested-range transcript (30..42 s)
T_NT = "8b3c4d5e-6f70-4b2c-8d3e-4f5a6b7c8d05"      # no word timing, unknown confidence
ASHA = "3f" * 32
CREATED = "2026-12-11T00:00:00Z"
WORDS_FA = ["سلام", "به", "بلوبری", "خوش", "آمدید", "امروز", "درباره", "زیرنویس", "حرف", "می‌زنیم", "و", "پایان"]


def did(n):
    return f"9c4d5e6f-7081-4c3d-9e4f-5a6b7c8d9e{n:02x}"


CONF = [0.5, 0.875, None, 0.1]   # Media P1: None = the engine gave no confidence (unknown), never synthesised


def body(tid, cid, rng, seg_from, nseg, word_from, words_per_seg=3, t0=None, conf=None, seg_text=None):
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
                          "confidence": (CONF[wn % 4] if conf is None else conf(wn)), "segment_id": sid})
            texts.append(text)
            t += SEC
            wn += 1
        segs.append({"id": sid, "start_us": st, "end_us": t - 100_000, "text": seg_text or " ".join(texts), "confidence": None})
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


def com(scope, extent, count):
    return {"scope": scope, "extent_us": extent, "part_count": count}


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
    dupseg = row(did(11), data(C1, body(T_LONG, C1, R(6, 12), 1, 2, 7)))           # reuses s000001/s000002 of part 1
    sub = row(did(12), data(C1, {"schema": "blueberry.subtitle.v1"}, kind="subtitle_doc", schema="blueberry.subtitle.v1"))
    # tampered row: data changed after the stored digest was written (storage-level tamper / corruption)
    t_rev = copy.deepcopy(p2); t_rev["document_id"] = did(13)
    t_rev["sha256"] = tr.sha_jcs(p2["data"]); t_rev["data"]["body"]["words"][0]["text"] = "دستکاری"
    # mutated transcript: a rev 2 exists (a writer violated immutability)
    p2r2_d = copy.deepcopy(p2["data"]); p2r2_d["body"]["words"][0]["text"] = "ویرایش"
    p2r2 = row(did(2), p2r2_d, rev=2)
    # R10: a part whose canonical data exceeds entity.snapshot_max_bytes (a foreign/corrupt store; a producer never writes it)
    big = row(did(14), data(C1, body(T_LONG, C1, R(18, 66), 7, 16, 19, seg_text="بلوبری " * 1400)))
    # R12c: words out of time order inside a part; a word id repeated across parts
    wo_b = body(T_LONG, C1, R(6, 12), 3, 2, 7); wo_b["words"][0], wo_b["words"][1] = wo_b["words"][1], wo_b["words"][0]
    worder = row(did(15), data(C1, wo_b))
    wdup = row(did(16), data(C1, body(T_LONG, C1, R(6, 12), 3, 2, 6)))            # w000006 is part 1's last word
    # R12d: a word of part 2 names a segment of part 1 (cross-part segment reference)
    xs_b = body(T_LONG, C1, R(6, 12), 3, 2, 7); xs_b["words"][0]["segment_id"] = "s000002"
    xseg = row(did(17), data(C1, xs_b))
    gs_b = body(T_LONG, C1, R(13, 19), 5, 2, 13, t0=13 * SEC); gs_b["segments"][1]["end_us"] = 20 * SEC
    gapsplit = row(did(18), data(C1, gs_b))                                          # gap AND split
    sl_b = body(T_LONG, C1, R(12, 18), 5, 2, 13); sl_b["segments"][1]["end_us"] = 19 * SEC
    split_last = row(did(19), data(C1, sl_b))
    dw_b = body(T_LONG, C1, R(6, 12), 1, 2, 7); dw_b["words"][0]["id"] = "w000001"
    dupseg_word = row(did(20), data(C1, dw_b))                                       # duplicate segment AND word ids
    copy_p2 = row(did(21), copy.deepcopy(p2["data"]))                                # a second stored copy (IB-1 pattern)
    tn_b = body(T_LONG, C1, R(6, 12), 3, 2, 7); tn_b["engine"]["word_timing"] = "none"
    timing_none = row(did(22), data(C1, tn_b))                                       # P2: provenance differs in one part
    pd_b = body(T_LONG, C1, R(6, 12), 3, 2, 7); pd_b["engine"]["package_version"] = "0.3.1"
    pin_diff = row(did(23), data(C1, pd_b))                                          # P3: engine pin differs in one part
    sub1 = row(did(24), data(C1, body(T_SUB, C1, R(30, 36), 1, 2, 1)))              # requested range 30..42 s, 2 parts
    sub2 = row(did(25), data(C1, body(T_SUB, C1, R(36, 42), 3, 2, 7)))
    nt_b = body(T_NT, C1, None, 1, 2, 1, t0=0, conf=lambda wn: None); nt_b["engine"]["word_timing"] = "none"
    no_timing = row(did(26), data(C1, nt_b))                                         # P1/P2: unknown confidence, no word timing
    wb_b = body(T_LONG, C1, R(6, 12), 3, 2, 6); wb_b["words"][0]["segment_id"] = "s000002"
    word_both = row(did(27), data(C1, wb_b))                                         # one word: repeated id AND foreign segment
    sb_b = body(T_LONG, C1, R(6, 12), 1, 2, 7); sb_b["segments"][0]["start_us"] = 5 * SEC
    seg_both = row(did(28), data(C1, sb_b))                                          # one segment: outside its part AND repeated id
    store = [p1, p2, p3, short, cross_c, cross_t, hdr_diff, overlap, gap, split, dupseg, sub, t_rev, p2r2, big, worder,
             wdup, xseg, gapsplit, split_last, dupseg_word, copy_p2, timing_none, pin_diff, sub1, sub2, no_timing, word_both, seg_both]
    by_key = {(r["document_id"], r["rev"]): r for r in store}
    tampered = {(t_rev["document_id"], 1)}
    for r in store:
        r["tampered"] = (r["document_id"], r["rev"]) in tampered
    # the part sets the producer stored (atomically) and the commitment it wrote for each
    real = {T_LONG: [p1, p2, p3], T_SHORT: [short], T_SUB: [sub1, sub2], T_NT: [no_timing]}
    commit = {T_LONG: com("whole_source", R(0, 18), 3), T_SHORT: com("whole_source", None, 1),
              T_SUB: com("requested_range", R(30, 42), 2), T_NT: com("whole_source", None, 1)}

    def ref(*parts, tid=T_LONG, cid=C1, basis=tr.BASIS, commitment=None):
        return {"transcript_id": tid, "content_id": cid, "digest_basis": basis,
                "commitment": copy.deepcopy(commitment or commit[tid]),
                "parts": [pref(x) if "data" in x else x for x in parts]}

    ok3 = ref(p1, p2, p3)

    def mod(r, f):
        r = copy.deepcopy(r); f(r); return r

    body_tamper = mod(ok3, lambda r: r["parts"][1].__setitem__("body_sha256", tr.sha_jcs(p3["data"]["body"])))

    def swap(r):
        q = r["parts"][1]; q["revision_sha256"], q["body_sha256"] = q["body_sha256"], q["revision_sha256"]
    swapped = mod(ok3, swap)
    stale = mod(ok3, lambda r: r["parts"][1].__setitem__("revision_sha256", tr.sha_jcs(p2r2["data"])))
    missing_doc = mod(ok3, lambda r: r["parts"][2].__setitem__("document_id", did(99)))
    noncanon = mod(ok3, lambda r: r["parts"][0].__setitem__("body_sha256", hashlib.sha256(json.dumps(
        p1["data"]["body"], ensure_ascii=False, separators=(",", ":")).encode()).hexdigest()))
    rev2 = mod(ok3, lambda r: r["parts"].__setitem__(1, pref(p2r2)))
    t_ref = pref(p2); t_ref["document_id"] = did(13)
    rm = mod(ok3, lambda r: r["parts"][1].__setitem__("range_us", R(6, 11)))
    no_com = mod(ok3, lambda r: r.pop("commitment"))
    big_end = big["data"]["body"]["source"]["range_us"]["end_us"] // SEC
    # (name, ref, project content id, extra store rows, status, reason, rule, why)
    X = []
    a = X.append
    a(("ok_three_parts", ok3, None, [], "BBF_OK", None, None, "three contiguous immutable parts, exact references, complete committed set"))
    a(("ok_single_part_whole", ref(short, tid=T_SHORT), None, [], "BBF_OK", None, None, "short transcript: one part, range_us null, extent null"))
    a(("ok_requested_subrange", ref(sub1, sub2, tid=T_SUB), None, [], "BBF_OK", None, None,
       "a legitimate requested subrange: the producer transcribed 30..42 s as asked (scope requested_range) and committed exactly that extent"))
    a(("ok_no_word_timing_unknown_confidence", ref(no_timing, tid=T_NT), None, [], "BBF_OK", None, None,
       "word_timing none and every confidence null are carried truthfully (P1/P2): unknown is not low"))
    a(("missing_document", missing_doc, None, [], "BBF_E_NOT_FOUND", "missing_part", "R3", "a referenced document does not exist"))
    a(("missing_part_in_ref", ref(p1, p3), None, [], "BBF_E_VERIFY", "range_gap", "R11b", "the ref omits the middle part"))
    a(("missing_final_part", ref(p1, p2), None, [], "BBF_E_VERIFY", "incomplete_set", "R13a",
       "a contiguous prefix: the commitment names 3 parts over 0..18 s, the ref holds 2 (replaces missing_last_part_is_undetectable_without_end)"))
    a(("missing_final_two_parts", ref(p1), None, [], "BBF_E_VERIFY", "incomplete_set", "R13a", "only the first of 3 committed parts is referenced"))
    a(("missing_first_part", ref(p2, p3, commitment=com("whole_source", R(0, 18), 2)), None, [], "BBF_E_VERIFY", "incomplete_set", "R13c",
       "count edited to 2, but the parts start after the committed extent"))
    a(("prefix_count_rewritten", ref(p1, p2, commitment=com("whole_source", R(0, 18), 2)), None, [], "BBF_E_VERIFY", "incomplete_set", "R13d",
       "a valid-looking prefix whose part_count was edited: the parts end before the committed extent"))
    a(("prefix_recommitted_whole_source", ref(p1, p2, commitment=com("whole_source", R(0, 12), 2)), None, [], "BBF_E_VERIFY", "unreferenced_part", "R14",
       "a valid-looking prefix with a self-consistent rewritten commitment: the stored set of this transcript still holds the third part"))
    a(("prefix_recommitted_as_requested_range", ref(p1, p2, commitment=com("requested_range", R(0, 12), 2)), None, [], "BBF_E_VERIFY", "unreferenced_part", "R14",
       "a truncated reference presented as a requested subrange: a real subrange is a separate producer transcript (own transcript_id), never a prefix of another"))
    a(("stored_copy_of_part", ok3, None, [copy_p2], "BBF_E_VERIFY", "unreferenced_part", "R14",
       "a second stored transcript document of the same (content_id, transcript_id) that the ref does not name (one document set per transcript)"))
    a(("extent_exceeded", ref(p1, p2, p3, commitment=com("whole_source", R(0, 12), 3)), None, [], "BBF_E_VERIFY", "extent_mismatch", "R13d",
       "the parts run past the committed extent"))
    a(("part_count_below_parts", ref(p1, p2, p3, commitment=com("whole_source", R(0, 18), 2)), None, [], "BBF_E_VERIFY", "extent_mismatch", "R13a",
       "more parts than committed"))
    a(("null_extent_multipart", ref(p1, p2, p3, commitment=com("whole_source", None, 3)), None, [], "BBF_E_VERIFY", "extent_mismatch", "R13b",
       "a null extent only for one whole-source part with a null range"))
    a(("requested_range_null_extent", ref(short, tid=T_SHORT, commitment=com("requested_range", None, 1)), None, [], "BBF_E_VERIFY", "extent_mismatch", "R13b",
       "a requested range always commits its range"))
    a(("commitment_missing", no_com, None, [], "BBF_E_FORMAT", "commitment", "R0c", "every ref carries the producer's completeness commitment"))
    a(("commitment_whole_source_offset", ref(p2, p3, commitment=com("whole_source", R(6, 18), 2)), None, [], "BBF_E_FORMAT", "commitment", "R0c",
       "a whole-source extent starts at 0"))
    a(("reordered", ref(p2, p1, p3), None, [], "BBF_E_VERIFY", "part_order", "R11a", "parts out of time order"))
    a(("duplicated", ref(p1, p2, p2, p3), None, [], "BBF_E_VERIFY", "duplicate_part", "R1", "one document referenced twice"))
    a(("duplicate_segment_ids", ref(p1, dupseg, p3), None, [], "BBF_E_VERIFY", "segment_order", "R12b", "segment ids repeat across parts"))
    a(("word_order_within_part", ref(p1, worder, p3), None, [], "BBF_E_VERIFY", "word_order", "R12c", "two words of one part out of time order"))
    a(("word_id_repeated_across_parts", ref(p1, wdup, p3), None, [], "BBF_E_VERIFY", "word_order", "R12c", "a word id of part 1 reappears in part 2"))
    a(("cross_part_segment_reference", ref(p1, xseg, p3), None, [], "BBF_E_VERIFY", "word_segment", "R12d",
       "a word of part 2 names a segment that exists only in part 1: every word belongs to a segment of its own part"))
    a(("part_size", ref(p1, p2, p3, big, commitment=com("whole_source", R(0, big_end), 4)), None, [], "BBF_E_ARG", "part_size", "R10",
       "part 4's canonical data exceeds entity.snapshot_max_bytes (262144, unchanged)"))
    a(("body_tampered_digest", body_tamper, None, [], "BBF_E_VERIFY", "body_digest", "R6", "body_sha256 does not match the stored body"))
    a(("revision_tampered_row", ref(p1, t_ref, p3), None, [], "BBF_E_VERIFY", "revision_tampered", "R4", "stored row data changed after its digest was written"))
    a(("stale_revision_digest", stale, None, [], "BBF_E_VERIFY", "revision_digest", "R4", "ref names a revision digest the stored revision does not have"))
    a(("digests_swapped", swapped, None, [], "BBF_E_VERIFY", "revision_digest", "R4", "body and revision digests are not interchangeable"))
    a(("non_canonical_body_digest", noncanon, None, [], "BBF_E_VERIFY", "body_digest", "R6", "a compact non-JCS serialisation digest is refused"))
    a(("cross_content_part", ref(p1, cross_c, p3), None, [], "BBF_E_VERIFY", "cross_content", "R7", "a part belongs to another content item"))
    a(("cross_content_project", ok3, C2, [], "BBF_E_VERIFY", "cross_content", "R0d", "project content_id differs from the transcript_ref content_id"))
    a(("cross_transcript_part", ref(p1, cross_t, p3), None, [], "BBF_E_VERIFY", "cross_transcript", "R8", "a part of another transcript"))
    a(("header_differs", ref(p1, hdr_diff, p3), None, [], "BBF_E_VERIFY", "cross_transcript", "R8", "same transcript_id, different language"))
    a(("timing_provenance_differs", ref(p1, timing_none, p3), None, [], "BBF_E_VERIFY", "cross_transcript", "R8",
       "one part claims word_timing none: a set never mixes timing provenance (P2)"))
    a(("engine_pin_differs", ref(p1, pin_diff, p3), None, [], "BBF_E_VERIFY", "cross_transcript", "R8",
       "one part was produced by another engine package version: provenance is set-wide (P3)"))
    a(("range_overlap", ref(p1, overlap), None, [], "BBF_E_VERIFY", "range_overlap", "R11c", "ranges overlap"))
    a(("range_gap", ref(p1, gap), None, [], "BBF_E_VERIFY", "range_gap", "R11b", "ranges leave a gap"))
    a(("segment_crosses_part_end", ref(p1, split, p3), None, [], "BBF_E_VERIFY", "segment_split", "R12a", "a segment is not whole inside its part"))
    a(("not_a_transcript", ref(p1, sub), None, [], "BBF_E_VERIFY", "not_a_transcript", "R5", "a subtitle_doc referenced as a part"))
    a(("transcript_mutated_rev2", rev2, None, [], "BBF_E_VERIFY", "transcript_mutated", "R2", "transcripts are immutable: rev 2 is refused"))
    a(("wrong_basis", ref(p1, p2, p3, basis="sha256-cjson-unformatted"), None, [], "BBF_E_FORMAT", "digest_basis", "R0a", "only SHA-256(JCS) is admitted"))
    a(("too_many_parts", {**ok3, "parts": [pref(p1)] * 65}, None, [], "BBF_E_FORMAT", "part_count", "R0b", "more than 64 parts"))
    a(("ref_range_mismatch", rm, None, [], "BBF_E_VERIFY", "range_mismatch", "R9", "ref range differs from the body range"))
    # mixed failures: two or more rules fail; the precedence decides (TRANSCRIPT_REF.md section 3)
    a(("mixed_basis_before_count", {**ref(p1, p2, p3, basis="x"), "parts": [pref(p1)] * 65}, None, [], "BBF_E_FORMAT", "digest_basis", "R0a", "R0a before R0b"))
    a(("mixed_count_before_commitment", {**no_com, "parts": []}, None, [], "BBF_E_FORMAT", "part_count", "R0b", "R0b before R0c"))
    a(("mixed_commitment_before_project", no_com, C2, [], "BBF_E_FORMAT", "commitment", "R0c", "R0c before R0d"))
    a(("mixed_project_before_duplicate", ref(p1, p2, p2, p3), C2, [], "BBF_E_VERIFY", "cross_content", "R0d", "R0d before R1"))
    a(("mixed_duplicate_before_mutated", ref(p1, p2, p2r2, p3), None, [], "BBF_E_VERIFY", "duplicate_part", "R1", "R1 (whole ref) before R2 of any part"))
    a(("mixed_part_major_digest_before_missing", mod(body_tamper, lambda r: r["parts"][2].__setitem__("document_id", did(99))), None, [],
       "BBF_E_VERIFY", "body_digest", "R6", "part 1's R6 before part 2's R3: R2..R10 run part-major"))
    a(("mixed_part_major_missing_before_digest", mod(ok3, lambda r: (r["parts"][1].__setitem__("document_id", did(99)),
       r["parts"][2].__setitem__("body_sha256", "00" * 32))), None, [], "BBF_E_NOT_FOUND", "missing_part", "R3", "part 1's R3 before part 2's R6"))
    a(("mixed_header_before_range", mod(ref(p1, timing_none, p3), lambda r: r["parts"][1].__setitem__("range_us", R(6, 11))), None, [],
       "BBF_E_VERIFY", "cross_transcript", "R8", "R8 before R9 within a part"))
    a(("mixed_size_before_order", ref(big, p1, commitment=com("whole_source", R(0, big_end), 2)), None, [], "BBF_E_ARG", "part_size", "R10",
       "R10 (all parts) before R11"))
    a(("mixed_overlap_before_gap", ref(p1, overlap, p3), None, [], "BBF_E_VERIFY", "range_overlap", "R11c",
       "pair (0,1) overlaps, pair (1,2) leaves a gap: R11 runs pair by pair"))
    a(("mixed_gap_before_split", ref(p1, p2, gapsplit, commitment=com("whole_source", R(0, 19), 3)), None, [], "BBF_E_VERIFY", "range_gap", "R11b",
       "R11 before R12"))
    a(("mixed_segment_before_word", ref(p1, dupseg_word, p3), None, [], "BBF_E_VERIFY", "segment_order", "R12b",
       "a part's segments (R12a/b) before its words (R12c/d)"))
    a(("mixed_segment_split_before_order", ref(p1, seg_both, p3), None, [], "BBF_E_VERIFY", "segment_split", "R12a",
       "one segment fails R12a and R12b: R12a decides"))
    a(("mixed_word_order_before_word_segment", ref(p1, word_both, p3), None, [], "BBF_E_VERIFY", "word_order", "R12c",
       "one word fails R12c (repeated id) and R12d (segment of part 1): R12c decides"))
    a(("mixed_word_before_later_split", ref(p1, worder, split_last, commitment=com("whole_source", R(0, 18), 3)), None, [],
       "BBF_E_VERIFY", "word_order", "R12c", "R12 is part-major: part 1's word before part 2's segment"))
    a(("mixed_word_segment_before_incomplete", ref(p1, xseg), None, [], "BBF_E_VERIFY", "word_segment", "R12d", "R12 before R13"))
    a(("mixed_incomplete_before_unreferenced", ref(p1, p2), None, [copy_p2], "BBF_E_VERIFY", "incomplete_set", "R13a", "R13 before R14"))
    a(("mixed_count_before_extent", ref(p1, p2, commitment=com("whole_source", R(0, 6), 4)), None, [], "BBF_E_VERIFY", "incomplete_set", "R13a",
       "R13a (count) before R13d (extent)"))
    out = []
    for name, rf, proj_cid, extra, status, reason, rule, why in X:
        view = {}
        for p in rf.get("parts") or []:
            k = (p.get("document_id"), p.get("rev"))
            if k in by_key:
                view[k] = by_key[k]
        for r in real.get(rf.get("transcript_id"), []) + extra:
            view[(r["document_id"], r["rev"])] = r
        got_status, got_reason, got_rule, whole = "BBF_OK", None, None, None
        try:
            bodies = tr.verify(rf, view, proj_cid)
            whole = tr.reassemble(rf, bodies)
        except tr.Refused as e:
            got_status, got_reason, got_rule = e.status, e.reason, e.rule
        if (got_status, got_reason, got_rule) != (status, reason, rule):
            raise SystemExit(f"reference model disagrees on {name}: {got_status} {got_reason} {got_rule} != {status} {reason} {rule}")
        c = {"name": name, "why": why, "project_content_id": proj_cid or C1,
             "store_view": [[d, r] for (d, r) in sorted(view)], "transcript_ref": rf,
             "expect": {"status": status, "reason": reason, "rule": rule}}
        if whole is not None:
            c["expect"]["transcript_sha256"] = tr.sha_jcs(whole)
            c["expect"]["words"] = len(whole["words"])
            c["expect"]["segments"] = len(whole["segments"])
            c["expect"]["range_us"] = whole["source"]["range_us"]
            c["expect"].update(tr.summary(rf, whole))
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
        "store.json": {"_note": "stored document revisions as a store returns them: sha256 = the stored RevisionRef digest (SHA-256(JCS(data))) except in the rows marked tampered, where it differs from the recomputed digest; computed = what a canonicaliser must produce (revision = SHA-256(JCS(data)), body = SHA-256(JCS(data.body))). Cases select their rows with store_view",
                       "rows": store},
        "cases.json": {"_note": "transcript_ref verification (TRANSCRIPT_REF.md section 3, R0a..R14, normative precedence). Build the store a reader sees from store.json rows restricted to store_view [document_id, rev]; verify transcript_ref against it with project_content_id. expect.status and expect.reason must both match (expect.rule names the deciding check). Accepted cases also give the compose transcript_sha256 of the reassembled transcript, its counts and range, confidence (null = unknown, never low) and the complete-set provenance",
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
        {"name": "commitment-missing-invalid", "valid": False,
         "body": {**proj, "transcript_ref": {k: v for k, v in ok3.items() if k != "commitment"}}, "why": "the completeness commitment is required"},
        {"name": "commitment-scope-invalid", "valid": False,
         "body": {**proj, "transcript_ref": {**ok3, "commitment": {**ok3["commitment"], "scope": "prefix"}}}, "why": "scope is whole_source or requested_range"},
        {"name": "commitment-count-invalid", "valid": False,
         "body": {**proj, "transcript_ref": {**ok3, "commitment": {**ok3["commitment"], "part_count": 0}}}, "why": "part_count 1..64"},
        {"name": "commitment-extra-member-invalid", "valid": False,
         "body": {**proj, "transcript_ref": {**ok3, "commitment": {**ok3["commitment"], "set_sha256": "00" * 32}}}, "why": "no producer-private set digest in the commitment"},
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
