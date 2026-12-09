"""Proves that server/qa_validation_phase04/tests is the independent PH04-K-QA01 suite byte-for-byte, apart from the
documented changes in PROVENANCE.json (path depth + the five strict-xfail markers QA-K-F1, F2, F3, F4 x2 removed).
Each change is reversed and the result must hash to the source file at cf2881f (PR #45). Assertions are untouched:
only comment/decorator lines differ. Exit 1 on any other difference."""
import hashlib
import json
import pathlib
import sys

HERE = pathlib.Path(__file__).resolve().parent
prov = json.loads((HERE / "PROVENANCE.json").read_text(encoding="utf-8"))
ok = True
present = {p.name for p in (HERE / "tests").glob("*.py")}
if present != set(prov["files"]):
    print("file set differs", sorted(present ^ set(prov["files"])))
    ok = False
markers = 0
for name, sha in sorted(prov["files"].items()):
    text = (HERE / "tests" / name).read_text(encoding="utf-8")
    for f, copy, orig in prov["changes"]:
        if f == name:
            assert text.count(copy) == 1, (name, copy[:60])
            text = text.replace(copy, orig)
            markers += "xfail" in orig
    got = hashlib.sha256(text.encode("utf-8")).hexdigest()
    print(("OK  " if got == sha else "BAD ") + name, got)
    ok &= got == sha
print(f"source {prov['source_commit']} ({prov['source_dir']}); xfail markers removed: {markers}")
ok &= markers == 4                      # 4 decorators = 5 instances (QA-K-F4 is parametrised queued|running)
sys.exit(0 if ok else 1)
