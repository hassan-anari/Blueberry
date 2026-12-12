# PH06-SEM-INT05 — Final Semantic engineering closure (PR #131 workstream)

> **PH06-SEM-INT06 (2026-12-12):** D4 = PIN applied (`5df93499`, final executable `fff5e8ef`); targeted acceptance incomplete — the real package manager refuses the accepted runtime package (F-1); legacy branches `phase06/semantic` and `phase06/semantic-model` retired by non-force commits, `phase06/semantic-fp32-recovery` held for #131 with a prepared commit; 8 retired workflow files disabled in Actions. See [`INT06_PIN_RESULTS.md`](INT06_PIN_RESULTS.md). The INT05 token is superseded by the INT06 status; the INT06 token is withheld.

Delivery: **SEMANTIC-ENGINEERING-READY-FOR-FINAL-CLOSURE** (2026-12-12, +03:30). Engineering integration handoff only.
Nothing was rebuilt, re-measured, re-signed, published, activated or promoted. No model weights were downloaded or
uploaded. Rules stays the default and only product provider; FP32 stays unavailable in product builds; no public
`semantic@1`. **Historical QA4 stays FAIL. M4 stays calculated (1 752.0 MiB), not measured.**

## 1. Inputs (verified through the GitHub API at preparation time)

| Input | Identity | Check |
|---|---|---|
| Promoted baseline | `phase03/integration` @ `829e4509701991bff978d1bd4fa7e8f94f33a032` (BB-PRODUCT-INT04 records) | branch head = this SHA |
| Accepted engineering recovery records | PR #131 head `598e96796ac4c1733b3b137ab89efcb1c91f39c8` (base `3e6a2517`) | PR head = this SHA, draft, open |
| Independent verdict | PR #131 comment 7650731735 — ACCEPTED: ENGINEERING IDENTITIES ONLY, condition C-1 | read verbatim |
| PH09-PKG-I04 custody closure | `I04_CUSTODY_CLOSURE.md` (records `a7d899a8`, executable `de05a883`), promoted in `829e4509` | C-1 caches 12012081031 / 12011506507 / 12010710666 **DELETED**; cache list today: 73 entries, 0 keys matching `sem|fp32|ort-static|onnx` |
| Canonical runtime draft | release 479430840, tag `pkg/runtime.semantic-ort/v1.32.0-bb.1` | `draft: true`, `published_at: null`, 5 assets; API digests = inventory (`0e40d40b…`, `da8b6079…`, `0559c35e…`, PROVENANCE `9c087e7d…`); anonymous GET 404 |
| PR #131 staging custody copy | release 479392646 | draft, 18 assets, untouched; anonymous GET 404 |

C-1 is closed per the accepted package records (§2 "Caches (C-1)" of `I04_CUSTODY_CLOSURE.md`).

## 2. Integration tree

Branch `integration/semantic-fp32-int05`, one tree commit on the baseline:

| | SHA |
|---|---|
| Baseline | `829e4509701991bff978d1bd4fa7e8f94f33a032` |
| **Integration tree commit** | `e150bd556f0bdfb56698466124f75b7c922ed4ef` (tree `edb78342689d7d6b27773c76f2aa3de8c59bc6da`) |
| Records head | the commit adding this file and `D4_PIN_DECISION.md` (`[skip ci]`) |

### 2a. Adopted from PR #131 — byte-identical to `598e9679` (32 files)

- `docs/development/phase06/agents/J-MODEL/RECOVERY_FP32_I04_CRITERIA.md`, `RECOVERY_FP32_I04_RESULTS.md`
- `docs/development/phase06/agents/J-MODEL/evidence/fp32-run-48616018911/**` (25 files; historical measurement, artifact
  16437793813, zip `a18d7f4c…4a12`). Its own `SHA256SUMS.txt` re-verified here: **23/23 OK** after path normalisation.
