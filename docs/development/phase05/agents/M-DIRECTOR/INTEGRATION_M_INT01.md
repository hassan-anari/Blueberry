# PH05-M-INT01 — Director CPU integration and closure (Phase 1: prepare and validate; NOT promoted)

Status: **integration candidate** on `integration/director-cpu-int01`. Phase 1 only: nothing is merged into
`phase03/integration` or `main`; PR #49 and PR #54 stay open; `director_view@1` is not admitted; no Studio work; no GPU
change; no signing, activation or deployment; independent component acceptance is not re-run. Owner of this record:
PH05-M-INT01 (integration). Engineering acceptance with TEST signatures only.

## 1. Exact inputs (verified against the remote before assembly)
| Input | Identity |
|---|---|
| Shared baseline | `phase03/integration` @ `21c995f507a5d31a1eed7c4160638daf6d445de3` (Foundation 1.5.0 `c2572623` + W01 Content Workspace) |
| Implementation PR | #49 `phase05/director`, head `af8f555d5f159dfce52b3540d9d3e296a4045b22` (docs head) |
| Accepted executable | `9ee3102bff6e389f37aa240519d51ba1d9009756` — `9ee3102..af8f555` = 34 files, all under `docs/development/phase05/agents/M-DIRECTOR/` |
| Author adoption run | 48560765718 (`phase05-director-adopt.yml` @ 9ee3102, 3/3 success); packages artifact 16411857682 zip `8175e1812b98c5ddb01ab955ce1ae45014aaede9087738c3391bebb8320a1e7d` |
| Independent QA | PR #54 `phase05/qa-director` head `251079155b68b62f582a49ecd794b4f3ae723f1e`: FINAL-DIRECTOR-CPU-ADOPTION-VERDICT **ACCEPT WITH CONDITIONS** (`qa/phase05/director/ADOPTION_ACCEPTANCE_QA03.md`) |
| QA03 acceptance run | 48581801588 @ `8630362c`: job 149277270782 candidate, job 149277270214 baseline-merge (both success); artifacts qa03-adopt-candidate 16423540996 `f82e1f49e591d897704fad7e97e4fdaa5bc9fd081f81d4c0651c7db86b189f77`, qa03-adopt-baseline-merge 16421268471 `774b6d68d58ad3950223f5ef89d704530ec22c75ce041a7f4004b1b34692b4eb` |
| QA03 trial merge | `git merge-tree --write-tree 21c995f5 9ee3102` = clean, tree `e4eca8fe1ca1b0afe1e1a746ff7b307d616ca5b2`; merge base `c2572623458c30697067e02d8f22e0acbda2e91a`; `c2572623..21c995f5` and `c2572623..af8f555` have no file in common |

