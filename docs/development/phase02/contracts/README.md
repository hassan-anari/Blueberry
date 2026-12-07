# Phase 02 contracts — v1.0.0

**The headers are authoritative.** This index only points to them; if a document and a header disagree, the header
wins and the document is a defect. Conventions shared by every header: `include/bbf/bbf_contract.h`.

| Contract | Header | Interface owner | Implementation owner | G0 state |
|---|---|---|---|---|
| Version, struct header, conventions (threads, lifetime, memory, UTF-8, time, IDs) | `include/bbf/bbf_contract.h` | A | — | complete |
| Status enum, errors, allocator, logging, SemVer, IDs, locale, build identity | `include/bbf/bbf_core.h` | A | A | status/errors/allocator/SemVer/build implemented; logging file+rotation NOT_IMPLEMENTED |
| Platform seam: threads/sync, dynamic loading, filesystem, data roots, disk space, network transport/policy, fault injection, process stats | `include/bbf/bbf_platform.h` | A | A | init/tag/time/URL policy/crash point implemented; rest NOT_IMPLEMENTED |
| SHA-256, Ed25519 verify, CSPRNG, hex | `include/bbf/bbf_crypto.h` | A | A | SHA-256 + hex implemented; Ed25519/RNG NOT_IMPLEMENTED (never reports valid) |
| Jobs, progress, cooperative cancel, event sequence | `include/bbf/bbf_jobs.h` | A | A | NOT_IMPLEMENTED (NULL-handle contract live) |
| Native module ABI 1 (PR #9 binary compatible) + negotiation | `include/bbf/bbf_module.h` | A | A | negotiation implemented and tested |
| Capability discovery and truthful states | `include/bbf/bbf_caps.h` | A | A | state names implemented; queries NOT_IMPLEMENTED |
| Host/registry lifecycle, A/B/C/D unload contract, trust gate | `include/bbf/bbf_host.h` | A | A (trust gate: D) | NOT_IMPLEMENTED |
| Storage: scope, transactions, revisions, outbox | `include/bbf/bbf_storage.h` | A | C | NOT_IMPLEMENTED seed |
| Settings and theme persistence | `include/bbf/bbf_settings.h` | A | C (schema with B) | NOT_IMPLEMENTED seed |
| Packages: classes, trust, catalog, install/remove/rollback, safe extract | `include/bbf/bbf_pkg.h` | A | D | kind→class implemented; rest NOT_IMPLEMENTED seed (predicates fail closed) |
| UI route registry and capability view model | `include/bbf/bbf_ui.h` | A | B | NOT_IMPLEMENTED seed |
| Composition root | `include/bbf/bbf_app.h` | A | A | skeleton: wires every service, reports real status |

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
