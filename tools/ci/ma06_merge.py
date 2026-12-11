#!/usr/bin/env python3
"""PH06-MA-I02-FINAL MA-06 CI helper: a THROW-AWAY combined tree of PR #101 (Media) and PR #93 (Subtitle Studio) for the
real producer -> consumer handoff test. Runs `git merge --no-commit` of the pinned Studio head into the checked-out Media
head and resolves only known, independent overlaps:
  * C/C header blocks where ours is an #ifdef BB_ENG_MEDIA_WORKFLOW block and theirs an #ifdef BB_ENG_SUBTITLE_STUDIO
    block: both kept (ours + "#endif" + theirs)
  * C/C header blocks where both sides only add #include / #ifdef / #endif lines: union (ours, then theirs)
  * assets/i18n/*.json: union of keys; a key both sides define differently is resolved 3-way: when one side still has
    the merge base's text, the side that changed it wins (e.g. the BB-UX02 shared-foundation wording PR #93 carries);
    a key both sides changed differently fails the job (a real coordination item)
Any other conflict fails the job. Nothing is committed or pushed.

FINAL: NO consumer patch is applied. The earlier MA-06 dependent patch (pr93_ma06_import.patch) is retired: the Studio
is exercised exactly as PR #93 implements its Media handoff. What the combination still needs from the consumer is
recorded as findings (tools/ci/ma06/CONSUMER_FINDINGS.md), not maintained here as a competing patch."""
import json, re, subprocess, sys


class R:
    def __init__(self, p): self.returncode, self.stdout, self.stderr = p.returncode, p.stdout.decode("utf-8", "replace"), p.stderr.decode("utf-8", "replace")


def sh(*a, check=True):   # bytes then UTF-8 (the Windows runner's Python would otherwise decode with the ANSI code page)
    p = subprocess.run(a, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if check and p.returncode: raise SystemExit("%s failed: %s" % (" ".join(a), p.stderr.decode("utf-8", "replace")))
    return R(p)


def stage(n, f):
    r = sh("git", "show", ":%d:%s" % (n, f), check=False)
    return json.loads(r.stdout) if r.returncode == 0 else {}


INC = re.compile(r"^\s*(#\s*include\b.*|#\s*ifn?def\b.*|#\s*endif\b.*|)$")

ref = sys.argv[1]
r = sh("git", "-c", "user.name=ci", "-c", "user.email=ci@invalid", "merge", "--no-commit", "--no-ff", ref, check=False)
print(r.stdout[-2000:], r.stderr[-1000:])
files = sh("git", "diff", "--name-only", "--diff-filter=U").stdout.split()
bad = []
for f in files:
    if f.startswith("assets/i18n/") and f.endswith(".json"):
        base, ours, theirs = stage(1, f), stage(2, f), stage(3, f)
        merged = dict(ours)
        took = []
        for k, v in theirs.items():
            if k in merged and merged[k] != v:
                if k in base and merged[k] == base[k]:
                    merged[k] = v; took.append(k + " (theirs; ours = base)")
                elif k in base and v == base[k]:
                    took.append(k + " (ours; theirs = base)")
                else:
                    bad.append("%s: key %s changed differently on both sides" % (f, k))
                continue
            merged.setdefault(k, v)
        lines = ["{"] + [" %s: %s," % (json.dumps(k, ensure_ascii=False), json.dumps(v, ensure_ascii=False)) for k, v in merged.items()]
        lines[-1] = lines[-1].rstrip(",")
        open(f, "w", encoding="utf-8", newline="\n").write("\n".join(lines + ["}"]) + "\n")
        print("resolved %s: %d + %d keys -> %d; 3-way: %s" % (f, len(ours), len(theirs), len(merged), ", ".join(took) or "none"))
        continue
    s = open(f, encoding="utf-8").read()

    def fix(m):
        a, b = m.group(1), m.group(2)
        if a.lstrip().startswith("#ifdef BB_ENG_MEDIA_WORKFLOW") and b.lstrip().startswith("#ifdef BB_ENG_SUBTITLE_STUDIO"):
            return a + "#endif\n" + b
        if all(INC.match(x) for x in (a + b).splitlines()):
            return a + b
        bad.append("%s: unexpected conflict block" % f)
        return m.group(0)
    s2 = re.sub(r"<<<<<<< [^\n]*\n(.*?)=======\n(.*?)>>>>>>> [^\n]*\n", fix, s, flags=re.S)
    open(f, "w", encoding="utf-8", newline="\n").write(s2)
    print("resolved %s" % f)
if bad:
    print("\n".join(bad)); sys.exit(1)
print("combined tree ready (not committed; no consumer patch applied)")
