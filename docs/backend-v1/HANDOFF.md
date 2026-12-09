# Phase 02.5 — Unified contract finalization: handoff

Role: F (Backend and Contracts). PR #22, branch `docs/backend-agent-contract-v1`, Draft. It is not merged and not marked ready. Updated 2026-12-09 after the targeted QA remediation (C1–C6).

## Baseline, checkpoints and provenance
| ID | SHA | Content | Verification |
|---|---|---|---|
| base | `7b7a052f7d52a7cf347c408fb4d7660b7e52f025` | original PR #22 HEAD | — |
| main | `6eaf7681153a06555e82420142e739307f532372` | accepted main baseline (PR base) | — |
| CP-1 | `0cafc24` | `--no-ff` merge of main (history preserved, no force-push) | remote ref verified |
| CP-2 | `997c22c` | shared schemas and policy tables (WIP, `[skip ci]`) | remote ref verified |
| CP-3 | `2e5c2ba` | OpenAPI, schemas, fixtures, native headers, validator, CI | `contracts-v1` PASS |
| CP-4 | `917f55dc1a85cbbff82f57aeb2e32daa838bd078` | first review candidate | `contracts-v1` PASS; QA verdict **NO-GO (C1–C6)** |
| QA | `273289c`, `7beed1909cfef34ef08b9fc03c6257edd3f7e6d3` | QA (E) handoff corrections and review evidence (`qa/contracts-v1-phase02.5/REVIEW.md`, `adversarial.py`, workflow `qa-contracts-v1-review`; CI 48216824766) | fast-forwarded into this branch **unchanged**: author, SHAs and files preserved |
| CP-5 | remediation WIP (`[skip ci]`) | C1–C5 contract changes | local only |
| CP-6 | `80a892a18562c982403033d09fee195e1ebf945f` | accepted contract candidate: C1–C6 remediation, SPEC/README/register/handoff | `contracts-v1` 48220796417 (PR), 48220787452 (push) PASS 3849/0, 13 checks |
| QA-Δ | `dfa04d5737372be02bf52099ea39904ac1ab5a92` | QA (E) delta review evidence (`REVIEW-DELTA.md`, `delta_80a892a.py` 66/66, `win_min_sizes.c`), QA CI 48222771769 success, verdict **GO**, C1–C6 closed | fast-forwarded unchanged |
| CP-7 | closure docs commit (this file, PR description) | records GO and the enforcement gap; contract contents identical to `80a892a` | `contracts-v1` on the final head |

Push method: Git Data API replay script (`ghpush.py`, kept outside the repository). It preserves commit SHAs. No commit was force-pushed, rewritten or discarded, and main was not changed.

## Commands
```
python3 -m venv .venv && .venv/bin/pip install --no-deps --require-hashes --only-binary=:all: -r tools/contracts/requirements.txt
cc -std=c99 -pedantic -Wall -Wextra -Werror -Iinclude tools/contracts/native_abi_test.c -o native_abi_test && ./native_abi_test > abi.json
x86_64-w64-mingw32-gcc -std=c99 -pedantic -Wall -Wextra -Werror -Iinclude tools/contracts/native_abi_test.c -o native_abi_test.exe   # compile only
.venv/bin/python tools/contracts/validate.py --native-abi abi.json --report report.json
.venv/bin/python qa/contracts-v1-phase02.5/adversarial.py --native-abi abi.json      # original QA probes, unchanged (evidence)
```

