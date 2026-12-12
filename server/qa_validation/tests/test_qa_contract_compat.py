"""PH03-E02 — contract compatibility of the P-1/P-2 delta.

* The delta against the accepted baseline is exactly the 10 pinned files plus the two O-OD2 amendment files (exact
  SHA-256, PH03-INT-QA02) plus the 10 CR-002 native interop files (exact SHA-256, PH03-INT03 / R-4) plus the native
  1.6.0 delta (11 files) and the shared transcript contract files (5 files), each by exact SHA-256 (owner decision on
  Issue #79, comment 7616874958, item 4), plus the 10 files of the accepted Agent 1.1.0 delta (exact SHA-256,
  PH04-AB-INT03 E-QA adaptation), plus the Native 1.7.0 delta (7 new paths, 3 superseding digests; exact SHA-256,
  BB-PRODUCT-ADMISSION-QA03, owner decisions OD-1..OD-9 / DA-1..DA-8, OD-7) and nothing else under contracts/.
* Responses the CANDIDATE server emits for 1.1 shapes (account/workspace/brand jobs, the export intent's sibling
  getJob/listJobs, job.updated envelopes) are accepted by the BASELINE 1.0 reader profile, built from the baseline
  commit's own contract files in a separate process (BLUEBERRY_CONTRACT_DIR), so 1.0 readers keep working.
* The 1.0 reader never sees an artificial brand: workspace jobs carry `scope: null`.
* /capabilities advertises domain 1.2.0 (native 1.7.0, S-W06-1; was 1.1.0) and the new retention limit value while
  api_version and min_client_contract stay 1.0.0.
* Native 1.7.0 stays additive: domain.v1 1.1.0 -> 1.2.0 adds exactly the four optional S-W06-1 PlanData members,
  compat.v1 1.0.0 -> 1.1.0 adds exactly three extensible enums, the two native mirrors equal include/bbf and declare
  exactly the 12 admitted functions and 3 structs; OpenAPI, agent.v1 and the native operation table are unchanged.
* The 1.0 OpenAPI has no P-1 operation, so a 1.0 client cannot call it by accident (additive). The only other new
  operations are the four accepted Agent 1.1.0 ones, each at its exact path and method; no 1.0 operation moved.
* Negative controls: the same guard functions refuse an unadmitted file, an edited admitted file, a removed delta file,
  an unadmitted or moved operation, a removed 1.0 operation, an OpenAPI info.version change and a non-additive Agent
  schema change."""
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

# PH04-AB-INT03 (E-QA adaptation of this validation copy; owner decision on PR #116, 2026-12-11): the accepted Agent 1.1.0
# contract delta (PR #67 executable 5218271a, records 3055ea64; QA05 PR #92 9b0238d1 FINAL-AGENT-DELTA-VERDICT ACCEPTED;
# docs/development/phase04/agent-bridge/contract/CONTRACT_CANDIDATE_AGENT_1_1_0.md C1/C2/CP-K6/CP-K8) joins the delta.
# Admitted by name AND exact SHA-256 = the accepted inventory (CONTRACT_DELTA_AGENT_1_1_0.sha256 at 5218271a, all 10
# lines byte-identical at the integration head); no pattern. Four of the paths were already in PINNED by name; their
# Agent 1.1.0 content is now pinned by digest as well, which only tightens the guard. Any other file, or any later edit
# of one of these, fails this guard.
AGENT_1_1_0 = {
    "contracts/v1/SPEC.md": "13496031f0165c17b715ccad6336c4c57928b2bda58b83b5561569cf7e257c2e",
    "contracts/v1/examples/index.json": "7876b1f6be33cce6ec19a6dffe803e9c668ae04fbf9fbbc87fce95a29c0e836f",
    "contracts/v1/examples/invalid/agent-local-action-outcome-no-digest.json":
        "c2f8858b93bba12dc297fa16900aa6e840ddb739f5896c89248b6b59aa4d6dc1",
    "contracts/v1/examples/invalid/agent-local-action-unknown-confirmation.json":
        "af71fa5cc04c6f93224db709ef96a536dc5110fb29f14ef403724794e3209787",
    "contracts/v1/examples/valid/agent-local-action-outcome.json":
        "61618d3764d14e34cfde29d9d45cbf150580110edaa89a569b6c393d44839640",
    "contracts/v1/examples/valid/agent-local-action.json":
        "16b098962fe790d0e9fde342526ba9bbd645e114bc4df71f2f8c6d2affd98bf9",
    "contracts/v1/examples/valid/agent-send-message-context.json":
        "277ab4c85d92a2c43790f783b34b1aab564665becceb0f338ceab088ce4796c8",
    "contracts/v1/openapi/blueberry-api.v1.yaml": "2580c6eed16d59ce3a7b4cc9948e521a4f5c23eace3605efd3fc361b48ed7c39",
    "contracts/v1/policy/compat.v1.json": "78c64d6d6d848edb177ab515377cf7ec58fe855f69d300f47a7c4c70d6966a99",
    "contracts/v1/schemas/agent.v1.json": "57303c8c935dbe4fb1a11a19b86ee62d1238e255296c781194596fd78b0a8ba3",
}
# The four additive Agent 1.1.0 operations, at their exact path and method (C2 + CP-K6).
AGENT_1_1_0_OPS = {
    "getLocalAction": ("/agent/local-actions/{action_id}", "get"),
    "ackLocalAction": ("/agent/local-actions/{action_id}/ack", "post"),
    "reportLocalActionOutcome": ("/agent/local-actions/{action_id}/outcome", "post"),
    "revertProposal": ("/agent/proposals/{proposal_id}/revert", "post"),
}
# The twelve $defs the Agent 1.1.0 schema adds (C1 + C2); every baseline $def stays.
AGENT_1_1_0_DEFS = {"RouteId", "CapabilityState", "CapabilityOp", "CapabilitySnapshot", "SurfaceContext", "DeviceBinding",
                    "LocalActionState", "LocalActionRequest", "LocalActionAck", "LocalActionOutcomeState",
                    "LocalActionOutcome", "LocalAction"}
