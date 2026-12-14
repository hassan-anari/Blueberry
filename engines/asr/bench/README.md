# engines/asr/bench — accuracy / speed evidence tooling (dev/CI only, never shipped)

`prepare.py`, `bb_norm.py` and `score.py` are copied **unmodified** from the frozen PR #7 feasibility branch
(`spikes/persian_asr/bench/` @ `03a02128c19406b810ed12cb3151c128bfa93f53`) so fixtures, normalisation and metrics are
identical to the evidence being compared. Only the run producer changed: audio now goes through the real `bb_asr`
module (asr@1 table, host `bbf_pcm_source_v1` pull) via `bbasr_harness bench`.

| file | role |
|---|---|
| prepare.py | pinned, checksum-verified fixture download + FFmpeg conversion to 16 kHz mono PCM16 WAV (PR #7, unmodified) |
| bb_norm.py, score.py | PR #7 normalisation and scorer (unmodified) |
| make_list.py | bench list from `<set>.ref.jsonl` with local paths |
| bench_to_runs.py | harness bench JSONL -> score.py run format (RTF excludes the cold first file, as PR #7) |
| pr7_reference.json | PR #7 `results.json` rows for the three frozen packs at 4 threads / beam 4 (values unmodified; source SHA-256 recorded) |
| compare_pr7.py | per (set, model) comparison and gate: 0 failures, same files, abs(dWER) <= 0.01 |

Fixtures: FLEURS fa_ir (CC BY 4.0), Common Voice fa test (CC0-1.0) — rights-cleared, never committed.
