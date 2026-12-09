# I-SUBTITLE — Phase 06 PH06-I01 handoff

Status: IN PROGRESS (Draft). Not ready for review.

## Task
Native `subtitle@1` engine and shared subtitle compositor (PH06-I01).

- Repository: hassan-anari/Blueberry
- Accepted baseline: `001b5419ecad1b202c7d56b09a9263e18f31ed44` (main)
- Branch: `phase06/subtitle` (created from the baseline)
- Draft PR target: `phase03/integration`

## Frozen inputs (to be read and pinned before implementation)
- AGENTS.md; docs/freeze/ARCHITECTURE_FREEZE.md (F06, F07, F08, F11)
- docs/freeze/DEPENDENCY_REGISTER.md, TECHNICAL_BACKLOG.md (TB-015..TB-020), EVIDENCE_AND_GATES.md
- contracts/v1/native/bbf_interop_v1.h (BBF_CAP_SUBTITLE_V1, BBF_SUBTITLE_OPS, BBF_ENGINE_V1_MIN_SIZE)
- contracts/v1/schemas/native/{engine,operations,transcript,subtitle,render}.v1.json
- contracts/v1/fixtures/native/op-subtitle-*.json, subtitle-*.json, transcript-*.json, manifest-subtitle.json
- Feasibility PR #8 HEAD `62cd866b592a4f49ebb7b83bdc9583dce03d8d0a`; tested source `9cceb5dea7b0da5ddbd0b10956ed58e78a5429a7`; Windows run 47663681173
- Supporting: PR #4, PR #9; handoffs Media PR #39, ASR PR #46

## Plan (I1..I9)
1. I1 engine descriptor/capability, size-gated ABI table, envelopes, errors, cancel/deadline, producer-owned memory, lifecycle.
2. I2 Transcript -> SubtitleDocument per SubtitleComposeInput, JCS SHA-256 verification, identity/timing preservation.
3. I3 shared compositor (FreeType/HarfBuzz/FriBidi), premultiplied BGRA, PNG render_preview.
4. I4 Persian typography fixtures, pixel/layout comparisons, contact sheets.
5. I5 import_srt / export_srt / export_ass / export_vtt with documented losses.
6. I6 declarative template primitives and inventory.
7. I7 timing/seek/determinism harness (rendering side of TB-015 only).
8. I8 optional package, dependency closure, hashes, licenses.
9. I9 Windows x64 CI evidence.

## Checkpoints
| # | Remote SHA | Content |
|---|---|---|
| 1 | (see PR) | Handoff skeleton, Draft PR opened |

## Next action
Read the frozen inputs in full, extract the reusable compositor source from feasibility tested source `9cceb5de`, and scaffold `engines/subtitle/` with the I1 ABI surface.