# BB-PRODUCT-ADMISSION03 (owner decision on Issue #79, comment 7616874958, item 4: narrowly scoped independent QA pin
# update for the accepted Native 1.6.0 contract delta; exact reviewed file identities and operations, no blanket
# exemption). Admitted by name AND exact SHA-256; no pattern. Three entries AMEND files already in the delta:
# fixtures/native/index.json and schemas/native/operations.v1.json (their CR-002 identities above stay recorded as
# history and are superseded here) and schemas/domain.v1.json (P-1/P-2 name-pinned above; now also exact). Digests:
# NATIVE_1_6_0_PINS.md (computed from the git blobs of the PR #115 executable head, re-computed independently from the
# GitHub contents API). Any other file, or any later edit of one of these, fails this guard.
NATIVE_1_6_0 = {
    "contracts/v1/fixtures/native/index.json": "3a84f189b5cf7f2afbf36b904f868cbb623847fc4c0d61186e36dac8154da0d2",
    "contracts/v1/fixtures/native/manifest-director-view-a1-no-feature-invalid.json":
        "454d7c367122416b8ace37db8b3a790f03e458fb16eb24df0c5ce85880d55605",
    "contracts/v1/fixtures/native/manifest-director-view-a1.json":
        "ccf863134395f3b21fcfa68a8be35d4cecc596484c0b2161c90c0967edbe1888",
    "contracts/v1/fixtures/native/manifest-director-view-base.json":
        "b9f792c695f8e4daf360bc04cc9f7683c186b8039cabe5ba25314f5f4454b935",
    "contracts/v1/fixtures/native/manifest-director-view-feature-base-size-invalid.json":
        "d7749e086f121747312cf95f4d2525be2bcfadce66f9e62fdcae2119f0f4bc73",
    "contracts/v1/fixtures/native/manifest-director-view-without-director-invalid.json":
        "7a7798dda9faf6e2d776e8ee680674d94403e04e03317c8e0e2b8ef2af8d7571",
    "contracts/v1/native/bbf_content_policy.h": "65ca28c52b79c63440734a27f579d2e9d7d83fa7cf2c0e7ba45f78ac8c997cc7",
    "contracts/v1/native/bbf_director_view_v1.h": "a6536a2b8284cdf768941c24ab04985f3b26dba87c3a399f7531d1fd8dcf1841",
    "contracts/v1/native/bbf_storage_revision.h": "2f65cb9b29b2fc63d2db988869fc32377f8cabb8b2e4d004f2b722a4816bdaa6",
    "contracts/v1/schemas/domain.v1.json": "c9ac8dc9700e8171799c0571440fac492910c7221b14aadf8aa1b115c433b967",
    "contracts/v1/schemas/native/operations.v1.json": "c03363d3809fe2d7fdb5e0b527d80aa217d06ec1a8282b64828e2f2d0655f201",
}
# Shared transcript contract (direction approved, item 3; formal admission conditional on the independent review of the
# B-1 closure). Pinned exactly so that any later edit fails here; if the transcript admission is refused these five
# files leave the branch together with this dict.
TRANSCRIPT_1_0 = {
    "contracts/v1/fixtures/transcript/cases.json": "d3ff88d083566048f863e7b9d2e697abc51712216726d1196785b5eae98b24c6",
    "contracts/v1/fixtures/transcript/jcs.json": "cde3d504c661c99ce7e01423316ea861cca2eff20afc04ed1ef0fff444e83e9c",
    "contracts/v1/fixtures/transcript/projects.json": "653d41a38db5e87661ecdf1fedb6c5b27d692ce29f636edc8f8ae79d10b0a724",
    "contracts/v1/fixtures/transcript/store.json": "7ca14c1651e7a4c9e4f6bd1adabb44a4dfff764b0935bbb0d6fe049eacf71b3c",
    "contracts/v1/schemas/native/subtitle_project.v1.json": "1f6ad809d2afdc3728d0156ea3085f204900560ec0030ca1d1b7a69e61ef19b9",
}
# native engine operation table after 1.6.0: exactly one table added (director_view@1, struct table, no operations)
NATIVE_OPERATIONS_1_6_0 = {
    "media@1": ["probe"], "asr@1": ["list_models", "transcribe"],
    "subtitle@1": ["compose", "export_ass", "export_srt", "export_vtt", "import_srt", "render_preview"],
    "render@1": ["export"], "director@1": ["export_shot_list", "render_preview", "validate_scene"], "director_view@1": [],
}
# BB-PRODUCT-ADMISSION-QA03 (E-QA, owner-approved coordinated Native 1.7.0 admission, BB-PRODUCT-INT05 OD-1..OD-9 /
# DA-1..DA-8; QA_PIN_HANDOFF_1_7_0.md at records 3dc527f3, executable 26d6338c). Digests re-computed independently by QA
# from the candidate tree's bytes. Seven new paths; three entries SUPERSEDE earlier pins (domain.v1.json of NATIVE_1_6_0
# c9ac8dc9..., compat.v1.json and examples/index.json of AGENT_1_1_0 78c64d6d... / 7876b1f6...): the earlier values stay
# recorded as history, and NATIVE_1_7_0 comes last in DIGESTS so it wins. Any other file, or any later edit of one of
# these, fails this guard.
NATIVE_1_7_0 = {
    "contracts/v1/examples/invalid/entity-plan-blocked-reversed.json":
        "42732e4d4bfae7dba410e482535d926474f5292f53ae862b80ef35f13e02287a",
    "contracts/v1/examples/invalid/entity-plan-blocked-span.json":
        "0f173208faf3aee5956b8a97e8ce2982f636eea181c1fcf58516441ab8224a95",
    "contracts/v1/examples/invalid/entity-plan-days-duplicate.json":
        "9fe88ac4bf225a2d6ecfe4664044df6a7dc41732e8f9abd3f3c70ce1320b3eb0",
    "contracts/v1/examples/valid/entity-plan-builder.json":
        "045fddb22c1b6554cf335273483743d5e7314d8b828c656059983c3865d76660",
    "contracts/v1/fixtures/compat/cases.json": "5814b09ffb9b1c0fd09ac093e0f6d358ec5493e7923d810681197220e9f6cb75",
    "contracts/v1/native/bbf_content_batch.h": "8eaea0449bae8064c6224e1664a8b8aa72a2e241c9d74eadc74b8f692e8d09cb",
    "contracts/v1/native/bbf_storage_research.h": "210fd16d412941fcdeea0cb587493d50e8c003b752cec5b2be6a312dab101cda",
    # superseding digests (3)
    "contracts/v1/schemas/domain.v1.json": "377cd4eb5bcdef196858e295125210580cd14bee45f18d465793f66b241a307d",
    "contracts/v1/policy/compat.v1.json": "61dda17a319552715e21eada255c8fb261b4b450eb8367545dddea727c4eb8b9",
    "contracts/v1/examples/index.json": "57c5ca405a1d4a60598d374e6cb1a69d5babe2d00603a72bad6d40faf917e7e4",
}
# The promoted Native 1.6.0 integration baseline the 1.7.0 step is additive to (BB-PRODUCT-INT04 records).
NATIVE_1_6_0_PROMOTED = "829e4509701991bff978d1bd4fa7e8f94f33a032"
# S-W06-1 (OD-2): the four optional PlanData members domain.v1 1.2.0 adds, and the three extensible enums of compat 1.1.0.
NATIVE_1_7_0_PLAN_MEMBERS = {"horizon_kind", "publishing_days", "item_format", "blocked_dates"}
NATIVE_1_7_0_COMPAT_ENUMS = {
    "domain.v1.json#/$defs/PlanData/properties/blocked_dates/items/properties/kind",
    "domain.v1.json#/$defs/PlanData/properties/horizon_kind",
    "domain.v1.json#/$defs/PlanData/properties/publishing_days/items",
}
# OD-1 / OD-3: the 12 admitted functions and 3 structs of the two opt-in headers (mirrored under contracts/v1/native).
NATIVE_1_7_0_FUNCTIONS = {
    "contracts/v1/native/bbf_content_batch.h": {"bbf_content_create_staged_batch", "bbf_plan_approve",
                                                "bbf_plan_approval_state_json", "bbf_board_snapshot_json",
                                                "bbf_board_digest"},
    "contracts/v1/native/bbf_storage_research.h": {"bbf_research_create", "bbf_research_update", "bbf_research_delete",
                                                   "bbf_research_get_json", "bbf_research_list_json",
                                                   "bbf_research_history_json", "bbf_research_source_key"},
}
NATIVE_1_7_0_STRUCTS = {
    "contracts/v1/native/bbf_content_batch.h": {"bbf_batch_expect", "bbf_content_batch", "bbf_content_batch_result"},
    "contracts/v1/native/bbf_storage_research.h": set(),
}
DIGESTS = {**O_OD2_AMENDMENT, **CR002_NATIVE, **NATIVE_1_6_0, **TRANSCRIPT_1_0, **AGENT_1_1_0, **NATIVE_1_7_0}
ADMITTED = PINNED | set(DIGESTS)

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


