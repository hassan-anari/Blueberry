"""Precedence mutants (BB-PRODUCT-ADMISSION03): each mutant reorders or drops one check of the independent model
(tools/contracts/transcript_ref_independent.py); the fixture set must refute every non-equivalent mutant.
Usage (repository root): python docs/development/phase03/contracts/transcript-1.0/admission03/precedence_mutants.py"""
import subprocess, sys, pathlib, tempfile
ROOT = pathlib.Path(__file__).resolve().parents[6]
src = (ROOT / 'tools/contracts/transcript_ref_independent.py').read_text()
M = {}
# 1 R11: overlap before gap
a = '''            if cur["start_us"] > prev["end_us"]:
                fail("BBF_E_VERIFY", "range_gap", "R11b")
            if cur["start_us"] < prev["end_us"]:
                fail("BBF_E_VERIFY", "range_overlap", "R11c")'''
b = '''            if cur["start_us"] < prev["end_us"]:
                fail("BBF_E_VERIFY", "range_overlap", "R11c")
            if cur["start_us"] > prev["end_us"]:
                fail("BBF_E_VERIFY", "range_gap", "R11b")'''
M["R11 overlap-before-gap"] = (a, b)
# 2 R12d before R12c
a = '''                if w["id"] in words_seen or w["start_us"] < word_t:
                    fail("BBF_E_VERIFY", "word_order", "R12c")
                if w["segment_id"] not in mine:
                    fail("BBF_E_VERIFY", "word_segment", "R12d")'''
b = '''                if w["segment_id"] not in mine:
                    fail("BBF_E_VERIFY", "word_segment", "R12d")
                if w["id"] in words_seen or w["start_us"] < word_t:
                    fail("BBF_E_VERIFY", "word_order", "R12c")'''
M["R12 word_segment-before-word_order"] = (a, b)
# 3 word membership set-wide instead of own part
M["R12a after R12b"] = ('''                if rng is not None and (s["start_us"] < rng["start_us"] or s["end_us"] > rng["end_us"]):
                    fail("BBF_E_VERIFY", "segment_split", "R12a")
                if s["id"] in segs_seen or s["start_us"] < seg_t:
                    fail("BBF_E_VERIFY", "segment_order", "R12b")''', '''                if s["id"] in segs_seen or s["start_us"] < seg_t:
                    fail("BBF_E_VERIFY", "segment_order", "R12b")
                if rng is not None and (s["start_us"] < rng["start_us"] or s["end_us"] > rng["end_us"]):
                    fail("BBF_E_VERIFY", "segment_split", "R12a")''')
M["R12d set-wide membership"] = ('if w["segment_id"] not in mine:', 'if w["segment_id"] not in segs_seen:')
# 4 R12 words before segments: move segment loop after words by renaming order
a_seg = src[src.index('            for s in b["segments"]:'):src.index('            for w in b["words"]:')]
a_w = src[src.index('            for w in b["words"]:'):src.index('        n, e = len(parts), c["extent_us"]')]
M["R12 words-before-segments"] = (a_seg + a_w, a_w.replace('not in mine', 'not in {s["id"] for s in b["segments"]}') + a_seg)
# 5 R10 after R11 (check sizes after ordering)
M["R10 after R11"] = ('            if len(jcs(d).encode("utf-8")) > limit:\n                fail("BBF_E_ARG", "part_size", "R10")\n', '')
# 6 drop R13
M["no R13"] = ('        if c["part_count"] != n:', '        if False:')
# 7 drop R14
M["no R14"] = ('doc not in docs:', 'doc not in docs and False:')
# 8 R13a count reason flipped
M["R13a reasons swapped"] = ('"incomplete_set" if c["part_count"] > n else "extent_mismatch"', '"extent_mismatch" if c["part_count"] > n else "incomplete_set"')
# 9 R0c no whole_source start rule
M["R0c no whole-source start"] = ('(c["scope"] == "requested_range" or e["start_us"] == 0)', 'True')
# 10 R2..R10 rule-major for R3 vs R6 : check all docs exist first
M["R3 hoisted (rule-major)"] = ('        bodies = []\n', '        bodies = []\n        for p in parts:\n            if view.get((p["document_id"], 1)) is None and p.get("rev") == 1:\n                fail("BBF_E_NOT_FOUND", "missing_part", "R3")\n')
a = '''            if cur["start_us"] < prev["start_us"]:
                fail("BBF_E_VERIFY", "part_order", "R11a")
'''
M["R11a after R11c"] = (a, "")
# 11 R12 not part-major: segments of all parts first
M["R12 segments of all parts first"] = None
res = []
for name, ab in M.items():
    if ab is None:
        continue
    a, b = ab
    assert a in src, name
    t = src.replace(a, b, 1)
    if name == "R11a after R11c":
        t = t.replace('''                fail("BBF_E_VERIFY", "range_overlap", "R11c")''', '''                fail("BBF_E_VERIFY", "range_overlap", "R11c")
            if cur["start_us"] < prev["start_us"]:
                fail("BBF_E_VERIFY", "part_order", "R11a")''', 1)
    if name == "R10 after R11":
        t = t.replace('        segs_seen, words_seen = set(), set()', '        for d0 in [view[(p["document_id"], 1)]["data"] for p in parts]:\n            if len(jcs(d0).encode("utf-8")) > limit:\n                fail("BBF_E_ARG", "part_size", "R10")\n        segs_seen, words_seen = set(), set()', 1)
    with tempfile.NamedTemporaryFile('w', suffix='.py', delete=False) as f:
        f.write(t.replace('Path(__file__).resolve().parents[2]', 'Path(%r)' % str(ROOT)))
    out = subprocess.run([sys.executable, f.name], capture_output=True, text=True).stdout.splitlines()
    killed = [l.strip().split(':')[0] for l in out[1:]]
    res.append((name, out[0].split('disagreements ')[1], killed[:4]))
EQUIVALENT = {"R11 overlap-before-gap"}   # R11b and R11c exclude each other for one pair: no input can tell them apart
survivors = []
for r in res:
    print(f"{r[0]:40s} disagreements={r[1]:3s} e.g. {r[2]}")
    if r[1] == "0" and r[0] not in EQUIVALENT:
        survivors.append(r[0])
print(f"mutants {len(res)}, refuted {sum(1 for r in res if r[1] != '0')}, equivalent {len(EQUIVALENT)}, surviving {survivors}")
sys.exit(1 if survivors else 0)
