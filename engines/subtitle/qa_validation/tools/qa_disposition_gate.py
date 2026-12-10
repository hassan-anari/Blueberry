#!/usr/bin/env python3
"""PH06-IJ-INT01 (C3, PR #57 ADOPTION_REVIEW.md section 6): checker-FAIL disposition gate of the author validation copy.

AUTHOR-VALIDATION ADAPTATION V13. Replaces the inline gate that matched "case|check" only. A checker FAIL is accepted
only when (a) its exact "case|check" is listed in DISPOSITIONS.json with an owner reference and an "expect" binding, and
(b) the row's detail matches that binding exactly. Any other FAIL, an unknown binding, an unbound (string-only) entry
or an unparsable detail fails the gate (fail closed). Accepted FAILs stay FAIL in the report and are printed as such:
the gate never turns a FAIL into a pass and never reports zero total failures when a dispositioned FAIL exists.

Bindings:
  srt_markup_only_loss   detail "export_srt -> import_srt text equal to the document: <got> vs <want>" (qa_check.py
                         roundtrip_exact). Accepted exactly when got != want, both are lists of the same length and,
                         per cue, got == want with SRT markup tags removed (<b> </b> <i> </i> <u> </u> <s> </s>
                         <font ...> </font>). Any other difference (text, order, cue count, whitespace) fails.

Usage:
  qa_disposition_gate.py REPORT.json DISPOSITIONS.json     gate (exit 0 accept, 1 reject)
  qa_disposition_gate.py --self-test DISPOSITIONS.json     positive anchor + required negative self-test
"""
import ast
import json
import re
import sys

ROUNDTRIP_DETAIL = re.compile(r"^export_srt -> import_srt text equal to the document: (\[.*\]) vs (\[.*\])$", re.S)
SRT_MARKUP = re.compile(r"</?(?:b|i|u|s)>|<font(?:\s[^<>]*)?>|</font>", re.I)


def _srt_markup_only_loss(detail):
    m = ROUNDTRIP_DETAIL.match(detail or "")
    if not m:
        return False, "detail not in the bound roundtrip_exact form"
    try:
        got, want = ast.literal_eval(m.group(1)), ast.literal_eval(m.group(2))
    except (ValueError, SyntaxError) as e:
        return False, "detail lists not parseable: %s" % e
    if not (isinstance(got, list) and isinstance(want, list) and all(isinstance(s, str) for s in got + want)):
        return False, "detail lists are not lists of strings"
    if got == want:
        return False, "no difference (a FAIL without a difference is not the dispositioned loss)"
    if len(got) != len(want):
        return False, "cue count differs (%d vs %d)" % (len(got), len(want))
    for i, (g, w) in enumerate(zip(got, want)):
        if g != SRT_MARKUP.sub("", w):
            return False, "cue %d differs beyond SRT markup removal: %r vs %r" % (i, g, w)
    return True, "difference is SRT markup removal only"


BINDINGS = {"srt_markup_only_loss": _srt_markup_only_loss}


def load_dispositions(path):
    with open(path, encoding="utf-8") as f:
        return {k: v for k, v in json.load(f).items() if not k.startswith("_")}


def evaluate(rows, disp):
    """Returns (accepted, lines). accepted is False when any FAIL is not a bound, matching disposition."""
    lines, bad = [], 0
    fails = [r for r in rows if r.get("verdict") == "FAIL"]
    for r in fails:
        key = "%s|%s" % (r.get("case"), r.get("check"))
        d = disp.get(key)
        if d is None:
            ok, why = False, "NOT DISPOSITIONED"
        elif not isinstance(d, dict) or not d.get("reference") or d.get("expect") not in BINDINGS:
            ok, why = False, "disposition not bound to an expected detail (needs reference + known expect)"
        else:
            ok, why = BINDINGS[d["expect"]](r.get("detail", ""))
            why = "%s [%s] -> %s" % (d["expect"], d["reference"], why)
        bad += 0 if ok else 1
        lines.append("FAIL %s %s -> %s: %s" % (r.get("case"), r.get("check"), "DISPOSITIONED (kept FAIL)" if ok else "REJECTED", why))
    lines.append("checker FAIL total=%d dispositioned=%d undispositioned_or_unmatched=%d (dispositioned FAILs remain FAIL)"
                 % (len(fails), len(fails) - bad, bad))
    return bad == 0, lines


# Exact detail of the L1 row in the author QA-copy report of run 48587398337 (qa_report.txt line 2404).
L1_DETAIL = "export_srt -> import_srt text equal to the document: ['الف --> ب', 'a-->b x'] vs ['الف --> ب', 'a-->b <b>x</b>']"


def self_test(disp):
    row = {"verdict": "FAIL", "case": "D2R1_rt_literal", "check": "roundtrip_exact"}
    ok_pos, out_pos = evaluate([dict(row, detail=L1_DETAIL)], disp)
    # required negative self-test: a non-markup difference on the same dispositioned case|check must fail the gate
    neg = L1_DETAIL.replace("'a-->b x']", "'a-->b y']", 1)
    assert neg != L1_DETAIL
    ok_neg, out_neg = evaluate([dict(row, detail=neg)], disp)
    for ln in out_pos:
        print("SELFTEST positive anchor (recorded L1 detail):", ln)
    for ln in out_neg:
        print("SELFTEST negative (non-markup difference, same case|check):", ln)
    res = ok_pos and not ok_neg
    print("SELFTEST %s: positive accepted=%s, negative rejected=%s" % ("PASS" if res else "FAIL", ok_pos, not ok_neg))
    return res


def main(argv):
    if len(argv) == 3 and argv[1] == "--self-test":
        return 0 if self_test(load_dispositions(argv[2])) else 1
    if len(argv) != 3:
        print(__doc__)
        return 2
    with open(argv[1], encoding="utf-8") as f:
        rows = json.load(f)["rows"]
    accepted, lines = evaluate(rows, load_dispositions(argv[2]))
    for ln in lines:
        print(ln)
    return 0 if accepted else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
