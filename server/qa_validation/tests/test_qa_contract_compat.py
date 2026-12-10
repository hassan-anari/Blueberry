"""PH03-E02 — contract compatibility of the P-1/P-2 delta.

* The delta against the accepted baseline is exactly the 10 pinned files plus the two O-OD2 amendment files (exact
  SHA-256, PH03-INT-QA02) plus the 10 CR-002 native interop files (exact SHA-256, PH03-INT03 / R-4) and nothing else
  under contracts/.
* Responses the CANDIDATE server emits for 1.1 shapes (account/workspace/brand jobs, the export intent's sibling
  getJob/listJobs, job.updated envelopes) are accepted by the BASELINE 1.0 reader profile, built from the baseline
  commit's own contract files in a separate process (BLUEBERRY_CONTRACT_DIR), so 1.0 readers keep working.
* The 1.0 reader never sees an artificial brand: workspace jobs carry `scope: null`.
* /capabilities advertises domain 1.1.0 (and the new retention limit value) while api_version and min_client_contract stay 1.0.0.
* The 1.0 OpenAPI has no P-1 operation, so a 1.0 client cannot call it by accident (additive)."""
from __future__ import annotations

import hashlib
import io
import json
import pathlib
import subprocess
import sys
import tarfile

import pytest
import yaml
from sqlalchemy import text

from blueberry_server import db, jobs
from blueberry_server.config import REPO_ROOT
from helpers import assert_schema

BASELINE = "001b5419ecad1b202c7d56b09a9263e18f31ed44"
PINNED = {"contracts/v1/SPEC.md", "contracts/v1/examples/index.json",
          "contracts/v1/examples/invalid/account-export-download-http.json",
          "contracts/v1/examples/invalid/job-workspace-scope-with-brand.json",
          "contracts/v1/examples/valid/account-export-download-intent.json",
          "contracts/v1/examples/valid/job-workspace-scope.json", "contracts/v1/openapi/blueberry-api.v1.yaml",
          "contracts/v1/policy/compat.v1.json", "contracts/v1/policy/limits.v1.json",
          "contracts/v1/schemas/domain.v1.json"}
# PH03-INT-QA02 (E-QA, independent targeted delta review of PR #55 @ 5382803): the owner-approved O-OD2 F-1 amendment
# (P03-D-15; OD2_F1_DELTA.md §1, applied by PH03-INT02 R3 in 8e6a590) adds exactly these two files to the delta. Admitted
# by name AND by exact SHA-256 independently verified by E-QA against OD2_F1_DELTA.md §1 (ODR-INT02-04/-07); any other
# file, or any later edit of these two, fails this guard. qa/phase03/combined-integration/delta/DELTA_REVIEW.md §R3.
O_OD2_AMENDMENT = {"contracts/v1/fixtures/state/sequences.json":
                   "332bdc695da8e968831726803d3f0ba862137dbf55259752eb3a77a0d4524891",
                   "contracts/v1/policy/state-machines.v1.json":
                   "a1fa5d3eabad69180c79bb6526802f4cf47c1058523e80a3f40f8ca9a4c8a2db"}

