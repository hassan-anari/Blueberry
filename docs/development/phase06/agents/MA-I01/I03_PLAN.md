# PH06-MA-I03 — Shared transcript contract adaptation (plan and running record)

Branch `ph06-ma-i03-transcript-contract`, Draft PR #118, base `ph06-ma-i01-media-workflow` (PR #101 head `77727354`,
docs-only on top of the frozen I02 executable `44994093745041e3ad40a0c14edb713869a5ea19`). DO NOT MERGE. No admission,
no activation, no package re-issue, no Subtitle patch, nothing pushed to PR #115 / PR #93 / any other branch. Studio
long-transcript editing stays gated (native-1.6.0 HANDOFF §3 Subtitle item 8).

Authorities (read from PR #115, never edited here):
- `0f2baeff:docs/development/phase03/contracts/transcript-1.0/TRANSCRIPT_REF.md` (rules R0–R12, reassembly §4, §8 legacy records)
- `0f2baeff:docs/development/phase03/contracts/native-1.6.0/HANDOFF.md` §3 Media items 1–7

## Work items (HANDOFF §3 Media)

| Item | What Media does | Where | Verified by |
|---|---|---|---|
| 1 Digest basis | `cJSON_PrintUnformatted` digest removed from every new write/handoff; SHA-256(JCS) via `bbf_jcs` for every part body (`body_sha256`) and part data (`revision_sha256`) | `src/ui/bb_media_core.c` (`bb_ma_data_digests`) | ma_conformance jcs 7/7, producer 17 outcomes |
| 2 Atomic part set | all part documents + job record + index in one `bbf_tx_begin..commit`, rollback on any failure; CONT-B pending/cleaned/reconcile/cleanup retired for new sets; legacy records read unchanged | `bb_ma_transcript_store` | ma_tx_test 16 boundaries + real SQLITE_FULL + 2 process-death children, ma_core_test M10 |
| 3 No `parts_set_sha256` | not written to any record or handoff surface | `bb_media_core.c`, `ma_ss_handoff.c` | ma_core_test M09, ma_func F09b |
| 4 Immutable transcripts | parts created at rev 1, never `bbf_entity_update`d | `bb_ma_transcript_store` | ma_conformance R2 cases, ma_tx_test |
| 5 `transcript_ref` | exact `subtitle_project.v1.json#/$defs/TranscriptRef` in the job record (rev 1, `revision_sha256` = `bbf_rev_ref.sha256` from create, required equal to SHA-256(JCS(data)), `body_sha256`, `range_us`) | `bb_media_core.c`, `bb_media.h` | ma_conformance, checkpoint |
| 6 Media-owned conformance | reader + R0..R12 verifier (normative order, status + reason) + reassembly | new `src/ui/bb_media_tref.c`; `tests/media_workflow/ma_conformance.c` | jcs 7/7, store 14/14, cases 25/25 on fixture rows and 25/25 on a real store, `ok_three_parts` reassembled == `expect.reassembled` |
| 7 Unchanged limits | ≤ 64 parts, whole segments, oversize segment refused with nothing stored, `entity.snapshot_max_bytes` (R10) | `bb_ma_transcript_store` | ma_core_test, ma_tx_test |

Contract inputs are imported VERBATIM from PR #115 executable `ae315eb9` (commit `2556777d`, git blob ids equal; SHA-256
equal to the digests #115 pins in its own `CONTRACT_DELTA_P1_P2.sha256`). They stay candidates of PR #115.

## Checkpoint log

| Checkpoint | SHA | Content | CI |
|---|---|---|---|
| I03-CP0 | `44994093` | frozen I02 executable (untouched) | 48684191228 + six shared gates (I02) |
| I03-CP1 | `2556777d` | verbatim contract import from #115 `ae315eb9` | — |
| I03-CP2 | `71f2100d` | Media A/B/C (digests, atomic set, `bb_media_tref.c`, conformance, ma_tx_test, checkpoint) | — |
| I03-CP3 | `48ed71d6` | CI: fixtures check, ma_conformance, ma_tx_test, ASan+UBSan job, Windows I03 suites, 60-min transcript_ref | 48752864521 FAIL (Windows build: `%zu` under MinGW `-Werror=format`); Linux jobs green |
| I03-CP4 | `edc26286` | D-fix 1: `%zu` → `%lld` cast in the R10 message (no behaviour change) | 48755713484 SUCCESS; phase03-build/win-e2e/e2e + contracts-v1 SUCCESS; server-ci FAIL (contract guard, blocker); QA FAIL (same as #115) — `EVIDENCE_I03.md` |
