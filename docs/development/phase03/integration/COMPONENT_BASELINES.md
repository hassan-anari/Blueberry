# PH03-INT01 — component baselines

Every input was verified against the remote (`git ls-remote` / `git cat-file`) on 2026-12-09 before assembly.
Integration baseline: `phase03/integration@823c40a62c5a132a29c6cbaee1296cb4587d6d27` (bootstrap `178aa2e` + `phase03-build`).

## Accepted implementation inputs

| Component | PR | Exact SHA | Branch tip matches | Fork point | Commits beyond fork | Independent acceptance |
|---|---|---|---|---|---|---|
| Core (A, PH03-CR-001, N-7, N-11) | #36 | `a8984d873aba1ed24518e9c052775cc6ae6e940b` | `phase03/core` | `823c40a` | 7 | QA PR #37 `f0d2e116631b626ee93fab3478f6e933253d4664` |
| Storage (C, m0005/m0006, sync, outbox) | #34 | `aa6727f70318d71e01d7eacc243bce090ec916ed` | `phase03/storage` | `823c40a` | 12 | QA PR #43 `5d5e475e82a828243d9f4be09f959dbdaf2b3c40` |
| Native UI (B) | #33 | `bf29a61b26b8382c7ac45ebc34ddfe8ac78dc98f` | `phase03/native-ui` | `823c40a` (contains Core `a8984d8` via merge `415c577`) | 24 (7 inherited Core) | QA PR #47 `d01dc3c5ddc2a4efdd726dd6f9f743d4b34f1a8d` |
| Packages (D, N-12, N-13, CR-D1..D3 proposals) | #35 | `02a57d4c7b99f4c9095a9addc528a5bf830581e1` | `phase03/packages` | `178aa2e` | 5 | N-12/N-13 GO via QA PR #41 |
| Native activation (A, CR-D1..D3, A03, A04) | #38 | `0b2b314efeba68a3435a6d89c949f9c172d0e118` | `phase03/native-activation` | `178aa2e` (stacked on #35) | 25 (5 inherited Packages) | QA PR #41 `12b4062035f6869d3ea193d173c4efe6e3326721` |
| Final A04 executable | (in #38) | `8b32db756265dd732b9a048691b7efa4b4449eea` | ancestor of `0b2b314` (`0b2b314` adds docs only) | — | — | run 48351956307, all six jobs success |
| Backend (F, PH03-F01/F02) | #32 | `0bf324da4e08bc46f314657f756604db1c107cfb` | `phase03/backend` | `main@001b541` | 19 | QA PR #40 `7d4520e4bb149c80c42c3b97ebf1e7ecda4eda01` |

Closed findings carried in: QA-D-1, QA-D-2, ΔO2 (CLOSED). Open observations carried in: ΔO1, ΔO3, ΔO4, ΔO7, ΔO8
(PR #41 `REVIEW.md`), UI O-1..O-5 (`agents/B-UI/UI_POLISH_BACKLOG.md`).

## Topology recovered

```
main 001b541 ─┬─ 178aa2e (bootstrap docs) ─┬─ 823c40a (phase03-build) ─┬─ Core a8984d8 ── (merged into) ── UI bf29a61
              │                            │                          └─ Storage aa6727f
              │                            └─ Packages 02a57d4 ── Native activation 0b2b314 (A04 8b32db7 + docs)
              └─ Backend 0bf324d
```
Ancestry checks: Core ⊂ UI; Packages ⊂ A04 ⊂ Native activation; no other containment.

## File overlap between component diffs (each against its own fork point)
- Core × Native activation: `CMakeLists.txt`, `src/app/bbf_app.c` — disjoint hunks, auto-merged (checked by diff, below).
- Packages × Native activation: 10 D-owned files — activation is a descendant, its versions win by ancestry (no merge).
- Storage × everything else: **none**. `src/storage/bb_stg_pkgreg.c` is changed only by the activation stack.
- Backend × native components: none (server/**, contracts/v1 P-1/P-2 delta).

## Reference tree check
`git merge-tree --write-tree 8b32db7 aa6727f` = `869f84881b7c71c70d73dfd8f28f5bf656099f14` (the previously verified
isolated A04/Storage tree, reproduced exactly). The candidate equals that tree for `src/storage`, `src/packages`,
`tests/storage`, `tests/packages`, `include/bbf/{bbf_pkg,bbf_host,bbf_file}.h`; it differs only by Core/UI/net/backend
paths and the 1.4.0 synchronisation commit.
