# PH03-W04-I01 — Coordinated native admission proposal, contract 1.6.0 (PREPARED, NOT ADMITTED)

**Status: engineering candidate + proposal for the native-contract owner. Nothing here admits anything.**
`BBF_CONTRACT_VERSION` stays "1.5.0", `BBF_STORAGE_SYNC_ABI` stays 1, `contracts/v1/native` is not touched, no admitted
signature changes. The version number 1.6.0 below is the proposed next minor; the number and the decision are the owner's.

## 1. What this candidate adds (isolated, opt-in)

| Id | Public form (candidate) | Wraps (unchanged) | Header | Stub |
|---|---|---|---|---|
| N-1..N-6 | `bbf_entity_revision_state`, `_revision_get_json`, `_history_ex_json`, `_head_check`, `_restore`, `_undo` | `bb_entity_*` | `include/bbf/bbf_storage_revision.h` (existing W02-I01 proposal, unchanged) | existing `bbf_storage_revision_stub.c` |
| N-7 | `bbf_content_stage_check_json(s, sc, id, base*, to, err)` | `bb_content_stage_check_json` | `include/bbf/bbf_content_policy.h` (new, opt-in) | `bbf_content_policy_stub.c` |
| N-8 | `bbf_content_stage_set(s, sc, id, base*, to, out*, op, err)` | `bb_content_stage_set` | idem | idem |
| N-9 | `bbf_content_approve(s, sc, id, displayed*, approver, out*, approval_id, op, err)` | `bb_content_approve` | idem | idem |
| N-10 | `bbf_content_create_staged(s, sc, data, to, out_id, out*, err)` | `bb_content_create_staged` | idem | idem |
| N-11 | `bbf_content_approval_state_json(s, sc, id, err)` | `bb_content_approval_state_json` | idem | idem |
| N-12 | `bbf_store_set_authority` (composition root only), `bbf_store_get_authority` (P-02 view JSON), `bbf_store_authority_reclaim_local` | `bb_store_set_authority`, `bb_store_authority_json`, `bb_store_authority_reclaim_local` | idem | idem |
| N-13 | `bbf_brief_duplicates_json(s, sc, err)` | `bb_brief_duplicates_json` | idem | idem |

`*` = `bbf_rev_ref`, size/abi-gated exactly like N-1..N-6 (`abi == 1 && size >= sizeof`, else `BBF_E_ARG`, nothing read
or written; outs cleared on every path). The wrappers add no behaviour: authority (D-1 fixed 604800 s ceiling, D-2
verified membership, local-first boundary), stage policy, approval binding and conflict rules are the accepted
implementation's. Tests: `tests/storage/test_storage_policy_api.c` (PA-01..PA-08: byte-equal JSON with the private forms,
guards, linked `linked_approval_unavailable`, unknown-until-`/me`), `tests/storage/test_storage_policy_stub.c` (stub parity,
runs in the Windows `stubs` leg).

## 2. Coordinated transition (one bump, not per capability)

| Capability | Source | State |
|---|---|---|
| Content Domain N-1..N-13 | this candidate (+ W02-I01 header) | candidate, tests green on Linux; Windows legs on the Draft PR |
| `director_view@1` | PH05-DS-I01 `engines/director/studio/candidate/director_view_v1/ADMISSION.md` (#86) | proposal |
| other pending native capabilities | their own workstreams | listed by the owner at admission |

Proposed mechanical steps on owner approval (NATIVE_ADMISSION.md §10, unchanged): move both candidate headers' blocks into
the admitted `include/bbf/` set, mirror in `contracts/v1/native`, bump `BBF_CONTRACT_VERSION` once to the owner's number,
update the `server-ci` pin, adopt NATIVE_ADMISSION §2 and §5–§8 sentences verbatim, run the shared gates on the exact
admission head.

## 3. Explicitly pending (not decided here)

- **O-7** clock persistence failure handling: options (a) admit as documented [recommended in NATIVE_ADMISSION §6] or
  (b) write-path-only advance first. No change in this task; clock-rollback protection is unchanged.
- **Schema 9 / F-07**: m0009 is one-way; shipping it is a release decision. No irreversible migration is approved for
  release by this task. Product surfaces in this task run on engineering builds only.
- W-1..W-5, S-02: wire/server/Agent items stay unavailable; linked approval stays unavailable until W-5.

## 4. Product consumers in this candidate

PLAN-01 and PLAN-04 (this workstream) call only the candidate forms above, compiled into the engineering build. They are
**engineering-only until coordinated admission**: no production activation, no release.
