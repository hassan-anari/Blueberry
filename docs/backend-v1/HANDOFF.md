# Phase 02.5 — Unified contract finalization: handoff

Role: F (Architecture & Contract Lead). PR #22, branch `docs/backend-agent-contract-v1`, Draft. Updated 2026-12-09.

## Baseline and checkpoints
| ID | SHA | Content | Verification |
|---|---|---|---|
| base | `7b7a052f7d52a7cf347c408fb4d7660b7e52f025` | original PR #22 HEAD | — |
| main | `6eaf7681153a06555e82420142e739307f532372` | accepted main baseline | — |
| CP-1 | `0cafc24` | `--no-ff` merge of main (history preserved, no force-push) | remote ref verified |
| CP-2 | `997c22c780c2f01c5a208914bd9e9f3eb95c451e` | shared schemas, policy tables (WIP, `[skip ci]`) | remote ref verified |
| CP-3 | `2e5c2ba64a084e364bc14bac085df41878bd9095` | OpenAPI, schemas, fixtures, native headers, validator, CI | CI `contracts-v1` PASS (push run 48214568640, PR run 48214575474) |
| CP-4 | final candidate SHA (see PR #22 head) | SPEC.md, README, backend-v1 reconciliation, this handoff | CI `contracts-v1` on that SHA |

Push method: the Git Data API replay script (`ghpush.py`, kept outside the repository), because plain HTTPS push has no credential helper. It preserves commit SHAs. No commit was force-pushed or discarded, and main was not changed.

## Commands
```
python3 -m venv .venv && .venv/bin/pip install --no-deps --require-hashes --only-binary=:all: -r tools/contracts/requirements.txt
cc -std=c99 -pedantic -Wall -Wextra -Werror -Iinclude tools/contracts/native_abi_test.c -o native_abi_test && ./native_abi_test > abi.json
.venv/bin/python tools/contracts/validate.py --native-abi abi.json --report report.json
```

## Results
- **CI result: PASS.** 2206 assertions, 0 failed, across 10 checks:

  | Check | Assertions |
  |---|---|
  | schemas | 529 |
  | openapi | 713 |
  | catalogue | 223 |
  | local-compat | 11 |
  | examples | 73 |
  | states | 184 |
  | isolation | 28 |
  | sync | 220 |
  | sse | 181 |
  | native | 44 |

- **Native ABI test: PASS.** It is compiled and executed on Linux x64 with gcc. Windows x64 evidence is **cross-compilation only**: mingw-w64 compiles the fixture with C99 `-pedantic -Werror`, so the compile-time layout asserts hold for the Windows x64 target, but nothing is executed on Windows. Windows runtime execution of the ABI fixture is not evidenced. The accepted native contract is unchanged at 1.3.0.
- **OpenAPI size:** 50 paths and 59 HTTP operations (verified by QA; SPEC.md's "50 operations" counts paths).
- **Not run:** a live backend, a live WinHTTP client, engines and provider calls. None of them exists in scope. All fixtures are synthetic.

## Contract versions and locations
`contracts/v1` holds these sources: OpenAPI `blueberry-api` 1.0.0 (`/api/v1`), the schemas `common`, `domain`, `sync`, `auth`, `events`, `agent` and `native/*` at 1.0.0, the policy tables, and the proposed headers `bbf_api_client_v1.h` and `bbf_interop_v1.h`. The normative text is in [SPEC.md](../../contracts/v1/SPEC.md).

## Decisions
- **BE-016 to BE-021** were selected under owner delegation. They are recorded in [DECISION_REGISTER.md](DECISION_REGISTER.md).
- **O-06 and O-24 (envelope) are resolved.**
- **O-07, O-08, O-09, O-13 and O-23 are partly resolved.**
- **O-15 and O-16: retention defaults approved for development** (owner, 2026-12-09): account deletion grace 14 days; tombstoned payloads retained 30 days; rejected or unreferenced objects 7 days; encrypted backups 35 days; active conversation history and approved memory kept until explicit deletion; every deletion invalidates derived retrieval data (indexes, embeddings, caches) immediately; export of owned data is preserved. Real multi-user deployment remains separately gated, and legal/production confirmation is still required before real user data.
- **Lucide 0.468.0 is replaced by Hugeicons** Stroke Rounded 4.4.0 (PH02-DEC-021 and PH02-DEC-026).
- Owner policy is unchanged: Personal-use, Win11 x64 primary, Ed25519 with empty production trust, C99/CUI, no telemetry, Instagram-only V1, FA/EN, GitHub CI. The OpenRouter development policy (BE-007) is also unchanged.

## Remaining obligations (not done here, by design)
1. **Phase 03 storage CR.** This covers:
   - m0005: the sync metadata, the remote-revision cache and `legacy_status`.
   - New outbox transitions: `blocked→pending` and `conflict→failed`.
   - A claim predicate so that a resolved conflict stops blocking.
   - The `unknown` reconcile flow.
2. **Phase 03 network CR.** It adopts `bbf_api_client_v1.h` into `include/bbf`. It also needs the N-11 grant refcount, the N-7 revoke-before-join and real WinHTTP tests (SSE, upload, refresh).
3. **Before native engine packages are enabled:** N-12, then adopt `bbf_interop_v1.h` through a CR.
4. **Owner decisions still open:**

   | Decision | Topic |
   |---|---|
   | O-01 | licence |
   | O-02 | Windows 10 |
   | O-10 and O-11 | provider eligibility |
   | O-15 and O-16 | legal/production confirmation of the development retention defaults |
   | O-18 | Meta |
   | O-19 | hosting |
   | O-20 | pricing |

**Blockers: none** for contract review.

## Proposed workstreams (max five active)
Phase placement: Director/3D is **Phase 05**. Media, ASR, Subtitle and Render are **Phase 06**; independent engine development against `fixtures/native` and `bbf_interop_v1.h` may start earlier, but nothing is enabled before N-12 and the interop CR.

| WS | Phase | Owner | Depends on | File boundary |
|---|---|---|---|---|
| WS-1 Backend core | 03 | F (Backend) | contracts/v1 | `server/**` (new), implements OpenAPI, isolation and sync fixtures as tests |
| WS-2 Storage & Domain (desktop sync storage) | 03 | C | CR m0005; WS-1 fixtures only | `src/storage/**`, `include/bbf/bbf_storage*.h`, migrations |
| WS-3 Core, Desktop Transport & Integration (API client) | 03 | A | N-11, N-7, CR from `bbf_api_client_v1.h` | `src/net/**`, `include/bbf/bbf_net.h`, new `bbf_api.h` |
| WS-4 Director/3D engine | 05 | engine team (per phase plan) | N-12, `bbf_interop_v1.h` CR, `fixtures/native` | `engines/director/**` |
| WS-5 Media/ASR/Subtitle/Render engines | 06 (independent development allowed earlier) | engine team (per phase plan) | N-12, `bbf_interop_v1.h` CR, `fixtures/native` | `engines/media|asr|subtitle|render/**` |

Other owners: Native UI is B. Packages & Recovery is D (single package-manager owner for N-12). Independent QA is E.

E verifies every workstream against `contracts-v1` CI, which stays required. F owns `contracts/**` and approves changes to it, and those changes must be additive within v1. Phase 04 Agent starts once WS-1 is accepted, against the `agent.v1` envelope.

**Next action:** independent review of PR #22. It is not to be merged and not marked ready without owner instruction.
