/* C-STORAGE workspace schema step 4 (contract v1.3.0, PH02-CR-003): the historical "installed" fact of a pin.
 * bbf_pin_add_verified (V0..V4) proves at pin time that package_id@version is an installed member of the registry's
 * authoritative membership set; V4 records that proof here, in the same transaction that marks the pin verified.
 * A row is written once and never changed or deleted (triggers): "installed" in bbf_pin_list_json is a historical fact
 * about the pin's creation (CR3-03), never re-evaluated and never proof of installation NOW. Legacy bbf_pin_add never
 * writes a row (it never establishes installation). Reversible: the step can be dropped when the table is empty. */
#ifndef BB_STG_M0004_H
#define BB_STG_M0004_H
static const char *const M0004_UP[] = {
"CREATE TABLE package_pin_installed("
"  pin_id TEXT PRIMARY KEY REFERENCES package_pin(id),"
"  epoch TEXT NOT NULL CHECK(length(epoch) BETWEEN 1 AND 80),"
"  verified_ms INTEGER NOT NULL) STRICT;\n",
"CREATE TRIGGER package_pin_installed_no_update BEFORE UPDATE ON package_pin_installed BEGIN"
"  SELECT RAISE(ABORT, 'immutable: installed proof is historical'); END;\n",
"CREATE TRIGGER package_pin_installed_no_delete BEFORE DELETE ON package_pin_installed BEGIN"
"  SELECT RAISE(ABORT, 'immutable: installed proof is historical'); END;\n", NULL };
static const char *const M0004_DOWN[] = { "DROP TABLE package_pin_installed;", NULL };
static const char *const M0004_DOWN_EMPTY[] = { "package_pin_installed", NULL };
#endif
