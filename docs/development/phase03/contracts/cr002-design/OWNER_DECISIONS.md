# Owner decisions (PH03-CR002-D01 requests, recorded for PH03-CR002-I01)

## Decision record (owner, 2026-12-10, PH03-CR002-I01 task statement)

| ID | Decision |
|---|---|
| OD-1 … OD-12 | **APPROVED** as recommended below, **with Amendments A, B and C** |
| OD-13 | **NOT APPROVED** as proposed. The accepted Subtitle I02 behaviour is preserved: an explicitly pinned template that is not installed is `BBF_E_NOT_FOUND` (Amendment B) |

### Amendment A — lifecycle correctness (normative; RUNTIME_TRUST §4 is rewritten accordingly)
Five accounts are kept apart: (1) active calls and jobs, (2) outstanding result buffers, (3) instance-owned asset and
runtime references, (4) module-load-generation leases, (5) process-pinned runtime mappings. Instance-owned references
are released by `destroy()` and therefore never block the unload check (no circular shutdown). Quiesce → drain → destroy
→ unmap is one host state machine on the main thread. A lease released on a worker thread never unmaps code: final
unmapping is scheduled to the host's main-thread reaper. Invalid-result quarantine refuses new work immediately but
unloads only through the normal idle path, never while calls, buffers or references remain.

### Amendment B — status semantics (normative; CONTRACT_DELTA §11 holds the operation-specific mapping)
`BBF_E_NOT_FOUND` = an explicitly requested asset or version is not installed · `BBF_E_UNAVAILABLE` = a capability or
runtime is unavailable · `BBF_E_VERIFY` = identity, digest or verification mismatch · `BBF_E_BUSY` = package or runtime
in use. These match the frozen `bbf_core.h` meanings (NOT_FOUND -3, UNAVAILABLE -24 "capability/package/service not
installed or not available now", VERIFY -5, BUSY -10); no status value is added or changed.

### Amendment C — trust scope (normative; RUNTIME_TRUST §0)
The mechanism establishes package identity, verified loading, dependency integrity and lifecycle ownership. **It is not
a sandbox**: verified native code runs with the full rights of the Blueberry process. Any executable package or runtime
whose bytes or manifest identity change receives a new immutable package version. The shared VC++ runtime package is
approved as an architectural direction only — **not** as redistribution clearance.

Original requests (each with its recommendation):

Each decision has a recommendation; nothing is adopted until the owner records a decision (DECISION_LOG row by the owner
or by the integration agent on the owner's instruction). "Blocks" = what cannot start until decided.

| ID | Decision | Options | Recommendation | Blocks |
|---|---|---|---|---|
| OD-1 | Adopt the CR-002 extension as native contract **1.5.0** with `bbf_interop.h` = frozen v1 + additive minor-1 section | (a) adopt as designed; (b) adopt interop v1 only (CR-002 original plan) and defer services; (c) reshape | **(a)** — (b) leaves IR-05/IR-04/F4/F10/F15 without a product route, so no engine could be activated anyway | IMPLEMENTATION_PLAN 1–2 |
| OD-2 | Runtime trust model | (a) host-leased runtime library packages, host-only mapping (RUNTIME_TRUST); (b) Director F8 option A (`runtime_path` returns a verified path); (c) Media `AddDllDirectory` model; (d) module wrapper (`director_gpu@1`) | **(a)**. (b)/(c) fail RT-2/RT-6/RT-7 (path hand-off, process-wide search); (d) duplicates lifecycle. Dummy module entry stays rejected | 2.1–2.5 |
| OD-3 | Package schema for kind `runtime` | (a) schema 1 kept, `entry` must name `runtime.manifest.json`; (b) package schema 2 with optional `entry` | **(a)** — fails closed on old hosts/pms, no schema migration | 2.1, 4.1 |
| OD-4 | VC++ runtime for ORT (and any MSVC-built runtime) | (a) one shared `runtime.vcredist-x64` package exact-bound by dependents; (b) app-local copies inside each runtime; (c) require system-installed VC++ redistributable | **(a)** — (b) produces base-name conflicts between runtimes (refused by design); (c) is "assumed installed", which F15 forbids. Redistribution terms remain a legal gate | 4.6 |
| OD-5 | Semantic optional model runtime | (a) ORT 1.32.0 CPU INT8 as the only candidate runtime package (QA #58 scoped recommendation), Tract engineering-only; (b) keep both; (c) none | **(a)** as *mechanism* only; model activation stays **blocked** pending model quality (F1/F2), human quality, trust acceptance and legal (G11/D3). No `semantic@1` | 4.6 |
| OD-6 | Semantic stays private within Subtitle; semantic options enter through `subtitle@1 compose` (feature-gated) | (a) yes; (b) public `semantic@1` | **(a)** (task constraint; J01 P2 rejected) | 4.3 |
| OD-7 | System32-shadowing libraries in runtime packages (Mesa `opengl32.dll`) | (a) forbidden; (b) per-package owner exception list | **(a)** for product; Mesa remains a CI device. Revisit only with the GPU gates | 4.5 |
| OD-8 | Updating a process-pinned runtime | (a) `BBF_E_BUSY` "in use until restart", user restarts, applied before engines load; (b) new staged "apply at next start" pm feature | **(a)** now; (b) as a later UX improvement | 4.1 |
| OD-9 | Director scene pinning a missing/mismatched pack | (a) hard failure `BBF_E_UNAVAILABLE`/`BBF_E_VERIFY`; (b) placeholder + `warnings[]` | **(a)** — consistent with "explicitly pinned assets fail truthfully"; placeholders only for unpinned content | 4.4 |
| OD-10 | Withdraw `host->path(BBF_ROOT_PACKAGES)` from signed engine modules at 1.5.0 | (a) yes (NULL); (b) keep for transition | **(a)** — no engine is active, so nothing shipped breaks; keeping it invites store scans | 2.4 |
| OD-11 | Host-side schema validation of requests/results | (a) mandatory for every engine call; (b) engine-side only | **(a)** (defence in depth; result validation protects storage) | 2.6 |
| OD-12 | `director_view@1` | (a) record declarations now, adopt with Director Studio; (b) adopt in 1.5.0 | **(a)** | Director Studio |
| OD-13 | Subtitle template unavailable status | (a) `BBF_E_UNAVAILABLE` (contract-wide "not installed"); (b) `BBF_E_NOT_FOUND` (I02) | ~~(a)~~ — **owner: NOT APPROVED; (b) `BBF_E_NOT_FOUND` kept** | 4.3 |

Gates the owner keeps (not decided by this CR, restated so nothing is implied): production signing and trust roots
(DEC-009) — **no production signing is claimed**; redistribution clearance for FFmpeg (LGPL), ASR (GPL-3.0-or-later),
FriBidi (LGPL), ONNX Runtime (MIT) + VC++ redistributables, model weights (G11) — **no redistribution clearance is
claimed**; Director GPU memory F4 (NO-GO) and TB-012 physical GPU — **not waived, GPU stays disabled**; Semantic model
quality, trust and legal acceptance — **model activation stays blocked**; physical-hardware tests (Media HW decode,
owner machines); N-12 final combined-head re-acceptance; owner-profile recovery acceptance; Core-only distribution with
explicit optional-package downloads — **preserved**.
