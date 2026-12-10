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
A3  tools/qa_fixtures.py: the BtbN kvazaar build crashes (0xC0000005, AVX2 code paths) on Intel CI runners, so
    luma_hevc.mp4 / luma_hevc_ra.mp4 were skipped there (QA's own run happened to get an AMD runner). Adaptation: after
    the original variants (unchanged, still tried first), the same parameter sets with kvazaar's `cpuid=0` (no SIMD;
    same coding tools, GOP structure and luma content) are appended as fallbacks. Expectations unchanged.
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

gen = os.path.join(sys.argv[1], "qa", "phase06", "media", "tools", "qa_fixtures.py")
gorig = open(gen, encoding="utf-8").read()
g = gorig
A3_1_OLD = """    ff_try("luma_hevc.mp4", [kv(base + ",qp=8,period=24"), kv(base + ",period=24"), kv(base), kv(base, "320x240")], "HEVC low delay")"""
A3_1_NEW = """    ff_try("luma_hevc.mp4", [kv(base + ",qp=8,period=24"), kv(base + ",period=24"), kv(base), kv(base, "320x240")]
           + [kv("cpuid=0," + base + ",qp=8,period=24"), kv("cpuid=0," + base)], "HEVC low delay")   # G02 adaptation A3"""
A3_2_OLD = """    ff_try("luma_hevc_ra.mp4", [kv(base + ",qp=8,gop=8,period=24,open-gop=1"), kv(base + ",gop=8,period=24"), kv(base + ",gop=8"),
                                kv(base + ",gop=8", "320x240")], "HEVC random access GOP 8")"""
A3_2_NEW = """    ff_try("luma_hevc_ra.mp4", [kv(base + ",qp=8,gop=8,period=24,open-gop=1"), kv(base + ",gop=8,period=24"), kv(base + ",gop=8"),
                                kv(base + ",gop=8", "320x240")]
           + [kv("cpuid=0," + base + ",qp=8,gop=8,period=24,open-gop=1"), kv("cpuid=0," + base + ",gop=8,period=24")],
           "HEVC random access GOP 8")   # G02 adaptation A3"""
for old, new in ((A3_1_OLD, A3_1_NEW), (A3_2_OLD, A3_2_NEW)):
    if g.count(old) != 1:
        sys.exit("A3: anchor not found exactly once")
    g = g.replace(old, new)
open(gen, "w", encoding="utf-8").write(g)
diff += "".join(difflib.unified_diff(gorig.splitlines(True), g.splitlines(True), "a/qa/phase06/media/tools/qa_fixtures.py", "b/qa/phase06/media/tools/qa_fixtures.py"))
open(sys.argv[2], "w", encoding="utf-8").write(diff)
print(diff)