- `engines/semantic/ci/pe_compare.py`; `engines/semantic/packaging/make_recovery_runtime_package.py`,
  `stage_recovery_assets.py`, `verify_recovery_assets.py`; `engines/semantic/packaging/make_packages.py` (optional
  `--version`, default unchanged). Kept as the recorded method and the offline verifier QA used; no workflow runs them.

The PR #131 delta was checked to apply cleanly: `3e6a2517..829e4509` touches no `engines/semantic/**` or J-MODEL path.

### 2b. Excluded from PR #131 (never enter the integration tree)

| File | Reason |
|---|---|
| `.github/workflows/phase06-semantic-fp32-recovery.yml` | caches `model-cache` (FP32 weights) and `rec-out` (built runtime); persisted credentials on a privileged job — fails the PH09 workflow check (8 findings) |
| `.github/workflows/phase06-semantic-fp32-recovery-stage.yml` | staging is done (release 479392646, adopted into 479430840); re-running would stage new bytes |
| `engines/semantic/ci/fp32_recovery.trigger`, `fp32_recovery_stage.trigger` | triggers for the two excluded workflows |

### 2c. Retired legacy Semantic workflows (removed from the integration tree)

| Removed file | Cache uses that could recreate prohibited content |
|---|---|
| `.github/workflows/phase06-semantic.yml` | `convert:model-cache`, `windows:model-cache` (key `sem-onnx-…`) |
| `.github/workflows/phase06-semantic-validation.yml` | `refs:model-cache`, `windows:model-cache` |
| `.github/workflows/phase06-semantic-model.yml` | `convert:model-cache` |
| `.github/workflows/phase06-semantic-model-runtime.yml` | `windows:model-cache` |
| `.github/workflows/phase06-semantic-model-eval.yml` | `eval:model-cache` (reusable) |
| `.github/workflows/phase06-semantic-model-fp32.yml` | `fp32:ort-static-out`, `fp32:model-cache`, `ortrebuild:ort-static-out` |
| `.github/workflows/phase06-semantic-model-ortstatic.yml` | `ortstatic:ort-static-out`, `ortstatic:model-cache` |
| `engines/semantic/ci/fp32.trigger`, `ortstatic.trigger` | push triggers of the two ORT-static workflows |

These are the 12 Semantic refs of the I04 legacy cache register (the I04 text says 11; the register itself holds 12,
two of which the checker printed as REPORT rather than BLOCKER because their key is an indirect `needs.*` output).
Their recorded runs, artifacts and evidence documents are unchanged; git history keeps the files.