## C1–C6 closure matrix
| # | Finding | Correction | Machine evidence |
|---|---|---|---|
| C1 | Closed schemas against forward-compatible readers | **Writer and reader separated.** Published schemas are strict writer schemas. The reader profile is generated from them, never hand-maintained, using `policy/compat.v1.json`: objects opened, `oneOf`→`anyOf`, and 49 extensible enums with declared fallbacks. 12 closed enums guard security and effect semantics, and every enum is classified exactly once. Required members, types, patterns, consts and closed enums are preserved. Block payloads dispatch by `if/then`, so an unknown kind renders its fallback. **Events:** an unknown SSE type advances `seq` and is ignored, while `must_understand` degrades without reconnect. **Clients and data:** clients emit only `x-since` ≤ the advertised version, and entity data is kept verbatim. | check `compat`: every valid example plus an unknown member at every object level passes the reader; dropping a required member or retyping a known one fails it; extensible enums accept future tokens and closed ones do not; 16 named positive and negative cases with reader decisions; emission rule. SSE fixtures `unknown-event-*`, `unknown-member-in-known-event` |
| C2 | Expired idempotency record and an advanced head | **Revision-aware queries.** `ReconcileQuery` carries (key, op_id, entity, id, rev, op, sha256) and is bound to the session device. **Answers:** `applied` (head unchanged or advanced), `superseded` (competing revision, with `same_effect` for an equal digest or both tombstones), `not_applied` only when proven absent, `in_progress`, and `indeterminate` when evidence is insufficient. **Evidence and safety:** content-free `RevisionEvidence` survives payload purge for the entity's life, followed by a purge marker until account deletion. Missing evidence is never `not_applied`, and uncertain or superseded ops are never resent. The outbox mapping is checked against the state machine. | fixtures `sync/09`, `sync/11` (head advanced, head equal, different digest, same digest, proven absent then re-push, purged entity, own and foreign tombstone, device binding, cross-tenant, in progress); invalid examples for key-only, delete-with-digest, not_applied without evidence and superseded without head |
| C3 | Scope-stream recovery | **Stream identities.** `scope:<ws>` and `scope:<ws>:<brand>` each have their own gap-free seq. A brand-restricted member cannot open the workspace-wide stream (403), and the sync seq is never an event seq. **Recovery.** `Blueberry-Event-Seq` watermark, then buffer frames > W (bounded), then snapshot, then apply W+1… idempotently. Attempts are bounded, then degraded polling. A reset is applied, then the client re-subscribes without `Last-Event-ID`, so there is no loop. **Jobs.** `Job.version` replaces the ambiguous `last_event_seq`, and account-level jobs are polled. | 9 recovery scenarios in `sse/recovery.json`, each consistent with the server projection and bounded: race during snapshot, brand filter, replay, replay expiry, reset without a loop, unknown event, must_understand, buffer overflow, polled account job. Also 5 isolation cases |
| C4 | Native interop insufficient | **Operation table.** `operations.v1.json` covers all 12 engine operations: ASR 2, Subtitle 6, Render 1, Director 3. Each has an input and output schema, and `EngineRequest`/`EngineResult` dispatch on the pair. **ASR transport:** host PCM 16 kHz, mono, f32 through `bbf_pcm_source_v1` (bounded pull, host-owned, cancellable), with no FFmpeg in ASR and no fully resident recording. **Pipeline:** ASR outputs `Transcript`, and Subtitle compose consumes it (digest-bound) and produces `SubtitleDocument`. **Manifests:** they carry the exported `*_MIN_SIZE` (x64: media 64, asr 40, others 32) and operation lists, all validated. | check `native`: valid and invalid request and result fixtures for every operation (48), dispatch rejection, header ops equal the table, PCM constants equal the schema, manifest sizes equal ABI output, feature and operation subsets |
| C5 | CI coverage | **Triggers.** `contracts-v1` runs on every pull request (any base branch, no path filter), on pushes to main, `integration/**`, `phase*/**`, `docs/**`, `contracts/**` and `qa/**`, and on manual dispatch. **Cost.** The job is deterministic, takes about 1 minute, and cancels superseded runs. **Windows.** Reported as cross-compilation only. | check `ci` reads the workflow itself: no path filter, branches covered, pinned SHAs, cancel-in-progress |
| C6 | Text corrections | **Counts and phases.** SPEC states 50 paths and 59 HTTP operations. Phases: Director/3D is 05, and Media/ASR/Subtitle/Render are 06. **Owners:** A Core, Desktop Transport and Integration; B Native UI; C Storage and Domain; D Packages and Recovery; E Independent QA; F Backend and Contracts. **Retention:** the approved development defaults are kept only in `limits.v1.json` (`retention.*`, `retention_policy`). The QA handoff corrections are adopted. | checks `openapi` (counts), `catalogue` (14/30/7/35 values, policy statements, no duplicated numbers in SPEC) |

