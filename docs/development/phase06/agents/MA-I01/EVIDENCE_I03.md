# PH06-MA-I03 — evidence record (shared transcript contract adaptation)

Candidate (tested executable source): `edc2628657a751de2946b13839c526cb28440215` on `ph06-ma-i03-transcript-contract`
(Draft PR #118, base `ph06-ma-i01-media-workflow`). Later commits: docs only, `[skip ci]`.
Frozen I02 executable `44994093745041e3ad40a0c14edb713869a5ea19` untouched (it is the parent of `2556777d`).

**Verdict: NOT READY-FOR-MEDIA-SHARED-TRANSCRIPT-CONFORMANCE.** Every Media gate passes. Two shared gates fail, both
because this branch carries the not-yet-admitted transcript contract files of PR #115. See "Blockers".

## CI on the candidate `edc26286`
| Workflow | Run | Event | Result |
|---|---|---|---|
| phase06-ma-i01 | [48755713484](https://github.com/hassan-anari/Blueberry/actions/runs/48755713484) | push | **SUCCESS**: ASan+UBSan 149882500878, Linux model tests 149882501380, MA-06 kit 149882501346, Windows 149882681380 |
| phase03-build | [48755798197](https://github.com/hassan-anari/Blueberry/actions/runs/48755798197) | workflow_dispatch (input ref = `edc26286…`) | **SUCCESS** (release, debug-asserts, stubs) |
| phase03-win-e2e | [48755803774](https://github.com/hassan-anari/Blueberry/actions/runs/48755803774) | workflow_dispatch (input ref = `edc26286…`) | **SUCCESS** |
| phase03-e2e | [48755809643](https://github.com/hassan-anari/Blueberry/actions/runs/48755809643) | workflow_dispatch (input ref = `edc26286…`) | **SUCCESS** |
| contracts-v1 | [48755720758](https://github.com/hassan-anari/Blueberry/actions/runs/48755720758) | pull_request (merge `edc26286` into `77727354`) | **SUCCESS** |
| qa-phase03-backend-validation | [48755814642](https://github.com/hassan-anari/Blueberry/actions/runs/48755814642) | workflow_dispatch (branch head) | **FAILURE**: 1 failed / 49 passed, only `test_delta_is_exactly_the_pinned_files`. Same failure as PR #115 (see comparison) |
| server-ci | [48755720950](https://github.com/hassan-anari/Blueberry/actions/runs/48755720950) | pull_request (merge) | **FAILURE**: job `test`, step "contracts/v1 = accepted baseline + pinned owner-approved P-1/P-2" (`server/scripts/contract_delta.py`). The later steps (toolchain, S3, integration tests, route coverage) were skipped, so they did not run. `compose` SUCCESS |

### Earlier head `48ed71d6` (replaced by D-fix 1)
| Workflow | Run | Result |
|---|---|---|
| phase06-ma-i01 | 48752864521 | FAILURE. Windows job 149873028109: product build failed with MinGW-w64 UCRT64 gcc `-Werror=format`, "unknown conversion type character 'z'" at `bb_media_core.c:734`. Every later Windows step failed as a result. Linux jobs SUCCESS (ASan+UBSan, model tests ON 143/143, OFF 145/145, MA-06 kit) |
| contracts-v1 | 48752983322 | SUCCESS |
| server-ci | 48752983318 | FAILURE (same contract guard as on `edc26286`) |
| phase03-build / phase03-win-e2e / phase03-e2e | 48753953910 / 48753959725 / 48753964618 | SUCCESS / SUCCESS / SUCCESS |
| qa-phase03-backend-validation | 48753969523 | FAILURE (same single test) |

### Comparison runs (pre-existing or expected?)
| Gate | On I02 `44994093` | On PR #115 `ae315eb9` | On I03 `edc26286` | Classification |
|---|---|---|---|---|
| qa-phase03-backend-validation | 48687101590 SUCCESS | 48692187306 FAILURE: `test_delta_is_exactly_the_pinned_files`, 1 failed / 49 passed. Extra items: 13 candidate files (the 5 below plus 5 director-view fixtures and 3 native headers) | FAILURE: same test, 1 failed / 49 passed. Extra items: exactly the 5 imported candidate files `contracts/v1/fixtures/transcript/{cases,jcs,projects,store}.json`, `contracts/v1/schemas/native/subtitle_project.v1.json` | **Expected**: the same failure as #115, on a subset of #115's own extra items. It clears when the transcript candidate is admitted |
| server-ci contract guard | 48687106612 SUCCESS | 48692187277 SUCCESS (#115 pins its candidate files in its own `CONTRACT_DELTA_P1_P2.sha256`) | FAILURE: "unapproved contract change" for the same 5 files | **Caused by this branch, not pre-existing.** The 5 digests the guard prints are byte-identical to the digests #115 pins (`7fcca198…`, `cde3d504…`, `fe8d9dc5…`, `75f4cb31…`, `e3facb39…`), so the files are the exact #115 candidates. The fix is a pin of the candidate files, and only the owner can authorize a pin (`contract_delta.py --write`). It was not applied here; see Blockers |

## Artifacts of run 48755713484
| Kind | Name | Id | Digest | Expires |
|---|---|---|---|---|
| **runnable** | ph06-ma-i01-blueberry-engineering-win64 | 16506324004 | `sha256:ce88fb5e6be62d9119e40fbc01cd1526e83881f027e13fae297772a16253fa68` | 2027-01-10 |
| evidence | ph06-ma-i01-evidence-win64 | 16505744228 | `sha256:5de69844577e82f15334671f1d7e7ff3370f4f8b2675c525024970f4bca5a239` | 2027-01-10 |
| evidence | ph06-ma-i01-linux-evidence | 16505737407 | `sha256:8fdfceded66a2bac48546c4cac12039170777425a70b8f4c0731a433a8fe1763` | 2027-03-11 |
| evidence | ph06-ma-i03-linux-sanitizers-evidence | 16506806245 | `sha256:69c2b6067b9cce0859e48e8acc59cd97fdd9489f2b6e86e60216bd0d3adc2cab` | 2027-03-11 |
| evidence | ma06-studio-kit-evidence | 16507615172 | `sha256:65684928c384afbbcfa4cd3e8d2d88e9ba70b6ccf0cfe1896f0ebd70a979aea9` | 2027-01-10 |
| internal (job hand-off, 7 days) | ma06-studio-kit | 16507525289 | `sha256:ba9c874f06b3618f57318d4a9ab5ace0c1f76bd0ed1aace8254752512eab07eb` | 2026-12-18 |

## Results (Windows unless stated)
| Gate | Result | File in the evidence artifact |
|---|---|---|
| ma_core_test (real storage) | 249 / 0 (I02: 243 / 0) | `ma_core_test.txt` |
| ma_conformance | 178 / 0: jcs 7/7 byte for byte, store rows 14, cases 25/25 on the fixture rows and 25/25 on a real store, 17 producer outcomes, checkpoint ok. Linux run with the reference-model cross-check: 181 / 0 | `ma_conformance.txt` |
| ma_tx_test | 44 / 0: 16 write boundaries (incl. a real SQLITE_FULL), 4 refusals, 2 process-death children | `ma_tx_test.txt` |
| ma_func | **41 / 0**. F09a: a real 60-minute recording, 4872 words in 3 range parts, each ≤ 262 144 bytes. F09b: after reopen, the `transcript_ref` (3 parts, rev 1, sha256-jcs-rfc8785) verified R0..R12 and reassembled, 4872 words, compose `cf28e110823dd14a2effa932ac7245e5293191f884979a8f1b5e162ae245acdf` (recomputed equal). F09c: handoff identical, 639 546 bytes | `ma_func.json`, `ma_func.txt` |
| 60-minute `transcript_ref` | 3 parts `{rev 1, range_us}`: [0, 1 478 360 000], [1 478 360 000, 2 928 464 000], [2 928 464 000, 3 593 920 000] µs | `handoff_long.transcript_ref.json` |
| Handoff vs `transcript.v1.json` | short + long PASS | `handoff_schema.txt`, `handoff_long_schema.txt` |
| Contrast | 4045 text nodes on 59 captures, 0 below minimum, 0 pairing errors, lowest enabled ratio 1.18 (shared overlay), 20 informational shared OV-03 findings. **Identical to I02 run 48684191228**: same counts, same 20 findings, same lowest ratio among enabled non-overlay nodes (4.07). The 61 node-level differences are run-dependent strings (ids, timestamps, free space, progress %, "~3 s" vs "~2 s") | `ma_contrast.txt`, `ui-media/ma_contrast.json` |
| Keyboard K1–K6 | 4/4 PASS: MEDIA-01 49 stops (coverage 47/47), MEDIA-02 34 stops (34/34), EN-dark + FA-light. **The four `ma_keyboard_*.tsv` files are byte-identical to I02 run 48684191228** (note: I02's `EVIDENCE_I02_FINAL.md` says 48/48; its own artifact 16474807546 says 47/47) | `ma_keyboard.txt`, `ui-media/ma_keyboard_*.tsv` |
| MA-06 combined (this head + PR #93 pinned `44c3b108`, no patch) | shared checks H00a–H06c all PASS. H06c is now on the `transcript_ref`: 3 parts, recorded, verified, reassembled 4872/4872 words, compose `0879387…5a92d`. Consumer findings 4 (H04e, H05b, H06a, H06b), the same as I02 | `ma06/ma_ss.json`, `ma06/ma_ss_findings.txt`, `ma06/heads.txt` (`media_head=edc26286…`, `studio_pinned=44c3b108…`) |
| Studio kit recovery (Linux kit job) | EXPECT_I02 10 files, 0 mismatches; engine DLL `05a79857…` OK | kit job log |
| Shared regression ctest (heavy excluded) | **146 / 146** (I02: 144 / 144; +`ma_conformance`, `ma_tx_test`) | `ctest.txt` |
| Linux engineering ON / default OFF | ON 143 / 143, OFF 145 / 145 | Linux evidence `ctest_on.txt`, `ctest_off.txt` |
| Transcript fixtures `--check` (Linux) | current (25 cases, 14 rows) | `transcript_fixtures_check.txt` |
| Producer checkpoint vs reference model (Linux) | `transcript_ref == the checked-in producer checkpoint`, 0 failures | `checkpoint_reference.txt` |
| ASan+UBSan (gcc 13.3, `-fsanitize=address,undefined -fno-sanitize-recover=undefined`, `detect_leaks=1`) | ma_core_test 249/0, ma_conformance 178/0, ma_tx_test 44/0; each exit 0, no sanitizer report | sanitizers artifact `sanitizers.txt` |

## Producer checkpoint (MA-06 D1 input)
`tests/media_workflow/fixtures/producer_checkpoint/` (`transcript_ref.json`, `digests.json`): 10 parts, 18 000 words,
compose `transcript_sha256` **`be765b99520c14f44af97d881df700e7f0f041ee8c9caae6467564443836fdd9`**. It reproduced
byte for byte in CI on Windows, Linux and under ASan+UBSan, and locally (ma_conformance MC-06 "checkpoint … ok"), and it
was cross-checked against `tools/contracts/transcript_ref.py` by `tests/media_workflow/check_checkpoint.py`.

## Local (sandbox; zig cc 0.13 / clang 18, no sanitizer runtimes, so UBSan runs in trap mode)
| Check | Result |
|---|---|
| UBSan-trap binaries (`-fsanitize=undefined -fsanitize-trap=undefined`), rebuilt at `edc26286` | ma_core_test 249/0, ma_conformance 178/0 (checkpoint ok), ma_tx_test 44/0; all exit 0 |
| Full `ctest -LE heavy`, engineering ON (build of `48ed71d6`; D-fix 1 changes only a format string) | 148 registered. With the 5 production-trust tests that the CI ON leg also excludes (they are by design wrong in a TEST-trust build): 143 run, **139 passed, 4 failed**. Those 4 are the baseline's environment failures: `test_file`, `test_ui_overlay` (timeout), `test_pkg_cr002_mech`, `test_pkg_cr002_mech_pkgreg_fx`. Baseline 137/141. The test set equals the baseline set plus `ma_conformance` and `ma_tx_test`, and both pass |
| Full `ctest -LE heavy`, default OFF (`edc26286`) | 145 run, 140 passed, 5 failed: the same 4 environment failures, plus `test_pkg_production_cr002` "Not Run" because its fixture dependency `test_pkg_cr002_mech` failed (environment) |

## Blockers
1. **server-ci contract guard (hard).** `contract_delta.py` refuses the 5 imported candidate files as "unapproved contract
   change". It passes only if those files are pinned, and a pin needs the owner's approval. Ways to clear it, in order
   of preference: (a) the owner records the native 1.6.0 / transcript-1.0 admission (Issue #79) and the admitted pin reaches
   the base of this branch; or (b) the owner explicitly authorizes a candidate pin on this branch, the same as PR #115 does
   (5 lines, digests identical to #115's). Neither was done here, because it would be an admission-side act. server-ci's
   integration/route steps were not executed on this head because the guard stops the job first.
2. **qa-phase03-backend-validation `test_delta_is_exactly_the_pinned_files`.** This is the same failure PR #115 has
   (expected). It clears with the same admission/pin.
