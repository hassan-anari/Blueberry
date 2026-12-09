/* Blueberry storage extension — outbox lifecycle, external assets, package pins, approvals/references, workspace
 * settings, backup/restore/migration rollback. Contract v1.1.0 (PH02-CR-001, additive; accepted); v1.3.0 (PH02-CR-003,
 * additive): bbf_pin_add_verified, documented pin-list keys, D11-1 reference-set definition.
 *
 * Interface owner: A-CORE. Implementation owner: C-STORAGE (src/storage/). Consumers: D (pins, GC guard,
 * backup/rollback for the updater), B (content lists, settings), future feature phases (references).
 * Provenance: proposed by C as src/storage/bb_storage_ext.h @ phase02/storage a425f98 (CR-C-01). A review changes:
 * public names use the bbf_ prefix (C maps its bb_ functions 1:1, see docs/development/phase02/contracts/CR-001.md);
 * test hooks (bb_stg_test_*, raw sqlite3* access, latest-schema probe) stay storage-private and are NOT part of the
 * contract; struct headers per bbf_contract.h.
 * Conventions (bbf_contract.h): UTF-8, int bbf_status, owned char* released with bbf_free, thread "owner" per
 * bbf_store handle, UTC int64 milliseconds, canonical lowercase UUID ids (char[37]).
 *
 * Scope rule: every function taking a bbf_scope refuses rows outside workspace_id AND brand_id with BBF_E_FORBIDDEN
 * (or BBF_E_NOT_FOUND where existence itself must not leak). There is no global/ambient scope.
 * JSON results (F-18.1, v1.1.0 r3): every *_json function returns an owned UTF-8 JSON document (bbf_free) whose shape
 * is stated beside it. Keys are exactly the listed names (snake_case); a reader ignores unknown keys (C may append keys,
 * never rename or remove one without a contract revision). Absent optional values are JSON null, never a missing key.
 * Integers are JSON numbers (int64 ms / revisions); booleans are true/false; ids are canonical UUID strings. Arrays
 * are ordered as stated. On error the function returns NULL and sets err. The JSON key names are NOT the C struct
 * field names: e.g. bbf_outbox_op.op_id is "op" in JSON (see bbf_storage.h bbf_outbox_list_json).
 * Adoption (CR-001): C provides these symbols in both of its configurations — the real store, and the stub
 * configuration where every function returns BBF_E_NOT_IMPLEMENTED (owned pointers: NULL + err). Until C adopts the
 * revision no other workstream may call them.
 */
#ifndef BBF_STORAGE_EXT_H
#define BBF_STORAGE_EXT_H
#include "bbf_storage.h"
BBF_EXTERN_C_BEGIN

/* ---------------------------------------------------------------- handle configuration (thread: owner) */
BBF_API int bbf_store_set_busy_timeout(bbf_store *s, int ms);          /* bounded lock wait, 0..60000 ms */
/* cooperative cancel: while *flag != 0 running statements stop with BBF_CANCELLED (transaction rolled back).
 * NULL clears. The flag must outlive its registration (e.g. bbf_job_cancel_flag of the job using the handle). */
BBF_API int bbf_store_set_cancel(bbf_store *s, volatile int *flag);
BBF_API const char *bbf_store_id(bbf_store *s);                        /* borrowed, valid until close */
BBF_API const char *bbf_store_db_path(bbf_store *s);                   /* borrowed, diagnostics only */
BBF_API int bbf_store_integrity(bbf_store *s, char *out, size_t cap);  /* BBF_OK when the integrity check is "ok" */
BBF_API int bbf_store_tx_depth(bbf_store *s);                          /* explicit transaction depth (>= 0) */

/* ---------------------------------------------------------------- content revisions and approvals (scoped) */
/* [ {"id","title","status","rev","created_ms","updated_ms","deleted_ms"|null}, ... ] ordered by created_ms, id;
 * deleted items only when include_deleted = 1 */
BBF_API char *bbf_content_list_json(bbf_store *s, const bbf_scope *sc, int include_deleted, bbf_error *err);
/* [ {"rev","parent_rev"|null,"op","snapshot":{<same object as one content_list_json entry>},"created_ms"}, ... ]
 * ordered by rev ascending; "op" here is the revision's operation name (a string chosen by C), not an outbox op id */
BBF_API char *bbf_content_revisions_json(bbf_store *s, const bbf_scope *sc, const char *content_id, bbf_error *err);
/* approval bound to one exact revision (provenance primitive, not a publishing workflow) */
BBF_API int bbf_approval_grant(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t content_rev,
                               const char *approver, char out_id[37], bbf_error *err);
