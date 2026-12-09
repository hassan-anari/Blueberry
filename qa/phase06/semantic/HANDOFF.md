# PH06-J-QA01 — Independent acceptance of the Persian subtitle semantic component — HANDOFF

Status: **IN PROGRESS — checkpoint 1: QA tools, MSVC QA host, QA workflow and pre-declared criteria pushed before the first QA run (unverified on Windows).** Draft QA PR (`phase06/qa-semantic` → `phase06/semantic`), not for merge.

## Frozen inputs (candidate)
- Implementation PR #52 `phase06/semantic`; final HEAD `d9f8dad97e91cd686bf1f62eb528efbb522d9213`; tested executable `1829bfacc33fffc56edf6b7554a3b63274d94fb2`.
- Author Windows run 48366354570 (push, success, attempt 1).
- Artifacts (run 48366354570): engineering binaries 16318469007 (`sha256:d07350a7…6ff0224`), evidence 16318703197 (`sha256:45752fcd…cbea46`),
  ORT comparison plugin 16318157991 (`sha256:0e3b9120…0130a8`), reference JSON 16312974267 (`sha256:de362365…2e00f0`).
- Read: F07 (docs/freeze/ARCHITECTURE_FREEZE.md), TB-016 (docs/freeze/TECHNICAL_BACKLOG.md), PR #8 feasibility evidence, all six J-SEMANTIC documents.

## Plan
1. Provenance: QA head ⊇ d9f8dad; 1829bfac..d9f8dad docs-only; QA branch touches only `qa/phase06/semantic/**` + its workflow; artifact digests, run id, head SHA and inner binary hashes.
2. QA-owned Windows workflow `.github/workflows/qa-phase06-semantic.yml`: Linux job reproduces the pinned ONNX conversion (frozen hashes) and independent tokenizer/FP32 references for QA-authored cases; Windows job runs the **reviewed binaries from the artifacts (not rebuilt)** plus an MSVC-built QA host over the exact `1829bfac` component source.
3. QA1–QA6 as assigned; pre-declared thresholds in REVIEW.md before any run; no threshold change after observing results.
4. Evidence committed under `qa/phase06/semantic/evidence/run-<id>/`; REVIEW.md verdict; stop at FINAL-QA-VERDICT.

## Constraints
No implementation change, shared contract edit, production signing, provider call, weight upload, force-push or merge.
