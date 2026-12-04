import json
import os

import pytest

from bb_instagram.upload import UploadError, UploadStore, signed_media_url, verify_media_url
from bb_instagram.webhooks import (SignatureError, WebhookInbox, normalize, sign, verify_handshake,
                                   verify_signature)

from .conftest import FIXTURES

SECRET = "app_secret_for_tests"


def load(name):
    with open(os.path.join(FIXTURES, "webhooks", name), "rb") as f:
        return f.read()


def test_handshake():
    assert verify_handshake({"hub.mode": "subscribe", "hub.verify_token": "t", "hub.challenge": "42"}, "t") == "42"
    assert verify_handshake({"hub.mode": "subscribe", "hub.verify_token": "x", "hub.challenge": "42"}, "t") is None
    assert verify_handshake({"hub.mode": "subscribe", "hub.verify_token": "", "hub.challenge": "1"}, "") is None


def test_signature_valid_invalid_and_tampered():
    raw = load("comment.json")
    verify_signature(SECRET, raw, sign(SECRET, raw))
    with pytest.raises(SignatureError):
        verify_signature(SECRET, raw, None)
    with pytest.raises(SignatureError):
        verify_signature(SECRET, raw, "sha256=" + "0" * 64)
    with pytest.raises(SignatureError):
        verify_signature(SECRET, raw + b" ", sign(SECRET, raw))  # body altered after signing
    with pytest.raises(SignatureError):
        verify_signature("other", raw, sign(SECRET, raw))


def test_normalize_kinds():
    c = normalize(json.loads(load("comment.json")))
    assert c[0].kind == "comment" and c[0].media_id and c[0].dedupe_key == "comments:17865799348089039"
    m = normalize(json.loads(load("message.json")))
    assert m[0].kind == "message" and m[0].actor_id == "555000111" and m[0].occurred_at == 1800000000
    assert normalize(json.loads(load("echo.json")))[0].kind == "echo"
    p = normalize(json.loads(load("postback.json")))[0]
    assert p.kind == "postback" and p.payload == "MENU_PRICES"
    assert normalize({"object": "page", "entry": []}) == []


def test_duplicate_delivery_dedup(db):
    inbox = WebhookInbox(db)
    body = json.loads(load("comment.json"))
    assert inbox.ingest(normalize(body)) == (1, 0)
    assert inbox.ingest(normalize(body)) == (0, 1)       # Meta retry
    assert inbox.ingest(normalize(body)) == (0, 1)
    assert len(inbox.pending()) == 1


def test_retry_then_dead_letter(db):
    inbox = WebhookInbox(db)
    inbox.ingest(normalize(json.loads(load("message.json"))))
    k = inbox.pending()[0][0]
    for _ in range(5):
        inbox.mark(k, "RETRY", "boom")
    assert db.execute("SELECT state FROM webhook_event").fetchone()[0] == "DEAD"


def test_fastapi_receiver():
    pytest.importorskip("fastapi")
    import sqlite3
    db = sqlite3.connect(":memory:", check_same_thread=False)
    from fastapi.testclient import TestClient
    from bb_instagram.webhooks import create_app
    app = create_app(SECRET, "verify", WebhookInbox(db))
    tc = TestClient(app)
    assert tc.get("/webhooks/instagram", params={"hub.mode": "subscribe", "hub.verify_token": "verify",
                                                 "hub.challenge": "c1"}).text == "c1"
    assert tc.get("/webhooks/instagram", params={"hub.mode": "subscribe", "hub.verify_token": "no",
                                                 "hub.challenge": "c1"}).status_code == 403
    raw = load("comment.json")
    r = tc.post("/webhooks/instagram", content=raw, headers={"X-Hub-Signature-256": sign(SECRET, raw)})
    assert r.status_code == 200 and r.json() == {"accepted": 1, "duplicates": 0}
    r = tc.post("/webhooks/instagram", content=raw, headers={"X-Hub-Signature-256": sign(SECRET, raw)})
    assert r.json() == {"accepted": 0, "duplicates": 1}
    assert tc.post("/webhooks/instagram", content=raw, headers={"X-Hub-Signature-256": "sha256=00"}).status_code == 401


# ------------------------------------------------------------------ upload
def _sha(b):
    import hashlib
    return hashlib.sha256(b).hexdigest()


def test_resumable_upload_with_interruption(db, clock, tmp_path):
    data = os.urandom(3 * 1024 * 1024 + 17)
    st = UploadStore(db, tmp_path, clock)
    s = st.open("ws", "rev1", _sha(data), len(data))
    ack = st.put_chunk(s.session_id, 0, data[:1_000_000])
    # client crashes; reopening the same revision+hash returns the same session and offset
    s2 = st.open("ws", "rev1", _sha(data), len(data))
    assert s2.session_id == s.session_id and s2.acknowledged == ack
    with pytest.raises(UploadError):
        st.put_chunk(s.session_id, ack + 10, b"x")   # gap rejected
    assert st.put_chunk(s.session_id, 0, data[:1_000_000]) == ack   # retransmit is harmless
    off = ack
    while off < len(data):
        off = st.put_chunk(s.session_id, off, data[off:off + 1_000_000])
    key = st.finalize(s.session_id)
    assert key == _sha(data) and st.is_durable(key)
    assert st.finalize(s.session_id) == key   # idempotent


def test_partial_write_tail_discarded(db, clock, tmp_path):
    data = b"a" * 100 + b"b" * 100
    st = UploadStore(db, tmp_path, clock)
    s = st.open("ws", "r", _sha(data), len(data))
    st.put_chunk(s.session_id, 0, data[:100])
    # simulate crash that left extra unacknowledged bytes in the part file
    with open(tmp_path / f"{s.session_id}.part", "ab") as f:
        f.write(b"GARBAGE")
    st.put_chunk(s.session_id, 100, data[100:])
    assert st.finalize(s.session_id) == _sha(data)


def test_hash_mismatch_never_durable(db, clock, tmp_path):
    st = UploadStore(db, tmp_path, clock)
    s = st.open("ws", "r", _sha(b"approved"), 8)
    st.put_chunk(s.session_id, 0, b"tampered")
    with pytest.raises(UploadError):
        st.finalize(s.session_id)
    assert not st.is_durable(_sha(b"approved"))
    assert st.status(s.session_id).state == "FAILED"


def test_incomplete_upload_not_final(db, clock, tmp_path):
    st = UploadStore(db, tmp_path, clock)
    s = st.open("ws", "r", _sha(b"abcd"), 4)
    st.put_chunk(s.session_id, 0, b"ab")
    with pytest.raises(UploadError):
        st.finalize(s.session_id)


def test_session_expiry(db, clock, tmp_path):
    st = UploadStore(db, tmp_path, clock, session_ttl=10)
    s = st.open("ws", "r", _sha(b"abcd"), 4)
    clock.advance(11)
    with pytest.raises(UploadError):
        st.put_chunk(s.session_id, 0, b"ab")


def test_signed_media_url(clock):
    k = b"m" * 32
    exp = int(clock.now()) + 3600
    url = signed_media_url("https://media.example", k, "abc", exp, "jpg")
    sig = url.split("sig=")[1]
    assert verify_media_url(k, "abc", exp, sig, clock.now())
    assert not verify_media_url(k, "abd", exp, sig, clock.now())
    assert not verify_media_url(k, "abc", exp, sig, exp + 1)