BBF_API int bbf_approval_revoke(bbf_store *s, const bbf_scope *sc, const char *approval_id, bbf_error *err);
/* BBF_OK when unrevoked AND bound to the content's current head revision; BBF_E_CONFLICT when stale */
BBF_API int bbf_approval_check(bbf_store *s, const bbf_scope *sc, const char *approval_id, bbf_error *err);
/* typed reference from a content revision to a transcript/template/export/publication/asset record */
BBF_API int bbf_content_ref_add(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t content_rev,
                                const char *ref_kind, const char *ref_id, int64_t ref_rev, char out_id[37],
                                bbf_error *err);

/* ---------------------------------------------------------------- outbox lifecycle (scoped). No live network sync in
 * Phase 02 (TB-009 is Phase 03); remote effects are exercised only by test adapters. */
typedef struct bbf_outbox_op {
    uint32_t abi, size;              /* abi = 1 */
    char op_id[37];
    char entity[32];
    char entity_id[37];
    int64_t entity_rev;
    char kind[64];
    char idempotency_key[192];
    int attempts;
    int64_t seq;                     /* durable FIFO order */
} bbf_outbox_op;
typedef enum bbf_outbox_outcome {
    BBF_OUTBOX_RETRY = 1,            /* transient failure BEFORE any remote effect; retry at retry_at_ms */
    BBF_OUTBOX_FAILED = 2,           /* permanent rejection; needs the user */
    BBF_OUTBOX_UNKNOWN = 3,          /* effect may have happened: reconcile, never blind retry */
    BBF_OUTBOX_BLOCKED = 4           /* approval / policy / offline-only capability */
} bbf_outbox_outcome;
/* Claims the oldest sendable op (pending, or retry due at now_ms) whose entity has no earlier op still open
 * (in flight / unknown / conflict / blocked); durably marked in flight BEFORE returning. BBF_E_NOT_FOUND: none. */
BBF_API int bbf_outbox_claim(bbf_store *s, const bbf_scope *sc, int64_t now_ms, bbf_outbox_op *out, bbf_error *err);
/* exact acknowledgement: acked_rev must equal the op's entity_rev, else BBF_E_CONFLICT and nothing changes */
BBF_API int bbf_outbox_ack(bbf_store *s, const bbf_scope *sc, const char *op_id, int64_t acked_rev,
                           const char *remote_ref, bbf_error *err);
BBF_API int bbf_outbox_fail(bbf_store *s, const bbf_scope *sc, const char *op_id, int outcome /* bbf_outbox_outcome */,
                            const char *reason, int64_t retry_at_ms, bbf_error *err);
/* explicit typed conflict: op -> conflict, a conflict row is recorded; local data is never overwritten */
BBF_API int bbf_outbox_conflict(bbf_store *s, const bbf_scope *sc, const char *op_id, int64_t remote_rev,
                                const char *detail, char out_conflict_id[37], bbf_error *err);
/* unknown -> succeeded (remote applied it) or pending (proven not applied) */
BBF_API int bbf_outbox_reconcile(bbf_store *s, const bbf_scope *sc, const char *op_id, int remote_applied,
                                 const char *remote_ref, bbf_error *err);
/* {"op":<op_id>,"seq","entity","entity_id","rev":<entity_rev>,"kind","key":<idempotency_key>,"payload":<JSON>,
 *  "state":BBF_OP_*,"attempts","last_error"|null,"remote_ref"|null,"acked_rev"|null,"next_attempt_ms"|null} */
BBF_API char *bbf_outbox_get_json(bbf_store *s, const bbf_scope *sc, const char *op_id, bbf_error *err);

/* ---------------------------------------------------------------- external asset registry (media stays outside the
 * database; user files are never deleted, moved or modified by storage) */
#define BBF_ASSET_OK       "ok"
#define BBF_ASSET_STALE    "stale"     /* size/mtime differ; content not yet re-verified */
#define BBF_ASSET_MISSING  "missing"
#define BBF_ASSET_MISMATCH "mismatch"  /* re-hashed: SHA-256 differs from the recorded fingerprint */
/* Path policy (F-18.2): `path` (and every relink target) must pass bbf_path_is_local()/bbf_net_url_policy() — no UNC,
 * device, NT-namespace, mapped/remote drive, or link resolving to a network share (bbf_platform.h, F-09/F-14) — else
 * BBF_E_FORBIDDEN and nothing is recorded. The check is repeated immediately before every file open done for hashing
 * (register, check deep = 1, relink), so a path that later becomes remote is refused at use, never followed to SMB.
 * Registration records the UTF-8 path as given; storage never creates, writes, moves or deletes the file. */
