# PH03-CR002-QA01 — independent decision review: handoff

Status: **FINAL-CR002-MECHANISM-VERDICT — CONDITIONAL GO** (PH03-CR002-QA02, 2026-12-10) on executable candidate
`097c4b96602b9e19f7b7f5933e2eeec6fc26bdaa` (docs head `1a3c8bf2fc2345b2756c7698cb47687545ac9c11`). Single condition C-1
(G-4 classifier, CI tooling). Verdict, matrix, blockers and the combined-integration handoff: `QA02_MECHANISM_VERDICT.md`;
reconciled checklist: `CHECKLIST.md`. Earlier stage (QA01): FINAL-CR002-INDEPENDENT-DECISION-REVIEW at `27d2693`
(`REPORT.md`). Not a merge, release or activation authorization; the 1.5.0 transition is not applied.

| Item | Value |
|---|---|
| Branch | `phase03/qa-cr002-interop`, created from the reviewed docs head `91fee534c18a9245b169666bab021c1a6b483b15` |
| Exact tested code | `3b77cfba37d236c4055ce865f5cb4facef78556a` (91fee53 differs only in 4 docs files) |
| Reviewed PR | #64 (Draft) → `phase03/integration-candidate` |
| QA PR | **#75** (Draft) → `phase03/cr002-implementation` |
| Owned paths | `qa/phase03/cr002-interop/**`, `.github/workflows/qa-cr002-interop.yml` only |
| Not done | implementation edits, 1.5.0 transition, signing, production trust, provider calls, activation, merge, force-push |

## Deliverables
- `REPORT.md` — independent decision report (Q1–Q5, outstanding matrix cases, preserved obligations).
- `abi/RESULTS.md` + `abi/results/ABI_RESULTS.md` — executed ABI, 275/0, Windows x64 gcc + Linux x64 gcc/clang.
- `n12/PROTOCOL.md` (predeclared at `0f6a6df`), `n12/RESULTS.md`, `n12/results/` — 80 runs, all kept.
- `dll13/PROTOCOL.md`, `dll13/results/`, `dll13/DEVIATIONS.md` — DLL-13 D1–D5.
- `probes/` — owner close-wait probe, protocol, W/L results with pre-fix mutation.
- `RECONCILIATION_1_5_0.md` — exact combined 1.5.0 + OD-10 requirements and CR-002 contract digests.
- `GUARD_AMENDMENTS.md` — G-1…G-6 proposals (none applied). `CHECKLIST.md` — short final review checklist.

## Checkpoints (each verified on GitHub: remote ref = commit, every pushed blob SHA compared)
| # | Content | Remote SHA |
|---|---|---|
| 1 | plan, N-12 PROTOCOL (predeclared before any run), ABI tools | `0f6a6dfb39626a26110b08020ab26afeb37cfcc4` |
| 2 | DLL-13 PROTOCOL, QA workflow | `b54d276cebee58e94255c332a6d89ec87c2dca3c` → run 48503920295 |
| 3 | N-12 S1 results + deviation (aarch64) | `9dcd77a06c4ac6ff2a4d935475178ac2e7deb24a` |
| 4 | run 48503920295 results; D2/D3 follow-up only | `a389ebbd6cdf407051fdf9b1f920e2a73f21ea35` → run 48506139973 |
| 5 | D2/D3 results, N-12 RESULTS, close-wait probe | `1a6eb79499c0e6e97fa91239036fe44addd97346` → run 48506881223 |
| 6 | close-wait Linux results, W preparation fix, drafts | `2701ebb50b3b0f309218e1ad0ec507f8115c21ff` → run 48507389871 |
| 7 | QA01 final report, checklist, close-wait W results | `27d2693a41ab2c9339327758d1e9369439ae672b` |
| QA02-1 | predeclared G-4 classifier controls | `477668a094f95b556b42c39a4ed497f91c27564e` |
| QA02-2 | close-wait probe on `097c4b9` (predeclared) | `7b2df7ddca4ef576cd5408a3d09ec48ece6c7a33` → run 48524817410 |
| QA02-3 | mechanism verdict, G-4 results + proposed fix, close-wait results, reconciled checklist | see PR #75 head |

## QA workflow runs (all kept; no run repeated)
| Run | Jobs executed | Conclusion |
|---|---|---|
| 48503920295 | ABI L/W + compare, N-12 S2/S3/S4, DLL-13 D1 (D2/D3 not executed: harness `-e`), D4/D5 | failure (only the D1–D3 step, harness) |
| 48506139973 | DLL-13 D2/D3 only | success |
| 48506881223 | close-wait Linux (ran) ; close-wait Windows (stopped in preparation, before any build) | failure (W preparation) |
| 48507389871 | close-wait Windows only | success |
| 48524817410 | QA02 close-wait on `097c4b9`, W + L (fixed only) | success |
Artifacts and SHA-256: `qa-cr002-abi-results` ea841dcd…, `qa-cr002-n12-linux` 609f7ed6…, `qa-cr002-windows` d502c5b4…,
`qa-cr002-abi-linux` b7125446…, `qa-cr002-dll13-asan` 865f2819…, `qa-cr002-dll13-asan-d2d3` 06ba02fe…,
`qa-cr002-close-wait-linux` ec9d7807…, `qa-cr002-close-wait-windows` ff40c348…

## Reproduce
```
# ABI (any x64 host with a C compiler; trees at exact SHAs)
python3 qa/phase03/cr002-interop/abi/gen_abi_probe.py <tree>/include cand probe.c --od10 && cc -std=c99 -I<tree>/include probe.c -o p && ./p > cand.json
python3 qa/phase03/cr002-interop/abi/compare_abi.py qa/phase03/cr002-interop/abi/abi_expected.json <dir-with-tree-jsons> [...]
# N-12 comparison (protocol fixed; do not re-run a stratum to change a verdict)
bash qa/phase03/cr002-interop/n12/run_n12_compare.sh <base_exe> <cand_exe> 10 <out> <stratum> [cpus]
```

## Exact next actions (owners)
Owner: acknowledgements in CHECKLIST.md. F/A/E: the single combined 1.5.0 commit per RECONCILIATION_1_5_0.md with
G-1/G-2 (and G-3/G-4 as decided). Implementer: NOT RUN / PARTIAL cases. E: N-12/N-13 re-acceptance on the combined head
and independent mechanism acceptance of the **completed** #64 candidate (mandatory, not done here).
