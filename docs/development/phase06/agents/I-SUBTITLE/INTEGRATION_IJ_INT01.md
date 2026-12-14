# PH06-IJ-INT01 — Subtitle and private Rules integration closure (prepare and validate; NOT promoted)

Status: **integration candidate** on `integration/subtitle-rules-int01`. Nothing is merged into `phase03/integration` or
`main` by this record; promotion is a separate, owner-approved, scoped step. PR #51 and PR #57 stay open until promotion.
No broad QA, no optional-model activation, no shared contract promotion, no signing, no deployment. Engineering
acceptance with TEST signatures only (`test-bb-subtitle-ci`).

## 1. Exact inputs (verified against the remote before assembly, 2026-12-10)
| Input | Identity |
|---|---|
| Shared baseline | `phase03/integration` @ `1b9270d0e1011bf7f86df5ca2b210d786cdddd20` (rechecked: unchanged; = Director CPU integration, PR #84) |
| Implementation PR #51 | `phase06/subtitle`, docs/validation head `9d3a2d70a68f82d4d64b4813a39e72cab84ce80a` |
| Accepted executable | `5a83c716fcfbb142a3f01d8df75b3754bb35872c` — `5a83c71..9d3a2d7` = docs, evidence and the validation-copy pin (`EXPECT_I02.json`) only |
| Author run / artifact | 48585974197 (`phase06-subtitle`, success) / 16424446582 `phase06-subtitle-windows-x64-1`, zip `d92e35132517f2d31dd26b2baf16fdc92912eb5e7550705433d9ea99815622f2` |
| Independent QA PR #57 | `phase06/qa-subtitle` head `7f13fb31fe333cad5710ee2bb25e1c419062ee83`, FINAL-SUBTITLE-RULES-ADOPTION-VERDICT **ACCEPTED** (Rules-only engineering integration), `qa/phase06/subtitle/ADOPTION_REVIEW.md` |
| QA run / evidence | 48594681419 (`phase06-qa-subtitle-adopt.yml` @ QA source `d7264310856914bf6e558dc83f000d242fb6e099`, success) / 16427347964, zip `a9ab9272df1fb1e5e5ee4632f060ec0e418dfaeac59b10d078f0f9e6da72feb6` |
| Merge base | `c2572623458c30697067e02d8f22e0acbda2e91a`; `c2572623..1b9270d0` (47 commits) and `c2572623..9d3a2d70` (51 commits) have **no path in common** |
| QA03 trial trees | `git merge-tree --write-tree 1b9270d0 9d3a2d70` = clean, `7fb02bc31fe6f27afb000eb9f24201d30491bb3b`; accepted executable `git merge-tree --write-tree 1b9270d0 5a83c716` = clean, `da978413f0fbf3969d7e65b5faf23bd173b75f68` |

## 2. Candidate assembly
| Step | Identity |
|---|---|
| Branch | `integration/subtitle-rules-int01`, created from `1b9270d0e1011bf7f86df5ca2b210d786cdddd20` |
| No-ff merge commit | `5c3abbb6af311d4877421afcb198af23e8181972` — parents `1b9270d0…` (first, baseline) and `9d3a2d70…` (second, PR #51 head); tree `7fb02bc31fe6f27afb000eb9f24201d30491bb3b` (= trial tree, clean) |
| C3 commit | `dcda56304ccf6cce0158ad72a91cfffea02211ed` — validation harness only (§5) |
| Closure commit | documentation only: this record, `SUBTITLE_STUDIO_TRACKING.md`, `HANDOFF.md` pointer |
| Not touched | `phase03/integration`, `main`, `phase06/subtitle`, `phase06/qa-subtitle`, `phase06/semantic`, `phase06/qa-semantic`, `phase06/semantic-model` (PR #82), any engine/package source |

Executable-tree rule: against the accepted-executable trial tree `da978413`, the candidate differs only in `docs/`,
`engines/subtitle/qa_validation/EXPECT_I02.json` (PR #51 pin to the accepted artifact) and the C3 paths
(`engines/subtitle/qa_validation/DISPOSITIONS.json`, `engines/subtitle/qa_validation/tools/qa_disposition_gate.py`,
`.github/workflows/phase06-subtitle-qa-validation.yml`). `engines/subtitle/{src,harness,packaging,templates}`,
`engines/subtitle/CMakeLists.txt`, `engine_manifest.json`, `engines/semantic`, `include`, `src`, `contracts` are
blob/tree-identical to the trial tree `da978413` (and `engines/subtitle/src`, `engines/semantic` to `5a83c716` itself). The exact-candidate CI re-checks this rule on the runner (identity job).

## 3. Exact package binding (bb.subtitle 1.1.0)
Integration binds **only** to these bytes (run 48585974197, artifact 16424446582). Machine pin:
`engines/subtitle/qa_validation/EXPECT_I02.json` (unchanged from PR #51).

| File | SHA-256 |
|---|---|
| `bb.subtitle-1.1.0.zip` | `ac5dd6362a06e67d1817166875076365976fe56e05cfaaf6e01e03bb2fe710c9` |
| `bb.subtitle-1.1.0.manifest.json` (TEST key `test-bb-subtitle-ci`) | `d30b47065721ad31a2bf21c74aa9eb5aea2961966918a2f2ecd566229440317b` (`.sig` `709c0cc8543c6eb05c4fd7c57726af3f0b4b79101c58e97cbd015e2fe16c2f00`) |
| `bb_subtitle.dll` (inside the signed package) | `05a79857dc848f5dd7af2358e50ebe8d98da14d1cec2ede52e772692ebc3afc3`, 2 918 816 B |
| package `engine.manifest.json` | `475c0cad0db713e95381aff158793fcdad7aa7cfc43dee23d50692c91539827b`; capabilities `["subtitle@1"]` only (no public `semantic@1`) |
| manifest `provenance.source_sha` | `5a83c716fcfbb142a3f01d8df75b3754bb35872c` |
| `bbsub_harness.exe` (test program) | `4d77fb4b73ca2d8f06e717cf99bafcb34ab8420c5d19df022c1c9821faf2166f` |
| `font.base` 1.0.0 (unchanged) | zip `6a8db242ca1a9163263ace6a044e36a44bef5c949b41e825391012696b2faa61`, manifest `0993ecd5567fa1cab7ec78bba1690c9bad04d50473466776f3652acd547c9ff3` |
| `bb.tpl.core` 1.0.0 (unchanged) | zip `e34e7d08c07fb177e8ade83a1ed1ca55b8c1879d64eb1016a4407e39c3995fc4`, manifest `e3a06a25001244317918fef3344483004ac248ba2c92d48fdd878f2cf204fcc3` |

Rules: (1) **no different bytes may be published as bb.subtitle 1.1.0**. The manifest embeds
`provenance.source_sha`, so a CI build at any other SHA (including this candidate) yields different manifest bytes; such
builds are engineering evidence by digest only and are never uploaded as packages. (2) The exact-candidate CI carries the
accepted artifact (digest-verified) and runs the gates on the accepted DLL and packages. (3) The next engine change gets a
new immutable version and targeted delta acceptance. Earlier 1.0.x artifacts are superseded for integration and not
referenced as the integrated version. (4) The package manager's immutability refusal is the run-time guard.

## 4. Preservation of the accepted bytes
- **Exact bytes:** the CI job `preserve-accepted` re-downloads artifact 16424446582 and the QA evidence artifact
  16427347964 by id, verifies the zip digests (`d92e3513…22f2`, `a9ab9272…eb6`) and stores both zips unmodified in the
  repository's Actions artifact store (`int01-subtitle-rules-accepted-bb.subtitle-1.1.0`, retention 90 days, the maximum
  for this repository). That is the channel the accepted bytes already live in, so it adds no new distribution.
- **Not committed to git:** `bb_subtitle.dll` statically links GNU FriBidi (LGPL-2.1-or-later), and `font.base` holds
  third-party fonts. Production redistribution is **not approved** (DEPENDENCY_LICENSE_INVENTORY.md §4), and this
  repository is public. So no package, DLL, font or executable bytes go into git refs. No model weights exist in scope.
- **Durable identity in git:** tag `evidence/bb.subtitle-1.1.0-accepted-identity` holds the full SHA-256 inventory of
  the artifact and of each package archive, the signed manifests and signatures (first-party text), and the
  identity/provenance records. Evidence tags pin the implementation and QA histories (§9).
- **Open release obligation RS-1:** before the artifact copy expires, the owner designates an access-controlled archive
  for the accepted bytes or approves the FriBidi distribution route. Until then the Actions copy is the authorized
  location.

## 5. C3 — disposition gate bound to the exact L1 difference (validation harness only)
`engines/subtitle/qa_validation/tools/qa_disposition_gate.py` (AUTHOR-VALIDATION ADAPTATION V13, CORRECTIONS.md):
`D2R1_rt_literal|roundtrip_exact` is accepted only when the `roundtrip_exact` detail's `got` and `want` cue lists have
equal length, differ, and each `got` cue equals its `want` cue with SRT markup (`<b> <i> <u> <s>`, closings, `<font …>`,
`</font>`) removed. Any other difference, an unbound (string-only) entry, an unknown binding or an unparsable detail fails.
Negative self-test: the same case/check with a non-markup difference (`'a-->b y'`) must be rejected. It runs before the
gate in the check job and in the identity job. Local replay of the run 48587398337 report: 3 490 rows (PASS 3 358,
INFO 131, **FAIL 1**); gate accepts the L1 row as `DISPOSITIONED (kept FAIL)`; the previous string-only disposition is
rejected by the new gate. `qa_check.py` / `qa_cases.py` (QA final) and the host sources are unchanged.

**L1 stays visible:** total checker FAIL = 1 (`D2R1_rt_literal | roundtrip_exact`, SRT import strips `<b>`). No zero-FAIL
claim is made anywhere in this integration.

## 6. Exact-candidate CI
Run on the exact candidate head. A commit cannot embed its own SHA: the head, run ids, job ids, conclusions and artifact
digests are recorded in the integration PR description.
- **Subtitle adoption gates:** harness workflows on the CI-only branch `ci/ph06-ij-int01-harness` (not part of the
  candidate; each job checks out the candidate by full SHA):
  `integration-ph06-ij-int01-subtitle.yml` = the candidate's `phase06-subtitle.yml` with the accepted bytes bound
  (fixtures, Windows build, rebuild recorded by digest, selftest + golden 18/18, Q7b / Q1c / SEM1–SEM4, bench, real
  package-manager import + pin probe, product host P01–P13, semantic component tests + N2, negative control vs 1.0.2,
  closure, clean extraction, contract validation of the outputs, identity, preserve-accepted), and
  `integration-ph06-ij-int01-subtitle-qa.yml` = the candidate's QA validation copy (1 001 QA cases, real PM probe, C3 gate
  with its self-test) on the accepted artifact.
- **Shared regression** (as for the Director integration of `1b9270d0`): `phase03-build`, `phase03-win-e2e`,
  `phase03-e2e`, `server-ci`, `contracts-v1`, dispatched with `ref` = candidate head, plus the push / pull_request runs.

## 7. Issue dispositions
**#68 (Subtitle adoption):** F7-R1/O3, O1, O2, E1, D1/F8 RESOLVED; IR-04 (CR-002 amendment B) VERIFIED in engineering
scope; L1 ACCEPTED LIMITATION, visible FAIL, Editor + Export help text → Studio SS-09; C3 DONE in this candidate (pending
CI). The adoption scope can close at promotion, after the remaining obligations below are recorded there. **Still open:**
release reproducibility and immutable-version labelling (RS-1..RS-3, §8), production signing / runtime trust, FriBidi
LGPL decision, render@1, product activation (N-12) and acceptance, CR-002/N-12 combined acceptance, IR-01–IR-06 remainder.
**#69 (Semantic adoption):** Rules-only part (N1, N2, N3, private Rules parity, digest v2, manual-override precedence,
no public `semantic@1`, model refused) integrated with the Subtitle adoption. The issue **stays open** for the optional
model work package (F2, F4, memory, human quality, redistribution/signing/activation) and the PH06-J-MODEL02 dependency.

## 8. Remaining obligations (recorded, not done here)
| ID | Obligation | Owner |
|---|---|---|
| RS-1 | Access-controlled archive of the accepted 1.1.0 bytes before the Actions copy expires, or an approved FriBidi distribution route | owner |
| RS-2 | Build reproducibility: CI rebuilds differ from the accepted bytes (provenance SHA embedded); a release must reproduce or carry forward the accepted bytes | I-SUBTITLE |
| RS-3 | `phase06-subtitle.yml` labels every rebuild "1.1.0"; enforce immutable-version labelling so no different bytes carry an existing version | I-SUBTITLE |
| RS-4 | Production signing and runtime trust (TEST key only today) | release |
| RS-5 | FriBidi LGPL decision (options A/B/C, DEPENDENCY_LICENSE_INVENTORY.md §4) | owner |
| RS-6 | render@1 (not admitted) | contract owner |
| RS-7 | Product activation (N-12) and product acceptance, CR-002/N-12 combined, IR-01–IR-06 remainder | owner / QA |
| RS-8 | PH06-J-MODEL02: consolidate PR #82 with the integrated Rules-only head (Rules-only `bbsem_model_open_services` returning `BBSEM_E_UNAVAILABLE` under `BBSEM_RULES_ONLY`; keep #51 guards in `bbsem_plat.c` / `bbsem_cli.c`; rerun the Subtitle Rules-only gates); optional-model compatibility and runtime gates stay there | J-SEMANTIC / MODEL02 |
| SS-01..SS-09 | Subtitle Studio (`SUBTITLE_STUDIO_TRACKING.md`) | TBD |

## 9. Consolidation boundaries and history
PR #82 is not merged and not overwritten. Optional-model compatibility and runtime gates stay with MODEL02. PRs #52
(`a308d23`) and #58 (`0fc56e0b`) stay open: the Rules sources in this candidate are identical to `a308d23`, but the
shared semantic source consolidation (Rules + optional model, #82) and model ownership are not yet settled. Evidence tags
(no branch moved): `evidence/ph06-subtitle-pr51-head` (`9d3a2d70`), `evidence/ph06-subtitle-accepted-exec` (`5a83c716`),
`evidence/ph06-ij-qa03-subtitle` (`7f13fb31`), `evidence/ph06-ij-qa03-source` (`d7264310`),
`evidence/ph06-semantic-pr52-head` (`a308d23`), `evidence/ph06-qa-semantic-pr58-head` (`0fc56e0b`),
`baseline/phase03-integration-pre-subtitle-rules` (`1b9270d0`).
