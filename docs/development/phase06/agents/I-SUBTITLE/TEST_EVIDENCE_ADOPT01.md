# PH06-IJ-ADOPT01 — test evidence (all dates 2026-12-10)

## 1. Exact identities

| Item | Identity |
|---|---|
| Foundation | `c2572623458c30697067e02d8f22e0acbda2e91a` (native contract 1.5.0; CR-002 accepted, not reopened) |
| **Candidate (executable source)** | **`5a83c716fcfbb142a3f01d8df75b3754bb35872c`** on `phase06/subtitle` (PR #51). Later commits change only `docs/` and the QA-copy pin (`engines/subtitle/qa_validation/EXPECT_I02.json`), which the build workflow does not consume |
| Windows author run | **48585974197** (`phase06-subtitle`: fixtures + windows-x64 + contracts) |
| Windows artifact | **16424446582** `phase06-subtitle-windows-x64-1`, zip sha256 **`d92e35132517f2d31dd26b2baf16fdc92912eb5e7550705433d9ea99815622f2`** (= GitHub API digest), 22 808 662 B |
| `bb_subtitle.dll` | **`05a79857dc848f5dd7af2358e50ebe8d98da14d1cec2ede52e772692ebc3afc3`**, 2 918 816 B (embeds source SHA `5a83c71…`) |
| `bb.subtitle-1.1.0.zip` | **`ac5dd6362a06e67d1817166875076365976fe56e05cfaaf6e01e03bb2fe710c9`**; manifest `d30b47065721ad31a2bf21c74aa9eb5aea2961966918a2f2ecd566229440317b`; sig `709c0cc8543c6eb05c4fd7c57726af3f0b4b79101c58e97cbd015e2fe16c2f00` |
| `font.base-1.0.0.zip` | `6a8db242ca1a9163263ace6a044e36a44bef5c949b41e825391012696b2faa61` (byte-identical to PH06-I01; manifest `0993ecd5…9ff3`) |
| `bb.tpl.core-1.0.0.zip` | `e34e7d08c07fb177e8ade83a1ed1ca55b8c1879d64eb1016a4407e39c3995fc4` (byte-identical to PH06-I01; manifest `e3a06a25…fcc3`) |
| `bbsub_harness.exe` | `4d77fb4b73ca2d8f06e717cf99bafcb34ab8420c5d19df022c1c9821faf2166f` (test tool, not shipped) |
| QA-copy validation run | **48587398337** (QA final cases/checker, pinned to this candidate artifact): Windows job + check job **success**; artifacts windows 16426202757 (`sha256:d3925116165d9bdd4808f2bff933a98546aed657c957bc34c76ae59fe4be7fac`), report 16425716898 (`sha256:b8bafb0409fb835fa4b2627b5677e984f7e97f6a7d55be50d6b1cb5c23a69dd9`) |
| Superseded runs | 48579116775 (`c7ac979`, all green; superseded by the O2/O1-offset code fixes the QA-final cases exposed), 48584243950 (`db2c748`, transient cJSON download error in the semantic step), 48585613369 (cancelled), 48577060628 (`713f067`): build/selftest/product host green; contracts job failed (missing `native_abi_1_5.c` in the job's compile line) and the negative control asserted V02 wrongly (§5); both corrected in `c7ac979`. Evidence kept in `ADOPT01_EVIDENCE/run_48577060628/` |

## 2. Windows author run 48585974197 (windows-2025, MSYS2 UCRT64 locked toolchain, static text stack)

| Step | Result |
|---|---|
| Module surface | exports = `bbf_module_entry` only; imports = KERNEL32 + api-ms-win-crt-* only (no psapi: the Rules-only semantic adds no import) |
| Immutable versions | font.base / bb.tpl.core zips + manifests byte-identical to PH06-I01; `bb.subtitle` 1.1.0 new |
| Selftest (staged layout, golden) | **85 PASS / 0 FAIL / 0 NOT_RUN**; V02 18/18 golden frames (13 unchanged + 5 O3, §4); Q1c (incl. O2 1e308 and O1 offset rows), Q7b, SEM1–SEM4 PASS |
| Bench 1080×1920 | preview warm p50 50.8 ms / p95 68.0 ms (I02 author: 51.1 / 86.5); cold 63.2 ms; compose < 1 ms; private 8.5 MiB after warm, 3.0 MiB after unload, WS peak 13.1 MiB |
| Real package manager import | 17/17 (I06b `native_entry_ex` engine flag; I06c plain entry refused); installed-layout selftest frames identical to staged (18) |
| Pin probe (real PM remove / re-import) | installed 0, removed `BBF_E_NOT_FOUND`, reinstalled 0, same frame, builtin unaffected → PASS |
| **Product-host integration** | **14/14** (P01–P13, §3); product frame `89cbca2f…c0dc` = staged-layout frame (same DLL) = Linux arm64 frame |
| Semantic component | `bbsem_tests` 24/24; **N2** `json-probe` with `C:\Program Files\Blue "berry"\<TAB>runtime\bbss_ort.dll` → valid JSON, exact round trip |
| Negative control | accepted 1.0.2 DLL `0cf73832…a038a7` (run 48404629407) with this harness: Q1c, Q7b, SEM1, SEM2, SEM3, SEM4 **FAIL** (79/6) → control PASS |
| DLL closure / clean extraction | PASS / clean System32-only selftest 84/0/1 (V02 not given there) |
| Contracts job | contract v1 validator (1.5.0 native ABI) PASS; module outputs (selftest, installed, clean) vs contract PASS |

## 3. Product-host integration path (transcript / style / template → Subtitle output)

`bbsub_product_host` (engines/subtitle/tests/product_host): real package manager (`bb_packages_testtrust`), A's trust gate
`bbf_pkg_trust_gate` (1.5.0 size 112), real host `bbf_host_new` / `bbf_host_load` / `bbf_host_engine_call`. Inputs from the
independent fixture `transcript_synthetic_creator_fa` with `transcript_sha256` from the contract canonicaliser
(`tools/contracts/contractlib.sha256_of`) and `bb.karaoke@1.0.0` pinned to the SHA-256 of its template file.

| ID | Check | Windows |
|---|---|---|
| P01 | signed import font.base, bb.tpl.core, bb.subtitle 1.1.0 | PASS |
| P02 | host with the 1.5.0 gate loads bb.subtitle from its installed signed package | PASS |
| P03 | compose (host-validated) with semantic rules + approved override; projection digest v2 in the result | PASS (7 highlighted, override applied) |
| P03b | compose without semantic = I01/I02 document | PASS |
| P04 | render_preview via template content pin + font.base verified views, no packages path | PASS |
| P05 | export SRT/ASS/VTT + import of the exported SRT (5/5 cues) | PASS |
| P06 | template version not installed → `BBF_E_NOT_FOUND` | PASS |
| P07 | template other bytes → `BBF_E_VERIFY` | PASS |
| P08 | provider model → refused by the host (`semantic_model` not declared) | PASS |
| P09 | bb.tpl.core removed between calls → `BBF_E_NOT_FOUND`; re-import → identical frame | PASS |
| P10 | removal of font.base while a call holds its lease → `BBF_E_BUSY`; the call completes | PASS |
| P11 | font.base removed → `BBF_E_UNAVAILABLE`; re-import → identical frame | PASS |
| P12 | installed template bytes tampered → `BBF_E_VERIFY` (version marked broken) | PASS |
| P13 | 1.4-size trust gate (no services) → `BBF_E_UNAVAILABLE` | PASS |

## 4. Golden frames

13/18 byte-identical; 5 changed by O3 with per-frame reasons and before/after PNGs in `ADOPT01_EVIDENCE/golden_o3/`.
`check_frames.py` 18/18 on the new frames; Windows V02 matches the new hashes (taken from the Linux arm64 cross-stack run
before the Windows run, so the Windows match is an independent confirmation). Note on what V02 measures: V01/V02 frames
are drawn by the harness's own static build of the compositor sources (not the DLL), so V02 follows the harness
revision; the DLL's rendering is covered by Q7b, Q8a, SEM4, the QA cases (§6) and the product host.

## 5. Preserved failing evidence and assertion corrections

| Item | Original evidence | Correction and justification |
|---|---|---|
| Q7b (F7-R1) | `linux_selftest_Q7b_F7R1_original_FAIL.txt` (top edge 9 px above the safe top) | fixed in code |
| Q7b interim top-only assertion | `linux_selftest_Q7b_O3_bottom_overshoot.txt` (bottom +2/+11 rows, reported not gated) | **withdrawn**; full assertion restored after the O3 fix |
| SEM4 | `linux_selftest_SEM4_original_FAIL.txt` (emphasis fill replaced the active fill) | the interim weakened assertion (`..._weakened_assertion_PASS_superseded.txt`) is **withdrawn**; the code now implements the D1 coincidence rule and SEM4 asserts full independence (byte-identical active frame, emphasis visible when not active, colour independently controllable) |
| Negative control V02 | run 48577060628: V02 PASSED with the 1.0.2 DLL | V02 removed from the control list: its frames come from the harness's compositor build, not the DLL under test (§4); the module-level O3 control is Q7b, which FAILs on 1.0.2 |

## 6. Original independent fixtures (QA #57 cases, author validation copy)

Run **48587398337**: QA final `qa_cases.py`/`qa_check.py`/`qa_sub_host.c` (QA src `67b9aab`, branch head `8e9e5a8b`)
against the exact candidate artifact (verified independently: artifact zip, every package hash, Ed25519 manifests,
DLL `05a79857...`; artifact check 31 PASS / 0 FAIL). Evidence: `ADOPT01_EVIDENCE/qa_run_48587398337/`.

| Item | This candidate | QA #57 final on 1.0.2 (run 48413261090) |
|---|---|---|
| Cases executed | **1 001 / 1 001** | 1 001 / 1 001 |
| Checker | **PASS 3 358 / FAIL 1 / INFO 131** | PASS 3 351 / FAIL 5 / INFO 131 |
| Original 869 cases | **0 FAIL** | 0 FAIL |
| Residual/delta group D (132) | 1 FAIL = L1 `D2R1_rt_literal`/`roundtrip_exact` (owner-dispositioned documented limitation; accepted by the gate only through `DISPOSITIONS.json`) | 5 FAIL |
| Native suite | **23/23** | 23/23 |
| Package manager (real, 1.5.0) | **33/33**, 0 FAIL | 33/33 |
| Seek forward vs reverse (two processes) | **600/600 byte-identical** | 600/600 |
| Clean environment | PASS | PASS |
| Workflow gates (E1) | all required steps success; PM evidence present; 0 blocking NOT_RUN; 0 undispositioned FAIL | n/a |

Earlier QA-copy runs kept as evidence: 48580477047 (869 cases, 2 160 PASS / 0 FAIL, PM executed: first run after the E1
fix), 48582537495 (1 001 cases with the older copied host: missing group-D output folder + O2), 48584244340 (QA final
host on `c7ac979`: FAIL O2 1e308, O1 offset, L1; O2 and O1 fixed in `db2c748` / `5a83c71`).

## 7. Semantic (QA #58 tools)

`ADOPT01_EVIDENCE/semantic_rules_qa58/`: QA's `qa_rules_cmp.py` (unchanged) — reviewed exec `48c12484` vs the adopted
Rules-only variant: **3 429 transcripts, 18 660 words, 0 differences**; QA's independent digest-v2 implementation equals
the module's reported digest. Component suite on Windows 24/24.

## 8. Linux arm64 development runs (not acceptance)

Selftest 84/0/1 (golden not given), product host 14/14, frame identical to Windows; `ADOPT01_EVIDENCE/linux_selftest_after_O3_D1.txt`.