# PH03-INT03 (combined Native 1.5.0 head, RECONCILIATION_1_5_0.md R-4 / ODR-07, QA01+QA02 of PR #64/#75): the CR-002
# native interop contract files join the delta. Admitted by name AND exact SHA-256 as independently computed by QA
# (RECONCILIATION_1_5_0.md R-4, identical to #64's CONTRACT_DELTA_P1_P2.sha256 lines) and re-verified unchanged at the
# combined head; no pattern. Any other file, or any later edit of one of these, fails this guard.
CR002_NATIVE = {
    "contracts/v1/fixtures/native/index.json": "3abb7c286d63c81eb4181314bfa7f874d9871e2464744183e7efcfc4d8bbc7ab",
    "contracts/v1/fixtures/native/op-asr-transcribe-request-pinned-invalid.json":
        "6bcdadc4188b8b00453f085545950dfc1a1309ccb4ba576c241e866d822d7919",
    "contracts/v1/fixtures/native/op-asr-transcribe-request-pinned.json":
        "06b18e0fc7c719adb00b4e58c8be2ded983ca431d6840e34ad46a54951d13f85",
    "contracts/v1/fixtures/native/runtime-manifest-ffmpeg.json":
        "92e7565810648c6668f9e9ee1562e550b2feb59f4f4f89fcd7afbcdfeedcfcf2",
    "contracts/v1/fixtures/native/runtime-manifest-interface.json":
        "23b8c747aecd53c9c37114ea85554ab7104460a2ba70a11867a09a851e941e7a",
    "contracts/v1/fixtures/native/runtime-manifest-shadow-invalid.json":
        "c05acf7f6dba5f980d11addd211ad434032fff51eeba06cc56cc430dd9625ce5",
    "contracts/v1/fixtures/native/runtime-manifest-vcrt-system-invalid.json":
        "5f797b2105e2ea630a806dd17989d2944e78e55ec8282794cff088a7039a1c8d",
    "contracts/v1/schemas/native/engine.v1.json": "452a6cb45a4eff81fd8ee1ff6baaec120fe70ff3075cef9ad8bcb52e91aa5ac9",
    "contracts/v1/schemas/native/operations.v1.json": "0bdcb27aa2ab7591d92b8580277020c44a0190dc03749c4fe1c8d7a44dc3cd56",
    "contracts/v1/schemas/native/runtime.v1.json": "e37889948016a7f3e24ad66790c9d18c1e84e5277f0fbd6189da647a79ecbc70",
}

pytestmark = pytest.mark.skipif(
    subprocess.run(["git", "-C", str(REPO_ROOT), "cat-file", "-e", BASELINE], capture_output=True).returncode != 0,
    reason="baseline commit not in the clone (CI checks out with fetch-depth 0)")


def _git(*a) -> str:
    return subprocess.run(["git", "-C", str(REPO_ROOT), *a], check=True, capture_output=True, text=True).stdout


@pytest.fixture(scope="module")
def baseline_dir(tmp_path_factory):
    out = tmp_path_factory.mktemp("baseline")
    data = subprocess.run(["git", "-C", str(REPO_ROOT), "archive", BASELINE, "contracts/v1"], check=True,
                          capture_output=True).stdout
    with tarfile.open(fileobj=io.BytesIO(data)) as t:
        t.extractall(out, filter="data")
    return out / "contracts" / "v1"


def _validate_with(contract_dir: pathlib.Path, items: list[tuple[str, str, int | None, dict]]) -> list:
    """items: (kind, target, status, doc) with kind 'resp' (operationId, status) or 'ref' (schema ref)."""
    code = r"""
import json, sys
from blueberry_server.contract import reader
out = []
for kind, target, status, doc in json.load(sys.stdin):
    v = reader().response_validator(target, status) if kind == "resp" else reader().ref_validator(target)
    out.append([e.message for e in v.iter_errors(doc)][:3])
print(json.dumps(out))
"""
    import os
    env = dict(os.environ, BLUEBERRY_CONTRACT_DIR=str(contract_dir))
    p = subprocess.run([sys.executable, "-c", code], input=json.dumps(items), capture_output=True, text=True, env=env,
                       cwd=str(REPO_ROOT / "server"))
    assert p.returncode == 0, p.stderr
    return json.loads(p.stdout)


def test_delta_is_exactly_the_pinned_files():
    changed = set(_git("diff", "--name-only", BASELINE, "HEAD", "--", "contracts/").split())
    assert changed == PINNED | set(O_OD2_AMENDMENT) | set(CR002_NATIVE)
    for path, digest in {**O_OD2_AMENDMENT, **CR002_NATIVE}.items():   # exact content, independent of the F-owned pin file
        assert hashlib.sha256((REPO_ROOT / path).read_bytes()).hexdigest() == digest, path
    # the delta guard itself passes on this tree
    subprocess.run([sys.executable, str(REPO_ROOT / "server" / "scripts" / "contract_delta.py"), BASELINE], check=True,
                   capture_output=True)


