"""Cross-module deletion hooks run inside the deleting transaction (retrieval denied before acknowledgement)."""
from __future__ import annotations

from .. import db


def before_conversation_purge(conn, conv) -> None:
    from . import artifacts, memory
    memory.on_conversation_deleted(conn, conv["id"], str(conv["account_id"]))
    db.exec_(conn, "DELETE FROM agent_summaries WHERE conversation_id=:c", c=conv["id"])
    # pending proposals of the conversation can no longer be approved
    db.exec_(conn, "UPDATE agent_proposals SET state='expired', decided_at=now() WHERE conversation_id=:c AND "
                   "state='pending'", c=conv["id"])
    artifacts.on_conversation_deleted(conn, conv)