**Original QA probes on the corrected tree.** Q0, Q2 and Q4 report OK. Q1, Q3 and Q5 still print CONFIRMED by construction:
- **Q1** validates the writer schemas, which stay strict by design. Its own required correction is the separate reader profile.
- **Q3** always records CONFIRMED.
- **Q5** translates `**` to a single path segment, so it cannot recognise an unfiltered trigger.

The corrected regression (check `qa-regression`, 47 assertions) replays each probe scenario against the corrected expectations. The probe script itself is left unchanged as evidence.

## Results
- **Local result: PASS.** 3849 assertions, 0 failed, across 13 checks:

  | Check | Assertions |
  |---|---|
  | schemas | 616 |
  | openapi | 715 |
  | catalogue | 236 |
  | local-compat | 11 |
  | examples | 78 |
  | compat | 964 |
  | states | 184 |
  | isolation | 33 |
  | sync | 338 |
  | sse | 451 |
  | ci | 14 |
  | native | 162 |
  | qa-regression | 47 |

  The CI result on the final SHA is given in the PR description.
- **Native ABI evidence.**
  - Compiled and executed on Linux x64 in CI (gcc). Locally it was also run on aarch64 with zig cc.
  - Windows x64 is cross-compiled only, with mingw-w64 in CI and zig locally. The compile-time layout asserts hold, but nothing is executed on Windows, so Windows runtime execution is not evidenced.
  - The accepted native contract is unchanged at 1.3.0, with module ABI 1 and core API 1.
- **Not run (out of scope):** a live backend, a WinHTTP client, engines and provider calls. All fixtures are synthetic.

## Contract versions and locations
`contracts/v1` holds:
- OpenAPI `blueberry-api` 1.0.0 (`/api/v1`): 50 paths, 59 HTTP operations.
- Writer schemas `common`, `domain`, `sync`, `auth`, `events` and `agent` at 1.0.0, together with the generated reader profile.
- `native/*` 1.0.0, including `operations`.
- Policy tables `errors`, `limits` (with retention), `compat`, `roles`, `merge` and `state-machines`.
- Proposed headers `bbf_api_client_v1.h` and `bbf_interop_v1.h`.

Version 1.0.0 is a pre-release candidate: changes before first release are not versioned. Normative text is in [SPEC.md](../../contracts/v1/SPEC.md).

## Decisions
- **New decisions:** BE-016 to BE-021 (first candidate) and BE-022 to BE-025 (remediation), all recorded in [DECISION_REGISTER.md](DECISION_REGISTER.md).
- **Resolved:** O-06 and O-24 (envelope).
- **Partly resolved:** O-07, O-08, O-09, O-13 and O-23.
- **O-15 and O-16: development retention defaults approved (owner, 2026-12-09).** These cover account deletion grace (14 days), tombstoned payloads (30 days), rejected or unreferenced objects (7 days) and encrypted backups (35 days). Conversation history and approved memory are kept until explicit deletion, every deletion invalidates derived retrieval data immediately, and export of owned data is preserved. Legal and production confirmation is still required before real user data, and real multi-user deployment remains separately gated.
- **Icons:** Lucide 0.468.0 is replaced by Hugeicons Stroke Rounded 4.4.0 (PH02-DEC-021 and PH02-DEC-026).
- **Owner policy unchanged:** Personal-use, Win11 x64 primary, Ed25519 with empty production trust, C99/CUI, no telemetry, Instagram-only V1, FA/EN, GitHub CI. The OpenRouter development policy (BE-007) is also unchanged.

## Remaining implementation obligations (not done here, by design)
1. **Phase 03 storage CR (C).** It covers:
   - m0005: sync metadata, the remote-revision cache and `legacy_status`;
   - new outbox transitions `blocked→pending` and `conflict→failed`, plus a claim predicate so a resolved conflict stops blocking;
   - mapping reconcile answers onto the outbox (`unknown→succeeded|pending|conflict`), with the quarantine table for unprocessable change items.
