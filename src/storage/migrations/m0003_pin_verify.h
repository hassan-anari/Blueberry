/* C-STORAGE workspace schema step 3 (PH02-DEC-011 / CR-002 r2 D11-2, D11-6, D11-9): pin verification state.
 * A pin row (package_pin, step 2) is immutable apart from its single release. The verification protocol of bbf_pin_add
 * (P1 commit pin -> P2 fresh fence read -> P3 release or verified) and workspace restore need a second, mutable record:
 *   pending  - P1 committed, P2 not finished (a crash between P1 and P3 leaves it: listed as "unverified", D11-9);
 *   restored - the pin came back with a restored workspace database and never passed P2 against the current registry
 *              (D11-6: reported, counted by reference checks, never resurrecting a removed version, never collected);
 *   released - storage released the pin itself (P3) and records why (reason), so nothing is released silently.
 * A verified pin has no row. Reversible: the step can be dropped when the table is empty (no state to lose). */
#ifndef BB_STG_M0003_H
#define BB_STG_M0003_H
static const char *const M0003_UP[] = {
"CREATE TABLE package_pin_state("
"  pin_id TEXT PRIMARY KEY REFERENCES package_pin(id),"
"  state TEXT NOT NULL CHECK(state IN ('pending','restored','released')),"
"  epoch TEXT CHECK(epoch IS NULL OR length(epoch) <= 80),"
"  reason TEXT CHECK(reason IS NULL OR length(reason) <= 64),"
"  updated_ms INTEGER NOT NULL) STRICT;\n", NULL };
static const char *const M0003_DOWN[] = { "DROP TABLE package_pin_state;", NULL };
static const char *const M0003_DOWN_EMPTY[] = { "package_pin_state", NULL };
#endif
