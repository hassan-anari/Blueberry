"""Traceability: matrix covers every relevant Phase 00 feature id, cited tests exist,
and generated docs are in sync with the single source of truth."""
import json
import os
import re
import subprocess
import sys

import pytest

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(HERE, "tools"))

import capability_matrix as cm  # noqa: E402

INVENTORY = os.path.join(ROOT, "docs", "phase00", "FEATURE_INVENTORY.json")


@pytest.mark.skipif(not os.path.exists(INVENTORY), reason="Phase 00 inventory not present")
def test_all_instagram_feature_ids_covered():
    inv = json.load(open(INVENTORY, encoding="utf-8"))["features"]
    ids = {x["id"] for x in inv}
    required = {i for i in ids if i.split("-")[1] in cm.REQUIRED_MODULES}
    covered = {r["feature_id"] for r in cm.MATRIX}
    assert not (required - covered), sorted(required - covered)
    assert not (covered - ids), f"unknown ids: {sorted(covered - ids)}"


def test_cited_tests_exist():
    src = ""
    for fn in os.listdir(os.path.join(HERE, "tests")):
        if fn.endswith(".py"):
            src += open(os.path.join(HERE, "tests", fn), encoding="utf-8").read()
    missing = []
    for r in cm.MATRIX:
        for name in re.findall(r"test_[a-z0-9_]+", re.sub(r"tests/[\w./]+\.py::", "", r["prototype_tests"])):
            if f"def {name}(" not in src:
                missing.append((r["feature_id"], name))
    assert not missing, missing


def test_no_live_claims():
    for r in cm.MATRIX:
        assert "LIVE_VERIFIED" not in r["verification_status"]
        assert "LIVE PASS" not in r["verification_status"]


def test_generated_docs_in_sync():
    out = os.path.join(ROOT, "docs", "phase01", "agent-b")
    if not os.path.exists(os.path.join(out, "INSTAGRAM_CAPABILITY_MATRIX.json")):
        pytest.skip("docs not generated in this checkout")
    r = subprocess.run([sys.executable, os.path.join(HERE, "tools", "capability_matrix.py"), "--check"])
    assert r.returncode == 0, "run tools/capability_matrix.py to regenerate"


def test_repo_contains_no_secrets():
    pat = re.compile(r"(EAA[A-Za-z0-9]{20,}|IGQV[A-Za-z0-9_-]{20,}|IGAA[A-Za-z0-9_-]{20,})")
    for dp, _, files in os.walk(HERE):
        for fn in files:
            if fn.endswith((".py", ".json", ".md", ".yml", ".txt")):
                assert not pat.search(open(os.path.join(dp, fn), encoding="utf-8", errors="ignore").read()), fn
