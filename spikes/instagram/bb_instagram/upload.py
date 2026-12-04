"""Resumable desktop -> server upload of the FINAL approved asset, plus temporary
media storage exposed to Meta through short-lived signed URLs.

Instagram's publishing API pulls media from a public URL (image_url/video_url)
or accepts a resumable upload to rupload.facebook.com. Either way the final
asset must be durably on the server BEFORE the scheduled time, because the
desktop may be offline. This module models:

* Upload session bound to (workspace, content revision, expected sha256, size).
* Chunk PUT with offset; server acknowledges contiguous bytes only.
* Resume: client asks for acknowledged offset and continues from there.
* Finalize verifies total size and sha256 equal the APPROVED hash; otherwise the
  publication stays NOT_READY.
* Signed GET URL with expiry for Meta to fetch; TTL purge after publication.
"""
from __future__ import annotations

import hashlib
import hmac
import os
import sqlite3
import uuid
from dataclasses import dataclass
from pathlib import Path

from .clock import Clock

MAX_CHUNK = 8 * 1024 * 1024


class UploadError(ValueError):
    pass


@dataclass
class UploadStatus:
    session_id: str
    acknowledged: int
    size: int
    state: str  # OPEN | COMPLETE | FAILED | EXPIRED


class UploadStore:
    def __init__(self, conn: sqlite3.Connection, root: Path, clock: Clock, session_ttl: float = 7 * 86400):
        self.db, self.root, self.clock, self.ttl = conn, Path(root), clock, session_ttl
        self.root.mkdir(parents=True, exist_ok=True)
        self.db.execute("""CREATE TABLE IF NOT EXISTS upload_session(
            id TEXT PRIMARY KEY, workspace_id TEXT, content_revision_id TEXT, sha256 TEXT, size INTEGER,
            acknowledged INTEGER NOT NULL DEFAULT 0, state TEXT NOT NULL, created_at REAL,
            object_key TEXT, UNIQUE(workspace_id, content_revision_id, sha256))""")

    def open(self, workspace_id: str, content_revision_id: str, sha256: str, size: int) -> UploadStatus:
        """Idempotent: reopening the same (revision, hash) returns the existing session."""
        row = self.db.execute("SELECT id FROM upload_session WHERE workspace_id=? AND content_revision_id=? "
                              "AND sha256=?", (workspace_id, content_revision_id, sha256)).fetchone()
        if row:
            return self.status(row[0])
        sid = str(uuid.uuid4())
        self.db.execute("INSERT INTO upload_session(id, workspace_id, content_revision_id, sha256, size, "
                        "state, created_at) VALUES(?,?,?,?,?, 'OPEN', ?)",
                        (sid, workspace_id, content_revision_id, sha256, size, self.clock.now()))
        self.db.commit()
        return self.status(sid)

    def _part(self, sid: str) -> Path:
        return self.root / f"{sid}.part"

    def status(self, sid: str) -> UploadStatus:
        r = self.db.execute("SELECT acknowledged, size, state, created_at FROM upload_session WHERE id=?",
                            (sid,)).fetchone()
        if not r:
            raise UploadError("unknown session")
        state = r[2]
        if state == "OPEN" and self.clock.now() - r[3] > self.ttl:
            state = "EXPIRED"
            self.db.execute("UPDATE upload_session SET state='EXPIRED' WHERE id=?", (sid,))
            self.db.commit()
        return UploadStatus(sid, r[0], r[1], state)

    def put_chunk(self, sid: str, offset: int, data: bytes) -> int:
        st = self.status(sid)
        if st.state != "OPEN":
            raise UploadError(f"session {st.state}")
        if len(data) > MAX_CHUNK:
            raise UploadError("chunk too large")
        if offset > st.acknowledged:
            raise UploadError(f"gap: expected offset {st.acknowledged}")
        if offset + len(data) > st.size:
            raise UploadError("exceeds declared size")
        if offset + len(data) <= st.acknowledged:
            return st.acknowledged  # duplicate retransmit: already have it
        p = self._part(sid)
        with open(p, "r+b" if p.exists() else "wb") as f:
            f.truncate(offset)  # discard any unacknowledged tail from a crashed write
            f.seek(offset)
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        new_ack = offset + len(data)
        self.db.execute("UPDATE upload_session SET acknowledged=? WHERE id=?", (new_ack, sid))
        self.db.commit()  # ack is durable only after data fsync
        return new_ack

    def finalize(self, sid: str) -> str:
        r = self.db.execute("SELECT sha256, size, acknowledged, state FROM upload_session WHERE id=?",
                            (sid,)).fetchone()
        if r[3] == "COMPLETE":
            return self.db.execute("SELECT object_key FROM upload_session WHERE id=?", (sid,)).fetchone()[0]
        if r[2] != r[1]:
            raise UploadError("incomplete upload")
        h = hashlib.sha256()
        with open(self._part(sid), "rb") as f:
            for blk in iter(lambda: f.read(1 << 20), b""):
                h.update(blk)
        if h.hexdigest() != r[0]:
            self.db.execute("UPDATE upload_session SET state='FAILED' WHERE id=?", (sid,))
            self.db.commit()
            raise UploadError("sha256 mismatch: asset differs from approved revision")
        key = f"{r[0]}"
        os.replace(self._part(sid), self.root / key)  # atomic publish of object
        self.db.execute("UPDATE upload_session SET state='COMPLETE', object_key=? WHERE id=?", (key, sid))
        self.db.commit()
        return key

    def is_durable(self, sha256: str) -> bool:
        return (self.root / sha256).exists()

    def purge(self, sha256: str) -> None:
        p = self.root / sha256
        if p.exists():
            p.unlink()


def signed_media_url(base_url: str, key: bytes, object_key: str, expires_at: int, ext: str) -> str:
    msg = f"{object_key}:{expires_at}".encode()
    sig = hmac.new(key, msg, hashlib.sha256).hexdigest()
    return f"{base_url.rstrip('/')}/media/{object_key}.{ext}?exp={expires_at}&sig={sig}"


def verify_media_url(key: bytes, object_key: str, expires_at: int, sig: str, now: float) -> bool:
    if now > expires_at:
        return False
    good = hmac.new(key, f"{object_key}:{expires_at}".encode(), hashlib.sha256).hexdigest()
    return hmac.compare_digest(good, sig)