def _delta_violations(changed: set[str], content: dict[str, bytes]) -> list[str]:
    """Pure guard: `changed` = paths changed under contracts/ vs BASELINE; `content` = bytes of each digest-pinned path."""
    bad = [f"unadmitted: {p}" for p in sorted(changed - ADMITTED)]
    bad += [f"no longer changed: {p}" for p in sorted(ADMITTED - changed)]
    bad += [f"digest: {p}" for p, d in sorted(DIGESTS.items())
            if p in changed and hashlib.sha256(content.get(p, b"")).hexdigest() != d]
    return bad


def _ops(d) -> dict:
    return {op["operationId"]: (p, m) for p, it in d["paths"].items() for m, op in it.items()
            if isinstance(op, dict) and "operationId" in op}


def _ops_violations(old: dict, new: dict) -> list[str]:
    o, n = _ops(old), _ops(new)
    want = {"createAccountExportDownloadIntent": n.get("createAccountExportDownloadIntent"), **AGENT_1_1_0_OPS}
    bad = [f"unadmitted op: {k}" for k in sorted(set(n) - set(o) - set(want))]
    bad += [f"missing op: {k}" for k in sorted(set(want) - set(n))]
    bad += [f"op moved: {k}" for k, v in AGENT_1_1_0_OPS.items() if k in n and n[k] != v]
    bad += [f"1.0 op removed: {k}" for k in sorted(set(o) - set(n))]
    bad += [f"1.0 op moved: {k}" for k in sorted(set(o) & set(n)) if n[k] != o[k]]
    if not (old["info"]["version"] == new["info"]["version"] == "1.0.0"):
        bad.append("info.version")
    if len(n) != 64:
        bad.append(f"operation count {len(n)}")
    return bad


