# Validation copy of the PH03-E03 independent suites (PH03-A03)

Source: `qa/phase03/native-activation/tests/` on `phase03/qa-native-activation` (PR #41) at
`f1b69b947100579a03cf23ead08db68615aa4b89`. The QA branch and its review history are not modified.

Differences from the original, and nothing else (verify with `diff -r`):
1. `qa_e03_common.h`: `QA_KNOWN(id, correct)` counts `correct` as a normal assertion (pass when the QA author's
   correct-behaviour expression holds, `QA-FAIL` otherwise) instead of recording a reproduced defect. No assertion text,
   threshold or scenario is changed; the ten markers (QA-N12-1, QA-N12-2 x2, QA-N12-3, QA-N13-1 x2, QA-N13-2 x2,
   QA-N13-3, QA-N13-4) become ten strict checks.
2. `qa_targets.cmake`: target names `qa_e03_n12_validation` / `qa_e03_n13_validation`, labels `qa_native_validation;packages`,
   included from the root build (`qa_hook.cmake` dropped: not needed in-tree).
3. This README.

The original suites still run unchanged through the QA workflow/hook; with the fixes they report the markers as
"NOT reproduced (fixed? remove the marker)", which is the QA's own signal that the defect is fixed.