2. **Phase 03 backend (F).** It covers:
   - the OpenAPI surface, with the server validating requests against the writer schemas;
   - `RevisionEvidence` and purge markers;
   - transactional event append to every stream identity, with the `Blueberry-Event-Seq` watermark;
   - per-stream replay retention;
   - deletion-time invalidation of derived data.

   The fixtures become the backend's acceptance tests.
3. **Phase 03 network CR (A).** It adopts `bbf_api_client_v1.h` into `include/bbf`. It also needs:
   - the N-11 grant refcount and the N-7 revoke-before-join;
   - real WinHTTP tests (SSE, upload, refresh);
   - the reader profile and the §5.3 recovery in the client.
4. **Engines.** N-12 (D) comes first, then the `bbf_interop_v1.h` CR adds `bbf_pcm_source_v1` and `bbf_asr_v1`. Director follows in Phase 05, and Media, ASR, Subtitle and Render in Phase 06.
5. **Owner decisions still open:**

   | Decision | Topic |
   |---|---|
   | O-01 | licence |
   | O-02 | Windows 10 |
   | O-10 and O-11 | provider eligibility |
   | O-15 and O-16 | legal/production confirmation of the development retention defaults |
   | O-18 | Meta |
   | O-19 | hosting |
   | O-20 | pricing |

**Blockers: none** for the delta review.

## Proposed workstreams (max five active)
Phase placement: Director/3D is **Phase 05**. Media, ASR, Subtitle and Render are **Phase 06**. Independent engine development against `fixtures/native`, `operations.v1.json` and `bbf_interop_v1.h` may start earlier, but nothing is enabled before N-12 and the interop CR.

| WS | Phase | Owner | Depends on | File boundary |
|---|---|---|---|---|
| WS-1 Backend core | 03 | F (Backend and Contracts) | contracts/v1 | `server/**` (new), implements OpenAPI, and the isolation, sync, SSE and compat fixtures as tests |
| WS-2 Storage & Domain (desktop sync storage) | 03 | C | CR m0005; WS-1 fixtures only | `src/storage/**`, `include/bbf/bbf_storage*.h`, migrations |
| WS-3 Core, Desktop Transport & Integration (API client) | 03 | A | N-11, N-7, CR from `bbf_api_client_v1.h` | `src/net/**`, `include/bbf/bbf_net.h`, new `bbf_api.h` |
| WS-4 Director/3D engine | 05 | engine team (per phase plan) | N-12, `bbf_interop_v1.h` CR, `fixtures/native` | `engines/director/**` |
| WS-5 Media/ASR/Subtitle/Render engines | 06 (independent development allowed earlier) | engine team (per phase plan) | N-12, `bbf_interop_v1.h` CR, `fixtures/native` | `engines/media|asr|subtitle|render/**` |

**Other owners:**
- B owns Native UI.
- D owns Packages & Recovery and is the single package-manager owner for N-12.
- E owns Independent QA and verifies every workstream against `contracts-v1`, which runs on every PR. **Enforcement gap:** `main` has no branch protection or ruleset (verified 2026-12-09), so `contracts-v1` is not yet a *required* check. The owner must enable it before any Phase 03 implementation merges; this closure did not change repository settings.
- F owns `contracts/**`, and changes there must be additive within v1.

Phase 04 Agent starts once WS-1 is accepted, against the `agent.v1` envelope.

## Phase 02.5 closure (2026-12-09)
- **Verdict:** independent QA (E) **GO** on `80a892a` ([REVIEW-DELTA.md](../../qa/contracts-v1-phase02.5/REVIEW-DELTA.md); QA CI [48222771769](https://github.com/hassan-anari/Blueberry/actions/runs/48222771769)). C1–C6 are closed and there are no material contract blockers.
- **Merge authority:** the owner authorised merging PR #22 by a normal, history-preserving merge commit (no squash and no rebase).
- **Contract integrity:** `contracts/**`, `tools/contracts/**` and `contracts-v1.yml` on the merged head are byte-identical to `80a892a`. Only QA evidence and this closure text were added after it.
- **Open gates:** required-check enforcement on `main` (see Other owners), the remaining implementation obligations above, and the open owner decisions. Phase 03 is assigned separately.
