# PH06-MA-I03 — Handoff: Media on the shared transcript contract (`transcript_ref`)

| | |
|---|---|
| Branch / PR | `ph06-ma-i03-transcript-contract`, **Draft PR #118, DO NOT MERGE** |
| Base | `ph06-ma-i01-media-workflow` (PR #101, `77727354`, docs-only over the frozen I02 executable `44994093`) |
| Tested executable | **`edc2628657a751de2946b13839c526cb28440215`** (docs commits after it are `[skip ci]`) |
| Contract authority | PR #115 executable `ae315eb9` / records `0f2baeff`: `TRANSCRIPT_REF.md` R0–R12, `native-1.6.0/HANDOFF.md` §3 Media 1–7. **Not admitted** |
| Producer checkpoint | `tests/media_workflow/fixtures/producer_checkpoint/`, compose `transcript_sha256` `be765b99520c14f44af97d881df700e7f0f041ee8c9caae6467564443836fdd9` (10 parts, 18 000 words) |
| Verdict | **MEDIA-I03-IMPLEMENTATION-COMPLETE-PENDING-FINAL-CONTRACT** (owner decision #79 comment 7616874958). Every Media gate passes (`EVIDENCE_I03.md`). The two contract-pin failures (server-ci guard 48755720950, QA pin test 48755814642) are pending coordinated admission of #115 and are not pinned here. P1–P3 dispositions, post-commit pin recovery, and pending items are in `I03_DISPOSITIONS.md`. Superseded wording: NOT READY-FOR-MEDIA-SHARED-TRANSCRIPT-CONFORMANCE |

## Commits
| SHA | Content |
|---|---|
| `2556777d` | Verbatim import from #115 `ae315eb9` (blob ids equal): `contracts/v1/fixtures/transcript/{jcs,store,cases,projects}.json`, `contracts/v1/schemas/native/subtitle_project.v1.json`, `tools/contracts/{transcript_ref,gen_transcript_conformance}.py`, `docs/development/phase03/contracts/transcript-1.0/TRANSCRIPT_REF.md`. Not a fork; the schema is embedded unchanged |
| `71f2100d` | Media A/B/C: JCS digests, exact `transcript_ref` in the job record, atomic part set, CONT-B retired for new sets, `src/ui/bb_media_tref.c` (reader, R0..R12 verifier, reassembly), `ma_conformance`, `ma_tx_test`, `ma_core_test` M09/M10, `ma_func` F09b, `ma_ss_handoff` H06c, producer checkpoint |
| `48ed71d6` | CI `phase06-ma-i01`: fixtures `--check`, ma_conformance + checkpoint vs reference model, ma_tx_test, gcc ASan+UBSan job, Windows I03 suites, 60-minute `transcript_ref` collected |
| `edc26286` | D-fix 1: `%zu` → `%lld` + cast in the R10 oversize message. MinGW `-Werror=format` broke the Windows build in run 48752864521. No behaviour change |

## HANDOFF §3 Media items: status
1. **Digest basis**: done. SHA-256(JCS) via `bbf_jcs` for every part `body_sha256` and `revision_sha256`. The `cJSON_PrintUnformatted` digest is used on no new write or handoff.
2. **Atomic part set**: done. Parts + record + index are written in one `bbf_tx_begin..commit`, and any failure rolls back with nothing stored (ma_tx_test 16 boundaries, real SQLITE_FULL, 2 process deaths). Pending/cleaned/cleanup are retired for new sets. Legacy I01/I02 records are read exactly as written, not converted, and get no `transcript_ref` (TRANSCRIPT_REF §8).
3. **No `parts_set_sha256`** on any handoff surface: done.
4. **Immutable transcripts**: done. Parts are created at rev 1 and never updated.
5. **`transcript_ref`**: done. It is the exact `TranscriptRef`, and `revision_sha256` = the `bbf_rev_ref.sha256` from create, which must equal SHA-256(JCS(data)) (else `BBF_E_VERIFY`, rolled back).
6. **Media-owned conformance suite**: done. jcs 7/7, store 14/14, cases 25/25 (fixture rows) + 25/25 (real store), `ok_three_parts` reassembled == `expect.reassembled` under JCS.
7. **Limits unchanged**: ≤ 64 parts, whole segments, oversize segment refused with nothing stored, `entity.snapshot_max_bytes`.

## Gates (details and run IDs in `EVIDENCE_I03.md`)
- phase06-ma-i01 **48755713484 SUCCESS**: ma_func 41/41 incl. real 60-min F09a/F09b/F09c on the `transcript_ref`. ASan+UBSan 3/3. MA-06 shared H00a–H06c PASS, with the 4 consumer findings unchanged from I02. Windows ctest 146/146. Linux ON 143/143, OFF 145/145. Keyboard TSVs byte-identical to I02 and contrast counts/findings identical to I02.
- phase03-build 48755798197, phase03-win-e2e 48755803774, phase03-e2e 48755809643, contracts-v1 48755720758: **SUCCESS**.
- qa-phase03-backend-validation 48755814642: **FAILURE**, `test_delta_is_exactly_the_pinned_files` only. #115 has the same failure (48692187306); it is expected.
- server-ci 48755720950: **FAILURE**, contract guard "unapproved contract change" for the 5 imported candidate files. Not pre-existing (I02 48687106612 and #115 48692187277 pass).

## Known limits
- The contract files are **candidates**. This branch cannot pass server-ci or the QA pin test until the owner records the admission (Issue #79) or explicitly authorizes a candidate pin here. Neither was self-applied.
- server-ci's integration / route-coverage steps were not executed on this head, because the guard stops the job first.
- Studio long-transcript editing stays **gated** (HANDOFF §3 Subtitle 8). MA-06 H06a/H06b remain consumer findings of PR #93 `44c3b108`, which is not patched here. Combined MA-06 D1 on the admission head is not part of this task.
- The local sandbox has no gcc and no sanitizer runtimes. Local sanitizer coverage is UBSan in trap mode (zig cc/clang 18); full ASan+UBSan+LeakSanitizer is CI only (gcc 13.3).
- Local full ctest has 4 environment failures that are identical to the baseline (`test_file`, `test_ui_overlay` timeout, `test_pkg_cr002_mech`, `test_pkg_cr002_mech_pkgreg_fx`).
- Records discrepancy in I02 (not changed here): `EVIDENCE_I02_FINAL.md` gives MEDIA-01 keyboard coverage as 48/48. Its run's artifact (16474807546) says 47/47, and so does I03.

## Owner decision follow-up
See `I03_DISPOSITIONS.md`:
- §1 P1–P3: closed vs pending.
- §2 recovery behaviour when post-commit pinning fails or the process dies before pins exist.
- §3 the contract-pin gates pending coordinated admission.

That record changes docs only. No CI is rerun.

## Not done (out of scope by instruction)
No merge, admission, activation, package re-issue, Subtitle patch, or push to PR #115 / PR #93 / any other branch.