## 2. Candidate assembly
| Step | Identity |
|---|---|
| Branch | `integration/director-cpu-int01`, created from `21c995f507a5d31a1eed7c4160638daf6d445de3` |
| No-ff merge commit | `e6e678500c20e216d89dec074c4be4bbdf35cbae` — parents `21c995f507a5d31a1eed7c4160638daf6d445de3` (first, baseline) and `af8f555d5f159dfce52b3540d9d3e296a4045b22` (second, PR #49 head); tree `93b9acf441db95d714d378ac222c646612532540` (= `git merge-tree --write-tree 21c995f5 af8f555d`, clean) |
| Closure commits | documentation only (this record, ADOPTION_M_ADOPT01.md §4/§7/§8 wording, INTERFACE_REQUIREMENTS.md note, DIRECTOR_STUDIO_TRACKING.md, HANDOFF.md pointer); no file outside `docs/development/phase05/agents/M-DIRECTOR/` |
| Not touched | `phase03/integration`, `main`, `phase05/director`, `phase05/qa-director`, the GPU remediation branch, any GPU code |

## 3. Executable tree comparison against the QA03 trial merge tree `e4eca8fe`
Rule: every path outside `docs/` (contracts, package manager, host, engine, toolchain, `src/`, `include/`, `cmake/`,
`CMakeLists.txt`, `engines/`, `tools/`, `tests/`, `assets/`, `server/`, `packaging/`, `.github/workflows/`) of the candidate
must be byte-identical (same blob/tree SHAs) to `e4eca8fe`.

Result (merge commit `e6e67850`, tree `93b9acf4`): `git diff --name-status e4eca8fe 93b9acf4` lists **34 paths, all under
`docs/development/phase05/agents/M-DIRECTOR/`** (2 modified: `HANDOFF.md`, `INTERFACE_REQUIREMENTS.md`; 32 added:
`ADOPTION_M_ADOPT01.md` and 31 text copies under `evidence/adopt01/run-48560765718/`). Reason: they are the PR #49 commit
`af8f555` (CP-A4, docs + evidence only) that follows the accepted executable 9ee3102 which QA merged for its trial. **No
executable path differs.** The closure commits of this task add/modify only files under the same documentation directory;
the exact-candidate CI re-computes `e4eca8fe` on the runner and re-checks the rule on the candidate head (identity job).

## 4. Q3-01 — exact package binding (bb.director 0.6.0)
Integration binds **only** to these bytes (author run 48560765718, artifact 16411857682, zip `8175e181…1e7d`):

| File | SHA-256 |
|---|---|
| `bb.director-0.6.0.zip` (archive) | `1dde7de82d338cf3ed073a1b1af94b2f2047c06702a234027a5005b58ce30d9a` |
| `bb.director-0.6.0.manifest.json` (signed, TEST key `test-director-ci`) | `060b8ea62ff79d522fc4c897c2bfaa7cec27213390c540a4d43a4d4126e08d27` (`.sig` `11b1bafe769a9b5c81e3ed1eebf1b244db9d25b2ccf27ce20b8a47f4eecb6cea`) |
| `bb_director.dll` | `0ba9d9e37cbb1965fca8cd5348e78f8b68da76254ed473286df3483ae5b5233f` |
| `engine.manifest.json` | `05a1d232e3f9be856f715c411a367f9289a7de96ac456893001d0154f45c67b9` |
| manifest `provenance.source_sha` | `9ee3102bff6e389f37aa240519d51ba1d9009756`; capabilities `["director@1"]` only |
| bb.materials.core 1.0.1 (unchanged) | archive `8f97d808b2f63b9c68c9900f95ec55cd9fa855cc238b8889badfa7a9a5543e4f`, manifest `796add12ca0a6136a53bc60af8a36d5a20a8df3bc172151f3c135ba33b5ba0fa` |
| bb.assets.interior 1.0.1 (unchanged) | archive `37ef1d9c0dfdf04ff25a0de96f523f3b9dba14e864dc00550f2cc40a7473f12c`, manifest `10c10a91168b69f717a17d77482f922af2b1b1112e116c1f791005ad4fb7640a` |

**SUPERSEDED — NOT FOR USE.** The first green adoption build is a different set of bytes that also claims 0.6.0. It must
never be imported, installed, published, mirrored or referenced as bb.director 0.6.0:

| Item | Identity |
|---|---|
| Run / source | 48558976976 @ `3a30ac845d4ff112a875b6d17c75b6a0c0fa6ab2` (CP-A2) |
| Artifact | `director-adopt-packages` 16410509781, zip `b401a2dbfffe1bced2ac1927f54ed1b013102c618d5993fab8f8a449c9d38c88` |
| Archive | `ab3ec3c8f85f828c62d244c43a988d1e4b662e5ee0402b8629ce02e237642ae7` |
| Signed manifest | `e4e3f02f7e8dec0965ae36f6883920e38f3e04772b7ac5b62a45346157b81979` (`.sig` `5548b9277c63152caf51f15ec5052786ae0a6970e88ac3aa21c3e4ef15842d9a`) |
| DLL | `021f42b53b8f6475e6a04c06bf86b5bcb17ec83dafb308191c32a331579cd372` (differs from the accepted DLL by the embedded build information) |

Rules: (1) **no different bytes may be published as bb.director 0.6.0** — 0.6.0 is the archive/manifest/DLL above, nothing
else; (2) `phase05-director-adopt.yml` rebuilds the engine with the tested SHA embedded, so its output at any other SHA
(including this candidate) is engineering evidence only and is never a 0.6.0 publication; (3) the integration CI carries
the accepted artifact 16411857682 (digest-verified) as its runnable artifact and records only the digests of any CI
rebuild; (4) the next engine change gets a new immutable version (see DIRECTOR_STUDIO_TRACKING.md DS-02); the package
manager's immutability rule (`BBF_E_CONFLICT` "versions are immutable", QA03 A06) is the run-time guard.

## 5. Corrected dispositions and evidence wording (QA03 conditions)
- **IR-10 — DEF** (Q3-03): "engine prerequisite implemented; host approval integration outstanding". The revision-checked
  `commit()` (S014/S015) exists only in the non-admitted `director_view@1` path; the proposal envelope, consent reference
  and approval-digest binding (Phase 04 / TB-014) are open host work. ADOPTION_M_ADOPT01.md §4 and INTERFACE_REQUIREMENTS.md
  are corrected accordingly.
- **Studio evidence** (Q3-04): S001–S022 ran on an adapter over `bbf_pkg_lease_*` with a statically compiled engine
  (`dir_host_engine`), not the canonical DLL and not the real host services. X002 (Studio shot render = host DLL render,
  `fdb66729…6941`) partially mitigates. **Studio behaviour is unverified on the product path.** ADOPTION_M_ADOPT01.md §8 is
  corrected accordingly.
- Q3-02 (Info, manifest `provenance.task` reads "PH05-M01/M02"): next version only; 0.6.0 is not re-signed.

## 6. Carried forward unchanged (not re-run, not weakened)
| Gate | State |
|---|---|
| F4 — GPU memory acceptance | **NO-GO** (frozen criterion GPU_MEMORY_ACCEPTANCE_M02.md, valid verdict on run 48372999699); optional GPU `bb.director.gpu.r3d` stays disabled, `director@1` CPU-only |
| F8 / IR-11 — GPU runtime route | OPEN (CR-002 runtime lease, IMPLEMENTATION_PLAN 4.5, GPU task) |
| TB-012 — physical-hardware / owner acceptance | OPEN |
| Production signing (TB-008) | OPEN — TEST key `test-director-ci` only |
| Licensing / rights gates G11 / TB-008 / TB-023 | OPEN |
| Photo consent (TB-014) | OPEN |
| N-12 production activation | OPEN (engineering acceptance with test trust only) |

## 7. Exact-candidate CI (Windows + shared regression)
Run on the exact candidate head (the last closure commit; a commit cannot embed its own SHA — the head, every run id, job id,
conclusion and artifact digest are recorded in the draft PR description and in the evidence artifact):
- **Director adoption integration** — harness `.github/workflows/integration-ph05-m-int01-director.yml` on the CI-only branch
  `ci/ph05-m-int01-harness` (not part of the candidate; it checks out the candidate by full SHA, so the candidate tree stays
  identical to `e4eca8fe` outside docs): identity (re-computed trial tree + rule of §3), author engine suites at the candidate
  (dir_tests, dir_interact, GPU fallback doubles, packaging rules, contract validation; rebuilt bytes compared with the
  accepted digests and never published), author product-host suite `dir_host` (ASCII + Persian/mixed-Unicode roots) with the
  **accepted** package, the QA03 probe (`main` ASCII/Unicode, `tamper`, `legacy`) against the candidate tree with the accepted
  package, and two published artifacts: runnable (accepted bb.director 0.6.0 + packs 1.0.1, digests verified) and evidence.
- **Shared regression** (as run for the W01 integration of `21c995f5`): `phase03-build` (Windows release / debug-asserts /
  stubs), `phase03-win-e2e` (Windows desktop ↔ real backend over TLS), `phase03-e2e`, `server-ci`, `contracts-v1` — dispatched
  with `ref` = candidate head; plus the push/pull_request runs GitHub starts for the branch and the draft PR.
