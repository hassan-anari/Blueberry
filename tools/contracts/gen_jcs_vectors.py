#!/usr/bin/env python3
"""RFC 8785 (JCS) digest vectors for the host's private canonicaliser (src/core/bbf_jcs.c), PH03-CR-002 I01.

The host recomputes subtitle@1 compose `transcript_sha256 = SHA-256(JCS(transcript))` before calling an engine
(CONTRACT_DELTA §12.8). Reference model: contractlib.canonical (the same function the contract tools hash with).
Writes tests/interop/jcs_vectors.json: every native fixture document, every transcript inside one, and number/ordering
edge cases, each with its reference SHA-256. tests/interop/test_interop_validate.c must reproduce every digest; CI
regenerates the file and fails on any difference (`--check`).
Usage: python tools/contracts/gen_jcs_vectors.py [--check]"""
import copy, hashlib, json, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from contractlib import canonical  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "tests" / "interop" / "jcs_vectors.json"
FIX = ROOT / "contracts" / "v1" / "fixtures" / "native"
EDGE = [
    "0", "-0", "-0.0", "1.0", "0.1", "1e21", "1e20", "1e-6", "1e-7", "123456789012345678901234567890",
    "9007199254740993", "1.5e300", "5e-324", "-1.7976931348623157e308", "0.000001234", "333333333.33333329",
    "[1, 2.50, -3e2, 4E+1]", '{"b": 1, "a": 2, "\\u00e9": 3, "\\ue000": 4, "\\ud83d\\ude00": 5, "A": 6, "": 7}',
    '"\\u0001\\u001f\\b\\t\\n\\f\\r\\"\\\\/\\u007f\\u2028"', '{"x": {"z": [], "y": {}}, "w": [{}, [], null, true, false]}',
    '"\\u0641\\u0627\\u06cc\\u0644 \\ud83d\\ude00"',
]


def transcripts(v, out, ptr=()):
    """(pointer, value) of every Transcript inside a document; pointers are member names / array indexes"""
    if isinstance(v, dict):
        if v.get("schema") == "blueberry.transcript.v1":
            out.append((list(ptr), v))
        for k, x in v.items():
            transcripts(x, out, ptr + (k,))
    elif isinstance(v, list):
        for i, x in enumerate(v):
            transcripts(x, out, ptr + (i,))


PAIRS = [   # (request fixture, result fixture) whose output echoes request identity (ACCEPTANCE_MATRIX VAL-03)
    ("op-asr-transcribe-request.json", "op-asr-transcribe-result.json"),
    ("op-asr-transcribe-request-pinned.json", "op-asr-transcribe-result.json"),
    ("op-asr-list-models-request.json", "op-asr-list-models-result.json"),
    ("op-subtitle-compose-request.json", "op-subtitle-compose-result.json"),
    ("op-subtitle-render-preview-request.json", "op-subtitle-render-preview-result.json"),
    ("op-subtitle-import-srt-request.json", "op-subtitle-import-srt-result.json"),
    ("op-subtitle-export-srt-request.json", "op-subtitle-export-srt-result.json"),
    ("op-subtitle-export-ass-request.json", "op-subtitle-export-ass-result.json"),
    ("op-subtitle-export-vtt-request.json", "op-subtitle-export-vtt-result.json"),
    ("op-director-validate-scene-request.json", "op-director-validate-scene-result.json"),
    ("op-director-render-preview-request.json", "op-director-render-preview-result.json"),
    ("op-director-export-shot-list-request.json", "op-director-export-shot-list-result.json"),
    ("op-render-export-request.json", "op-render-export-result.json"),
]
OTHER_UUID = "00000000-0000-4000-8000-0000000000ff"
OTHER_SHA = "0" * 64


def sha_jcs(v):
    return hashlib.sha256(canonical(v).encode("utf-8")).hexdigest()


def ref_request(cap, op, inp):
    """Reference rules (CONTRACT_DELTA §12.8): status name the host must return before calling the engine."""
    if (cap, op) == ("subtitle@1", "compose"):
        if inp.get("transcript_sha256") != sha_jcs(inp.get("transcript")):
            return "BBF_E_VERIFY"
    if (cap, op) == ("asr@1", "transcribe"):
        pin = inp.get("model_pin")
        if isinstance(pin, dict) and pin.get("package_id") != inp.get("model_package_id"):
            return "BBF_E_ARG"
    return "BBF_OK"


def ref_echo(cap, op, inp, out):
    """1 when a BBF_OK output echoes the request identity the operation requires."""
    if not isinstance(out, dict):
        return 1
    g = lambda d, k: d.get(k) if isinstance(d, dict) else None
    def same(a, b):
        return a is not None and b is not None and canonical(a) == canonical(b)
    ok = True
    if (cap, op) == ("asr@1", "transcribe"):
        eng, pin = g(out, "engine"), g(inp, "model_pin")
        ok = isinstance(g(out, "transcript_id"), str) and g(out, "transcript_id") == g(inp, "transcript_id") \
            and same(g(out, "content_id"), g(inp, "content_id")) and same(g(out, "source"), g(inp, "source"))
        if ok and isinstance(pin, dict):
            ok = isinstance(g(eng, "package_id"), str) and g(eng, "package_id") == pin.get("package_id") and \
                isinstance(g(eng, "package_version"), str) and g(eng, "package_version") == pin.get("version")
        elif ok:
            ok = isinstance(g(eng, "package_id"), str) and g(eng, "package_id") == g(inp, "model_package_id")
    elif (cap, op) == ("subtitle@1", "compose"):
        t = g(out, "transcript")
        ok = all(isinstance(x, str) for x in (g(out, "document_id"), g(out, "content_id"), g(t, "transcript_id"), g(t, "sha256"))) \
            and g(out, "document_id") == g(inp, "document_id") and g(out, "content_id") == g(inp, "content_id") \
            and g(t, "transcript_id") == g(g(inp, "transcript"), "transcript_id") and g(t, "sha256") == g(inp, "transcript_sha256") \
            and same(g(out, "style_ref"), g(inp, "style_ref"))
    elif (cap, op) == ("director@1", "export_shot_list"):
        sc = g(inp, "scene")
        ok = isinstance(g(out, "scene_id"), str) and g(out, "scene_id") == g(sc, "scene_id") and same(g(out, "revision"), g(sc, "revision"))
    elif (cap, op) == ("render@1", "export"):
        ok = isinstance(g(out, "job_id"), str) and g(out, "job_id") == g(inp, "job_id")
        if ok and isinstance(g(out, "output"), dict):
            ok = isinstance(g(g(out, "output"), "handle"), str) and g(g(out, "output"), "handle") == g(g(inp, "output"), "handle")
    if ok and cap != "render@1" and isinstance(g(inp, "output"), dict) and isinstance(g(out, "output"), dict):
        h = g(g(out, "output"), "handle")
        ok = isinstance(h, str) and h == g(g(inp, "output"), "handle")
    return 1 if ok else 0


