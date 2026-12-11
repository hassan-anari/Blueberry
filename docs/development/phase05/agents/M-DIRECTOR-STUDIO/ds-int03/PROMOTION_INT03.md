# PH05-DS-INT03: final Native 1.6.0 and Director promotion

Status: **NATIVE-1.6.0-AND-DIRECTOR-INTEGRATED**. `phase03/integration` was fast-forwarded, without force, from `33631e17` to the records commit that carries this file. This file is the records commit's only change over the gated candidate `0cb21e067ff452fd1c693f23dfd299245e3c3625` (docs only, `[skip ci]`). Nothing was merged to `main`. Nothing was issued, rebuilt, production-signed, activated or deployed.

## 1. Authority
- Native 1.6.0 and shared transcript admission: PR #115, executable `e76354bf`, records `9703abf2`.
- Director issuance disposition: Issue #79 comment 7621563447 (owner). The existing 0.8.2 engineering package from run 48769611455 (source `66431dfd`) is accepted for reuse only. No second issuance is authorized. The sequencing deviation stays recorded (`ds-int02/ISSUANCE_DEVIATION_RECORD.md`) and is not waived as a precedent.

## 2. Identity
| Item | SHA |
|---|---|
| Promoted baseline before (verified unchanged at promotion) | `33631e176d03702f22b77a5499a60167804af8bd` (BB-PLAN-BRAND-INT01) |
| Director candidate before: gated executable / records | `33e4480d28ec2c863d084ceda3706179da4304ee` / `8f5ac25dd1bfca698922b81cce4092974fc09584` |
| Merge base (canonical Agent lifetime correction, on both sides) | `6432b12aaf87a88bf819801d1f5ee76f2fefb62a` |
| Forward-integration merge (parents `8f5ac25d`, `33631e17`) | `f3d93a4999da249a8cf157d9e3c0075a4c25ae6f` |
| INT01_ADMISSION_ADOPTION.patch applied | `e30402532c1639d37eb1892b67ecfbbb0e266d1f` |
| CI trigger: phase03-w05-brand head-exact on this branch | `0cb21e067ff452fd1c693f23dfd299245e3c3625` = **gated executable** |
| Records (this file) = promoted head | the commit that adds this file |

## 3. Resolution
- **One canonical N-7..N-13 implementation and public interface.** The admitted #115 versions of the seven add/add files are kept. Planning's engineering-candidate duplicates drop out (INT01_RECORD.md §3 step 1):
  - `include/bbf/bbf_content_policy.h`
  - `src/storage/bbf_content_policy.c`, `src/storage/bbf_content_policy_stub.c`, `src/storage/CMakeLists.txt`
  - `tests/storage/CMakeLists.txt`, `tests/storage/test_storage_policy_api.c`, `tests/storage/test_storage_policy_stub.c`
- `INT01_ADMISSION_ADOPTION.patch` applied unchanged (§3 step 2): `test_ui_plan_w04` sets authority through the storage-private `bb_store_set_authority`, and `src/ui/bb_content_policy.h` names the admitted 1.6.0 forms. No product code calls `bbf_store_set_authority`; `test_storage_authority_writer_private` passes in every configuration.
- `assets/i18n/en.json`, `fa.json`: key-level union of Director `ds.*` and Planning/Brand keys. 1394 keys each, no duplicates, no value conflicts, EN/FA key sets equal.
- `bb_router.c`, `bb_shell.c`, `bb_shell_priv.h`: clean three-way merges (Director selftest observers plus the Planning/Brand/Agent routes and views).
- Every other baseline path is taken as promoted.
- **Unchanged from the gated Director candidate:** the engine files, the producer patch, the 0.8.2 identity and `CANON_*`, the QA02-C1 union (`server/qa_validation/tests/test_qa_contract_compat.py`), `contracts/` and `server/`.
- **Agent lifetime fix:** `bb_agent.c`, `bb_shell_agent.c` and `test_agent_lifetime.c` are byte-identical to `6432b12a`.
- `BBF_CONTRACT_VERSION` is `1.6.0`.

