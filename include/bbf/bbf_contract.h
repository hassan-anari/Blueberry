/* Blueberry Phase 02 shared contract — version and binary conventions.
 *
 * Owner: A-CORE. Authoritative for every role; documentation references this file, not the reverse.
 * Changes only through a PH02-CR request (docs/development/phase02/COORDINATION.md).
 *
 * Provenance: conventions adopted from PR #9 Foundation include/bbf/bbf_core.h + bbf_module.h
 * (hassan-anari/Blueberry @ e078bf748b17ebceca0beee26d27562adede5b88, tested source 4901a42), adapted for Phase 02.
 *
 * ---------------------------------------------------------------------------------------------------------------
 * Conventions (apply to every bbf_*.h header unless a function documents otherwise)
 *
 * Language / ABI   Plain C99. No C++ types, no CRT objects (FILE*, errno, malloc'd memory) cross a module boundary.
 *                  Integers have fixed width at binary boundaries; enums cross binary boundaries as int32_t.
 * Strings          UTF-8, NUL-terminated, everywhere in the ABI. UTF-16 exists only inside src/platform (Win32 W APIs)
 *                  and src/ui (CUI, IME, UIA). Paths are UTF-8.
 * Versioned structs Every struct that crosses a binary boundary or may grow starts with bbf_struct_header
 *                  { uint32_t abi; uint32_t size; }. Structs only grow by appending fields. A reader checks
 *                  BBF_STRUCT_HAS(ptr, type, field) before touching a field added in a later minor revision.
 *                  A caller initialises with BBF_STRUCT_INIT(type). A struct with size < the minimum documented
 *                  size is rejected with BBF_E_INCOMPATIBLE.
 * Handles          Opaque pointers (struct declared, never defined in public headers). Every function taking a
 *                  handle accepts NULL and returns BBF_E_ARG (or a documented neutral value); it never crashes.
 * Memory           const char* returned by a service is borrowed: valid until the owning object is freed (or for the
 *                  process for static tables). char* / void* documented as "owned" is released with the free
 *                  function of the provider that returned it: bbf_free() for the core, the capability table's
 *                  free_mem for a module. Callers may supply a bbf_allocator where a function accepts one.
 *                  Buffers passed in are never retained after the call unless documented.
 * Errors           Functions return int status (bbf_status). 0 = BBF_OK. A function that is not implemented returns
 *                  BBF_E_NOT_IMPLEMENTED; a capability that is not installed/available returns BBF_E_UNAVAILABLE.
 *                  Neither is ever reported as success. Optional bbf_error* out-parameter carries domain + message.
 * Threads          Each handle documents its thread: "main" (UI thread that created the host), "any" (internally
 *                  synchronised), or "owner" (the thread that opened it). Debug builds assert thread affinity.
 *                  Callbacks state the thread they run on. Long operations run as jobs (bbf_jobs.h) with a cancel
 *                  token and progress; they never block the main thread.
 * Lifetime         Objects are created by xxx_new or xxx_open and destroyed only by the matching xxx_free or xxx_close. Capability
 *                  table pointers and module instances are invalidated only by a *successful* unload.
 * Time             Durable instants: int64 UTC milliseconds since the Unix epoch (bbf_unix_ms). Media positions:
 *                  int64 microseconds. Monotonic durations: double seconds (bbf_now). Display time zone is an IANA
 *                  name stored beside the UTC instant; presentation calendar (Solar Hijri/Gregorian) is a UI concern.
 * IDs              Stable entity IDs are canonical lowercase RFC 4122 UUID strings (36 chars + NUL, char[37]).
 *                  Package/module/capability IDs are ASCII "a-z0-9._-" ; capability id = "<name>@<major>".
 * ---------------------------------------------------------------------------------------------------------------
 */
#ifndef BBF_CONTRACT_H
#define BBF_CONTRACT_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>   /* memset for BBF_STRUCT_INIT_HEADER */

