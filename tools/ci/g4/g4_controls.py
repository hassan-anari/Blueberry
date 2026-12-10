#!/usr/bin/env python3
"""PH03-CR002-QA02 independent G-4 classifier controls (QA-owned).

Runs the implementer's classifier (tools/ci/dll13_classify.py of the reviewed candidate, unmodified) against
controls derived from the REAL sanitizer CTest log of run 48520501096 (job 149061847817, evidence/ctest.log) and the
REAL strict linux-native log of the same run. Each control mutates the real log minimally; the expected outcome is fixed
here before execution. A classification of anything except the unmodified real DLL-13 shape is a classifier defect.

usage: g4_controls.py <classifier.py> <asan ctest.log> <native ctest.log>"""
import os
import re
import subprocess
import sys
import tempfile

CLS, ASAN, NATIVE = sys.argv[1], sys.argv[2], sys.argv[3]
real = open(ASAN, encoding="utf-8", errors="replace").read()
native = open(NATIVE, encoding="utf-8", errors="replace").read()

RET = re.compile(r"retention: threads (\d+)->(\d+) handles (\d+)->(\d+) modules (\d+)->(\d+) private (\d+)->(\d+)")


def sub_ret(text, **kw):
    def f(m):
        v = dict(zip(["t0", "t1", "h0", "h1", "m0", "m1", "p0", "p1"], m.groups()))
        v.update({k: str(x) for k, x in kw.items()})
        return "retention: threads %(t0)s->%(t1)s handles %(h0)s->%(h1)s modules %(m0)s->%(m1)s private %(p0)s->%(p1)s" % v
    return RET.sub(f, text)


p0 = int(RET.search(real).group(7))
DLL13 = "[FAIL] dll/DLL-13"
# insert text right after the first DLL-13 FAIL line (inside qa_dll's own output)
def after13(text, ins):
    i = text.index(DLL13)
    j = text.index("\n", i) + 1
    return text[:j] + ins + text[j:]
# another test of the same run marked failed / crashed / timed out (its CTest status line rewritten)
m_other = re.search(r"^(\s*\d+/\d+ Test +#\d+: )(test_pkg_cr002_mech)( \.*)\s+Passed\s+([\d.]+ sec)", real, re.M)
def other(status):
    return real[:m_other.start()] + m_other.group(1) + m_other.group(2) + m_other.group(3) + status + "  " + m_other.group(4) + real[m_other.end():]

CONTROLS = [
    # (name, text, expected classification token)
    ("P1 real ASan log unmodified (DLL-13 only, flat, +4.69 MB)", real, "SANITIZER-DIAGNOSTIC"),
    ("P2 real strict linux-native log (all pass)", native, "none"),
    ("N1 AddressSanitizer report inside qa_dll", after13(real, "==4242==ERROR: AddressSanitizer: heap-use-after-free on address 0x1\n"), "REFUSED"),
    ("N2 LeakSanitizer report", after13(real, "==4242==ERROR: LeakSanitizer: detected memory leaks\n"), "REFUSED"),
    ("N3 UBSan runtime error", after13(real, "src/core/x.c:10:5: runtime error: load of misaligned address\n"), "REFUSED"),
    ("N4 unrelated test failed", other("***Failed"), "REFUSED"),
    ("N5 unrelated test crashed", other("***Exception: SegFault"), "REFUSED"),
    ("N6 unrelated test timed out", other("***Timeout"), "REFUSED"),
    ("N7 second qa_dll check failing (DLL-12)", after13(real, "120: [FAIL] dll/DLL-12: 150 load -> require -> unload cycles\n"), "REFUSED"),
    ("N8 qa_dll STRICT failure (BLOCKED check in an implemented suite)", after13(real, "120: [FAIL] dll/STRICT: 1 BLOCKED check(s) in a suite whose implementation is present\n"), "REFUSED"),
    ("N9 qa_dll BLOCKED check hidden behind DLL-13", after13(real, "120: [BLOCKED] dll/DLL-05: service not implemented (BBF_E_NOT_IMPLEMENTED)\n"), "REFUSED"),
    ("N10 growth above 8 MiB cap", sub_ret(real, p1=p0 + 8 * 1024 * 1024 + 4096), "REFUSED"),
    ("N11 thread growth", sub_ret(real, t1=4), "REFUSED"),
    ("N12 handle growth", sub_ret(real, h1=99), "REFUSED"),
    ("N13 module growth", sub_ret(real, m1=36), "REFUSED"),
    ("N14 no growth but DLL-13 failing", sub_ret(real, p1=p0), "REFUSED"),
    ("N15 retention line missing", RET.sub("retention: (removed)", real), "REFUSED"),
]

rows, bad = [], 0
for name, text, want in CONTROLS:
    with tempfile.NamedTemporaryFile("w", suffix=".log", delete=False, encoding="utf-8") as f:
        f.write(text)
    r = subprocess.run([sys.executable, CLS, f.name], capture_output=True, text=True)
    os.unlink(f.name)
    got = re.search(r"dll13_classification=(\S+)", r.stdout)
    got = got.group(1) if got else "?"
    rc_ok = (r.returncode == 0) == (want in ("SANITIZER-DIAGNOSTIC", "none"))
    ok = got.startswith(want) and rc_ok
    bad += not ok
    rows.append("| %s | %s | %s (rc %d) | %s |" % (name, want, got, r.returncode, "as expected" if ok else "**CLASSIFIER DEFECT**"))
print("| Control | Expected | Classifier | Verdict |\n|---|---|---|---|")
print("\n".join(rows))
print("g4_controls=%d/%d as expected" % (len(CONTROLS) - bad, len(CONTROLS)))
sys.exit(1 if bad else 0)
