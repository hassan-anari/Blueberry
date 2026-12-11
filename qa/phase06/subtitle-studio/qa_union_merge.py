#!/usr/bin/env python3
"""PH06-SS-QA02: resolve the two ADDITIVE conflicts of merging PR #93 candidate 82f1c41e with the latest promoted
baseline phase03/integration 07efc78e (Calendar W03-A) by keeping BOTH sides, for a QA compatibility build only.
Never pushed to PR #93; the author owns the real forward-integration."""
import re, sys
def blocks(t):
    return re.findall(r"<<<<<<< [^\n]*\n(.*?)=======\n(.*?)>>>>>>> [^\n]*\n", t, re.S)
# src/ui/CMakeLists.txt: one add_library line; union = ours + the baseline's two Calendar sources
p = "src/ui/CMakeLists.txt"; t = open(p, encoding="utf-8").read(); b = blocks(t)
assert len(b) == 1, b
ours, theirs = b[0]
assert "bb_shell_calendar.c bb_calendar.c" in theirs and "bb_ui_kit.c" in ours
merged = ours.replace(" bb_uia_selftest_win32.c", " bb_shell_calendar.c bb_calendar.c bb_uia_selftest_win32.c")
t = re.sub(r"<<<<<<< [^\n]*\n.*?>>>>>>> [^\n]*\n", lambda m: merged, t, count=1, flags=re.S)
open(p, "w", encoding="utf-8").write(t)
# src/ui/bb_shell.c: two blocks, each = ours then theirs
p = "src/ui/bb_shell.c"; t = open(p, encoding="utf-8").read(); b = blocks(t)
assert len(b) == 2, len(b)
t = re.sub(r"<<<<<<< [^\n]*\n(.*?)=======\n(.*?)>>>>>>> [^\n]*\n", lambda m: m.group(1) + m.group(2), t, flags=re.S)
assert "<<<<<<<" not in t and ">>>>>>>" not in t
open(p, "w", encoding="utf-8").write(t)
print("union resolved: src/ui/CMakeLists.txt (1 block), src/ui/bb_shell.c (2 blocks)")
