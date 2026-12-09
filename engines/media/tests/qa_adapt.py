#!/usr/bin/env python3
"""PH06-G02: the two documented adaptations of the validation COPY of the independent QA host (PR #44 @ cbf9703).
QA assertions and expectations are otherwise unchanged; the original files stay untouched on the QA branch.

    qa_adapt.py QA_SRC_DIR OUT_DIFF

A1  qa_media.c cmd_vcancel(): the result line passed `h.d->active_work(h.m)` and `host_unload(&h)` as arguments of the
    same printf call. C leaves argument evaluation order unspecified; MSVC x64 evaluates right to left, so
    host_unload() (which memsets the host struct) ran first and active_work() then dereferenced a NULL descriptor ->
    0xC0000005 in the QA host itself, but only once a cancellation completes cleanly (the reviewed build crashed or
    hung earlier, so the defect never showed). Adaptation: evaluate active_work() first, then unload, into locals; the
    printed fields and the ok/bad rule are unchanged.
A2  qa_media.c Q01: the descriptor version was asserted to be exactly "1.0.0" (the reviewed revision). The remediated
    module is 1.0.1 (package content changed: immutable package versions). Adaptation: accept "1.0.1"; every other Q01
    assertion is unchanged.
"""
import difflib, os, sys

src = os.path.join(sys.argv[1], "qa", "phase06", "media", "src", "qa_media.c")
orig = open(src, encoding="utf-8").read()
s = orig
A1_OLD = '''    printf("{\\"mode\\":\\"%s\\",\\"fmt\\":%d,\\"delay\\":%d,\\"result\\":\\"%s\\",\\"status\\":%d,\\"latency_ms\\":%.1f,\\"iters\\":%ld,\\"active_work_after\\":%d,\\"unload\\":%d}\\n",
           seekmode ? "seek" : "read", fmt, delay, c.status == BBF_CANCELLED && c.t_end - tc <= 250 ? "ok" : "bad", c.status, c.t_end - tc, c.iters,
           h.d->active_work(h.m), host_unload(&h));'''
A1_NEW = '''    {   /* G02 adaptation A1: evaluation order made explicit (active_work before unload) */
        int aw_after = h.d->active_work(h.m), unl = host_unload(&h);
        printf("{\\"mode\\":\\"%s\\",\\"fmt\\":%d,\\"delay\\":%d,\\"result\\":\\"%s\\",\\"status\\":%d,\\"latency_ms\\":%.1f,\\"iters\\":%ld,\\"active_work_after\\":%d,\\"unload\\":%d}\\n",
               seekmode ? "seek" : "read", fmt, delay, c.status == BBF_CANCELLED && c.t_end - tc <= 250 ? "ok" : "bad", c.status, c.t_end - tc, c.iters,
               aw_after, unl);
    }'''
A2_OLD = '''    CHECK(t, d->version && !strcmp(d->version, "1.0.0"), "version");'''
A2_NEW = '''    CHECK(t, d->version && !strcmp(d->version, "1.0.1"), "version");   /* G02 adaptation A2: remediated module version */'''
for name, old, new in (("A1", A1_OLD, A1_NEW), ("A2", A2_OLD, A2_NEW)):
    if s.count(old) != 1:
        sys.exit(f"{name}: anchor not found exactly once")
    s = s.replace(old, new)
open(src, "w", encoding="utf-8").write(s)
diff = "".join(difflib.unified_diff(orig.splitlines(True), s.splitlines(True), "a/qa/phase06/media/src/qa_media.c", "b/qa/phase06/media/src/qa_media.c"))
open(sys.argv[2], "w", encoding="utf-8").write(diff)
print(diff)
