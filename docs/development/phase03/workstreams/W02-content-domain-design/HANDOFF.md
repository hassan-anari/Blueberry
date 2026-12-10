# PH03-W02-D Content Domain and Workflow Architecture — HANDOFF

**Status: READY-FOR-CONTENT-DOMAIN-OWNER-REVIEW.** Documentation-only design. No production code, contract/ABI/
schema/migration adoption, deployment, provider call, engine activation, merge or force-push.

## Identities

| Item | Value |
|---|---|
| Frozen input | PR #73 head `3a6f727549b68f83761636c81ce604496cc95084` (W01 executable `506236ad3c68`) |
| Other refs read | Agent bridge M1 `origin/phase04/agent-bridge-m1` @ `1affa09466d23af56c16e9f78b85c805f3c37fe0`; agent backend `origin/phase04/agent-backend` @ `10b923187588d2fb2f83e3db24bdaf9d96291f58`; issues #60, #71 (read 2026-12-10) |
| Branch | `phase03/content-domain-design`, created from remote `phase03/content-workspace` = `3a6f727` |
| Draft PR | #78 → `phase03/content-workspace` — https://github.com/hassan-anari/Blueberry/pull/78 |
| Publication path | GitHub remote MCP server (`push_files`); each checkpoint = one remote commit, verified with `git ls-remote` |

## Checkpoints (remote, verified)

| cp | Remote SHA | Content |
|---|---|---|
| branch | `3a6f727` | created from base |
| cp1 | `ef09806db5f0bc3d2d4e29f37f32fde5ef720860` | PRODUCT_WORKFLOW, CONTENT_DOMAIN, HANDOFF skeleton |
| cp2 | `89b6ab21cbcccd2c332ba14188ef91e098c80026` | REVISION_AND_UNDO, PERMISSIONS_AND_OFFLINE, PLANNING_IMPLEMENTATION_PLAN |
| cp3 | `f18908c1ee64f19c6873809a8be019f7aa562f41` | INTERFACE_REVIEW, OWNER_DECISIONS, ACCEPTANCE_MATRIX |
| final | recorded in the PR description (a commit cannot carry its own SHA) | this HANDOFF, EVIDENCE_SHA256.txt |

## Package

| File | Content |
|---|---|
| PRODUCT_WORKFLOW.md | identity rule; 13-step journey table; scenarios 1–3 |
| CONTENT_DOMAIN.md | REQ-W01-01 evaluator + D-01..D-03; REQ-W01-02/03 model (V1 vs later) |
| REVISION_AND_UNDO.md | REQ-W01-04 R-01; compare/restore/undo; reconciliation with CP-K6 revert |
| PERMISSIONS_AND_OFFLINE.md | REQ-W01-05 Contributor mapping; P-01/P-02 authority |
| PLANNING_IMPLEMENTATION_PLAN.md | PLAN-02/03 prerequisites, slices, sequence S1–S8, PLAN-05/engine dependencies |
| INTERFACE_REVIEW.md | findings F-*, all candidate deltas, Agent integration and manual twins |
| ACCEPTANCE_MATRIX.md | A (this task) / B (implementation) |
| OWNER_DECISIONS.md | 23 decisions with recommendations |
| HANDOFF.md | this file |

## Key findings for the owner

1. Stage edges are not enforced anywhere (native writers, server `apply_op`, Agent proposal apply/revert) — F-CD-02, F-RU-02.
2. No consistent path to `approved` exists (approval on R, stage write makes R+1 → stale) — F-CD-01; `stage=approved`
   can persist on an unapproved head — F-CD-03.
3. Historical payloads already exist in `entity_revision`; REQ-W01-04 is a read, not a new revision system.
4. Server revert restores whole documents against the current head (can undo later user edits) — F-RU-01.
5. "Contributor" maps to `editor`; no new role; enforcement belongs in storage (P-01), not only UI.

## Verification (documentation task)

- Reference check: 25 of 26 repository paths cited in the package resolve at their stated ref; the remaining one is the
  proposed fixture `content_stage_vectors.json` (intentionally absent). Report in the separate evidence artifact.
- Input digests: `state-machines.v1.json` sha256 `a1fa5d3e…a8c2db` equals P03-D-27.
- No build or CI run: documentation-only, none required (task §9). CI: NOT RUN (`[skip ci]` commits).

## Not done / out of scope

No implementation, no deltas adopted, no layout or design-system change, no M1/M1b change, no engine activation, no merge.

## Next action

Owner review of PR #78 and decisions OD-CD-*, OD-RU-*, OD-PO-*, OD-PL-*, OD-AG-01. Then implementation tasks S1–S8
(PLANNING_IMPLEMENTATION_PLAN §5), native deltas joining one coordinated native minor after combined 1.5.0 (#71).
