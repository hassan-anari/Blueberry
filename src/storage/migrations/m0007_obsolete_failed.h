/* C-STORAGE workspace schema step 7 (PH03-INT02 R3, coordinated O-OD2 amendment; owner decision P03-D-15).
 *
 *  F-1  The wire policy (contracts/v1/policy/state-machines.v1.json, machine outbox_op, since_phase 3) gains
 *       pending -> failed and blocked -> failed on "obsoleted_by_resolution", guarded: the op is PROVEN never sent
 *       (effect 'unsent') or without effect (effect 'no_effect'); identity and evidence are kept. Step 6 carried the
 *       interim form (pending|blocked -> blocked + resolution 'obsolete'). This step switches the storage form:
 *       - the two interim triggers are replaced by their 'failed' forms with the SAME proof predicate
 *         (effect IN ('unsent','no_effect'), unchanged by the same statement);
 *       - a new edge guard: a revision-aware op leaves pending|blocked for failed ONLY as a proven obsolete op, so an
 *         op whose effect is uncertain (or applied) can never become failed/no-effect/obsolete without proof;
 *       - existing interim rows (state 'blocked', resolution 'obsolete') become state 'failed'; op_id, seq, key,
 *         payload, revision identity, effect, resolution and reason (last_error) are kept byte for byte.
 *       An obsolete op stays final: no state change, no un-obsoleting (failed is also final by pending_operation_failed_final).
 *
 * Atomicity: ONE BEGIN IMMEDIATE transaction like every step (no table rebuild, foreign keys stay on). A crash leaves
 * schema 6 unchanged (interim rows still 'blocked'); the next open runs the step again from the start.
 * Steps 1-6 are untouched (checksums unchanged). Irreversible: rollback below 7 restores the verified pre-migration
 * backup written by the engine before the step. Order inside the step matters: the old 'obsolete is final' trigger
 * would refuse the conversion, so the triggers are dropped, the rows converted, then the new triggers created. */
#ifndef BB_STG_M0007_H
#define BB_STG_M0007_H

static const char *const M0007_UP[] = {
"DROP TRIGGER pending_operation_obsolete_proven;\n",
"DROP TRIGGER pending_operation_obsolete_final;\n",
/* conversion of the interim rows (proof re-checked: only proven unsent/no-effect rows were ever obsolete) */
"UPDATE pending_operation SET state = 'failed' WHERE state = 'blocked' AND resolution IS 'obsolete' AND op_kind IS NOT NULL"
"  AND effect IN ('unsent','no_effect');\n",
"CREATE TRIGGER pending_operation_obsolete_proven BEFORE UPDATE OF resolution ON pending_operation"
"  WHEN NEW.resolution IS 'obsolete' AND OLD.resolution IS NOT 'obsolete'"
"    AND NOT (OLD.state IN ('pending','blocked') AND NEW.state = 'failed' AND OLD.effect IN ('unsent','no_effect')"
"             AND NEW.effect IS OLD.effect) BEGIN"
"  SELECT RAISE(ABORT, 'obsolete only for operations proven never sent or without effect'); END;\n",
"CREATE TRIGGER pending_operation_obsolete_final BEFORE UPDATE ON pending_operation"
"  WHEN OLD.resolution IS 'obsolete' AND (NEW.resolution IS NOT 'obsolete' OR NEW.state IS NOT OLD.state) BEGIN"
"  SELECT RAISE(ABORT, 'immutable: an obsolete operation is final'); END;\n",
"CREATE TRIGGER pending_operation_obsolete_edge BEFORE UPDATE OF state ON pending_operation"
"  WHEN NEW.state = 'failed' AND OLD.state IN ('pending','blocked') AND OLD.op_kind IS NOT NULL"
"    AND NOT (NEW.resolution IS 'obsolete' AND OLD.effect IN ('unsent','no_effect') AND NEW.effect IS OLD.effect) BEGIN"
"  SELECT RAISE(ABORT, 'pending|blocked -> failed only as obsoleted_by_resolution with proven unsent/no-effect'); END;\n",
NULL };

#endif
