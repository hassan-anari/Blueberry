# PH06-I-QA01 — Independent Subtitle acceptance — HANDOFF

Status: **COMPLETE — FINAL-QA-VERDICT: NOT ACCEPTED (changes required: F1 Critical, F2/F3 Major; see REVIEW.md).** Draft PR #57 (`phase06/qa-subtitle` → `phase06/subtitle`).
Checkpoint parent: `79617683ec3dac8fc27cbe37d0d95bb956f733e9` (remote HEAD at the start of this continuation session).

## Frozen inputs
| Item | Value |
|---|---|
| Reviewed PR | #51, HEAD `02c191e5e6a503ffecd153a281ededa89c80cf36` (docs/evidence only after the executable source) |
| Executable source | `9e4c1d3f8f017f699bd9bb7088b4d1c106c4dc5b` |
| Author Windows run | 48362910337 (all jobs success) |
| Exact artifact | 16314436363 `phase06-subtitle-windows-x64-1`, zip SHA-256 `58a0e8fd006d769e3983a898b61634028ebb76c20836c553c97913787b80ebeb` |
| `bb_subtitle.dll` | 2 814 579 B, SHA-256 `9a43e0316e41bb7088fd38c9c4df432cd1a8574edd5a6d0874c149df970e887b` |
| Packages | `bb.subtitle-1.0.0.zip` `de401db9…`, `font.base-1.0.0.zip` `6a8db242…`, `bb.tpl.core-1.0.0.zip` `e34e7d08…` (pinned in `tools/qa_artifacts.py`) |
| Requirements | AGENTS.md; PR #51 I-SUBTITLE documents (SUBTITLE_ENGINE, INTERFACE_REQUIREMENTS, COMPOSITOR_INTERFACE, DEPENDENCY_LICENSE_INVENTORY, TEST_EVIDENCE, HANDOFF); frozen contract v1 (`contracts/v1`, `include/bbf`) |

Rules: QA-owned paths only (`qa/phase06/subtitle/`, `.github/workflows/phase06-qa-subtitle.yml`). The implementation
branch, contracts and the reviewed DLL are never modified or rebuilt; no activation; no merge.

## Recovered vs. new work (this session)
Recovered from the committed tree at `7961768` (read and reviewed, not rewritten):
- `host/qa_sub_host.c` (563 lines) — MSVC host: native suite N01–N16, bench L01/L02, `plan`/`one` (isolated child)/`probe`.
- `tools/qa_cases.py` (594) — 869 QA-authored cases in groups A/C/T/R/P/M/S/B/X/I/K, `plan.tsv`, `plan_rev.tsv`.
- `tools/qa_jcs.py` (112) — RFC 8785 JCS + SHA-256 with self-test. `tools/qa_png.py` (64) — PNG reader.

Review of the recovered tooling (this session): all compile/run locally where possible (`qa_sub_host.c` compiles and
links for x86_64-windows with a MinGW-compatible toolchain; MSVC build happens in CI); `qa_jcs` self-test passes;
every case whose expectation includes `BBF_OK` validates against the frozen `EngineRequest` schema and the contract's
semantic rules (contractlib), after one fix:
- **Fixed** `C34_30000_words`: a single 30 000-word segment exceeded `Segment.text maxLength 10000` (the case would have
  tested the validator instead of compose throughput); now 150 segments × 200 words.

Added (missing pieces, committed before any execution):
- `tools/qa_artifacts.py` — downloads are verified against the pinned digests; independent RFC 8032 Ed25519 verifier
  (RFC vectors self-test) checks every manifest signature; archive SHA-256/size and signed per-file inventories; DLL hash
  and embedded source SHA; stages the store layout from the exact archives (no rebuild).
- `host/qa_pm_probe.c`, `host/qa_pm_inject.cmake`, `host/qa_pm_target.cmake` — package-manager probe linked against the
  real D-PACKAGES manager (`bb_packages_testtrust`) through an injected deferred target; root build unchanged.
