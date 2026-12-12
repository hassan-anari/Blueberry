# Native 1.7.0 — independent QA pin handoff (OD-7)

Owner of the pin: independent QA (E-QA). File: `server/qa_validation/tests/test_qa_contract_compat.py`. **Engineering has
not modified it.** Until it is reconciled, `qa-phase03-backend-validation` fails on the INT05 candidate by design
(`test_delta_is_exactly_the_pinned_files`, `test_capabilities_advertisement`); promotion waits for it.

Baseline of the guard: `001b5419ecad1b202c7d56b09a9263e18f31ed44` (unchanged). Digests below are SHA-256 of the files in
the INT05 tree (computed from the integration branch; Publishing is expected to add no `contracts/` file — re-checked
after its merge, INT05 record §5). Engineering pin for comparison: `CONTRACT_DELTA_P1_P2.sha256` (48 lines, = tree).

## 1. Files to admit (new paths in the delta, 7)

| File | SHA-256 | Origin |
|---|---|---|
| contracts/v1/examples/invalid/entity-plan-blocked-reversed.json | 42732e4d4bfae7dba410e482535d926474f5292f53ae862b80ef35f13e02287a | S-W06-1 (#119) |
| contracts/v1/examples/invalid/entity-plan-blocked-span.json | 0f173208faf3aee5956b8a97e8ce2982f636eea181c1fcf58516441ab8224a95 | S-W06-1 (#119) |
| contracts/v1/examples/invalid/entity-plan-days-duplicate.json | 9fe88ac4bf225a2d6ecfe4664044df6a7dc41732e8f9abd3f3c70ce1320b3eb0 | S-W06-1 (#119) |
| contracts/v1/examples/valid/entity-plan-builder.json | 045fddb22c1b6554cf335273483743d5e7314d8b828c656059983c3865d76660 | S-W06-1 (#119) |
| contracts/v1/fixtures/compat/cases.json | 5814b09ffb9b1c0fd09ac093e0f6d358ec5493e7923d810681197220e9f6cb75 | S-W06-1 extensible enums (#119) |
| contracts/v1/native/bbf_content_batch.h | 8eaea0449bae8064c6224e1664a8b8aa72a2e241c9d74eadc74b8f692e8d09cb | OD-1 mirror (INT05) |
| contracts/v1/native/bbf_storage_research.h | 210fd16d412941fcdeea0cb587493d50e8c003b752cec5b2be6a312dab101cda | OD-3 / DA-8 mirror (INT05) |

## 2. Digests that supersede existing pins (3)

| File | Current QA pin | New SHA-256 | Change |
|---|---|---|---|
| contracts/v1/schemas/domain.v1.json | c9ac8dc9700e8171799c0571440fac492910c7221b14aadf8aa1b115c433b967 (NATIVE_1_6_0) | 377cd4eb5bcdef196858e295125210580cd14bee45f18d465793f66b241a307d | x-contract.version 1.1.0 -> 1.2.0; S-W06-1 PlanData members (x-since 1.2.0) |
| contracts/v1/policy/compat.v1.json | 78c64d6d6d848edb177ab515377cf7ec58fe855f69d300f47a7c4c70d6966a99 (AGENT_1_1_0) | 61dda17a319552715e21eada255c8fb261b4b450eb8367545dddea727c4eb8b9 | x-contract.version 1.0.0 -> 1.1.0; S-W06-1 extensible enums on top of the Agent 1.1.0 entries |
| contracts/v1/examples/index.json | 7876b1f6be33cce6ec19a6dffe803e9c668ae04fbf9fbbc87fce95a29c0e836f (AGENT_1_1_0) | 57c5ca405a1d4a60598d374e6cb1a69d5babe2d00603a72bad6d40faf917e7e4 | the four S-W06-1 examples indexed |

All other QA-pinned files are byte-identical (no "no longer changed" path). Changed paths vs baseline: 48.

## 3. Expected version assertions

- `test_capabilities_advertisement`: `cap["schemas"]["blueberry.domain"]` 1.1.0 -> **1.2.0** (the server reads
  `x-contract.version`; `api_version` and `min_client_contract` stay 1.0.0; `blueberry.limits` still not listed).
- OpenAPI unchanged (2580c6ee…, `info.version` 1.0.0, 64 operations): no new operation.
- Native operations table unchanged (operations.v1.json c03363d3…; `NATIVE_OPERATIONS_1_6_0` still exact).
- agent.v1 unchanged (x-contract 1.1.0).

## 4. Suggested shape (QA decides)

A dict `NATIVE_1_7_0` with the 7 + 3 entries above, added to `DIGESTS` after `AGENT_1_1_0` (later dicts supersede) and to
the changed-set union in `test_delta_is_exactly_the_pinned_files`; the capabilities assertion moved to 1.2.0. Re-verify the
digests independently from the git blobs of the final candidate.
