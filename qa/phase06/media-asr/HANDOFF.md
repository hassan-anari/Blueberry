# PH06-GH-QA01 — Targeted ASR H02 acceptance + combined Media→ASR acceptance (QA-owned)

Status: **IN PROGRESS** (checkpoint 0: plan). Draft QA PR → `phase06/media-asr-integration` (not for merge).
QA-owned paths: `qa/phase06/media-asr/**`, `.github/workflows/qa-phase06-media-asr.yml`.

| Pinned input | Value |
|---|---|
| ASR PR #46 HEAD / tested executable | `d623737e` (docs only) / `4a96d3b9a2e96faf3b5793d439344c38e92daa4b`, module.asr 1.0.1 |
| ASR author run / QA validation copy | 48352372352 / 48356571852 (branch `phase06/asr-h02-qa-validation` @ `5e7d199`) |
| ASR artifacts | test 16311140382 (`220bf18c…06a1`), evidence 16307484990, fixtures 16309605737 (expires 2026-12-11), validation copy 16312111612 / 16310667885 / 16310384631 |
| ASR identity | `bb_asr.dll` `45b72519…07d0c9`, `module.asr-1.0.1.zip` `56482023…327a1d` |
| Original ASR QA | PR #50 @ `75ecc321ff8f9311a3eb0f59f37cc0cc47eeb184` |
| Media | PR #39 HEAD `56f7a92` / executable `63c6751`, run 48328783730; QA PR #44 `000e614a`, run 48338778101; module.media 1.0.2 + runtime.ffmpeg-min 8.1.4-bb.3 |
| Integration | PR #53 HEAD `a377b96` (docs only) / executable `efc9c0a75287c8e2e709e2301c72c6a90ed1e26f`, run 48349148746, evidence 16306003503 |

Plan: Gate A (F1, F2, F6, preserved behaviour) on the exact 1.0.1 artifact → only on GO, Gate B: PR #53's unmodified
harness at `efc9c0a` retargeted (QA-owned pins + workflow) to ASR 1.0.1, plus focused independent checks.
