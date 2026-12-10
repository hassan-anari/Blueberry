#!/usr/bin/env python3
"""Finite self-test of tools/ci/dll13_classify.py (G-4): each synthetic CTest log has a fixed expected outcome."""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
OK = "120/131 Test #120: qa_dll ..............................   Passed    0.80 sec\n100% tests passed, 0 tests failed out of 131\n"
RET = "120:    retention: threads {t0}->{t1} handles {h0}->{h1} modules 35->35 private 8470528->{p1} ws 1->2\n"
FAIL13 = "120: [FAIL] dll/DLL-13: no thread, module or handle growth; private bytes growth 1 B < 1 MiB\n"
DLLFAIL = "119/131 Test #120: qa_dll ..............................***Failed    0.80 sec\n"
SUM1 = "99% tests passed, 1 tests failed out of 131\n"


def log(t1=3, h1=7, p1=13168640, extra="", other=""):
    return RET.format(t0=3, t1=t1, h0=7, h1=h1, p1=p1) + FAIL13 + extra + DLLFAIL + other + SUM1


CASES = [
    ("all pass", OK, 0, "none"),
    ("DLL-13 only, flat, +4.5 MiB", log(), 0, "SANITIZER-DIAGNOSTIC"),
    ("growth above 8 MiB cap", log(p1=8470528 + 8 * 1024 * 1024 + 1), 1, "REFUSED"),
    ("no growth but failing (not sanitizer-shaped)", log(p1=8470528), 1, "REFUSED"),
    ("thread growth", log(t1=4), 1, "REFUSED"),
    ("handle growth", log(h1=9), 1, "REFUSED"),
    ("second qa_dll check failing", log(extra="120: [FAIL] dll/DLL-12: cycles\n"), 1, "REFUSED"),
    ("another test failing", log(other="80/131 Test #80: test_x ...***Failed 1.0 sec\n"), 1, "REFUSED"),
    ("another test crashing", log(other="80/131 Test #80: test_x ...***Exception: SegFault 1.0 sec\n"), 1, "REFUSED"),
    ("ASan report", log(extra="==1==ERROR: AddressSanitizer: heap-use-after-free\n"), 1, "REFUSED"),
    ("LSan report", log(extra="==1==ERROR: LeakSanitizer: detected memory leaks\n"), 1, "REFUSED"),
    ("UBSan report", log(extra="x.c:1:2: runtime error: signed integer overflow\n"), 1, "REFUSED"),
    ("retention line missing", FAIL13 + DLLFAIL + SUM1, 1, "REFUSED"),
]

bad = 0
for name, text, rc_exp, tag in CASES:
    with tempfile.NamedTemporaryFile("w", suffix=".log", delete=False) as f:
        f.write(text)
    r = subprocess.run([sys.executable, os.path.join(HERE, "dll13_classify.py"), f.name], capture_output=True, text=True)
    os.unlink(f.name)
    ok = r.returncode == rc_exp and ("dll13_classification=" + tag) in r.stdout and ("PASS" not in r.stdout.replace("NOT A PASS", "").replace("tests passed", ""))
    print("%s %s (rc=%d)" % ("ok  " if ok else "FAIL", name, r.returncode))
    bad += not ok
print("dll13_classify_selftest=%d/%d" % (len(CASES) - bad, len(CASES)))
sys.exit(1 if bad else 0)
