# PH04-AG-DRAFT-PERSIST — handoff

Branch `phase04/agent-draft-persistence`, Draft PR into `phase03/integration`.
Verified starting SHA (promoted baseline): `3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb`.

## Checkpoint 1 (plan, unverified, docs only)

Baseline local Linux (aarch64, gcc 14, Debug, asserts, fault injection) on `3c5b00ea`:
`test_agent_core` 363/0, `test_bridge` 682/0, `test_bridge_ctl` 101/0, `test_bridge_lifetime` 20/0.

Plan (obligation INT02 §5.1 / R03 §6):
1. Model (`bb_agent.c/.h`), additive only: export / import of one account's durable state (drafts, scope-less draft,
   Not-sent and Not-confirmed records, uncertain-create identities) and a durability hook called before a send, edit or
   conversation create is submitted. No behaviour change when no hook is set.
2. Device-local store `src/ui/agent/bb_agent_recovery.c/.h`: one protected file per account under the user root
   (Windows DPAPI, account-bound entropy; atomic write via `bbf_write_file_atomic`; cross-process lock via
   `bbf_file_lock_acquire`; revision check so a stale writer merges instead of clobbering; corrupt / foreign files are
   set aside, never deleted; newer formats are left untouched). No SQLite table, no migration, no sync outbox.
3. Shell wiring (`bb_shell_agent.c`): load on account bind, save on account change, durability points, a 1 s dirty check
   and shutdown. Composition passes the directory through the composition-internal `bb_agent_host` (no public ABI).
4. Tests: restart, real child-process death (`bbf_crash_point`), duplicate prevention, unknown outcome, stale revision,
   account / workspace switch, corrupted records, authority change; negative controls.
