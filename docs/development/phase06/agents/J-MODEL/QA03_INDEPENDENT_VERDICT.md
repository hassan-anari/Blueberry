# Independent QA03 verdict on the optional FP32 Semantic model — attributed record

**Attribution.** This file records the latest **independent** QA03 verdict on PR #82 (PH06-J-MODEL03, executable
`2242120ebc30926eb871b18b511ed97cd65a0ed0`, records `a07ec4cfefd6aeacf0279bac51f50a702b46411a`) **as supplied by the
owner** with the PH06-J-MODEL-INT01 instruction (2026-12-10). It is the reviewer's verdict, not the author's. Nothing the
author (J-MODEL / D-PACKAGES agent) verified is presented here or anywhere else as independent QA. The author's own
dispositions of these findings are in `INTEGRATION_J_MODEL_INT01.md` §5 and are author verification only.

**Scope of the verdict (as supplied).** The FP32 model is accepted for the **CI-establishable engineering scope only**.
This is not product activation. No further model optimization.

**Completeness.** The full reviewer report is now preserved **verbatim** in `QA03_INDEPENDENT_REPORT.md`. The owner supplied it on 2026-12-11 with the promotion approval for PH06-J-MODEL-INT01. The file is a byte-for-byte copy with no author edits, including the original formatting artefacts such as `&#x20;`. Its SHA-256 is `b34a5bca0c0f0795a530d662aa9fc695171cd2ff0549c66074686b7f0254690d` (13 777 B).
- **Reviewer attribution:** as the report titles itself, *PH06-J-MODEL-QA03 FP32 Targeted Verdict*. The reviewer is independent of J-MODEL and D-PACKAGES and worked read-only.
- **Verdict line (verbatim):** "FINAL-OPTIONAL-FP32-TARGETED-VERDICT: PASS (CI-establishable scope), CONDITIONAL."

The report numbers its own findings F1–F10. The summary list below was the owner's INT01 instruction, numbered 1–8. The two numberings differ, and the report's text is authoritative.

| Report finding | Where the author recorded it |
|---|---|
| F1 | INT01 §2–§3 |
| F2, F5, F8, F9 | §7 gates and #105 A3–A9 |
| F3 | §5 item 2 / #105 A10 |
| F4 | §5 item 3 |
| F6 | §5 item 5 |
| F7 | §4 |
| F10 | PR #82 description |

## Findings as supplied (verbatim list, owner instruction PH06-J-MODEL-INT01)
1. Distinguish measured memory from calculated M4.
2. Require explicit resource admission for future product callers; no zero/default bypass in product paths.
3. Correct download disclosure to 609 MB / 675 MB, or explicitly label 581 MiB / 644 MiB.
4. Incorporate verified report-field corrections without repeating model experiments.
5. Correct the historical Windows ORT regression claim.
6. Record immutable runtime, plugin and model manifest identities, including fixture versus distribution manifest
   distinctions.
7. Preserve exact approved artifacts and prohibit silent same-version replacement.
8. Update the stale PR description.

## Outstanding gates named by the verdict (not passed; nobody claims they passed)
Physical 8 GB validation; cold load (physical); peak commit; measured concurrent full-application memory; installation
peak; uninstall; offline operation; Persian human-quality acceptance.

## Historical record kept separate
Historical QA4 (>= 10x Tract speed, <= 110 % Tract footprint) remains **FAIL** and is not relabelled. Earlier
independent QA of the Semantic component (#58, PH06-J-QA01/QA02, `0fc56e0b`) and of the Rules-only adoption (#57,
PH06-IJ-QA03, `7f13fb31`) are separate records and are not changed by this file.
