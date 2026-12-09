# PH06-I-QA01 — Independent Subtitle acceptance — HANDOFF

Status: **IN PROGRESS — tooling complete, Windows QA run pending.** Draft PR #57 (`phase06/qa-subtitle` → `phase06/subtitle`).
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

## Pending
1. Run `phase06-qa-subtitle` on the tooling checkpoint; fix QA-tooling defects only (never the module).
2. Visual review of the contact sheets (Persian joining, ZWNJ, diacritics, bidi, digits, wrap, safe area).
3. REVIEW.md with every result (PASS/FAIL/INFO/NOT RUN), findings, FINAL-QA-VERDICT; PR #57 body.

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
| 3 | (this commit; see PR #57) | remaining tooling + workflow, C34 fix, handoff |

## Exact next action
Trigger `phase06-qa-subtitle` (workflow_dispatch or push) on the remote head of `phase06/qa-subtitle`; download both
artifacts; run/iterate `qa_check.py`; write REVIEW.md.