def _agent_schema_violations(old: dict, new: dict) -> list[str]:
    bad = []
    if old.get("x-contract", {}).get("version") != "1.0.0" or new.get("x-contract", {}).get("version") != "1.1.0":
        bad.append("agent x-contract.version")
    if not set(old["$defs"]) <= set(new["$defs"]):
        bad.append(f"baseline $defs removed: {sorted(set(old['$defs']) - set(new['$defs']))}")
    if set(new["$defs"]) - set(old["$defs"]) != AGENT_1_1_0_DEFS:
        bad.append(f"new $defs: {sorted(set(new['$defs']) - set(old['$defs']))}")
    return bad


def test_delta_is_exactly_the_pinned_files():
    changed = set(_git("diff", "--name-only", BASELINE, "HEAD", "--", "contracts/").split())
    assert changed == PINNED | set(O_OD2_AMENDMENT) | set(CR002_NATIVE) | set(NATIVE_1_6_0) | set(TRANSCRIPT_1_0) \
        | set(AGENT_1_1_0) | set(NATIVE_1_7_0)
    # exact content, independent of the F-owned pin files; later dicts supersede the amended entries of earlier ones
    for path, digest in DIGESTS.items():
        assert hashlib.sha256((REPO_ROOT / path).read_bytes()).hexdigest() == digest, path
    assert _delta_violations(changed, {p: (REPO_ROOT / p).read_bytes() for p in DIGESTS}) == []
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
    assert cap["schemas"]["blueberry.domain"] == "1.2.0"   # native 1.7.0, S-W06-1 (was 1.1.0)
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
    # P-1 is still the only new non-Agent operation; the accepted Agent 1.1.0 delta adds exactly four (C2 + CP-K6)
    assert set(n) - set(o) == {"createAccountExportDownloadIntent"} | set(AGENT_1_1_0_OPS) and set(o) <= set(n)
    assert all(n[k] == v for k, v in AGENT_1_1_0_OPS.items())          # each at its exact path and method
    assert all(n[k] == o[k] for k in o)                                 # no path/method of a 1.0 op moved
    assert old["info"]["version"] == new["info"]["version"] == "1.0.0"
    assert len(n) == 60 + len(AGENT_1_1_0_OPS)
    assert _ops_violations(old, new) == []