def set_path(doc, path, value):
    d = copy.deepcopy(doc)
    cur = d
    for k in path[:-1]:
        cur = cur[k]
    cur[path[-1]] = value
    return d


def echo_cases():
    """Each case: request/result fixture names, an optional mutation (side, pointer, JSON value) the C test splices into
    the fixture text, and the reference verdicts."""
    out = []
    for rq_name, rs_name in PAIRS:
        rq = json.loads((FIX / rq_name).read_text(encoding="utf-8"))
        rs = json.loads((FIX / rs_name).read_text(encoding="utf-8"))
        cap, op, inp, res = rq["capability"], rq["operation"], rq["input"], rs["output"]
        muts = [None]
        for path, val in [(["transcript_id"], OTHER_UUID), (["content_id"], OTHER_UUID), (["source", "asset_id"], OTHER_UUID),
                          (["engine", "package_id"], "bb.other.model"), (["engine", "package_version"], "9.9.9"),
                          (["document_id"], OTHER_UUID), (["transcript", "transcript_id"], OTHER_UUID), (["transcript", "sha256"], OTHER_SHA),
                          (["style_ref", "template_sha256"], OTHER_SHA), (["style_ref", "template_version"], "9.9.9"),
                          (["style_ref", "params"], {"zz": 1}), (["scene_id"], OTHER_UUID), (["revision"], 987654),
                          (["job_id"], OTHER_UUID), (["output", "handle"], OTHER_UUID)]:
            if exists(res, path):   # only replacements of existing members (a splice needs a span to replace)
                muts.append(("result", path, val))
        if (cap, op) == ("subtitle@1", "compose"):
            muts += [("request", ["transcript_sha256"], OTHER_SHA), ("request", ["transcript", "language"], "en"),
                     ("request", ["transcript", "words", 0, "text"], "x")]
        if (cap, op) == ("asr@1", "transcribe") and "model_pin" in inp:
            muts += [("request", ["model_pin", "package_id"], "bb.other.model"), ("request", ["model_pin", "version"], "2.0.0")]
        for m in muts:
            i, o = inp, res
            entry = {"request": rq_name, "result": rs_name}
            if m:
                side, path, val = m
                if side == "result":
                    o = set_path(res, path, val)
                else:
                    i = set_path(inp, path, val)
                entry.update({"side": side, "ptr": path, "value": val})
            entry.update({"want_request": ref_request(cap, op, i), "want_echo": ref_echo(cap, op, i, o)})
            out.append(entry)
    return out


def exists(doc, path):
    cur = doc
    for k in path:
        if isinstance(k, int):
            if not isinstance(cur, list) or k >= len(cur):
                return False
        elif not isinstance(cur, dict) or k not in cur:
            return False
        cur = cur[k]
    return True


def build():
    """Fixture documents are referenced by file name and JSON pointer (the C test reads them from contracts/v1), so
    the vector file stays small; edge cases are inline."""
    cases = []
    def add(entry, doc):
        entry["sha256"] = hashlib.sha256(canonical(doc).encode("utf-8")).hexdigest()
        cases.append(entry)
    for p in sorted(FIX.glob("*.json")):
        doc = json.loads(p.read_text(encoding="utf-8"))
        add({"file": p.name, "ptr": []}, doc)
        found = []
        transcripts(doc, found)
        for ptr, t in found:
            add({"file": p.name, "ptr": ptr}, t)
    for i, e in enumerate(EDGE):
        add({"name": "edge%02d" % i, "doc": json.loads(e)}, json.loads(e))
    return {"_note": "GENERATED by tools/contracts/gen_jcs_vectors.py (reference: contractlib.canonical); do not edit",
            "cases": cases, "echo": echo_cases()}


def main():
    text = json.dumps(build(), ensure_ascii=False, separators=(",", ":")).replace('},{', '},\n{') + "\n"
    if "--check" in sys.argv:
        cur = OUT.read_text(encoding="utf-8") if OUT.exists() else ""
        if cur != text:
            print("jcs_vectors.json is stale: run tools/contracts/gen_jcs_vectors.py", file=sys.stderr)
            return 1
        print("jcs vectors up to date (%d cases, %d echo cases)" % (len(json.loads(text)["cases"]), len(json.loads(text)["echo"])))
        return 0
    OUT.write_text(text, encoding="utf-8")
    print("wrote %s (%d cases)" % (OUT, len(json.loads(text)["cases"])))
    return 0


if __name__ == "__main__":
    sys.exit(main())