BBF_API int bbf_asset_register(bbf_store *s, const bbf_scope *sc, const char *content_id /* may be NULL */,
                               const char *kind, const char *path, char out_id[37], bbf_error *err);
/* deep = 0: stat only (ok|stale|missing); deep = 1: also re-hash (ok|mismatch|missing). Result is persisted. */
BBF_API int bbf_asset_check(bbf_store *s, const bbf_scope *sc, const char *asset_id, int deep, char out_status[16],
                            bbf_error *err);
/* relink after checksum verification; a changed checksum is BBF_E_VERIFY unless accept_changed = 1 (new fingerprint
 * recorded with history). The old file is never touched. Paths are subject to bbf_net_url_policy (no UNC/mapped). */
BBF_API int bbf_asset_relink(bbf_store *s, const bbf_scope *sc, const char *asset_id, const char *new_path,
                             int accept_changed, bbf_error *err);
/* {"id","content_id"|null,"kind","path","size","mtime_ms","sha256":<64 lowercase hex>,"status":BBF_ASSET_*,"rev",
 *  "verified_ms"|null,"history":[{"event","old_path"|null,"new_path"|null,"old_sha256"|null,"new_sha256"|null,
 *  "status","at_ms"}, ...] ordered oldest first} */
BBF_API char *bbf_asset_get_json(bbf_store *s, const bbf_scope *sc, const char *asset_id, bbf_error *err);

/* ---------------------------------------------------------------- package-version pins (D: GC guard)
 * Version identity (F-13, F-18.4): `version` must satisfy bbf_version_package_valid() (canonical SemVer 2.0.0, NO
 * build metadata), else BBF_E_ARG. A pin names exactly one package version: matching is byte-exact on package_id and
 * version (bbf_version_identical), never precedence-equal (bbf_version_cmp() == 0) and never a range. "1.2.3" and
 * "1.2.3-rc.1" are different versions; "1.2.3+build" cannot be pinned. package_id: [a-z0-9._-], 1..128 bytes. */
BBF_API int bbf_pin_add(bbf_store *s, const bbf_scope *sc, const char *holder_kind, const char *holder_id,
                        const char *package_id, const char *version /* canonical SemVer */, char out_pin_id[37],
                        bbf_error *err);
BBF_API int bbf_pin_release(bbf_store *s, const bbf_scope *sc, const char *pin_id, bbf_error *err);
/* Guarantees of bbf_pin_add (v1.2.0 behaviour, unchanged; stated explicitly in v1.3.0, PH02-CR-003 / CR-C-06):
 *   - it never establishes that package_id@version is INSTALLED. An absent fence is not proof of installation.
 *   - inside its own window it is fence-consistent (bbf_pkgreg.h "pinner" P0..P3): the pin is committed durably, then
 *     the fence state is read in a fresh transaction on a new connection; a fenced version, an unreadable fence state,
 *     or any fence event / packages.db restore between its first probe and that read releases the pin again and fails
 *     (BBF_E_STATE, or BBF_E_BUSY / BBF_E_UNAVAILABLE when the state cannot be read). Unbound storage (bbf_pkgreg_bind_storage not called) -> BBF_E_UNAVAILABLE.
 *   - it does NOT exclude a version that was completely removed (fence set and cleared) before the call started, nor a
 *     version that was never installed. Such a pin is harmless for safety (it only blocks a later removal and is listed
 *     and counted), but it must never be read as "installed".
 * Production consumers that need an installed package (D, B, any feature holding a package) MUST use
 * bbf_pin_add_verified. bbf_pin_add stays for compatibility and for holders that pin a version independently of its
 * installation state. */