def test_agent_schema_is_additive_1_1_0(baseline_dir):
    old = json.loads((baseline_dir / "schemas/agent.v1.json").read_text())
    new = json.loads((REPO_ROOT / "contracts/v1/schemas/agent.v1.json").read_text())
    assert _agent_schema_violations(old, new) == []


# ---- negative controls (PH04-AB-INT03): unauthorized contract changes still fail the same guard functions
def _live_delta():
    changed = set(_git("diff", "--name-only", BASELINE, "HEAD", "--", "contracts/").split())
    return changed, {p: (REPO_ROOT / p).read_bytes() for p in DIGESTS}


@pytest.mark.parametrize("mutation", ["extra_file", "edit_agent_schema", "edit_agent_example", "edit_spec",
                                      "edit_openapi", "edit_cr002", "edit_od2", "drop_agent_file"])
def test_negative_control_unauthorized_file_change_fails(mutation):
    changed, content = _live_delta()
    target = {"edit_agent_schema": "contracts/v1/schemas/agent.v1.json",
              "edit_agent_example": "contracts/v1/examples/valid/agent-local-action.json",
              "edit_spec": "contracts/v1/SPEC.md", "edit_openapi": "contracts/v1/openapi/blueberry-api.v1.yaml",
              "edit_cr002": "contracts/v1/schemas/native/runtime.v1.json",
              "edit_od2": "contracts/v1/policy/state-machines.v1.json"}.get(mutation)
    if mutation == "extra_file":
        changed = changed | {"contracts/v1/schemas/agent-extra.v1.json"}
    elif mutation == "drop_agent_file":
        changed = changed - {"contracts/v1/examples/invalid/agent-local-action-unknown-confirmation.json"}
    else:
        content = dict(content, **{target: content[target] + b"\n"})
    assert _delta_violations(changed, content), mutation


@pytest.mark.parametrize("mutation", ["extra_op", "move_agent_op", "drop_agent_op", "drop_1_0_op", "move_1_0_op",
                                      "bump_info_version"])
