# PH03-CR002-D01 — handoff

**Status: READY-FOR-OWNER-CONTRACT-REVIEW** (design only; nothing implemented, adopted, activated, signed or merged).

Task: design the coordinated native engine interop, executable runtime trust and verified asset-resolution contract.
Extends and reconciles [`PH03-CR-002.md`](../PH03-CR-002.md); **that file and its status (DRAFT / PREPARATION ONLY) are
unchanged** by this task.

| Item | Value |
|---|---|
| Branch | `phase03/cr002-interop-design` |
| Exact starting point | `d9d12f0e58016af39d41163994aaa6e20c5571d1` (`phase03/integration-candidate`, contract 1.4.0) |
| Draft PR | #62 → `phase03/integration-candidate` (not for merge) |
| Files | only `docs/development/phase03/contracts/cr002-design/*.md` (9 files) |
| Scope limits honoured | no implementation, public-header, schema, fixture, workflow or package change; no activation, provider call, signing, deployment or merge; no force-push |

## Checkpoint log (remote SHAs verified on GitHub after each push)
| # | Content | Remote SHA |
|---|---|---|
| 1 | branch + handoff skeleton | `ed1a6208fae695ee8684711f0e6447b30b6da204` |
| 2 | DESIGN, RUNTIME_TRUST | `54a27219b6000935a6f680d7f498c8e50d70ea13` |
| 3 | CONTRACT_DELTA, ASSET_RESOLUTION | `82152b95ed31f5317d59e8a0d07f27d20c0f8207` |
| 4 | INTERFACE_RECONCILIATION, IMPLEMENTATION_PLAN, ACCEPTANCE_MATRIX, OWNER_DECISIONS | `626dcdf32dbba67ede2b3e0b7c2e1ab0b94e75c2` |
| 5 | this final handoff (status READY-FOR-OWNER-CONTRACT-REVIEW) | see PR #62 head (a commit cannot contain its own SHA) |

All commits are docs-only and carry `[skip ci]`; no executable source changed, so no CI is required for this design.

## Frozen inputs read (branch heads at review time)
Base tree: `bbf_interop_v1.h`, `bbf_module.h`, `bbf_host.h`, `bbf_pkg.h`, `bbf_caps.h`, SPEC §9, `engine.v1.json`,
`operations.v1.json`, `subtitle.v1.json`, `director.v1.json`, `src/core/bbf_host.c`, `src/platform/bbf_proc.c`,
`src/packages/pkg_engine.c`, `pkg_ops.c`, `pkg_internal.h`, CR-001, CR-002, CR-D123, CONTRACT_1_4_ADOPTION.
PR heads: #34 `aa6727f`, #35 `02a57d4`, #36 `a8984d8`, #38 `0b2b314`, #41 `12b4062`, #55 `d9d12f0`, #61 `650bc2e`,
#39 `56f7a92`, #44 `000e614`, #46 `d623737`, #56 `285adb8`, #53 `a377b96`, #49 `54901bd`, #54 `68b214d`, #51 `6b7654e`,
#57 `f8400ac`, #52 `4a94e25`, #58 `0bdc47f`.
Accepted vs implementation vs proposal is classified in DESIGN.md §1. Subtitle I02 (`5919ce0`) and Semantic J02
remediation are treated as **unaccepted implementation**.

## Verification performed / not performed
- PERFORMED: source and document review of every input above; cross-check of current loader flags, lease lifetime and
  trust-gate sequence against the design.
- NOT RUN: ABI size assertions (no C compiler in the design sandbox). All x64 sizes in CONTRACT_DELTA are **computed**
  (media 72, host_api 72, services 96, gate 88) and must be asserted by ACCEPTANCE_MATRIX ABI-01/02 (IMPLEMENTATION_PLAN 1.2).
- NOT RUN: any Windows/Linux build, test, package import or engine execution (out of scope).

## Known limitations of the design
- Linux runtime loading relies on soname binding to preloaded objects (documented, CI-only platform).
- A library that pins itself in memory cannot be unmapped; the host then marks the process tainted (RUNTIME_TRUST §8).
- Host-side JSON Schema validation strategy is a private A-CORE choice (INTERFACE_RECONCILIATION §4.5).

## Exact next action
Owner reviews DESIGN.md → OWNER_DECISIONS.md (OD-1…OD-13) and records decisions. On acceptance: F starts
IMPLEMENTATION_PLAN step 1.1 on a new branch; A/D steps 2.x only after G0.2 (N-12 final combined-head re-acceptance).
Until then: no engine activation; CR-002 remains a separate gate; Director GPU disabled (F4 NO-GO, TB-012 open);
Semantic model activation blocked; no production signing or redistribution clearance claimed.
