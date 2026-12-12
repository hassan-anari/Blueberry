> **Superseded for sync behaviour by PH08-ANL-INT01** (`docs/development/phase08/anl-int01/HANDOFF.md`, executable `74a13470`): the interim link/resume/push/claim refusals are gone; records stay local through the canonical emission boundary.

# PH08-ANL-I02 — handoff

**Disposition: READY-FOR-ANALYTICS-FINAL-ADMISSION.** This is self-verified. The independent final admission and any owner merge approval are still pending.

Draft PR #123 into `phase03/integration`. No merge, promotion, provider activation, live Insights, deployment or merge to main.

## Identity
- Branch: `phase08/anl-i01-analytics-workspace` (Draft PR #123, continued).
- Input: I01 executable `1c12627e`, records `254206ad`. The accepted foundation is preserved: ANL-T01..T11 are unchanged and pass.
- Forward integration: promoted `phase03/integration` **`3c5b00ea`** was merged (`f33913d`, textual merge clean). The branch is 0 behind the baseline.
- **Final executable source: `cb8bfb7cf2529335a8d3d8e30de83ab24e37158b`**:
  - `49688be8` holds the I02 source;
  - `cb8bfb7c` adapts the Win32 evidence test to F01.
- The records commit after it is docs only (`[skip ci]`).

## CI on cb8bfb7c (head-exact, attempt 1, all success)
| Workflow (event) | Run | Result |
|---|---|---|
| phase08-anl-i01 (push) | [48853098955](https://github.com/hassan-anari/Blueberry/actions/runs/48853098955) | Windows release + debug-asserts: 11/11 suites, every ANL-T/AS/AM marker, 19 Win32 captures, 7 UIA walks, 25 headless captures; **Linux x64 ASan+UBSan 8/8**, no sanitizer report; schema fixtures 17/17 |
| phase03-build (push) | [48853098949](https://github.com/hassan-anari/Blueberry/actions/runs/48853098949) | release 180/180, debug-asserts 180/180, stubs 75/75 |
| phase03-build (pull_request) | [48853107620](https://github.com/hassan-anari/Blueberry/actions/runs/48853107620) | success (release, debug-asserts, stubs) |
| phase03-win-e2e (push / pull_request) | [48853098973](https://github.com/hassan-anari/Blueberry/actions/runs/48853098973) / [48853107431](https://github.com/hassan-anari/Blueberry/actions/runs/48853107431) | Windows desktop ↔ real backend over TLS: success |
| phase03-e2e, server-ci, qa-phase03-backend-validation, contracts-v1 (pull_request) | 48853107588, 48853107438, 48853107497, 48853107624 | success |
| contracts-v1 (push) | 48853099352 | success |

Run 48845601334 on `49688be8` failed in one test only: `test_ui_analytics_window` linked a workspace that still held a record. That is exactly the I01 leak F01 closes, so the test now expects the refusal (`cb8bfb7c`). The superseded phase03-build runs of `49688be8` were cancelled (own runs).

## Artifacts (run 48853098955)
| Artifact | ID | GitHub digest (zip) |
|---|---|---|
| `blueberry-anl-i01-win64-cb8bfb7cf252` (runnable portable engineering build, unsigned, NOT a release) | 16559548100 | `sha256:5639995446ffbeb07a7aacb774ef03ea636181f45d90e0cce364af3cf0686dff` |
| `blueberry-anl-i01-evidence-release-1` | 16559812779 | `sha256:492348af046386335a43808bcb709d33f8170c943dea8649b62472740b771c60` |
| `blueberry-anl-i01-evidence-debug-asserts-1` | 16560115947 | `sha256:8c252b26bad106536a02c967ca400f5208d751ac820ff24708c74d93994b0d9a` |
| `blueberry-anl-i02-evidence-linux-sanitizers-1` | 16559517160 | `sha256:7b72153fe0bb640424d7c0a45e831c3e246a17ca89dfd0ce5d9a6ee615ec91f6` |

- `blueberry.exe` SHA-256: `9e9df6d45ec29bf0c4965bab5a461387e35da7b7de4f2585d546822c5e7d45e4`.
- `--version` reports `contract=1.6.0 … source=cb8bfb7cf2529335a8d3d8e30de83ab24e37158b`.
- The release, sanitizer and build digests were re-verified by download + `sha256sum`.

## What changed (see ACCEPTANCE.md for the per-finding matrix)

**A. Sync and authority (F01, F02).**
- `src/storage/bb_stg_anl.{h,c}` (storage-private) adds:
  - the module classification (reason `local_only`);
  - one fail-closed emission checkpoint at link, reconnect, push generation and claim;
  - the record write policy (local-only write, provenance, exact and immutable identity, metrics, observation-not-deliverable).
- Hooks are in `bb_stg_policy.c`, `bb_stg_sync.c` and `bb_stg_outbox.c`. There is no outbox filter and no change to any claim, push or link query.
- `EMISSION_ADOPTION.md` gives the exact delta for consuming the storage-owned emission filter when it lands. At that point the link/resume/push refusals become holds.

**B. Metric correctness (F03–F07).** In `src/ui/bb_analytics.{h,c}`, inclusion rules R1–R7 are documented in `METRIC_RULES.md`:
- provenance exclusion;
- duplicate remote media ids not counted;
- zero-reach pool exclusion;
- exact 128-bit `ppm` and checked sums;
- missing data stays unavailable;
- cohort member identities in findings JSON.

The UI shows the new states: overflow, not counted, quality lines for duplicates, exclusions and zero reach, and two new finding kinds. EN/FA have 13 new keys each.

**C. Product and contract evidence (F08, ANL-F01/F02).**
- Identity immutability is enforced at storage.
- Titles in RTL rows are isolated, and KPI cards flex, so five fit at 1280 px.
- Added: ANL-CR-01/02 r2 (`CONTRACT_PROPOSALS.md`), JSON Schemas, 17 examples, `validate_examples.py`, the AS-09 storage fixture run and the AM-08 golden.
- No admitted DocumentKind and no public contract change.

**Tests and CI.**
- `tests/storage/test_storage_anl.c` (AS-01..AS-09, 159 checks) and `tests/ui/test_anl_metrics.c` (AM-01..AM-08, 162 checks) are new.
- `tests/ui/test_ui_analytics_window.c` follows F01.
- The `phase08-anl-i01.yml` workflow now has 11 Windows suites, a Linux ASan+UBSan job and a schema-fixtures job.

## Local reproduction (Linux aarch64, zig clang, ASan+UBSan)
```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_WERROR=ON -DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON -DBB_FAULT_INJECTION=ON \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer"
cmake --build build
ctest --test-dir build -R "^(test_storage_anl|test_anl_metrics|test_ui_analytics|test_storage_.*|test_ui_router|test_ui_i18n|test_bridge|test_ui_local_action|test_ui_content|test_ui_brand|test_ui_plan_w04|qa_.*storage.*)$" -E "measure|faults"
python3 docs/development/phase08/anl-i02/validate_examples.py
```
- Locally 34/34 and the focused 12/12 pass (`evidence/linux-local/`).
- For the negative controls, apply `evidence/linux-local/NEGCTL.patch` and run the two new suites (63 and 53 failures).

## Limitations / residual (non-blocking, tracked)
- **Interim F01 behaviour.** Until the storage-owned emission filter exists, a workspace that holds live performance records **cannot be linked**. The link is refused with `local_only`, and the user removes the local records or keeps the workspace local. Once the filter lands, records stay behind as local rows and the link proceeds (`EMISSION_ADOPTION.md`). The link UI shows the storage error text; a dedicated explanation is a later UI pass.
- A held op of a classified document can only come from a pre-I02 build or a foreign writer. It blocks push and resume for its workspace (fail closed, kept and visible in `bb_stg_anl_local_only_json`) until the filter holds it per op.
- Pooled sums overflow only beyond about 2.3 million records at the 10¹² limit. Overflow detection is coded and reported as unavailable. It is not reproduced at that scale in a test; AM-04 covers the arithmetic at the limit.
- Engineering evidence only. G-OWNER stays open. Unsigned; not a release.

## Next action
1. Independent final Analytics admission of PR #123 at `cb8bfb7c`.
2. Owner decisions on ANL-CR-01/02 r2 and on the storage emission filter (`local_only` member) that replaces the interim refusals.
