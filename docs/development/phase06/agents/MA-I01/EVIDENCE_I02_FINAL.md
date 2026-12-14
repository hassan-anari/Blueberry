# PH06-MA-I02-FINAL — evidence record

Candidate (tested executable source): `44994093745041e3ad40a0c14edb713869a5ea19`. Later commits: docs only, `[skip ci]`.

## CI on the candidate
| Workflow | Run | Event | Result |
|---|---|---|---|
| phase06-ma-i01 | [48684191228](https://github.com/hassan-anari/Blueberry/actions/runs/48684191228) | push | SUCCESS — Windows 149642751588, Linux 149642546227, MA-06 kit 149642546666 |
| phase03-build | [48687083650](https://github.com/hassan-anari/Blueberry/actions/runs/48687083650) | workflow_dispatch (ref = candidate) | SUCCESS |
| phase03-win-e2e | [48687087307](https://github.com/hassan-anari/Blueberry/actions/runs/48687087307) | workflow_dispatch (ref = candidate) | SUCCESS |
| phase03-e2e | [48687091842](https://github.com/hassan-anari/Blueberry/actions/runs/48687091842) | workflow_dispatch (ref = candidate) | SUCCESS |
| contracts-v1 | [48687097018](https://github.com/hassan-anari/Blueberry/actions/runs/48687097018) | workflow_dispatch (branch head = candidate) | SUCCESS |
| qa-phase03-backend-validation | [48687101590](https://github.com/hassan-anari/Blueberry/actions/runs/48687101590) | workflow_dispatch (branch head = candidate) | SUCCESS |
| server-ci | [48687106612](https://github.com/hassan-anari/Blueberry/actions/runs/48687106612) | workflow_dispatch (branch head = candidate) | SUCCESS |

The shared gates were dispatched because the Git-Data-API branch updates of FINAL-2/FINAL-3 raised no
`pull_request: synchronize` runs; FINAL-1 (`5e8ca421`) had them by event: all six SUCCESS.

## Artifacts of run 48684191228
| Kind | Name | Id | Digest | Expires |
|---|---|---|---|---|
| **runnable** | ph06-ma-i01-blueberry-engineering-win64 | 16474777596 | `sha256:91aec15d7bf00af0cadaafcbef062bcedece39abb9f63698409de534c903ac6c` | 2027-01-10 |
| evidence | ph06-ma-i01-evidence-win64 | 16474807546 | `sha256:b0958f5f29c4209dfa935aceeef05b13636817c2aa9679fa9b3f8a9b201c45dd` | 2027-01-10 |
| evidence | ph06-ma-i01-linux-evidence | 16473402958 | `sha256:6a44f33a894ec4895a2e06b9852cc8a1b150e49d2b30f3e35587ff81d3abd697` | 2027-03-11 |
| evidence | ma06-studio-kit-evidence | 16474240121 | `sha256:d0f85ccb752db31f4851b34636db46c93babdf88d7cdae8898ba9fc447969733` | 2027-01-10 |
| internal (job hand-off, 7 days) | ma06-studio-kit | 16474210199 | `sha256:47e881217c270a504488d54b08dc8f0071fe5a8a29d379f1ee001195bfef1689` | 2026-12-18 |

No model weights and no packages in any upload (upload guard step).

## Results (Windows unless stated)
| Gate | Result | File in the evidence artifact |
|---|---|---|
| ma_core_test (real storage) | 243 / 0 | `ma_core_test.txt` |
| ma_func (real package manager, exact issued bytes, host jobs, engines, persisted records) | 41 / 0, incl. F09a real 60-minute recording: 4872 words in 3 range parts each ≤ 262 144 bytes; F09b reopen + whole digest; F09c handoff identical (639 516 bytes) | `ma_func.json`, `ma_func.txt` |
| Issued package recovery (DUR-5 bundle 16438076294, inner 16423014801 / 16425675775) + check_issued | 6 packages, 0 refused | `dur5_recovery.txt`, `check_issued.json` |
| Product windows | 59 captures (EN/FA × Light/Dark × 1600×1000 + 1280×720), UIA walks PASS | `ui-media/` |
| Contrast (pixels of each capture, paired with its own tree) | 4045 nodes, 0 below minimum, 0 pairing errors; enabled text ≥ 4.55:1 (WCAG 1.4.3); 145 enabled label-less checkboxes ≥ 4.07:1 (WCAG 1.4.11, 3:1); shared OV-03 overlay: 20 informational findings for the shared owner | `ma_contrast.txt`, `ui-media/ma_contrast.json` |
| Keyboard K1–K6 | 4/4 PASS: MEDIA-01 49 stops, MEDIA-02 34 stops, EN-dark + FA-light; coverage 48/48, 34/34 | `ma_keyboard.txt`, `ui-media/ma_keyboard.json`, `ui-media/ma_keyboard_*.tsv` |
| Reference ↔ implementation sheets | 5/5 (MEDIA-01, MEDIA-02, OV-06, OV-10, OV-03) | `ux-compare/` |
| Handoff transcripts vs `transcript.v1.json` | short + long valid | `handoff_schema.txt`, `handoff_long_schema.txt` |
| MA-06 combined (PR #101 + PR #93 `44c3b108`, no patch) | shared checks H00a–H06c PASS; consumer findings 4 (CF-1 H04e, CF-2 H05b, CF-3 H06a/H06b) | `ma06/ma_ss.json`, `ma06/ma_ss_findings.txt`, `ma06/merge.txt`, `ma06/heads.txt` |
| Shared regression ctest (heavy excluded) | 144 / 144 | `ctest.txt` |
| Linux engineering ON / default OFF | ON 141 / 141, OFF 145 / 145 (OFF builds no Media workflow code) | Linux evidence |
| Studio kit recovery | preservation 16431312166 outer + SHA256SUMS + inner 16424446582 + 10/10 EXPECT_I02 + engine zip + DLL: OK | kit evidence `identity.txt` |

## Correction note (PH06-MA-I04, appended 2026-12-11; the record above is kept as written)
The contrast row above ("4045 nodes, 0 below minimum … shared OV-03 overlay: 20 informational findings") did **not**
represent full contrast coverage. `ma_contrast` at `44994093` carried a blanket OV-03 exemption: the 20 findings on the
Job Center captures were reported as "shared informational" and **not gated**, and they were measured on page nodes
under the drawer, not on the drawer's own nodes (e.g. 1.20:1, 1.28:1). "0 below minimum" therefore held only for the
non-OV-03 captures. Re-measured without any exemption by the I04 harness on this same frozen evidence (artifact
16474807546, digest verified): **20 below the minimum**, lowest enabled text 1.20:1, 0 drawer nodes measured; B1, B3,
B4 and keyboard K8 also FAIL. The I04 result on `b8978b95` (run 48765182433: 0 below minimum, zero exemptions, 228 drawer
nodes measured) is in [I04/EVIDENCE_I04.md](I04/EVIDENCE_I04.md).
