# D-PACKAGES — proposed shared-ABI / host / composition changes (for owner review)

Status: **PROPOSED, not applied.** D changed no file under `include/bbf/**`, `src/core/**`, `src/app/**`, `src/ui/**`,
`src/storage/**`, the root build or CI. Everything below is already implemented and tested on D's side as D-internal
symbols (`bbf_pkg__*`, declared in `src/packages/pkg_internal.h`); adoption = A copies the declarations into the public
header (additive minor, contract 1.3.0 → next minor), wires the callers, and B/C act where noted.

## CR-D1 — public registry diagnosis and explicit set-aside (N-13)

```c
/* include/bbf/bbf_pkg.h (additive). Read-only classification of a package root; owned JSON (bbf_free), schema
 * "blueberry.pkg_diagnosis.v1": classification (fresh|current|older_supported|newer_unsupported|foreign_prototype|
 * corrupt|incomplete|stale_binding|unknown), blocks_open, action, set_aside_allowed, findings[{artifact,class,
 * blocks_open,detail,bytes,sha256}]. Never opens SQLite, never writes. app_root may be NULL. Thread: any (no manager). */
BBF_API char *bbf_pkg_diagnose_json(const char *packages_root, const char *app_root, bbf_error *err);
/* Explicit, user-confirmed recovery for foreign_prototype / corrupt / unknown registries only: renames the blocking
 * files into <packages_root>/recovered/<ms>-<class>/ with RECOVERY.json, never deletes, rolls back a partial move.
 * confirm_class must equal the class the user was shown (else BBF_E_CONFLICT). BBF_E_BUSY while a manager is open on
 * the root in this process; BBF_E_STATE for supported/newer registries. Thread: owner, no manager open. */
BBF_API int bbf_pkg_set_aside_registry(const char *packages_root, const char *confirm_class, char **report_json, bbf_error *err);
```

Implementation: `bbf_pkg__diagnose_json`, `bbf_pkg__set_aside_registry` (`src/packages/pkg_diagnose.c`), tests
`test_pkg_n13`. Callers to add:
- **A (`src/app`)**: when `bbf_pkg_open` fails (not BUSY), keep the message (D already appends
  `[registry: <class> in <artifact>; existing files left untouched]`) and expose `bbf_pkg_diagnose_json` in the startup
  report / `--status`; optional `blueberry --diagnose-packages` printing the JSON (read-only).
- **B (UI)**: in the Packages "failed" state, show the classification's `action`; for `set_aside_allowed`, a confirmed
  "Set aside and start an empty registry" that calls the function with the shown class after the package manager is
  closed, then reopens through the root. Strings FA/EN.
- **C**: optional — an exclusive `packages.lock` helper would let set-aside also exclude other processes (today: in-process
  exclusion; on Windows an open handle elsewhere makes the rename fail, which rolls back).

## CR-D2 — host checks a loaded module against the signed binding (N-12)

Today the host (`src/core/bbf_host.c`) negotiates the descriptor generically, checks `desc->id == declared id`, learns
capabilities from `desc->provides`, and checks every capability table only against `{abi 1, size >= 8}`. The signed
engine manifest is now verified by D at install and at every gate call, but only the host sees the descriptor and the
tables. Proposal (additive, size-gated, abi stays 1):

```c
typedef struct bbf_trust_gate {
    uint32_t abi, size;        /* abi = 1 */
    void *user;
    int (*verify_native_entry)(void *user, const char *package_id, char *dll_path, size_t cap, bbf_error *err);
    int (*package_state)(void *user, const char *package_id, char *version, size_t vcap);
    /* v1.4 additive (CR-D2). NULL in older gates: the host keeps today's behaviour. */
    int (*verify_descriptor)(void *user, const char *package_id, const bbf_module_desc *desc, bbf_error *err);
    int (*verify_table)(void *user, const char *package_id, const char *cap_id, const void *table, bbf_error *err);
} bbf_trust_gate;
```

Host obligations: after `bbf_module_negotiate`, call `verify_descriptor` (refuse the load on non-OK, before `create()`);
in `bbf_host_require`, call `verify_table` instead of `bbf_cap_table_check(t, 1, 8)` for package-backed modules (cache
the result per load generation). Adapter (`src/app/bbf_pkg_gate.c`): `verify_descriptor` → `bbf_pkg__check_module_desc`,
`verify_table` → `bbf_pkg__check_cap_table` (both serialised by D's owner). D checks: descriptor id == engine
manifest module_id == package id; descriptor version identical to the installed package version; core API range equal to
the signed range; `provides` and `requires_caps` exactly the signed sets; table ABI == signed `table_abi` and size >=
signed `table_min_size` (which itself must equal the approved minimum on the target). Evidence: `test_pkg_native`
(real test module DLL: OK / abi2 / core-future / bad-version / no-destroy; version 1.0.1 package carrying a 1.0.0
descriptor refused; 16-byte table refused; undeclared capability refused). Optional: `bbf_pkg__native_binding_json`
as a public diagnostic.

## CR-D3 — busy state for the gate's package_state (N-12, minor)

`bbf_pkg_active` is a predicate (1/0). With the single owner, a main-thread call during a job's package operation
returns 0, so `package_state` reports `BBF_CAP_NOT_INSTALLED` until the job ends (fail closed, transient). Proposal:
`BBF_API int bbf_pkg_active_ex(pm, id, version, vcap, dir, dcap, bbf_error *err)` returning 1 / 0 / `BBF_E_BUSY`, and the
adapter mapping BUSY to `BBF_CAP_BUSY`. Not required for safety.

## Documentation obligations for A/B (N-12)

- `bbf_pkg.h` thread note: "a bbf_pkgmgr is used by one thread at a time" is now **enforced** by the package manager
  (single owner, re-entrant, other threads wait, the main thread gets `BBF_E_BUSY`); `bbf_pkg_close` waits for the owner.
- `bbf_ui` is a **process singleton** (one `bbf_ui` per process; `src/ui/bb_services.c` keeps process-global
  serialiser state). Record it in `bbf_ui.h` (B/A). D did not edit it.
- Interop CR (PH03-CR-002) stays blocked until N-12 is accepted; nothing in D enables an engine.
