# Phase 01R-D feasibility report — Subtitle Intelligence & Template Factory

Branch `feasibility/phase01r-d-subtitle-intelligence`, Draft PR #8. Tested source 9cceb5d; Windows CI run 47663681173 (all three jobs success).
Bounded feasibility work; not production code.

## Answer

**Feasible.** A portable native Windows x64 Subtitle Lab (C99 + CUI, ~31 MB extracted, no runtime toolchains) imports tinyasr word-timed
transcripts, edits them without losing original ASR text or timing, scores word importance (rules built in; ShenavaSanj optional pack),
renders correct Persian animated captions with 21 distinct functional templates, exports MP4 with preserved audio plus TXT/SRT/ASS,
and receives new templates as data through a curated catalog without changing its executable.

## What was delivered (continuation agent, on top of the previous agent's 2 commits)

| Area | Result | Report |
|---|---|---|
| Baseline | 62/62 reproduced; missing base-font input fixed (pinned fetch); now 88 tests | GATE_REGISTER |
| Audio | never silently dropped: copy, transcode to AAC, or explicit refusal; A/V sync 0 ms | GATE_REGISTER G4–G5 |
| Lab threading | immutable snapshots, mutex job state, async tinyasr subprocess, stale-result merge | ADR-D08 |
| Preview/export | layout ≤ 0.004 normalised; codec-only differences ~39 dB | PREVIEW_EXPORT_VALIDATION |
| Rotation | "sign discrepancy" explained (clockwise convention), output matches FFmpeg autorotate | PREVIEW_EXPORT_VALIDATION |
| Typography | Persian shaping/bidi/ZWNJ visually verified; Latin-term digit defect fixed; emoji fallback shipped | PERSIAN_TYPOGRAPHY_VALIDATION |
| Renderer vs libass | native compositor kept; ASS/SRT as reported approximations | RENDERER_COMPARISON |
| Templates | 22 packages, 21 functional families + 1 experimental; 2 broken parameters fixed | TEMPLATE_INVENTORY |
| Factory + catalog | 3 post-build families published to unchanged exe; versioning, rollback, offline, search/categories/favourites | TEMPLATE_FACTORY_WORKFLOW, MARKETPLACE_FEASIBILITY |
| Trends | 11 style rows with sources dated 2026-12-06, no popularity claims | TREND_REFERENCE_REGISTER |
| Semantic | Windows parity reproduced; **INT8 latency CPU-dependent on x64** | SHENAVASANJ_NATIVE_EVALUATION, PERSIAN_SEMANTIC_EVALUATION |
| Segmentation | measured (ARM64); experimental/future module | SUBJECT_SEGMENTATION_REPORT |
| Windows CI + artifacts A–D, F | workflow added; all gates green except G19 latency | GATE_REGISTER |

## Recommendations (simplest viable architecture)

1. **Semantic**: rules by default; ShenavaSanj as an optional in-process plugin pack. INT8 file format provisionally, gated by an owner-PC `sem-bench`;
   if tract-INT8 is slow there, use FP32 or ORT for this model. Never bundle in the core app.
2. **Rendering**: native FreeType/HarfBuzz/FriBidi compositor for preview + burn-in; ASS/SRT exports with fidelity reports.
3. **Templates**: `blueberry.template/1` declarative packages with capability negotiation and immutable versions.
4. **Factory**: brief → manual/AI JSON → validate → Persian preview → human review → publish; new primitives need a renderer update.
5. **Marketplace**: static curated catalog + hash chain; replace the prototype client with the Unified Foundation package manager behind install/resolve/list.
6. **Segmentation**: experimental optional module only; MediaPipe FP32 is fast enough but too coarse; MODNet too slow.

## Limitations

Unsigned artifacts; Windows numbers from shared CI VMs; real tinyasr inside the Lab on Windows, owner-hardware interaction, Windows segmentation
and committed moving-mask demo NOT RUN; semantic reference is machine-assisted, not human; colour emoji and per-letter effects unsupported;
1080x1920 export ran at 0.92x real time on a 2-vCPU runner.
