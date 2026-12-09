# Phase 02 contracts — v1.0.0

**The headers are authoritative.** This index only points to them; if a document and a header disagree, the header
wins and the document is a defect. Conventions shared by every header: `include/bbf/bbf_contract.h`.

| Contract | Header | Interface owner | Implementation owner | State (A1 @ `e3de6c7`, not yet integrated) |
|---|---|---|---|---|
| Version, struct header, conventions (threads, lifetime, memory, UTF-8, time, IDs) | `include/bbf/bbf_contract.h` | A | — | complete |
| Status enum, errors, allocator, logging, SemVer, IDs, locale, build identity | `include/bbf/bbf_core.h` | A | A | implemented (A1: file logging, rotation, ring tail) |
| Platform seam: threads/sync, dynamic loading, filesystem, data roots, disk space, network transport/policy, fault injection, process stats | `include/bbf/bbf_platform.h` | A | A | implemented (A1; F-02 URL policy hardened); production HTTPS transport absent → UNAVAILABLE by design |
| SHA-256, Ed25519 verify, CSPRNG, hex | `include/bbf/bbf_crypto.h` | A | A | implemented (A1: Ed25519 via Monocypher 4.0.2 when built with BB_FETCH_DEPS, else NOT_IMPLEMENTED; CSPRNG; file hashing) |
| Jobs, progress, cooperative cancel, event sequence | `include/bbf/bbf_jobs.h` | A | A | implemented (A1: condvar pool, bounded queue, events) |
| Native module ABI 1 (PR #9 binary compatible) + negotiation | `include/bbf/bbf_module.h` | A | A | negotiation implemented and tested |
| Capability discovery and truthful states | `include/bbf/bbf_caps.h` | A | A | implemented (A1) |
| Host/registry lifecycle, A/B/C/D unload contract, trust gate | `include/bbf/bbf_host.h` | A | A (trust gate: D) | implemented (A1); no trust gate = no native load (fail-closed) until D provides one |
| Storage: scope, transactions, revisions, outbox | `include/bbf/bbf_storage.h` | A | C | C real store on phase02/storage (not integrated); seed in integration |
| Storage extension (v1.1.0 proposal) | `include/bbf/bbf_storage_ext.h` | A | C | proposed, CR-001 |
| Settings and theme persistence | `include/bbf/bbf_settings.h` | A | C (schema with B) | NOT_IMPLEMENTED seed |
| Packages: classes, trust, catalog, install/remove/rollback, safe extract | `include/bbf/bbf_pkg.h` | A | D | kind→class implemented; rest NOT_IMPLEMENTED seed (predicates fail closed) |
| UI route registry and capability view model | `include/bbf/bbf_ui.h` | A | B | NOT_IMPLEMENTED seed |
| Composition root | `include/bbf/bbf_app.h` | A | A | skeleton: wires every service, reports real status |

## Current revision — ACCEPTED, FROZEN for downstream adoption

**v1.3.0 — PH02-CR-003 r2** (`CR-003.md`; E CR-003-GO on `514ca1f`; integrated via PR #26 merge `b4bfb86` and QA PR #25
merge `f3d7ab4`): installed-version membership as a packages.db schema increment + `bbf_pin_add_verified` (CR-C-06),
three-valued verification, REQ D-09/D-10 package/update entries, REQ D-11 WINHTTP import, F-34..F-37, DEC-021 notices,
composition plan. v1.2.0 (`CR-002.md`) and v1.1.0 (`CR-001.md`) are ACCEPTED. New v1.3.0 storage/package/update
interfaces are contract-only until C and D implement them; changes require a new CR with independent E review.

### Earlier (accepted)

**v1.1.0 — PH02-CR-001** (`CR-001.md`): job enumeration, storage extension header, strict SemVer (F-08), version label
(F-12), mapped-drive policy (F-09). Proposed on the A follow-up PR; not integrated before independent E GO. B/C
request dispositions: `INTEGRATION_ENABLEMENT.md`.

## Versioning

- `BBF_CONTRACT_VERSION` (document SemVer): minor for additive changes, major for breaking. Each published revision
  is identified by the integration commit SHA posted in the `[PH02][A-CORE]` comment that announces it.
- `BBF_CORE_API_VERSION` = 1 and `BBF_MODULE_ABI` = 1 are unchanged from PR #9 (PH02-DEC-001).
- Status values are frozen; new codes are appended (PH02-DEC-002).

## Contract tests

`tests/contract/test_status.c` (frozen values/names), `test_abi.c` (PR #9 layout, negotiation, incompatible
rejection, table size checks, provider-owned free, UTF-8 crossing), `test_stubs.c` (no stub reports success; app
reports truthful service status), header self-containment (C99 -pedantic, each header alone and twice) and C++11
compilation of all headers.

## Return conventions (F-05)

Two conventions coexist in contract v1.0.0 and are kept unchanged (changing them would be a breaking revision):

- **Status functions** return `bbf_status`: `BBF_OK` (0) on success, a negative code otherwise.
- **Predicates** return `1` (true) / `0` (false) and are named as questions: `bbf_job_wait` (1 = done before the
  timeout), `bbf_job_done`, `bbf_job_cancelled`, `bbf_path_component_safe`, `bbf_cap_list_contains`,
  `bbf_host_is_loaded`, `bbf_exists`, `bbf_dl_is_loaded`, `bbf_thread_is_main`, `bbf_version_valid`,
  `bbf_uuid_is_canonical`, `bbf_net_available`.

Pitfall: `bbf_job_wait(j, t) == BBF_OK` is a bug — `0` means *timed out*. Compare predicates with `!= 0`, never with
status constants. Future additive revisions use `_is_` / `_has_` names for predicates. E's acceptance tests guard
misuse.
