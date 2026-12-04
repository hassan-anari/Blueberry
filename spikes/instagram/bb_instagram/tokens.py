"""Token storage interface with encryption at rest (Fernet / AES-128-CBC + HMAC).

Production target: PostgreSQL table with KMS-wrapped data key. This spike uses
SQLite so tests run without services. Tokens are never logged and never sent
to the desktop client.
"""
from __future__ import annotations

import sqlite3
from typing import Protocol

from cryptography.fernet import Fernet, InvalidToken

from .oauth import TokenGrant


class TokenStore(Protocol):
    def put(self, workspace_id: str, grant: TokenGrant) -> None: ...
    def get(self, workspace_id: str, ig_user_id: str) -> TokenGrant | None: ...
    def revoke(self, workspace_id: str, ig_user_id: str, reason: str) -> None: ...
    def status(self, workspace_id: str, ig_user_id: str) -> str: ...


class EncryptedSqliteTokenStore:
    def __init__(self, conn: sqlite3.Connection, key: bytes) -> None:
        self.db = conn
        self.f = Fernet(key)
        self.db.execute("""CREATE TABLE IF NOT EXISTS oauth_grant(
            workspace_id TEXT NOT NULL, ig_user_id TEXT NOT NULL,
            token_ct BLOB, issued_at REAL, expires_at REAL, scopes TEXT,
            status TEXT NOT NULL DEFAULT 'ACTIVE', status_reason TEXT,
            PRIMARY KEY(workspace_id, ig_user_id))""")

    def put(self, workspace_id: str, grant: TokenGrant) -> None:
        ct = self.f.encrypt(grant.access_token.encode())
        self.db.execute("""INSERT INTO oauth_grant VALUES(?,?,?,?,?,?, 'ACTIVE', NULL)
            ON CONFLICT(workspace_id, ig_user_id) DO UPDATE SET token_ct=excluded.token_ct,
            issued_at=excluded.issued_at, expires_at=excluded.expires_at, scopes=excluded.scopes,
            status='ACTIVE', status_reason=NULL""",
                        (workspace_id, grant.ig_user_id, ct, grant.issued_at, grant.expires_at,
                         ",".join(sorted(grant.scopes))))
        self.db.commit()

    def get(self, workspace_id: str, ig_user_id: str) -> TokenGrant | None:
        row = self.db.execute("""SELECT token_ct, issued_at, expires_at, scopes, status FROM oauth_grant
            WHERE workspace_id=? AND ig_user_id=?""", (workspace_id, ig_user_id)).fetchone()
        if not row or row[4] != "ACTIVE":
            return None
        try:
            tok = self.f.decrypt(row[0]).decode()
        except InvalidToken:
            return None
        return TokenGrant(ig_user_id, tok, row[1], row[2], frozenset(filter(None, row[3].split(","))))

    def revoke(self, workspace_id: str, ig_user_id: str, reason: str) -> None:
        self.db.execute("""UPDATE oauth_grant SET token_ct=NULL, status='REVOKED', status_reason=?
            WHERE workspace_id=? AND ig_user_id=?""", (reason, workspace_id, ig_user_id))
        self.db.commit()

    def status(self, workspace_id: str, ig_user_id: str) -> str:
        row = self.db.execute("SELECT status FROM oauth_grant WHERE workspace_id=? AND ig_user_id=?",
                              (workspace_id, ig_user_id)).fetchone()
        return row[0] if row else "DISCONNECTED"