/* Phase 02 contract document version (SemVer). Minor = additive/compatible, major = breaking.
 * 1.1.0 (PH02-CR-001, pending independent E review): bbf_jobs_list + bbf_job_info (B REQ-2); bbf_storage_ext.h
 *       (C CR-C-01, additive); strict canonical SemVer in bbf_version_* (F-08, corrective: non-canonical strings such
 *       as "v1.2.3", "01.2.3" and "1.2" are invalid instead of silently equal); BBF_CORE_VERSION label (F-12);
 *       local-path policy names mapped network drives (F-09).
 *       Revision r2/r3 (A2 NO-GO follow-up, same version number, still pending E review): whole-range validation and one
 *       pre-release rule for bbf_version_satisfies, bbf_version_range_valid, package identity = exact canonical string
 *       without build metadata (bbf_version_package_valid/identical) (F-13/F-15/F-17); bbf_jobs_list true total (F-16);
 *       link-resolving bbf_path_is_local (F-14); storage-ext JSON shapes, asset path policy, cross-process restore
 *       exclusion, exact pin identity (F-18); bbf_settings fell_back 0/1/2 (F-19).
 *       No struct layout, status value or ABI change. ACCEPTED 2026-12-08 (E A2-GO, PH02-DEC-019).
 * 1.2.0 (PH02-CR-002, pending independent E review): additive only — bbf_net.h (D-01: explicitly authorized network
 *       access, WinHTTP production backend, redirect/bound/timeout/cancel policy, response metadata, bbf_transport v1
 *       adapter); bbf_file.h (D-02: bounded streaming files, no-follow opens, bbf_path_is_link); bbf_pkg_trust_gate
 *       in bbf_pkg.h (D-05, implemented by A in src/app; composition root wires the host's trust gate to the package
 *       manager, NULL without one); bbf_update.h (D-07, interface only, D implements); bbf_activation.h (D-08:
 *       versioned activation record, launcher selection, process spawn/restart).
 *       Revision r2 (E CR-002-NO-GO follow-up, same version number, never integrated before): F-24 header values
 *       validated (BBF_NET_HEADER_VALUE_MAX); F-25 security policy calls fail closed; F-26 writers refuse hard-linked
 *       files; F-27 revocation aborts in-flight requests and every later hop; F-28 duplicate record keys refused;
 *       F-29 process exit only when confirmed; F-30 certificate revocation (hard fail); F-31 BBF_NET_GET_MAX and
 *       adapter ceilings; F-32 post-open locality. New shared interfaces: bbf_jobs_cancel_id (B REQ-6);
 *       bbf_path_check_local + bbf_path_reason (B REQ-7); long-path file helpers and BBF_E_BUSY on sharing violations
 *       (C CR-C-05, behaviour only); bbf_pkgreg.h (PH02-DEC-011 shared package registry; interface only, C implements).
 *       No existing struct, prototype, status value, module ABI (1) or core API (1) changes; startup stays offline;
 *       production trust roots stay empty. ACCEPTED 2026-12-08 (E CR-002-GO).
 * 1.3.0 (PH02-CR-003, pending independent E review): additive only — installed-version membership in bbf_pkgreg.h
 *       (bbf_pkgreg_installed_change, bbf_pkgreg_commit_ex, bbf_pkgreg_installed, bbf_pkgreg_membership_json) and
 *       bbf_pin_add_verified in bbf_storage_ext.h (CR-C-06; legacy bbf_pin_add guarantees stated, unchanged); documented
 *       bbf_pin_list_json keys state/fenced/released_reason (+ new "installed"); D11-1 reference-set definition;
 *       bbf_pkg_bind_storage (REQ D-09), bbf_pkg_reconcile_pins and bbf_pkg_registry_restore (REQ D-10) in bbf_pkg.h;
 *       bbf_update_resume_restore (REQ D-10) in bbf_update.h. Interface only until C/D implement (contract-only in the
 *       core tree). Behaviour corrections with no prototype change: bbf_write_file_atomic temp-name text (F-34),
 *       bbf_net_download validates before touching the partial file (F-35), aborted WinHTTP calls discard their result
 *       (F-36), platform reader shares delete (F-37). No existing struct, prototype, status value, module ABI (1) or core
 *       API (1) changes.
 *       Revision r2 (E CR-003 NO-GO follow-up, text only, same version; no prototype, struct, status or code change):
 *       membership arrives as a packages.db schema increment that older storage refuses, and rollback restores the
 *       compatible pre-update registry (CR3-01, S19); three-valued verification outcomes, indeterminate trust never
 *       marks a package broken (CR3-02); pin-list "installed" meaningful only with state "verified" (CR3-03); no package
 *       pin while the registry is quarantined (CR3-04).
 * 1.4.0 (PH03-INT01 coordinated adoption, pending independent combined-head review): additive only, ONE revision for
 *       every owner-approved Phase 03 native change — PH03-CR-001 (bbf_api.h desktop API client over the single
 *       bbf_net backend; bbf_net_grant_acquire/release + bbf_net_revoke_all, N-11 reference-counted grants with
 *       bbf_net_authorize mapped to one implicit legacy grant; N-7 revoke-before-join); PH03-CR-D1 (bbf_pkg_diagnose_json,
 *       bbf_pkg_set_aside_registry bound to a "<class>:<sha256>" confirmation token, bbf_file_lock_acquire/unlock,
 *       bbf_paths_resolve, bbf_app_packages_diagnosis/diagnose_packages/set_aside); PH03-CR-D2 (bbf_pkg_native_entry_ex,
 *       BBF_PKG_ENTRY_ENGINE, bbf_pkg_check_module_desc/check_cap_table/native_binding_json, size-gated bbf_trust_gate
 *       verify_native_entry_ex/verify_descriptor/verify_table, BBF_TRUST_GATE_V1_SIZE); PH03-CR-D3 (bbf_pkg_active_ex,
 *       BBF_CAP_BUSY from package_state); A03 additive (bbf_pkg_set_aside_resume + BBF_PKG_RESUME_*,
 *       bbf_file_identity/rewind/load_path, bbf_path_identity, bbf_sqlite_peek, bbf_rename_noreplace, bbf_dl_path).
 *       Behaviour change of a 1.3.0 function (owner-approved, CR-D123 / A03 R3): bbf_pkg_native_entry refuses every
 *       signed engine package (BBF_E_INCOMPATIBLE); engines only through bbf_pkg_native_entry_ex + host verification.
 *       Other recorded behaviour: bbf_host_is_loaded is true while LOADING; diagnosis class interrupted_recovery.
 *       No existing struct layout, prototype, status value, module ABI (1), core API (1), bbf_trust_gate.abi (1) or
 *       bbf_pkg_config.abi (1) changes; v1-size gates keep the legacy rules. Owner decisions of 2026-12-09
 *       (P03-D-22, P03-D-23, P03-D-11..17) add, additively and size-gated: OD-1 include/bbf/bbf_storage_sync.h (1:1 bbf_ renames of the
 *       storage sync API, bbf_rev_ref / bbf_pull_stats {abi,size}); OD-4 bbf_approval_grant_ref / bbf_approval_check_ref
 *       (exact RevisionRef identity); OD-6 bbf_ui_workspace_ops, OD-8 bbf_account_state + bbf_ui_account_ops, OD-9
 *       bbf_ui_recovery_ops (bbf_ui_context appended members workspace_ops/account_ops/recovery_ops,
 *       BBF_UI_CONTEXT_V1_SIZE) and bbf_app_packages_resume. NOT in 1.4.0: OD-5 deletion markers (deferred), OD-7
 *       bbf_brand_rename (not introduced), the OD-2 state-machine amendment (coordinated, interim behaviour kept),
 *       PH03-CR-002 (interop) and every Phase 04/05/06 engine amendment. Engine activation stays disabled; production
 *       trust roots stay empty. */