`packaging/distribution/artifact_custody.v1.json`: the 12 refs move from `legacy_cache_register.workflow_paths` to a new
`legacy_cache_register.retired_workflow_paths` record (removed files, excluded PR #131 files, original refs). Because
they are no longer registered, re-adding any of them fails the workflow check. No checker code changed.

**Semantic component coverage is kept**: `phase06-subtitle.yml` still builds and runs `engines/semantic` component tests
(`bbsem_tests`, fake plugin, Rules) on every `engines/semantic/**` change.

## 3. Verification (local, read-only; no CI run, no rebuild)

| Check | Result |
|---|---|
| `check_restricted_boundary.py workflows .` on the baseline | PASS, 13 BLOCKER lines (12 Semantic refs printed + Media `ffmpeg-min`) |
| same on the integration tree | **PASS, 0 findings; 0 Semantic lines**; only the Media `ffmpeg-min` BLOCKER remains (other workstream) |
| Negative control: each of the 7 retired workflows re-added alone | **FAIL** for all 7 (1–3 findings each: cache path outside the allowlist and unregistered) |
| Negative control: PR #131 recovery workflow re-added | **FAIL** (8 findings: privileged job, persisted credentials, `model-cache`, `rec-out`) |
| Any workflow in the tree naming `model-cache`, `ort-static`, `sem-fp32`, `sem-onnx`, `sem-model-f2`, `av-sem-onnx` | none |
| Weight files tracked | none besides the pre-existing 112 B fake fixture `engines/semantic/tests/fixtures/fake_model/fake_int8.onnx` (test-only, not a model) |
| Adopted files vs `598e9679` | byte-identical (`git diff 598e9679 -- <32 files>` empty) |
| Remote tree = local tree | `edb78342…` asserted equal when the commit was created |
| Python tools | `py_compile` OK |

## 4. Engineering disposition of the recovered identities

| Item | Disposition |
|---|---|
| `runtime.semantic-ort` **1.32.0-bb.1** (archive `0e40d40b…11f7`, manifest `da8b6079…e267e`, sig `0559c35e…43a6`; members runtime `67beeb1e…1b11e`, plugin `2b90e559…1b00`) | **ACCEPTED engineering identity, VERIFIED-RECOVERABLE** from canonical draft 479430840 (TEST trust). Not pinned until the owner answers D4. Not activated. |
| FP32 model content pin `189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2` | **Accepted and unchanged** (`bbsem_pins.h`). Weights live nowhere in GitHub; upstream acquisition only. Model package 1.0.0-bb.1 (`afc80cf5…4763`) stays a never-uploaded TEST-trust measurement identity. |
| Historical 1.32.0 (`5ce3f3fa…`, `e9cb84df…`, `84a0486d…`), model 1.0.0 `87616216…`, I2 `ffdff52f…` | UNAVAILABLE / NOT FOR USE; never substituted or relabelled |
| Measurement evidence (run 48957649165, staging 48965209455, historical 48616018911) | preserved verbatim; not re-run |

D4: exact decision text, identities and every affected file are in **`D4_PIN_DECISION.md`** (prepared, not applied).

## 5. Gates that stay OPEN (explicitly preserved)

| Gate | State |
|---|---|
| Physical 8 GB validation, RD-A/RD-B, #105 A1–A10 on **these** identities (A9 offline is CI-scope only so far) | **OPEN** |
| Persian human-quality review, #58 / #105 B1 | **OPEN** |
| Production signing and trust, #105 E1/E2 (production-signed runtime manifest and model package are new identities) | **OPEN** |
| `semantic@1` public capability (E3) and activation (E4); release/deployment (E5) | **OPEN — NOT AUTHORIZED** |
| Owner D4 pin | **OPEN — prepared** |
| Licensing C1–C3 | DEFERRED (personal-use direction), not approved |

## 6. Residuals outside this tree (reported, not acted on)

- The retired workflows still exist on the legacy branches `phase06/semantic` and `phase06/semantic-model` (and on
  older heads). A `workflow_dispatch` or matching push there could still populate a cache. The PH09 `custody-audit`
  fails on any `sem-fp32*`, `sem-onnx*`, `sem-model-f2*`, `av-sem-onnx*` or `ort-static-*` key, so recurrence is detected,
  not prevented. Owner option: delete or archive those two branches after PR #131 closes (not done here).
- `phase06-media.yml:windows:ffmpeg-min` BLOCKER and the 6 `asr-models-*` caches belong to Media/ASR (I04 §7).

## 7. Integration handoff

1. Review the tree commit `e150bd55` against baseline `829e4509` (42 paths: 31 added, 1 modified tool, 1 modified
   register, 9 deleted).
2. Promotion is a fast-forward of `phase03/integration` from `829e4509` to this branch's records head, re-checking that
   `phase03/integration` is still `829e4509`; if it has moved, replay the one tree commit (no conflicts expected unless
   another change touches the retired workflows or the register).
3. After promotion run only the PH09 workflow check (`check_restricted_boundary.py workflows .`) on the promoted head.
   No Semantic model run is needed or permitted.

## 8. PR #131 finite disposition

**Close without merge, superseded by the INT05 integration, at INT05 promotion.** Its accepted records and tools enter
`phase03/integration` byte-identically through this branch; its two recovery workflows are deliberately excluded and
must never be merged. Branch `phase06/semantic-fp32-recovery` and draft 479392646 are kept as records (no deletion
authorised here). Closing comment: promotion SHA, this file, `D4_PIN_DECISION.md`, the open gates of §5.

**SEMANTIC-ENGINEERING-READY-FOR-FINAL-CLOSURE**
