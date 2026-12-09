# Provenance — PH03-E-QA-INT01 (independently re-derived by E-QA, 2026-12-09)

All values below were recomputed by E-QA from a fresh clone of `hassan-anari/Blueberry` (git 2.47.3), not copied from
the author's records. Remote refs read 2026-12-09.

## Candidate identity
| Item | Value | Check |
|---|---|---|
| PR #55 head | `d9d12f0e58016af39d41163994aaa6e20c5571d1` | `refs/pull/55/head` = `origin/phase03/integration-candidate` = given SHA ✅ |
| PR #55 base | `phase03/integration@823c40a62c5a132a29c6cbaee1296cb4587d6d27` | unchanged ✅ |
| Tested executable | `7ab4fbf50d3330ecbf3b73c0e64e23a33882d4a9` | first parent of `d9d12f0` ✅ |
| `7ab4fbf..d9d12f0` | 7 files, all `docs/development/phase03/**` (handoffs, TEST_EVIDENCE) | docs-only ✅ — no executable, header, workflow or contract path |

## Accepted component inputs (all six)
| Component | PR | Exact SHA | branch tip = PR head = SHA | ancestor of candidate | QA PR head |
|---|---|---|---|---|---|
| Core | #36 | `a8984d873aba1ed24518e9c052775cc6ae6e940b` | ✅ | ✅ | #37 `f0d2e116631b626ee93fab3478f6e933253d4664` |
| Storage | #34 | `aa6727f70318d71e01d7eacc243bce090ec916ed` | ✅ | ✅ | #43 `5d5e475e82a828243d9f4be09f959dbdaf2b3c40` |
| Native UI | #33 | `bf29a61b26b8382c7ac45ebc34ddfe8ac78dc98f` | ✅ | ✅ | #47 `d01dc3c5ddc2a4efdd726dd6f9f743d4b34f1a8d` |
| Packages | #35 | `02a57d4c7b99f4c9095a9addc528a5bf830581e1` | ✅ | ✅ | #41 (N-12/N-13) |
| Native activation | #38 | `0b2b314efeba68a3435a6d89c949f9c172d0e118` (exe `8b32db756265dd732b9a048691b7efa4b4449eea`) | ✅ | ✅ (both) | #41 `12b4062035f6869d3ea193d173c4efe6e3326721` |
| Backend | #32 | `0bf324da4e08bc46f314657f756604db1c107cfb` | ✅ | ✅ | #40 `7d4520e4bb149c80c42c3b97ebf1e7ecda4eda01` |

## Merge provenance (first-parent chain `823c40a..d9d12f0`)
Each INT1 merge re-derived with `git merge-tree --write-tree <p1> <p2>`; recomputed tree == committed tree for all six,
i.e. no manual ("evil") edits inside any merge commit.

| # | Merge | 2nd parent | recomputed tree = actual |
|---|---|---|---|
| 1 | `9947edd14b19dc056c2d4ef30e7833ce17974cd5` | Core `a8984d8` | `b808ad4e…` ✅ |
| 2 | `5d131fb2014b8198ec06f194edb2d9086e3540d3` | Storage `aa6727f` | `cffd72a3…` ✅ |
| 3 | `921b3c875d27f0fa503321cfbb074408edb54475` | UI `bf29a61` | `b243f3b2…` ✅ |
| 4 | `2472761d4709285e0edd57b55a2d869796c78f33` | Packages `02a57d4` | `ecd8b338…` ✅ |
| 5 | `21ea71cf605bfec9df24e16c0b87954fbcdcc6dd` | Activation `0b2b314` | `324a9d95…` ✅ |
| 6 | `b617f0954381b15cefaaccde260cc607605b056f` | Backend `0bf324d` | `d27386d6…` ✅ |

Post-merge integration commits (single-parent): `33d235a` (INT2 1.4.0), `6d9425b` (INT4), `414005b` (docs),
`da03137` (OD-1/OD-4), `22eb96f` (OD-6/8/9 + INT3), `7ab4fbf` (OD-3 + ABI asserts), `d9d12f0` (docs).
`b617f09..7ab4fbf`: 46 files, +4400/−24.

## Reference tree
`git merge-tree --write-tree 8b32db7 aa6727f` = `869f84881b7c71c70d73dfd8f28f5bf656099f14` (reproduced). At `b617f09`
(after all merges) `src/storage`, `src/packages`, `tests/storage`, `tests/packages`, `include/bbf/{bbf_pkg,bbf_host,bbf_file}.h`
are identical to it. At `7ab4fbf`, `src/packages`, `tests/packages` and those three headers are still identical;
`src/storage` differs by 5 files (+466/−5) and `tests/storage` by 2 files (+123) — all from integration commit `da03137`
(OD-1/OD-4; see REVIEW.md F-INT-03). `src/storage/bb_stg_pkgreg.c` is byte-identical to #38 `0b2b314` ✅.

## CI evidence (read from the public run pages by E-QA; logs need auth and were not downloaded)
| Run | Workflow | Event | Commit | Conclusion |
|---|---|---|---|---|
| 48387759356 | phase03-build.yml (Windows matrix, 3 jobs, 3 artifacts) | workflow_dispatch | `7ab4fbf50d33…` | Success, 11m 24s |
| 48387766300 | phase03-e2e.yml | workflow_dispatch | `7ab4fbf50d33…` | Success, 1m 47s |
| 48383692134 | phase03-native-a04.yml (6 artifacts) | workflow_dispatch | `7ab4fbf50d33…` | Success, 20m 46s |
| 48383699844 | phase03-native-remediation.yml (A03) | workflow_dispatch | `7ab4fbf50d33…` | Success, 7m 20s |
| 48383707256 | phase03-n13-script.yml | workflow_dispatch | `7ab4fbf50d33…` | Success, 38s |
| 48383683658 | server-ci.yml | pull_request #55 (synchronize) | head `7ab4fbf` (merge ref) | Success, 2m 16s |
| 48383683753 | qa-phase03-backend-validation.yml | pull_request #55 | head `7ab4fbf` (merge ref) | Success, 1m 16s |
| 48383683769 | contracts-v1.yml | pull_request #55 | head `7ab4fbf` (merge ref) | Success, 32s |

The pull_request runs build `refs/pull/55/merge`; because base `823c40a` is an ancestor of `7ab4fbf`, that merge's tree
equals `7ab4fbf`'s tree. Per-test counts (124/124/61, 17/17) are the author's figures from TEST_EVIDENCE.md; E-QA
confirmed only the run conclusions, the gating `grep` lines in the workflows, and its own local re-execution (REVIEW.md §5).