#define BBF_CONTRACT_VERSION "1.4.0"
#define BBF_CONTRACT_VERSION_MAJOR 1
#define BBF_CONTRACT_VERSION_MINOR 4
#define BBF_CONTRACT_VERSION_PATCH 0

/* Host-facing core API version (PR #9 value retained; bumped only on an incompatible host contract change). */
#define BBF_CORE_API_VERSION 1

#if defined(__cplusplus)
#define BBF_EXTERN_C_BEGIN extern "C" {
#define BBF_EXTERN_C_END }
#else
#define BBF_EXTERN_C_BEGIN
#define BBF_EXTERN_C_END
#endif

/* Linkage for the core API. G0 links the core statically (BBF_STATIC is the only supported mode). */
#define BBF_API

/* printf-style format checking for variadic logging/error functions. */
#if defined(__GNUC__) || defined(__clang__)
#define BBF_PRINTF(fmt_index, first_arg) __attribute__((format(printf, fmt_index, first_arg)))
#else
#define BBF_PRINTF(fmt_index, first_arg)
#endif

/* Exported symbol of a native module DLL. */
#if defined(_WIN32)
#define BBF_MODULE_EXPORT __declspec(dllexport)
#else
#define BBF_MODULE_EXPORT __attribute__((visibility("default")))
#endif

typedef struct bbf_struct_header {
    uint32_t abi;   /* ABI generation of the table/struct family (e.g. BBF_MODULE_ABI) */
    uint32_t size;  /* sizeof() of the struct as compiled by its producer */
} bbf_struct_header;

/* offsetof-based "is this field present" check for append-only structs whose first members are {abi,size}. */
#define BBF_STRUCT_HAS(ptr, type, field) \
    ((ptr) != NULL && (size_t)((ptr)->size) >= offsetof(type, field) + sizeof(((type *)0)->field))

/* Designated-initialiser-free init (C99-compatible, also usable from C++). */
#define BBF_STRUCT_INIT_HEADER(var, type, abi_value) \
    do { memset(&(var), 0, sizeof(var)); (var).abi = (abi_value); (var).size = (uint32_t)sizeof(type); } while (0)

#endif /* BBF_CONTRACT_H */
