#!/usr/bin/env python3
"""PH06-MA-I03 C: cross-check of Media's producer checkpoint with the shared REFERENCE MODEL (tools/contracts/transcript_ref.py,
verbatim from PR #115 ae315eb9). Input: the directory `ma_conformance --dump DIR` writes (the stored rows of the checkpoint
transcript as store.json rows, the transcript_ref, the compose digest Media computed, the engine-shaped input, Media's
reassembled RFC 8785 text). Checks: the reference verify() accepts Media's transcript_ref over Media's stored rows (rules
R0a..R14), reassemble() hashes to Media's transcript_sha256 and equals Media's reassembled text byte for byte under JCS,
the words/segments equal the input's, every stored row digest is SHA-256(JCS(data)), and the ref equals the checked-in
tests/media_workflow/fixtures/producer_checkpoint/transcript_ref.json byte for byte.
Usage: python tests/media_workflow/check_checkpoint.py DUMP_DIR   (needs tools/contracts/requirements.txt)"""
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "contracts"))
import transcript_ref as tr  # noqa: E402
from contractlib import canonical  # noqa: E402


def main(dump):
    d = Path(dump)
    cp = json.loads((d / "checkpoint_store.json").read_text(encoding="utf-8"))
    store = {(r["document_id"], r["rev"]): {"sha256": r["sha256"], "data": r["data"]} for r in cp["rows"]}
    ref = cp["transcript_ref"]
    bad = 0

    def check(ok, what):
        nonlocal bad
        print(("OK   " if ok else "FAIL ") + what)
        bad += not ok

    for r in cp["rows"]:
        check(r["sha256"] == tr.sha_jcs(r["data"]), f"row {r['document_id']}: stored digest == SHA-256(JCS(data))")
    bodies = tr.verify(ref, store, project_content_id=cp["project_content_id"])
    check(True, f"reference verify(): accepted, {len(bodies)} parts")
    whole = tr.reassemble(ref, bodies)
    check(tr.sha_jcs(whole) == cp["transcript_sha256"], f"compose transcript_sha256 {cp['transcript_sha256']} == reference reassembly")
    media_text = (d / "reassembled.jcs.json").read_text(encoding="utf-8")
    check(media_text == canonical(whole), "Media's reassembled text == JCS(reference reassembly), byte for byte")
    inp = json.loads((d / "input.transcript.json").read_text(encoding="utf-8"))
    check(canonical(inp["words"]) == canonical(whole["words"]) and canonical(inp["segments"]) == canonical(whole["segments"]),
          f"words ({len(whole['words'])}) and segments ({len(whole['segments'])}) == the input's under JCS")
    rest = {k: v for k, v in inp.items() if k not in ("words", "segments", "source")}
    check(all(canonical(whole[k]) == canonical(v) for k, v in rest.items()), "header members == the input's")
    check(whole["source"]["range_us"] == {"start_us": ref["parts"][0]["range_us"]["start_us"], "end_us": ref["parts"][-1]["range_us"]["end_us"]},
          "reassembled source.range_us = {parts[0].start_us, parts[last].end_us} (TRANSCRIPT_REF.md 4)")
    pinned = (ROOT / "tests" / "media_workflow" / "fixtures" / "producer_checkpoint" / "transcript_ref.json").read_text(encoding="utf-8")
    check(json.loads(pinned) == ref, "transcript_ref == the checked-in producer checkpoint")
    digests = json.loads((ROOT / "tests" / "media_workflow" / "fixtures" / "producer_checkpoint" / "digests.json").read_text(encoding="utf-8"))
    check(digests["transcript_sha256"] == cp["transcript_sha256"], "compose digest == the checked-in digests.json")
    print(f"checkpoint reference cross-check: {bad} failure(s)")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