def test_negative_control_unauthorized_operation_change_fails(mutation, baseline_dir):
    import copy
    old = yaml.safe_load((baseline_dir / "openapi/blueberry-api.v1.yaml").read_text())
    new = copy.deepcopy(yaml.safe_load((REPO_ROOT / "contracts/v1/openapi/blueberry-api.v1.yaml").read_text()))
    if mutation == "extra_op":
        new["paths"]["/agent/local-actions/{action_id}/cancel"] = {"post": {"operationId": "cancelLocalAction"}}
    elif mutation == "move_agent_op":
        new["paths"]["/agent/proposals/{proposal_id}/undo"] = new["paths"].pop("/agent/proposals/{proposal_id}/revert")
    elif mutation == "drop_agent_op":
        new["paths"]["/agent/local-actions/{action_id}"].pop("get")
    elif mutation == "drop_1_0_op":
        first = next(iter(_ops(old).values()))
        new["paths"][first[0]].pop(first[1])
    elif mutation == "move_1_0_op":
        k, (p, m) = next(iter(_ops(old).items()))
        new["paths"].setdefault(p + "-moved", {})[m] = new["paths"][p].pop(m)
    else:
        new["info"]["version"] = "1.1.0"
    assert _ops_violations(old, new), mutation


@pytest.mark.parametrize("mutation", ["remove_baseline_def", "extra_def", "drop_new_def", "version"])
def test_negative_control_non_additive_agent_schema_fails(mutation, baseline_dir):
    import copy
    old = json.loads((baseline_dir / "schemas/agent.v1.json").read_text())
    new = copy.deepcopy(json.loads((REPO_ROOT / "contracts/v1/schemas/agent.v1.json").read_text()))
    if mutation == "remove_baseline_def":
        new["$defs"].pop(next(iter(old["$defs"])))
    elif mutation == "extra_def":
        new["$defs"]["UnreviewedDef"] = {"type": "object"}
    elif mutation == "drop_new_def":
        new["$defs"].pop("LocalActionAck")
    else:
        new["x-contract"]["version"] = "1.2.0"
    assert _agent_schema_violations(old, new), mutation


def test_native_1_6_0_operation_table_is_additive():
    ops = json.loads((REPO_ROOT / "contracts/v1/schemas/native/operations.v1.json").read_text())
    assert ops["x-contract"]["version"] == "1.2.0"
    assert {k: sorted(v.get("operations", {})) for k, v in ops["x-operations"].items()} == NATIVE_OPERATIONS_1_6_0


# ---- Native 1.7.0 (BB-PRODUCT-ADMISSION-QA03): additive scope of the admitted delta, and its negative controls
import re  # noqa: E402

_C_DECL = re.compile(r"\b(bbf_[a-z0-9_]+)\s*\(")
_C_STRUCT = re.compile(r"\}\s*(bbf_[a-z0-9_]+)\s*;")


def _promoted(path: str) -> bytes:
    return subprocess.run(["git", "-C", str(REPO_ROOT), "show", f"{NATIVE_1_6_0_PROMOTED}:{path}"], check=True,
                          capture_output=True).stdout


def _strip_c_comments(src: str) -> str:
    return re.sub(r"/\*.*?\*/|//[^\n]*", "", src, flags=re.S)


def _native_1_7_0_header_violations(path: str, src: str) -> list[str]:
    code = _strip_c_comments(src)
    funcs = {m for m in _C_DECL.findall(code) if not m.isupper()}
    structs = set(_C_STRUCT.findall(code))
    bad = []
    if funcs != NATIVE_1_7_0_FUNCTIONS[path]:
        bad.append(f"{path}: functions {sorted(funcs ^ NATIVE_1_7_0_FUNCTIONS[path])}")
    if structs != NATIVE_1_7_0_STRUCTS[path]:
        bad.append(f"{path}: structs {sorted(structs ^ NATIVE_1_7_0_STRUCTS[path])}")
    return bad