## 4. Gates on `0cb21e06` (all success, attempt 1)
| Gate | Run | Result |
|---|---|---|
| phase05-director-studio (**reuse mode**) | 48807704387 | Issuance gate selected reuse and the package step was skipped. The designated 0.8.2 bytes and packs 1.0.1 were verified. GPU runtime 0.7.0 was reused. engine 0.6.0-config 208/0, Studio 194/0 (70 png), lifecycle ASCII/Unicode 42/0, GPU routes all pass, baseline 4/0 |
| phase03-build | 48807743577 | Windows stubs 75/75, debug-asserts 176/176, release 176/176. DLL-13 PASS. Includes test_ui_plan_w04(+window), test_ui_brand(+bounds, window), calendar, content, router, policy_api, authority_writer_private |
| phase03-cr002-linux | 48807772851 | native 169/169. ASan+UBSan 168/169; the only failure is qa_dll DLL-13, classified SANITIZER-DIAGNOSTIC. test_agent_lifetime 25/0 in both |
| phase03-e2e | 48807748434 | success |
| phase03-win-e2e | 48807755675 | success |
| server-ci | 48807761410 | success |
| qa-phase03-backend-validation | 48807767307 | success |
| contracts-v1 | 48807704188 | success |
| phase04-agent-ui | 48807778253 | success |
| phase04-win-agent-e2e | 48807783376 | success |
| qa-phase04-agent-backend-validation | 48807788684 | success |
| phase04-m1-r01 | 48807794621 | success |
| phase03-w03a-calendar | 48807801209 | success |
| phase03-w01-content (Planning W01+W04 window + UIA) | 48807806525 | success |
| phase03-w05-brand (Brand, bounds, real window, ASan) | 48807704241 | success |

- Issue #90 determinism (`W01B-B05 issue90 … same=1`) appears again on Windows debug-asserts and release, and on cr002 native and ASan.
- **Local supplement** (Linux aarch64, zig cc, Debug and asserts) was not authoritative. The full build was clean. test_ui_plan_w04, test_ui_brand(+bounds), test_ui_content(+bounds), test_ui_router and test_ui_i18n passed. The only local failures were sandbox limitations, in unchanged code: test_file (hard link) and test_storage_ext (killed-child lock release). Both pass on Windows.

## 5. Package identities (reused, never re-produced)
- bb.director 0.8.2:
  - zip `e2aec9903598e11a9b5a60f22cd11fb32e9c0b4bf63c73b4d54184d4fc4a9485`
  - manifest `53c2c2ddf5b15fec7ce1221537f952c61fe244904bcc84fd301e4af4ca9c30db`
  - sig `60ae59979b3285fda9e2a3de25bf93865344402c0fc0307e3fab36d5763fe670`
  - producing run 48769611455, source `66431dfd`
- 0.8.1 and GPU runtime 0.7.0 (`12d4c0a4…e10b`) are unchanged. Asset packs 1.0.1 were verified byte-for-byte.

## 6. Dispositions
- PR #115 (native 1.6.0 + transcript) is closed as incorporated.
- PR #86 (Director Studio) and PR #85 (Director GPU, already merged into #86) are closed as incorporated.
- These are preserved and left open: the QA evidence PRs (#94, #111, #106 and the others) and every unrelated workstream PR.
- Umbrella PR #31 and Issue #79 are updated.
- **Carried forward, open:**
  - Planning obligations (INT01_RECORD.md §9: PLAN-03, W-5, module entries #86/#93 now able to switch to exact-UUID launch in their own change, O-1..O-7, schema 9 / m0009, F-4, Q2-1, Q2-3)
  - Brand #112 QA-O1..O3
  - D-A1..D-A3, D-B1/D-B2
  - Agent INT03 §5
  - transcript consumers (#93, #101, #117, #118)
  - the 0.8.2 issuance deviation record
- No production signing, activation, release, deployment or merge to `main` is authorized.