- `tools/qa_pm_run.py` — package-manager scenarios PM01–PM16 (fail-closed import, class separation, tamper, import,
  verify, resolve, native entry, module loaded from the store by the MSVC host, template identity after tampering /
  removal / re-import, font package removal).
- `tools/qa_check.py` — independent output checker (status/rc truthfulness, EngineResult schema + semantic rules,
  compose preservation and rules model, PNG geometry/alpha/safe-area/anchor, Style absent/null/value, SRT/VTT/ASS
  parsers incl. injection, import expectations, round trip, seek forward vs reverse in two processes, native suite,
  performance budgets, package-manager results).
- `tools/qa_sheet.py` — contact sheets for the visual typography review.
- `.github/workflows/phase06-qa-subtitle.yml` — `windows-qa` (exact artifact download + verification, MSVC host,
  native suite, forward plan, reverse seek run, clean System32-only environment, real package manager) and `check`
  (Linux, hash-pinned contract toolchain).

## Executed (authoritative)
QA source `883e36aa12895a2b03358e4ab054f1f69d9c1739`, run https://github.com/hassan-anari/Blueberry/actions/runs/48389180892
(Windows artifact 16326578864, report artifact 16329395910; hashes in REVIEW.md §3). 869/869 cases, 2 143 PASS / 15 FAIL /
42 INFO checks; native suite 22 PASS / 0 FAIL; package manager 31/32; seek 600/600; clean environment PASS.
Committed evidence: `evidence/run-48389180892/` (native, package manager, artifact verification, non-PASS report lines,
reproducers for F1–F3, hashes of the full report and contact sheets).

Bring-up runs (QA-tooling fixes only, module untouched): 48386004716 (verifier formatting), 48386941456 (host stale
outputs before cancel runs, package-manager trust is per-session runtime state, C26/T_wrap fixtures). Checker fixes
were validated locally against the downloaded run outputs before pushing.

## Pending
Nothing for PH06-I-QA01. Owner decisions: F1–F8 remediation by I-SUBTITLE on a new executable SHA + author run; then
re-run this workflow (update `EXPECT` in `tools/qa_artifacts.py` and `REVIEWED_RUN`/`REVIEWED_ARTIFACT` in the workflow).

## Commands
```
python qa/phase06/subtitle/tools/qa_artifacts.py verify reviewed.zip qa-work
python qa/phase06/subtitle/tools/qa_cases.py qa-cases qa-work/stage/store/bb.tpl.core/1.0.0/payload
qa_sub_host native|plan <dll> <qa-work/stage> <qa-cases> <out> [plan.tsv]
python qa/phase06/subtitle/tools/qa_pm_run.py qa_pm_probe.exe qa_sub_host.exe qa-work qa-cases qa-out qa-pm
python qa/phase06/subtitle/tools/qa_check.py qa-cases qa-out --rev qa-out-rev --pm qa-pm --report r.json --text r.txt
```

## Checkpoints
| # | Remote SHA | Content |
|---|---|---|
| 1 | `7192105` | scaffold |
| 2 | `7961768` | host, cases, JCS, PNG reader (recovered this session) |
| 3 | `1c8d7c4`, `bd6f0be` | remaining tooling + workflow, C34 fix, handoff |
| 4 | `1a28d87`, `9cbcc6a`, `883e36a` | QA-tooling fixes from bring-up runs (authoritative QA source `883e36a`) |
| 5 | (this commit; see PR #57) | REVIEW.md with FINAL-QA-VERDICT, evidence, handoff (docs/evidence only) |

## Exact next action
Owner: review REVIEW.md findings; I-SUBTITLE: fix F1–F5 (F6–F8 as decided) on `phase06/subtitle`; QA: re-run
`phase06-qa-subtitle` against the new artifact. PR #57 stays Draft; no merge.
