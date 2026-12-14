#!/usr/bin/env python3
"""G-4 DLL-13 sanitizer diagnostic classification (D-CR002-QA01-06). Reads a CTest -V log of the ASan+UBSan job.

Exit 0 when every test passed, or when the ONLY failure is qa_dll DLL-13 AND all of the following hold:
  * qa_dll has no other check reported FAIL, BLOCKED or OPEN (any id, incl. dll/STRICT), its QA-SUMMARY is present and every
    copy of it reads fail=1 blocked=0 open=0, and no other test failed, crashed or timed out;
  * no sanitizer report anywhere in the log (AddressSanitizer / LeakSanitizer / UBSan "runtime error:");
  * the DLL-13 retention line shows threads and mapped modules unchanged and handles not grown;
  * private-byte growth is positive and <= 8 MiB (a DIAGNOSTIC cap, not an acceptance threshold).
Such a DLL-13 stays FAIL: it is reported as "FAIL (classified SANITIZER-DIAGNOSTIC, inconclusive) - not a pass". The
classification is valid only together with the strict non-sanitized controls (linux-native job of this workflow and the
Windows phase03-build run of the same commit), where DLL-13 must PASS its original criterion (< 1 MiB).
Exit 1 otherwise (genuine failure). The original DLL-13 criterion in tests/acceptance/qa_dll.c is not changed."""
import re
import sys

CAP = 8 * 1024 * 1024


def main(path):
    log = open(path, encoding="utf-8-sig", errors="replace").read()
    # tolerate a downloaded job log (each line prefixed with its timestamp); evidence/ctest.log has no prefix
    log = re.sub(r"(?m)^(?:\d{4}-\d\d-\d\dT[\d:.]+Z |\w{3} \d{4}-\d\d-\d\d \d+:\d\d [AP]M \(UTC[+-]\d\d:\d\d\) )", "", log)
    out = []
    failed = sorted(set(re.findall(r"^\s*\d+/\d+ Test +#\d+: (\S+) \.*\s*\*\*\*(?:Failed|Exception|Timeout|Not Run)", log, re.M)))
    summary = re.search(r"(\d+)% tests passed, (\d+) tests failed out of (\d+)", log)
    if summary:
        out.append("ctest: %s tests failed out of %s" % (summary.group(2), summary.group(3)))
    if not failed and (not summary or summary.group(2) == "0"):
        print("\n".join(out + ["dll13_classification=none (no failing test)"]))
        return 0
    reasons = []
    if failed != ["qa_dll"]:
        reasons.append("failing tests %s (only qa_dll may be classified)" % failed)
    # C-1 (QA02 / PR #75): any qa_dll check id (DLL-<n>, STRICT, ...) reported FAIL, BLOCKED or OPEN is seen, and the
    # qa_dll QA-SUMMARY must be present and every copy of it (CTest --output-on-failure repeats the failing test's output)
    # must read exactly fail=1 blocked=0 open=0 (DLL-13 being that one fail).
    dllfails = sorted(set(re.findall(r"\[(?:FAIL|BLOCKED|OPEN)\] (dll/[^:\s]+)", log)))
    if dllfails != ["dll/DLL-13"]:
        reasons.append("qa_dll failing/blocked/open checks %s (only DLL-13 may be classified)" % dllfails)
    qs = sorted(set(re.findall(r"QA-SUMMARY suite=dll pass=\d+ fail=(\d+) blocked=(\d+) open=(\d+)", log)))
    if qs != [("1", "0", "0")]:
        reasons.append("qa_dll summary %s (must be present and exactly fail=1 blocked=0 open=0)" % qs)
    san = re.findall(r"(ERROR: AddressSanitizer[^\n]*|ERROR: LeakSanitizer[^\n]*|runtime error:[^\n]*)", log)
    if san:
        reasons.append("sanitizer report(s): %s" % san[0])
    m = re.search(r"retention: threads (\d+)->(\d+) handles (\d+)->(\d+) modules (\d+)->(\d+) private (\d+)->(\d+)", log)
    growth = None
    if not m:
        reasons.append("DLL-13 retention line missing")
    else:
        t0, t1, h0, h1, m0, m1, p0, p1 = (int(x) for x in m.groups())
        growth = p1 - p0
        out.append("dll13_retention threads %d->%d handles %d->%d modules %d->%d private_growth=%d B" % (t0, t1, h0, h1, m0, m1, growth))
        if t1 != t0 or m1 != m0 or h1 > h0:
            reasons.append("thread/handle/module counts not flat")
        if growth <= 0 or growth > CAP:
            reasons.append("private growth %d B outside (0, 8 MiB] diagnostic bound" % growth)
    if reasons:
        out.append("dll13_classification=REFUSED - genuine failure: " + "; ".join(reasons))
        print("\n".join(out))
        return 1
    out.append("DLL-13 RESULT: FAIL (classified SANITIZER-DIAGNOSTIC, inconclusive) - NOT A PASS; growth %d B <= 8 MiB diagnostic cap "
               "(not an acceptance threshold); valid only with the strict linux-native and Windows controls" % growth)
    out.append("dll13_classification=SANITIZER-DIAGNOSTIC")
    print("\n".join(out))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
