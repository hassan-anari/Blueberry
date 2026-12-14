# PH06-I-QA02 — Owner disposition and integration carry-forward

Recorded 2026-12-10 following owner approval to consolidate residual work with the next Subtitle integration instead of duplicating implementation and QA.

## Exact accepted scope

- Component engineering: **CONDITIONAL GO**, `bb.subtitle` 1.0.2. Product integration/activation: **NO-GO**. No merge approval.
- Reviewed #51 HEAD `74a829efdc0b714fe30678a4927d56d98812c398`; tested source `6e6747caad0d2dc36b2becf9b9a58ee7e73bacf6`; author run 48404629407, artifact 16336091584, DLL SHA-256 `0cf73832cd450ad47ac689fb34253b8bab32041cdc460ff6745e36ce13a038a7`.
- Independent #57 HEAD `8e9e5a8bab1f7600571d41ad9053a0fbf3ea4dce`; [DELTA_REVIEW](https://github.com/hassan-anari/Blueberry/blob/8e9e5a8bab1f7600571d41ad9053a0fbf3ea4dce/qa/phase06/subtitle/DELTA_REVIEW.md); run 48413261090: 1001/1001, 3351 PASS, 5 FAIL, 131 INFO. All 869 original cases pass, real PM 33/33, native 23/23, seek 600/600, golden 18/18. Preserve the red checker and its evidence. F1–F6 and F2-R1 resolved; F7 partial; F8 precedence resolved.

## Owner decisions

| ID | Disposition | Closure |
|---|---|---|
| D1 / F8 | Accepted interpretation: `Style.highlight` is semantic emphasis for `CueWord.highlight`; absent inherits, null disables semantic emphasis, value overrides. Template `states.active` owns currently spoken word animation; BB-SUB-011 / `word_highlight` is that active-word feature. | Recorded here and in COMPOSITOR_INTERFACE §4. Separate Active Word and Emphasis UI controls; clarify FA terminology at Studio adoption. No schema or existing package rewrite. |
| F7-R1 | Schedule, not waive: composed outline/upward shadow/blur crosses safe top by 9 px in portrait and landscape. | Fix combined extents and check unaffected goldens during CR-002 Subtitle adoption. |
| O1 | Schedule non-binary-scale rounding fix at the mathematical radius limit. | Test exact 256 px and just above; no resource-limit relaxation. |
| O2 | Schedule status/document alignment for extreme invalid values. | Preserve bounded refusal; document ARG where model range validation requires it. |
| E1 | Historical evidence corrected in TEST_EVIDENCE §I02.2 and HANDOFF: run 48406171455 PM did not execute despite workflow success. Independent PM 33/33 is authoritative. | Prevention remains OPEN: fix validation probe path/build and require explicit PM coverage/fail-closed accounting during adoption. Preserve historical artifacts. |
| L1 | SRT markup is a documented limitation. | Editor/export help must disclose markup interpretation and import behavior. |

## Required next work

**Tracking issue [#68](https://github.com/hassan-anari/Blueberry/issues/68)** is the carry-forward checklist. Fold the fixes into CR-002 implementation plan §4.3 Subtitle adoption after shared mechanisms (#64) and N-12 combined acceptance. Do not expand #64's current mechanism-only scope or create standalone I03. New executable/manifest bytes require a new immutable package identity; targeted independent delta QA on that exact adoption artifact must close the above obligations. No full repeated standalone audit.

All IR-01–IR-06, verified asset resolution, runtime trust, FriBidi licensing, production signing, render@1 and product acceptance/activation gates remain open. Preserve exact missing-pin NOT_FOUND and mismatch VERIFY distinctions from approved CR-002 amendment B. Semantic remains private to Subtitle; optional model trust/quality gates are not waived.
