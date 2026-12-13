# BB-CORE-RA02 — final accounting and Semantic coordination: records

Continues Draft PR #133 from the accepted RA01 checkpoint (executable `c221161a4d5882957384a68b90ef60104f5eedec`,
records `35f6462089b10d005b04d62d356603b443c0f8e3`). Not merged, not promoted.

| | SHA |
|---|---|
| Executable (head-exact CI) | `d7dcf7d892e9e78c0c527e914ffadf8341ace7c0` |
| Records (docs only, `[skip ci]`) | this commit |

## A. Accounting defect closed
RA01 `realised_of()` credited the drop of the OS figure since the first reservation's epoch to admitted work. Reproduced
with the deterministic probe (`test_admission` §5a: 4000 available, A reserves 3000, an external process takes 1500 →
RA01 admitted a second 1000 MiB). RA02 removes the credit: every heavy reservation counts in full until DONE, no
in-flight merging by session key. Temporary conservative refusals documented in `ADMISSION_MODEL.md` §2.

## B. Semantic coordination
Read #133 comment 7662143366 and `RA_SEMANTIC_INTEGRATION.md` (#134 @ `b4792e43`). D1–D3 applied; final contract in
`SEMANTIC_INTEGRATION_INTERFACE.md`; posted to ACT03 on #134 (comment 7662289806) and #133 (comment 7662290074).
Mechanisms: `retain_mib` (resident) vs `mem_mib` (peak); `bbf_adm_ticket_id` / `bbf_adm_release_id` (idempotent; a session
released before DONE is never retained); `bbf_adm_set_end_listener` (module unload) and `bbf_adm_reservation_state`
(reconciliation, no OS query); records allocated at reserve time (retained capacity cannot drop accounting).
ACT-side change required: `admit` moves from inside the job to the request path before `prepare` and the admitted submit.

## C. Verification (`test_admission` 145 checks, deterministic probe)
External consumption (§5a), concurrent pending reservations (§5b), same key vs independent concurrent work (§5c), retained
vs peak + same-key reuse (§10), release before DONE (§10), failed load / cancel / no-op release (§8, §10), unload with
listener (§10), shutdown (§13), atomic race (§4), unknown memory (§6).

## Targeted CI on `d7dcf7d8`
| Workflow | Run | Result |
|---|---|---|
| phase03-cr002-linux (ASan+UBSan / native) | 49042261642 | 190/191 (sole `qa_dll` DLL-13, accepted G-4) / 191/191; `test_admission` 145/145, `test_host` 71/71, `test_jobs` 63/63, `test_jobs_cancel_id` 32/32, `test_platform` 92/92, `test_app_compose` 52+11+19, `test_pkg_native` 198/198 in both |
| phase03-build (dispatch) | 49042264131 | 3/3 |
| phase03-build (PR) | 49042259842 | 3/3 on attempt 2; attempt 1 Windows release failed only `qa_registry_real` RR-15 (package-registry pin/removal race, no admission code) |
| product-i01-integrated | 49042269005 | success |
| contracts-v1 / server-ci / phase03-e2e / phase03-win-e2e / qa-phase03-backend-validation | 49042259867, 49042335946 / 49042259833 / 49042259757 / 49042259765 / 49042259861 | success |
| phase06-ma-i01 | 49042266463 | 4/5 both attempts. Failing: Windows "MA-08 / I04 … keyboard K1-K9" step, OV-03 drawer traversal only (all MEDIA-01/02 traversals pass). The jobs it traverses finished during the traversal (captures show the 60-min transcription and the 7 queued ones Done/successful; MA-BUSY still "after 7 running jobs … too many media jobs", no admission refusal). The same OV-03 K4 step failed on unrelated heads 49022259481 (int05) and 48960755390 (ux03). Not claimed as passing. |

Director Studio evidence reused from RA01 (49037577094): `bb_director.c` unchanged; its admission is one open per session
(retained account semantics unchanged except `retain_mib` defaulting to the peak).

Not run: full matrix (out of scope). Public ABI and Native 1.7.0 unchanged (contracts-v1 green); no new public error
code, no module-side ABI service, no scheduler.

## OV-03 gate closure (final)

Executable `f553ed9d5f7844df253064c0772da94101854136` (supersedes `d7dcf7d8`; admission files unchanged).

**Cause.** In run 49042266463 (attempt 2, job 150863201349), the self-test's live transcription and the seven MA-BUSY transcriptions queued behind it finished on the runner's own ASR schedule:
- EN-dark: jobs finished *during* the MA-KEYJ1 traversal. Their rows lost the Cancel stop between the Tab and Shift+Tab passes, giving 60 vs 56 stops and failing K4.
- FA-light: every job had finished *before* the traversal began. The list held only Done rows, which have no focus stop, so the drawer list had 0 stops. K7 requires at least one in-view list stop, so it failed.

No product focus defect was involved. A stable list passes K1 through K8 unchanged.

**Fixture.** This is engineering self-test only (`bb_ma__selftest_hold`, which stays 0 outside `BB_MA_SELFTEST`):
- The MA-RUN transcription holds at 25 % of its PCM inside the job's PCM tap. It stays RUNNING and cancellable through its job flag.
- The module.asr slot (RA-2) keeps the MA-BUSY transcriptions QUEUED and cancellable. The earlier reads stay Done.
- The list is therefore identical through MA-RUN, MA-JCEND and both MA-KEYJ1 traversals.
- MA-END releases the hold and cancels per job; shutdown also cancels.

No assertion, coverage or stop count changed. Captures still show running, queued, completed and cancellable rows.

**CI on f553ed9d:**
- phase06-ma-i01 49049410989: **5/5 success on the first attempt**. Windows job 150874696442: OV-03 en-dark and fa-light each have Tab 60 / Shift+Tab 60, with K1–K8 and K7 ok and coverage 60/60. All 10 traversals passed. Contrast and B1 drawer checks passed.
- product-i01-integrated 49049413399: success.
- PR runs: phase03-build 49049411582, contracts-v1 49049411547 / 49049406810, server-ci 49049411589, phase03-e2e 49049411611, phase03-win-e2e 49049411617, qa-phase03-backend-validation 49049411646: all success.
- Admission evidence on d7dcf7d8 (cr002-linux 49042261642) is reused, because `bbf_admission.*`, `bbf_host.c` and `bbf_jobs*` are unchanged.

Production signing and trust are deferred by the owner to the final/main release.