def test_baseline_reader_accepts_every_1_1_job_shape(api, http, owner_engine, baseline_dir):
    owner = api.user()
    ws, (b1,) = api.setup_workspace(owner)
    acct = http.post("/account/export", headers=owner.hk()).json()
    with db.scoped(owner.account_id) as conn:
        bj = jobs.job_json(jobs.create(conn, owner.account_id, "test.sleep", tenant_id=owner.tenant_id,
                                       workspace_id=ws, brand_id=b1))
    wj = http.delete(f"/workspaces/{ws}", headers=owner.hk()).json()
    lst = assert_schema("listJobs", http.get("/jobs", params={"workspace_id": ws}, headers=owner.h), 200)
    with owner_engine.begin() as c:
        env = c.execute(text("""SELECT stream, seq, type, created_at, data, must_understand FROM events
                                WHERE type='job.updated' AND data->'job'->>'id' = :j LIMIT 1"""),
                        {"j": wj["id"]}).mappings().one()
    from blueberry_server.events import envelope
    e = envelope(dict(env, tenant_id=owner.tenant_id, event_brand_id=None))
    got = http.get(f"/jobs/{wj['id']}", headers=owner.h).json()
    items = [("resp", "getJob", 200, got), ("resp", "exportAccount", 202, acct), ("resp", "deleteServerWorkspace", 202, wj),
             ("resp", "listJobs", 200, lst), ("ref", "domain.v1.json#/$defs/Job", None, bj),
             ("ref", "events.v1.json#/$defs/Envelope", None, e)]
    errs = _validate_with(baseline_dir, items)
    assert errs == [[]] * len(items), errs
    # what a 1.0 reader sees: no fabricated brand for account/workspace jobs
    assert acct["scope"] is None and wj["scope"] is None and got["scope"] is None
    assert bj["scope"] == {"workspace_id": ws, "brand_id": b1}


def test_baseline_strict_writer_would_reject_1_1_members_so_they_are_reader_only(baseline_dir, api, http):
    """Documents the compatibility direction: 1.1 members are additive for READERS (the server is the only Job
    writer). The baseline WRITER profile (additionalProperties:false) rejects them, which is why clients must never
    echo Job bodies back as writes."""
    u = api.user()
    acct = http.post("/account/export", headers=u.hk()).json()
    code = r"""
import json, sys
from blueberry_server.contract import writer
doc = json.load(sys.stdin)
print(json.dumps([e.message for e in writer().ref_validator("domain.v1.json#/$defs/Job").iter_errors(doc)]))
"""
    import os
    p = subprocess.run([sys.executable, "-c", code], input=json.dumps(acct), capture_output=True, text=True,
                       env=dict(os.environ, BLUEBERRY_CONTRACT_DIR=str(baseline_dir)), cwd=str(REPO_ROOT / "server"))
    assert p.returncode == 0, p.stderr
    assert json.loads(p.stdout), "baseline writer unexpectedly accepts 1.1 members"


def test_capabilities_advertisement(http):
    cap = assert_schema("getCapabilities", http.get("/capabilities"), 200)
    assert cap["api_version"] == "1.0.0" and cap["min_client_contract"] == "1.0.0"
    assert cap["schemas"]["blueberry.domain"] == "1.1.0"
    # Observation QA-O4 (Low): policy documents are not listed in `schemas`, so limits 1.1.0 is not advertised by
    # version; the new key itself is advertised in `limits`, which is what a client can rely on.
    assert "blueberry.limits" not in cap["schemas"]
    assert cap["limits"]["retention.account_export_days"] == 7 and cap["limits"]["objects.download_url_ttl_s"] == 300


def test_new_operation_is_additive(baseline_dir):
    new = yaml.safe_load((REPO_ROOT / "contracts/v1/openapi/blueberry-api.v1.yaml").read_text())
    old = yaml.safe_load((baseline_dir / "openapi/blueberry-api.v1.yaml").read_text())
    ops = lambda d: {op["operationId"]: (p, m) for p, it in d["paths"].items() for m, op in it.items()
                     if isinstance(op, dict) and "operationId" in op}
    o, n = ops(old), ops(new)
    assert set(n) - set(o) == {"createAccountExportDownloadIntent"} and set(o) <= set(n)
    assert all(n[k] == o[k] for k in o)                                 # no path/method of a 1.0 op moved
    assert old["info"]["version"] == new["info"]["version"] == "1.0.0"
    assert len(n) == 60
