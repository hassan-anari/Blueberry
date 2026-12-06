# ADR proposals — Phase 01R-D (Subtitle Intelligence & Template Factory)

Proposals for owner approval. Each states the decision, the evidence it rests on, and what would reverse it.

## ADR-D01 Canonical caption document `blueberry.caption/1`
**Decision**: one JSON document per project holding transcript (original + edited words, integer-µs timestamps, stable ids),
separate analysis, separate user overrides, pinned template reference and a revision log. Analysis never edits the transcript.
**Evidence**: CAPTION_DOCUMENT_SPECIFICATION.md; 88 unit tests incl. byte-identical round trips, stale-result merge, override survival.
**Reverse if**: a shared Unified Foundation project format supersedes it — then this becomes its caption sub-document.

## ADR-D02 Native compositor as the only preview/export renderer
**Decision**: FreeType + HarfBuzz + FriBidi CPU compositor (renderer 0.2.0) for preview and burn-in; ASS/SRT/TXT are interchange exports with a fidelity report; libass not used by the Lab.
**Evidence**: RENDERER_COMPARISON.md (libass cannot express per-word stagger, glow, gradient, blur, word pills, masks), PREVIEW_EXPORT_VALIDATION.md
(layout ≤ 0.004 normalised between preview and export sizes), deterministic frames.
**Reverse if**: GPU compositing becomes necessary for 4K real-time preview (not needed at 1080x1920 in this spike).

## ADR-D03 Declarative, capability-negotiated template packages
**Decision**: `blueberry.template/1` data-only packages; strict schema; `requires[]` against a renderer whitelist; immutable versions; projects pin `id@version+sha256`.
**Evidence**: TEMPLATE_PACKAGE_SPECIFICATION.md; 22 packages, 21 distinct functional families; hostile-input tests.
**Consequence**: new looks = new data; new visual effects = renderer update + new capability name (documented, e.g. `bg.every_word_pill`).

## ADR-D04 Template Factory as a validated publication pipeline (not a code generator)
**Decision**: brief → (manual | AI-assisted | AI-generated) JSON → `bbsi validate` → manifest → Persian preview → human review → `catalog-build`.
**Evidence**: TEMPLATE_FACTORY_WORKFLOW.md; three post-build families published to an unchanged executable (hash verified), version update with pinned project unchanged, rollback, offline.

## ADR-D05 Central curated catalog = static index + hash chain; package management delegated
**Decision**: `catalog.json` + content-hashed packages on any static host; the Lab's catalog code is a thin client that will be replaced by the Unified
Foundation package manager behind the `install / resolve / list_installed` contract.
**Evidence**: MARKETPLACE_FEASIBILITY.md. No payments/sellers (out of scope).

## ADR-D06 Semantic enhancement: rules by default, ShenavaSanj INT8 as an optional pack, in-process plugin
**Decision**: built-in rule provider always available (no download); ShenavaSanj-v1.0 @ c1f2c771, dynamic-INT8 ONNX (163 MB) on tract in a
separately installed plugin DLL, loaded on demand and unloadable; INT4 not used (larger: 363 MB, embeddings stay FP32).
**Windows caveat**: tract INT8 was 1.29 s per short caption on one Windows runner (FP32 31 ms); confirm on owner hardware, else FP32 or ORT runtime for this model.
**Evidence**: SHENAVASANJ_NATIVE_EVALUATION.md, PERSIAN_SEMANTIC_EVALUATION.md (INT8 P@K 0.749 vs rules 0.596 against a *machine-assisted* reference).
**In-process vs worker process**: see PERFORMANCE_REPORT.md — after unload the Windows process returns to within ~8 MB of its pre-load working set; acceptable for an
optional feature used per document. Move to an isolated worker process only if owner testing shows memory pressure on low-RAM PCs.

## ADR-D07 Audio is preserved or the export fails
**Decision**: AAC stream copy; other decodable codecs transcoded to AAC (native FFmpeg encoder in the PR #4 build); undecodable audio → explicit error unless the user chooses "export without audio".
**Evidence**: media tests (AAC, PCM, MP3, Opus, ALAC refusal on the minimal build, no-audio, explicit strip, A/V sync 0 ms) on Windows.

## ADR-D08 Background work on immutable snapshots
**Decision**: Lab workers (analysis, export, transcription) receive cloned documents/template paths/params/masks; job state is mutex-guarded;
results merge back by word id + text; shutdown cancels and joins.
**Evidence**: Lab `--auto` steps `edit_during_analysis`, `switch_media_during_export`, `export_cancel`; unit tests SEM-*.

## ADR-D09 Subject segmentation stays an experimental, separately evaluated module
**Decision**: see SUBJECT_SEGMENTATION_REPORT.md for the verdict; the `subject-depth` template remains labelled experimental and is not counted.
