/* C-STORAGE workspace schema step 8 (PH03-C03, QA02-F1 of independent QA #61 @ 8b99c51; owner decision P03-D-29).
 *
 *  QA02-F1  On schema 7 a raw UPDATE ... SET state='failed' of an op in state 'unknown' (effect 'uncertain') was accepted,
 *           and the accepted step-6 AFTER trigger pending_operation_effect_none then derived effect 'no_effect' from that
 *           edge: an operation that may have reached the server acquired a definite no-effect classification through a
 *           transition the outbox_op policy does not contain (contracts/v1/policy/state-machines.v1.json). No product/API
 *           path performs it (bbf_outbox_fail requires in_flight; every reconcile/ack/conflict path leaves unknown only
 *           for succeeded, pending or conflict), so the gap was in database-level defence in depth.
 *
 *  This step adds ONE guard, the exact exit set of 'unknown' in the policy:
 *       unknown -> succeeded  (reconcile_applied / exact ACK; still bound by pending_operation_exact_ack)
 *       unknown -> pending    (reconcile_not_applied, proven by revision evidence)
 *       unknown -> conflict   (reconcile superseded / indeterminate, never resent)
 *  Any other state written over 'unknown' (failed, blocked, retry_wait, in_flight) is refused, so pending_operation_effect_none
 *  can no longer see OLD.state='unknown' with NEW.state='failed', and an 'unknown' op cannot detour through in_flight or
 *  retry_wait to reach failed/no-effect either. The guard applies to every op: the Phase 02 machine has the same exit set
 *  for 'unknown' and no Phase 02 path writes any other state over it.
 *
 *  Unchanged: steps 1..7 (bytes and checksums), every existing trigger including pending_operation_effect_none, the
 *  reconcile, exact-ACK, identity and obsoleted_by_resolution semantics, and every stored row (no data is rewritten:
 *  the step only creates a trigger; it cannot and does not reclassify rows written before it).
 *
 *  Correction of the step-7 header: its sentence "an op whose effect is uncertain (or applied) can never become
 *  failed/no-effect/obsolete without proof" held for pending|blocked -> failed only; with this step it also holds for
 *  'unknown'. The step-7 text is left as released (its bytes are part of the reviewed history).
 *
 *  Trust boundary: these triggers are defence in depth for the application's own connections (the documented storage
 *  trust boundary). They do not authenticate SQL writers: a process with write access to the database file can drop a
 *  trigger or edit the file, which no schema rule can prevent.
 *
 * Atomicity: ONE BEGIN IMMEDIATE transaction like every step (no table rebuild, foreign keys stay on). A crash leaves
 * schema 7 unchanged; the next open runs the step again from the start. Irreversible in the registry sense like steps
 * 5..7: rollback below 8 restores the verified pre-migration backup written by the engine before the step. */
#ifndef BB_STG_M0008_H
#define BB_STG_M0008_H

static const char *const M0008_UP[] = {
"CREATE TRIGGER pending_operation_unknown_exit BEFORE UPDATE OF state ON pending_operation"
"  WHEN OLD.state = 'unknown' AND NEW.state NOT IN ('unknown','succeeded','pending','conflict') BEGIN"
"  SELECT RAISE(ABORT, 'unknown leaves only for succeeded (exact ack), pending (proven not applied) or conflict: an uncertain operation is never failed without proof'); END;\n",
NULL };

#endif
