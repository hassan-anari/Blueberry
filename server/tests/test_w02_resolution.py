"""PH03-W02-I02-R01 B-1: native conflict resolution and the server agree (QA02 QP-01 / SQ-01).

A native resolution (keep_local / merged) is pushed as an ordinary update based on the remote revision; the server applies
it through domain.apply_op -> stage_policy.check_content_op. Native refuses, before any write, every resolution the server
would refuse, and the server accepts every resolution native writes.

  RS-VEC   shared resolution vectors (tests/storage/fixtures/content_resolution_vectors.json, also run natively against
           bb_stage_resolution_gate): every row equals stage_policy.resolution_gate; the file is fresh
  RS-AGREE for every (remote, local, resolved): native "ok" (resolved != remote) => check_content_op accepts the update;
           check_content_op refusal => native refuses (a resolution never queues an op the server rejects)
  RS-PUSH  real PostgreSQL: the resolution op of an accepted native resolution (local stage kept, client edge from the
           remote stage) is accepted; the QA SQ-01 third-stage op and a non-representable op are rejected, nothing written
The pre-existing content_stage_vectors.json (1690 gate rows) is unchanged and still checked by test_w02_stage_policy."""
from __future__ import annotations

import hashlib
import json
import pathlib

from blueberry_server import stage_policy
from helpers import new_id, op_create, op_update
from test_w02_stage_policy import _counts, _cd, _ok, _push, _rejected, _setup, _walk

ROOT = pathlib.Path(__file__).resolve().parents[2]
VECTORS = ROOT / "tests" / "storage" / "fixtures" / "content_resolution_vectors.json"
POLICY = ROOT / "contracts" / "v1" / "policy" / "state-machines.v1.json"


def _rows():
    v = json.loads(VECTORS.read_bytes())
    assert hashlib.sha256(POLICY.read_bytes()).hexdigest() == v["policy_sha256"], "regenerate content_resolution_vectors.json"
    return v["resolution"]


def test_resolution_vectors_parity():
    rows = _rows()
    bad = [r for r in rows if stage_policy.resolution_gate(r[0], r[1], r[2], bool(r[3])) != r[4]]
    print(f"EVIDENCE RS-VEC resolution vectors: {len(rows)} rows, {len(bad)} mismatches")
    assert len(rows) == 4732 and not bad, bad[:5]


def test_resolution_native_server_agree():
    accepted = refused = 0
    for remote, local, resolved, linked, reason in _rows():
        if not linked or remote == resolved:
            continue
        server = stage_policy.check_content_op("update", {"stage": remote}, {"stage": resolved})
        if reason == "ok":
            accepted += 1
            assert server is None, (remote, local, resolved, server)
        if server is not None and resolved in stage_policy._machine()[0] and remote in stage_policy._machine()[0]:
            refused += 1
            assert reason != "ok", (remote, local, resolved)
    print(f"EVIDENCE RS-AGREE native-ok rows accepted by the server: {accepted}; server-refused rows refused natively: {refused}")
    assert accepted > 0 and refused > 0


def test_resolution_ops_on_server(api, owner_engine):
    u, ws, b = _setup(api)
    # RS-PUSH-1: both sides draft; QA SQ-01 resolution document review (third stage) -> rejected, nothing written
    cid = new_id()
    r = _ok(api, u, ws, b, op_create("content_item", cid, _cd("c", "draft")))
    r = _ok(api, u, ws, b, op_update("content_item", cid, r[0], r[1], {**_cd("c", "draft"), "tags": ["x"]}))  # the remote side
    before = _counts(owner_engine)
    res = _push(api, u, ws, b, [op_update("content_item", cid, r[0], r[1], _cd("mine", "review"))])[0]
    _rejected(res, "not_an_edge")
    assert _counts(owner_engine) == before
    # RS-PUSH-2: local side scripting, remote draft: the native keep_local op (scripting, based on remote) is accepted
    res = _push(api, u, ws, b, [op_update("content_item", cid, r[0], r[1], {**_cd("mine", "scripting"), "tags": ["x"]})])[0]
    assert res["status"] == "accepted", res
    # RS-PUSH-3: remote moved to editing, local kept draft: editing -> draft is not representable -> rejected
    cid2 = new_id()
    r2 = _ok(api, u, ws, b, op_create("content_item", cid2, _cd("d", "draft")))
    r2 = _walk(api, u, ws, b, cid2, r2, "d", ["scripting", "pre_production", "filming", "editing"])
    before = _counts(owner_engine)
    res = _push(api, u, ws, b, [op_update("content_item", cid2, r2[0], r2[1], _cd("mine", "draft"))])[0]
    _rejected(res, "not_an_edge")
    assert _counts(owner_engine) == before
    print("EVIDENCE RS-PUSH third stage rejected, keep-local edge accepted, non-representable rejected")