def _domain_1_2_0_violations(old: dict, new: dict) -> list[str]:
    bad = []
    if old["x-contract"]["version"] != "1.1.0" or new["x-contract"]["version"] != "1.2.0":
        bad.append("domain x-contract.version")
    if set(old) != set(new) or any(old[k] != new[k] for k in old if k not in ("$defs", "x-contract")):
        bad.append("domain top level changed")
    if {k: v for k, v in old["x-contract"].items() if k != "version"} != \
            {k: v for k, v in new["x-contract"].items() if k != "version"}:
        bad.append("domain x-contract changed beyond version")
    if set(old["$defs"]) != set(new["$defs"]):
        bad.append(f"domain $defs set changed: {sorted(set(old['$defs']) ^ set(new['$defs']))}")
    for k in set(old["$defs"]) & set(new["$defs"]):
        if k != "PlanData" and old["$defs"][k] != new["$defs"][k]:
            bad.append(f"domain $def changed: {k}")
    op, np_ = old["$defs"].get("PlanData", {}), new["$defs"].get("PlanData", {})
    if {k: v for k, v in op.items() if k != "properties"} != {k: v for k, v in np_.items() if k != "properties"}:
        bad.append("PlanData changed beyond properties (required / additionalProperties)")
    oprops, nprops = op.get("properties", {}), np_.get("properties", {})
    if any(oprops[k] != nprops.get(k) for k in oprops):
        bad.append("PlanData existing member changed or removed")
    added = set(nprops) - set(oprops)
    if added != NATIVE_1_7_0_PLAN_MEMBERS:
        bad.append(f"PlanData added members {sorted(added)}")
    bad += [f"PlanData.{k} not x-since 1.2.0" for k in sorted(added) if nprops[k].get("x-since") != "1.2.0"]
    bad += [f"PlanData.{k} required" for k in sorted(added) if k in np_.get("required", [])]
    return bad


def _compat_1_1_0_violations(old: dict, new: dict) -> list[str]:
    bad = []
    if old["x-contract"]["version"] != "1.0.0" or new["x-contract"]["version"] != "1.1.0":
        bad.append("compat x-contract.version")
    if set(old) != set(new) or any(old[k] != new[k] for k in old if k not in ("extensible_enums", "x-contract")):
        bad.append("compat top level changed")
    oe, ne = old["extensible_enums"], new["extensible_enums"]
    bad += [f"compat enum removed or changed: {e.get('pointer')}" for e in oe if e not in ne]
    added = [e for e in ne if e not in oe]
    if {e["pointer"] for e in added} != NATIVE_1_7_0_COMPAT_ENUMS or len(added) != len(NATIVE_1_7_0_COMPAT_ENUMS):
        bad.append(f"compat added enums {sorted(e.get('pointer') for e in added)}")
    return bad


def test_native_1_7_0_headers_are_exact_admitted_mirrors():
    for path in NATIVE_1_7_0_FUNCTIONS:
        mirror = (REPO_ROOT / path).read_bytes()
        assert mirror == (REPO_ROOT / "include" / "bbf" / pathlib.Path(path).name).read_bytes(), path
        assert _native_1_7_0_header_violations(path, mirror.decode("utf-8")) == []
    hdr = (REPO_ROOT / "include/bbf/bbf_contract.h").read_text()
    assert '#define BBF_CONTRACT_VERSION "1.7.0"' in hdr and re.search(r"#define BBF_CONTRACT_VERSION_MINOR 7\b", hdr)


def test_native_1_7_0_domain_and_compat_are_additive():
    for path, check in (("contracts/v1/schemas/domain.v1.json", _domain_1_2_0_violations),
                        ("contracts/v1/policy/compat.v1.json", _compat_1_1_0_violations)):
        old = json.loads(_promoted(path))
        new = json.loads((REPO_ROOT / path).read_text())
        assert check(old, new) == [], path
    oi = json.loads(_promoted("contracts/v1/examples/index.json"))["examples"]
    ni = json.loads((REPO_ROOT / "contracts/v1/examples/index.json").read_text())["examples"]
    assert all(e in ni for e in oi)
    assert {e["file"] for e in ni if e not in oi} == {p.split("examples/", 1)[1] for p in NATIVE_1_7_0
                                                      if "/examples/" in p and not p.endswith("index.json")}


def test_native_1_7_0_unchanged_contract_surfaces():
    for path in ("contracts/v1/openapi/blueberry-api.v1.yaml", "contracts/v1/schemas/agent.v1.json",
                 "contracts/v1/schemas/native/operations.v1.json"):
        assert (REPO_ROOT / path).read_bytes() == _promoted(path), path


@pytest.mark.parametrize("mutation", ["edit_mirror", "edit_research_mirror", "edit_domain", "edit_compat",
                                      "edit_examples_index", "edit_plan_example", "edit_compat_cases",
                                      "revert_domain_to_1_6_0", "drop_new_example", "extra_native_header"])
