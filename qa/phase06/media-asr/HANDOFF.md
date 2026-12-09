# PH06-GH-QA01 — Targeted ASR H02 acceptance + combined Media→ASR acceptance (QA-owned)

Status: **FINAL-TARGETED-AND-COMBINED-QA-VERDICT — Gate A GO, Gate B GO** (REVIEW.md §7). Final QA head `336222b`, run
48376841707 (success). Draft QA PR #56 → `phase06/media-asr-integration`
(not for merge). QA-owned paths only: `qa/phase06/media-asr/**`, `.github/workflows/qa-phase06-media-asr.yml`.

| Pinned input | Value |
|---|---|
| ASR PR #46 HEAD / tested executable | `d623737e` (docs only) / `4a96d3b9a2e96faf3b5793d439344c38e92daa4b`, module.asr 1.0.1 |
| ASR author run / QA validation copy | 48352372352 / 48356571852 (branch `phase06/asr-h02-qa-validation` @ `5e7d199`) |
| ASR artifacts | test 16311140382 (`220bf18c…06a1`), evidence 16307484990, fixtures 16309605737 (expires 2026-12-11) |
| ASR identity | `bb_asr.dll` `45b72519…07d0c9`, `module.asr-1.0.1.zip` `56482023…327a1d` |
| Negative control | ASR 1.0.0 artifact 16298196859 (`398fda94…4021c`), `bb_asr.dll` `a7b19d48…e58c` |
| Original ASR QA | PR #50 @ `75ecc321ff8f9311a3eb0f59f37cc0cc47eeb184` |
| Media | PR #39 HEAD `56f7a92` / executable `63c6751`, run 48328783730; QA PR #44 `000e614a`, run 48338778101; module.media 1.0.2 + runtime.ffmpeg-min 8.1.4-bb.3 |
| Integration | PR #53 HEAD `a377b96` (docs only) / executable `efc9c0a75287c8e2e709e2301c72c6a90ed1e26f`, run 48349148746, evidence 16306003503 — unchanged by QA |

## Files

| Path | What it is |
|---|---|
| `asr/qa_h02_host.c` | QA H02 host: `f1` time bounds, `f2` load race + equal-size replacement, `fc` forced cuts, `lc` Q195 scenario repeated, `mc` Q190 scenario per fresh process, `qx` targeted Q195 experiment (A4d) |
| `asr/qa_h02_check.py` | analysis/verdicts for f1 / f2 (`--negative` for the 1.0.0 control) / fc |
| `combined/pins_asr101.json` | PR #53 pins with only the module.asr entry retargeted to 1.0.1 |
| `combined/qa_gb_focus.py` | Gate B focused checks B-REF, B-NL1..3, B-ID (B-NL3 predicate corrected at `22a9721`) |
| `evidence/q190_analysis*.{py,json}`, `evidence/run*_mc_asr10{1,0}.txt` | Q190 3×20 fresh-process comparison (runs 48369778246, 48373935656, 48376841707), raw and analysed |
| `evidence/run48376841707_qx_asr10{1,0}.txt` | A4d Q195 experiment raw output |
| `REVIEW.md` | full review, evidence tables and verdicts |
| `.github/workflows/qa-phase06-media-asr.yml` | Gate A job, then Gate B job (runs after Gate A whatever its status; used only on Gate A GO) |

## How to re-run

Push to the branch (pull_request synchronize on PR #56). The workflow is not on `main`, so `workflow_dispatch` is not
available. Nothing is rebuilt: DLLs and archives are downloaded and digest-checked; model packs are rebuilt from pinned
upstream revisions for the run only and are checked for absence in every uploaded artifact.

## Known items carried forward (non-blocking)

* Q190 is sensitive to F7 heap retention (two-sample window on a bimodal value). Threshold unchanged; a windowed metric is
  recommended for a future QA revision.
* Q195 (original check) fails on fast runners because the 5-min job can complete before the 2.5 s cancel and the check
  never releases the result (A4d). Recommend a revised check; hosts keep the destroy-at-`active_work()==0` obligation.
* Fixture `luma_hevc_ra.mp4` (Media QA, video only) is CPU-dependent and not used by Gate B.
* ASR fixtures artifact 16309605737 expires 2026-12-11; re-runs after that need a refreshed fixture artifact pin.

## Stop point

FINAL-TARGETED-AND-COMBINED-QA-VERDICT. No merge, no activation, no implementation change.
