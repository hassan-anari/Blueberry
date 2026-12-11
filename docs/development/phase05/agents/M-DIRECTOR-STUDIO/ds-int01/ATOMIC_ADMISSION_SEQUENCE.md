# PH05-DS-INT01 — Director coordinated admission integration (prepared, NOT executed)

**Status: READY-FOR-ATOMIC-DIRECTOR-ADMISSION** (prepared candidate; results in §6). The designated bb.director 0.8.2
issuance run has **not** been executed and **cannot** start until the owner records formal native 1.6.0 + `director_view@1`
+ A1 authorization on Issue #79. No baseline promotion, no merge, no production signing, no activation.

## 1. Inputs

| Input | Identity |
|---|---|
| Accepted Director executable (PR #86) | `dc6ec514c2644dd23ec7da515b21e207e7875a2f`, records `3ed1fea58643b206ee16a29f813ad47cc16649ea` |
| QA | #111 `9d13c8b0` FINAL-DIRECTOR-I04-ACCEPTANCE-VERDICT (ACCEPTED; QA04-F1..F4) |
| Native admission | PR #115 head `0f2baeff` (executable `ae315eb9`), QA note comment 7614748782 |
| Engine delta | `director_0_8_2_engine.patch` sha256 `8f23caf45219be50eee6a22e443907e255c88856adba4e711c79e17dcb46d5db` (from #115) |
| Baseline | `phase03/integration` `d41a7017` (unchanged; ancestor of both #86 and #115) |

## 2. The integration candidate (branch `phase05/director-admission-candidate`, not a PR)

One branch carries every change that must land together (QA04-F2). It is **not** a second native admission: it is #86's
accepted executable with #115's head merged in unchanged, plus the Director-side switch.

| Commit | Content |
|---|---|
| `afc47751` | merge #115 `0f2baeff` into `3ed1fea5` (textually clean; contract, A1 checks, APPROVED row, DV-01..06 come only from #115) |
| `f89cebb0` | QA04-F1/F2 switch: patch `8f23caf4` (three engine files verified first: `dir_view.h` `d5cfeb78…`, `dir_engine.c` `a2d1d399…`, `dir_view.c` `bb8c944a…`); `ENG_CANDIDATES` row + `BBF_ENG_DIRECTOR_VIEW` switch deleted; Studio candidate header deleted (Studio and tests use `bbf/bbf_interop.h`); Details row "admitted, native 1.6.0"; ds_lifecycle A000 / A00R / S002b / S003b; workflow 0.8.2 + 0.8.1 history + issuance gate + Linux pre-verification |
| `6d4f42ad` | A00R tests DV-05 where it applies (host table check, not import) |

QA04-F1 resolved: the producer base is `dc6ec514` + records (`3ed1fea5`) + #115, and the patch applied unchanged
(`git apply --check` clean, hashes as in #115's PRODUCER_INPUTS). QA04-F2 resolved: in this candidate the A1 admission,
the APPROVED row, the removal of the engineering row, the 0.8.2 package switch and the isolation/compatibility updates
are one change; no commit of it is promotable on its own and PR #86 stays at the accepted 0.8.1 configuration until §4.

## 3. Isolation and compatibility after the switch

| Before (#86 at dc6ec514) | After (candidate) |
|---|---|
| `windows-baseline`: option OFF **refuses** director_view@1 (A000) | option OFF **admits** the A1 package only through the shared APPROVED row (A000), and the 0.8.1 identity is refused (A00R); the build still carries no engineering flag |
| engineering build admits via `ENG_CANDIDATES` | engineering and shared builds use the same single APPROVED row (no second admission path) |
| 0.8.1 = CANON (reused) | 0.8.1 = `HIST_081_*` (downloaded from run 48646656304, sha256-verified, never re-emitted), expected refused |
| — | `ISSUANCE_AUTHORIZATION` empty → `issuance-gate` = blocked → Windows jobs skipped; Linux pre-verification only |

GPU runtime 0.7.0 (`12d4c0a4…`, RT_RUN_ID 48598081727) and packs 1.0.1 are untouched and reused byte-for-byte.

## 4. Exact sequence after authorization (owner / integration owner)

1. Owner records formal native 1.6.0 + director_view@1 + A1 authorization on Issue #79 (comment URL).
2. #115 is re-checked against the then-current `phase03/integration`; if either #115 or the baseline moved, the candidate
   is forward-merged (no change to the switch) and the Linux pre-verification is green again on the new head.
3. One commit on the candidate sets `ISSUANCE_AUTHORIZATION` to the #79 comment URL. That SHA is the designated producer
   source. `phase05-director-studio` is dispatched once with `inputs.ref` = that SHA (`issuance-gate` = produce):
   windows-engine produces bb.director 0.8.2 (`DIR_TASK` PH05-DS-INT01, test-trust signing only, manifest checked as A1:
   `table_min_size` 72 + `frame_info`), and the Studio and baseline jobs run the acceptance in §5 in the same run.
4. A records-only commit sets `CANON_RUN_ID` / `CANON_ZIP_PREFIX` / `CANON_SOURCE` / `CANON_SUMS` to that run. A second
   dispatch on it is `issuance-gate` = reuse: it downloads and verifies the 0.8.2 bytes and repeats the acceptance (no second
   production). If the first run failed after producing, its bytes are discarded and the producer is fixed under a new
   version; 0.8.2 is never produced twice.
5. Promotion, in exactly one of two orders (the integration owner chooses; both keep the switch atomic):
   - **(a) #115 first** (its own sequence: QA re-pins its 16 `contracts/` files, scoped merge → baseline B1). #86 is NOT
     promoted before this. The candidate forward-merges B1 (no content change: #115 is already in it) and
     `phase05/director-studio` (PR #86) is fast-forwarded to it; #86 is then promoted with the 0.8.2 switch in one merge.
   - **(b) together through #86.** `phase05/director-studio` is fast-forwarded to the candidate; the single #86 promotion
     lands #115's commits, A1, the APPROVED row and the 0.8.2 switch together; #115 closes as included.
   Forbidden in both: #86 promoted at 0.8.1 and #115 merged after it (0.8.1 would be refused and the isolation job inverts,
   QA04-F2); any baseline state with the APPROVED row but without the 0.8.2 package, or with 0.8.2 and the engineering row.
6. The 1.6.0 PR gates (contracts-v1, phase03-build, phase03-e2e, phase03-win-e2e, server-ci, qa backend) run on the exact
   promoted head.

## 5. Post-issuance acceptance (step 3 run and step 4 verification)

| Check | Where |
|---|---|
| DV-01..06 (base/A1 accepted, A1 mis-shapes refused, 0.8.1 table shape refused) | `test_pkg_native` (#115), shared build |
| 0.8.2 accepted / 0.8.1 refused on the real package manager + host | ds_lifecycle A000 (baseline), A001 + A00R (engineering, ASCII + Unicode) |
| `frame_info` before first render = `BBF_E_STATE`, `*out_json` NULL; after render OK | ds_lifecycle S002b / S003b |
| lifecycle | ds_lifecycle (DS-03/04/05, L001..L005, S022H) |
| Studio U150–U157, U160–U167, U166n/U167n | ds_studio_ui (Windows CPU + Win32, Mesa) |
| `dir_host_gpu` with reused runtime 0.7.0 (sysgl, pin, fake, hang, Mesa) | windows-studio |
| engine `dir_tests` | windows-engine (0.6.0 config) |

Not repeated: F4 GPU matrix and the accepted engine matrix (no runtime, teardown or GPU-path change; the patch touches
the manifest/descriptor and one `rendered` flag).

## 6. Pre-verification results (before authorization; no 0.8.2 package issued)

Exact candidate head `6d4f42ad9e53bca06e5b36d3470c28591c9fa7b3` (executable; this records commit follows, docs only).

| Run | Result |
|---|---|
| phase05-director-studio 48751841556 (dispatch) | **success**. issuance-gate = **blocked** (no #79 authorization): Windows engine / Studio / baseline jobs **SKIPPED** (NOT RUN by design: no 0.8.2 producer). Linux ASan+UBSan job (local identity `0.8.2-local.1`, test key, never issued): A1 manifest `{"table_min_size":72,"features":["frame_info"],"operations":[]}`; ds_lifecycle engineering **42/0** incl. A001, **A00R** (0.8.1-shaped manifest valid, import OK, host refuses director_view@1: "no installed provider for director_view@1"), **S002b** (frame_info before render = BBF_E_STATE, NULL), S003b; ds_studio_ui **168/0** incl. U150–U157, U160–U167 (U166a–f, U167a–f); shared configuration: `test_pkg_native` (DV-01..06) + `test_interop_abi` 2/2, ds_lifecycle baseline 4/0 (A000 admitted by APPROVED row, A00R refused), shared `ctest -L ui` 30/30; 0 sanitizer reports. Evidence artifact `director-studio-evidence-linux-sanitizers` id 16504412639 `sha256:39dac47cbf669d4d1ac32f317968231c654524a524af9b98f71740b4c1f83762` |
| engine dir_tests (local advertising build, informational) | 206/2: `abi.desc` and `gpu_rt.product_build_does_not_expose_director_view` — the same configuration-expected pair #115 recorded for its local 0.8.2 build; the gating engine suite is the Windows 0.6.0-config `dir_tests` |
| phase03-build 48751894460 / phase03-e2e 48751899715 / phase03-win-e2e 48751905187 / contracts-v1 48751910648 / server-ci 48751916125 | **success** |
| qa-phase03-backend-validation 48751920732 | **failure, expected and inherited from #115** (same as #115's own run 48692187306): `test_delta_is_exactly_the_pinned_files` — QA's independent pin does not yet list #115's 16 `contracts/` files. QA-owned path, not edited here; closes at #115 sequence step 1 (QA re-pin). 49 other tests pass |

Not run before authorization (by design): Windows 0.8.2 production, Windows ds_lifecycle with the real 0.8.1 bytes (A00R),
Win32 U079–U086, Mesa U166n/U167n, `dir_host_gpu`. They are the step-3 acceptance. U166n/U167n negative controls are
GPU-frame (Mesa) controls and run there; the Linux job uses CPU frames.

## 7. Preserved

0.8.1 (`0554be4d…`, `e96dc1e2…`, `7b4a9df5…`) immutable; GPU runtime 0.7.0 (`12d4c0a4…`) reused; L-1 (`ds_notice` anchor) and
L-2 (uncropped 9:16 card) workarounds unchanged; QA04-F3 (Narrator, asset-library notice) and QA04-F4 (sliders glyph) stay
with the L-1 kit fix / physical checks. Physical gates (TB-012, HiDPI, IME, Narrator) and activation gates (DS-07, DS-08,
TB-008, G11/TB-023, OD-7) unchanged — **production activation NOT AUTHORIZED**.