def test_negative_control_native_1_7_0_file_change_fails(mutation):
    changed, content = _live_delta()
    target = {"edit_mirror": "contracts/v1/native/bbf_content_batch.h",
              "edit_research_mirror": "contracts/v1/native/bbf_storage_research.h",
              "edit_domain": "contracts/v1/schemas/domain.v1.json", "edit_compat": "contracts/v1/policy/compat.v1.json",
              "edit_examples_index": "contracts/v1/examples/index.json",
              "edit_plan_example": "contracts/v1/examples/valid/entity-plan-builder.json",
              "edit_compat_cases": "contracts/v1/fixtures/compat/cases.json"}.get(mutation)
    if mutation == "revert_domain_to_1_6_0":
        content = dict(content, **{"contracts/v1/schemas/domain.v1.json": _promoted("contracts/v1/schemas/domain.v1.json")})
    elif mutation == "drop_new_example":
        changed = changed - {"contracts/v1/examples/invalid/entity-plan-blocked-span.json"}
    elif mutation == "extra_native_header":
        changed = changed | {"contracts/v1/native/bbf_storage_unadmitted.h"}
    else:
        content = dict(content, **{target: content[target] + b"\n"})
    assert _delta_violations(changed, content), mutation


@pytest.mark.parametrize("mutation", ["extra_function", "dropped_function", "renamed_function", "extra_struct"])
def test_negative_control_native_1_7_0_abi_change_fails(mutation):
    path = "contracts/v1/native/bbf_content_batch.h"
    src = (REPO_ROOT / path).read_text()
    if mutation == "extra_function":
        src += "\nBBF_API int bbf_plan_unapprove(bbf_ctx *ctx, const char *plan_id);\n"
    elif mutation == "dropped_function":
        src = re.sub(r"\bbbf_board_digest\s*\(", "bbf_board_digest_removed_(", src)
    elif mutation == "renamed_function":
        src = re.sub(r"\bbbf_plan_approve\s*\(", "bbf_plan_approve_v2(", src)
    else:
        src += "\ntypedef struct bbf_batch_extra { int x; } bbf_batch_extra;\n"
    assert _native_1_7_0_header_violations(path, src), mutation


@pytest.mark.parametrize("mutation", ["extra_def", "removed_def", "changed_def", "extra_plan_member", "required_member",
                                      "existing_member_changed", "wrong_since", "version_1_3_0", "plan_closed_changed"])
def test_negative_control_non_additive_domain_fails(mutation):
    import copy
    old = json.loads(_promoted("contracts/v1/schemas/domain.v1.json"))
    new = copy.deepcopy(json.loads((REPO_ROOT / "contracts/v1/schemas/domain.v1.json").read_text()))
    plan = new["$defs"]["PlanData"]
    if mutation == "extra_def":
        new["$defs"]["ResearchRecord"] = {"type": "object"}
    elif mutation == "removed_def":
        new["$defs"].pop(next(k for k in new["$defs"] if k != "PlanData"))
    elif mutation == "changed_def":
        k = next(k for k in new["$defs"] if k != "PlanData")
        new["$defs"][k]["description"] = "changed"
    elif mutation == "extra_plan_member":
        plan["properties"]["auto_publish"] = {"type": "boolean", "x-since": "1.2.0"}
    elif mutation == "required_member":
        plan.setdefault("required", []).append("horizon_kind")
    elif mutation == "existing_member_changed":
        plan["properties"]["title"] = {"type": "string"}
    elif mutation == "wrong_since":
        plan["properties"]["item_format"]["x-since"] = "1.1.0"
    elif mutation == "version_1_3_0":
        new["x-contract"]["version"] = "1.3.0"
    else:
        plan["additionalProperties"] = not plan.get("additionalProperties", False)
    assert _domain_1_2_0_violations(old, new), mutation


@pytest.mark.parametrize("mutation", ["removed_enum", "changed_enum", "extra_enum", "version"])
def test_negative_control_non_additive_compat_fails(mutation):
    import copy
    old = json.loads(_promoted("contracts/v1/policy/compat.v1.json"))
    new = copy.deepcopy(json.loads((REPO_ROOT / "contracts/v1/policy/compat.v1.json").read_text()))
    if mutation == "removed_enum":
        new["extensible_enums"].pop(0)
    elif mutation == "changed_enum":
        new["extensible_enums"][0]["fallback"] = "changed"
    elif mutation == "extra_enum":
        new["extensible_enums"].append({"pointer": "domain.v1.json#/$defs/PlanData/properties/item_format", "fallback": "x"})
    else:
        new["x-contract"]["version"] = "1.2.0"
    assert _compat_1_1_0_violations(old, new), mutation