/* v1.3.0 (PH02-CR-003, resolves CR-C-06): pin a version that is INSTALLED according to the registry's authoritative
 * installed-version membership (bbf_pkgreg.h "Installed-version membership"). Same arguments, identity and scope rules
 * as bbf_pin_add. Protocol (storage; D11-2 and D11-3 preserved):
 *   V0 fresh probe of packages.db (new read transaction): membership valid, (id, version) a member, not fenced; record
 *      the probe epoch (registry incarnation + last fence/membership event). Fails -> BBF_E_STATE, nothing written.
 *   V1 commit the pin durably in the workspace database (state pending; synchronous=FULL; refused with BBF_E_STATE
 *      inside an explicit transaction).
 *   V2 AFTER V1 returned: new connection, new read transaction: membership valid, still a member, not fenced, and the
 *      epoch unchanged (no fence or membership event for ANY version and no restore since V0).
 *   V3 any V2 failure: release the pin in the workspace database with released_reason ("not_installed", "fenced",
 *      "registry_changed", "membership_invalid", "registry_unreadable") and return BBF_E_STATE (BBF_E_UNAVAILABLE when the registry is
 *      unbound or cannot be read). out_pin_id is cleared on every failure; a pin released in V3 stays listed.
 *   V4 success: state "verified", "installed": true in bbf_pin_list_json; BBF_OK.
 * Correctness against D's removal protocol (bbf_pkgreg.h; R1 removes the membership in the SAME commit as fence_set):
 *   removal before the call       -> not a member at V0 (or V2): refused, with or without fence history;
 *   removal during the call       -> R1 committed before V2's read: not a member / fenced at V2 -> released; R1
 *                                    committed after V2's read -> R2 starts after R1, so it reads this workspace after
 *                                    V1 committed -> the pin is counted -> removal reverted (BBF_E_BUSY);
 *   fence retirement (R4)         -> membership was removed at R1 and only a later install adds it back, so retiring a
 *                                    fence never makes a removed version pinnable;
 *   reinstall of the same version -> only after R4 (D11-5) and only through a membership add; a pin then refers to an
 *                                    installed version. A reinstall between V0 and V2 is an event -> released (registry_changed);
 *   packages.db restore           -> the restored membership is INVALID until D re-verifies inventories (D11-7) and
 *                                    commits mark_valid, so every verified pin is refused meanwhile; a restore between V0
 *                                    and V2 renews the incarnation -> released (registry_changed);
 *   downgrade / foreign writer    -> a build without membership cannot open the membership schema (INCOMPATIBLE);
 *                                    after a rollback to the compatible pre-update registry, the next v1.3.0+ open
 *                                    migrates with the set INVALID and re-verifies (bbf_pkgreg.h "Schema", S19);
 *   quarantined registry          -> storage is not bound in that run: every package pin is refused (CR3-04);
 *   stale observations            -> the caller supplies no observation or revision; storage decides only from its own
 *                                    fresh reads, so a stale caller view can never establish installation;
 *   concurrent callers            -> each call is independent; SQLite serialises writes; a concurrent membership or
 *                                    fence event makes the later V2 fail (registry_changed), never pass;
 *   crash after V1, before V3/V4  -> the pin stays pending: listed ("unverified", "installed": false), counted,
 *                                    releasable, never verified implicitly (D11-9).
 * Stub configuration: BBF_E_NOT_IMPLEMENTED, out_pin_id cleared, nothing written. */
BBF_API int bbf_pin_add_verified(bbf_store *s, const bbf_scope *sc, const char *holder_kind, const char *holder_id,
                                 const char *package_id, const char *version /* canonical SemVer */,
                                 char out_pin_id[37], bbf_error *err);

/* [ {"id","holder_kind","holder_id","package_id","version","created_ms","released_ms"|null,
 *    "state","fenced","released_reason","installed"}, ... ] ordered by created_ms, id; released pins stay listed with
 * released_ms set. Keys "state", "fenced" and "released_reason" were added additively by C (D11-6/D11-9) and are
 * documented here in v1.3.0; "installed" is new in v1.3.0. Readers ignore unknown keys.
 *   "state":           "verified"   passed the post-commit check of the operation that created it (bbf_pin_add: the
 *                                   fence check only; bbf_pin_add_verified: the membership check, see "installed");
 *                      "unverified" committed, but its post-commit check never completed (crash between commit and
 *                                   check). Pins created before workspace schema 3 (no check existed) list as
 *                                   "verified" with "installed": false;
 *                      "restored"   came back with a workspace restore/import and was not reconciled yet (D11-6);
 *                      "released"   released (by the holder, by reconciliation, or by the operation's own P3/V3).
 *   "fenced":          true / false: the version's fence state read freshly while listing; null when it cannot be read
 *                      (registry unbound or unreadable). Informational only: never a reason to keep or drop a pin.
 *   "released_reason": null while unreleased; otherwise a short ASCII token. As implemented by C
 *                      (@494667c): "released_by_holder" (bbf_pin_release), and the bbf_pin_add P3 reasons "fenced",
 *                      "fence_changed", "fence_unreadable". Added in v1.3.0 for V3: "not_installed",
 *                      "membership_invalid", "registry_changed", "registry_unreadable" (and "fenced").
 *   "installed":       true only for a pin created by bbf_pin_add_verified that reached V4 (installation proven at pin
 *                      time); false otherwise, including every bbf_pin_add pin. Never re-evaluated later: a later
 *                      removal is guarded by the remover's reference count, not by this key.
 *                      r2 (CR3-03, normative): it is a HISTORICAL fact about the pin's creation and is meaningful only
 *                      together with "state":"verified"; with any other state ("unverified", "restored", "released")
 *                      it carries no meaning. It is never proof that the version is installed NOW: reconciliation, the
 *                      UI and every consumer decide current installation only from the registry
 *                      (bbf_pkgreg_installed / bbf_pkg_reconcile_pins), never from this key.
 * Unreleased pins in every state are counted by bbf_store_package_referenced and can be released with bbf_pin_release;
 * nothing is collected silently (D11-9). */
