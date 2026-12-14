"""PH04-AB-INT02 (IP-5): merge of the two forward-only lines that both start at 0006.

- Content Domain (PH03-W02-I01, PR #103): 0006 -> 0007_revision_provenance.
- Phase 04 Agent (PH04-K02 / AB-M1, PR #67): 0006 -> ag01 .. ag06.

No schema change. One head, so `alembic upgrade head` works from any point of either line (empty, 0005, 0006, 0007
only, ag06 only). Forward-only like every revision: downgrade refused, alembic_version unchanged. Not named 0*: the
Content Domain pins the Foundation + 0007 file set by that pattern (test_qa_w02_r01r02 QS-07).

Revision ID: mg01
Revises: 0007, ag06
"""
revision = "mg01"
down_revision = ("0007", "ag06")
branch_labels = None
depends_on = None


def upgrade():
    pass


def downgrade():
    raise NotImplementedError("forward-only migrations")