BBF_API char *bbf_pin_list_json(bbf_store *s, const bbf_scope *sc, bbf_error *err);
/* across ALL workspaces under cfg->user_root: *count = unreleased pins of package_id@version (byte-exact identity as
 * above; a non-package-valid version is BBF_E_ARG, never "0 references"). Any unreadable
 * workspace makes the answer an error (fail-closed: the caller must not collect).
 * "ALL workspaces" (D11-1, stated in v1.3.0): the union of every workspace directory under <user_root>/workspaces/ and
 * every workspace in storage's persistent workspace set (recorded durably at create and at open; never removed by
 * storage). A known workspace that is missing, locked by a restore/downgrade, unreadable or of an unknown schema makes
 * the call fail (BBF_E_BUSY for a lock, another error otherwise); a count is never computed over a subset. Unreleased
 * pins in every "state" are counted. Thread: any; opens and closes its own read handles and holds nothing after it
 * returns. Stub configuration: BBF_E_NOT_IMPLEMENTED with *count = 0; callers treat every non-OK result as
 * "referenced" (never delete). */
BBF_API int bbf_store_package_referenced(const bbf_store_config *cfg, const char *package_id, const char *version,
                                         int *count, bbf_error *err);

/* ---------------------------------------------------------------- workspace-scope settings (app scope: bbf_settings.h) */
/* owned; def copied when unset. Known limit (F-18.5, P3): no error channel, so a read failure is indistinguishable from
 * "unset"; callers needing the difference must not rely on it for security decisions (tracked for a later CR). */
BBF_API char *bbf_ws_setting_get(bbf_store *s, const char *key, const char *def);
BBF_API int bbf_ws_setting_set(bbf_store *s, const char *key, const char *value, bbf_error *err);

/* ---------------------------------------------------------------- backup / restore / migration rollback (D's updater) */
BBF_API int bbf_store_backup(bbf_store *s, const char *dest_path /* must not exist */, bbf_error *err);
/* replaces the workspace database with a verified backup: BBF_E_VERIFY for a failed integrity check or another
 * workspace's backup, BBF_E_INCOMPATIBLE for a newer schema. The replaced database is kept as a backup.
 * Exclusion (F-18.3, cross-process): BBF_E_BUSY, and nothing is changed, while ANY handle to the workspace is open in
 * this process OR in another process. The in-process handle registry alone is not sufficient: every bbf_store_open
 * holds an OS-level shared lock on the workspace (a lock file in the workspace directory, opened with the platform
 * helpers; LockFileEx on Windows), and restore/downgrade take it EXCLUSIVELY without waiting before touching any file,
 * holding it until the replacement (and its WAL/SHM cleanup) is durable. A lock that cannot be taken immediately is
 * BBF_E_BUSY, never a wait and never a forced replacement; a crashed holder's lock is released by the OS. The same
 * rule applies to bbf_store_downgrade. */
BBF_API int bbf_store_restore(const bbf_store_config *cfg, const char *workspace_id, const char *backup_path,
                              bbf_error *err);
/* {"current":N,"target":M,"steps":[{"version":V,"reversible":bool,"reason":"..."}, ...] ordered current -> target+1,
 *  "reversible":bool (true when current <= target or every step is reversible),
 *  "backup":"<path of the newest pre-migration backup, or empty string>"} */
BBF_API char *bbf_store_rollback_plan_json(const bbf_store_config *cfg, const char *workspace_id, int target_version,
                                           bbf_error *err);
/* downgrade only when every step above target is reversible (takes its own backup first); else BBF_E_UNSUPPORTED */
BBF_API int bbf_store_downgrade(const bbf_store_config *cfg, const char *workspace_id, int target_version,
                                bbf_error *err);

BBF_EXTERN_C_END
#endif
