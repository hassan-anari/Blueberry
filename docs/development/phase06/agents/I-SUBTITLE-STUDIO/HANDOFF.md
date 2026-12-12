# PH06-SS-I01..I04 — Subtitle Studio product implementation (HANDOFF)

Branch `phase06/subtitle-studio`, created from the promoted baseline `phase03/integration` @
`8fbe9f6da1a6635c669bf7589eaf3d89b60f6f83`. Draft PR (do not merge). Product implementation of SS-01..SS-09
(`docs/development/phase06/agents/I-SUBTITLE/SUBTITLE_STUDIO_TRACKING.md`, Issue #91) on the integrated Subtitle + private
Rules engine. Not engine development: `engines/subtitle/**`, `engines/semantic/**`, `contracts/**` are not changed.

## Frozen inputs
| Input | Identity |
|---|---|
| Baseline | `8fbe9f6da1a6635c669bf7589eaf3d89b60f6f83` (PRs #51 + #88 integrated, QA PR #57 accepted) |
| Canonical packages | run 48585974197, artifact 16424446582 (zip `d92e3513…22f2`): `bb.subtitle-1.1.0.zip` `ac5dd636…10c9`, manifest `d30b4706…317b`, DLL `05a79857…c3afc3`; `bb.tpl.core` 1.0.0 zip `e34e7d08…3fc4`; `font.base` 1.0.0 zip `6a8db242…fa61`; TEST key `test-bb-subtitle-ci` |
| Design | `docs/design/layouts/SUB-02-Subtitle-Studio.png` (owner approved), SUB-03 / SUB-04 for template and export surfaces, CUI design system |
| Semantic policy | Rules default; optional FP32 model policy Issue #69 comment 7593865922 — model NOT available: not enabled, not advertised, no weights |

## Plan (product slice)
1. `src/ui/bb_subtitle.{c,h}` — Studio model + host binding (main thread state, host jobs for engine calls):
   - real `bbf_host` + package-manager trust gate (verified asset services); `subtitle@1` only (compose with
     `semantic {provider: rules, overrides}`, render_preview, export_srt/ass/vtt, import_srt);
   - template catalog from the installed `bb.tpl.core` through a verified asset lease (exact version + content SHA-256);
   - persistence on the admitted storage contract only: domain.v1 `document` entities attached to a content item —
     `doc_kind "transcript"` (schema `blueberry.transcript.v1`, body = the transcript) and `doc_kind "subtitle_doc"`
     (schema `blueberry.subtitle.v1`, body = the last composed SubtitleDocument), Studio settings (style, pin,
     overrides) in the subtitle document's `style_ref` / `style` and a Studio section kept beside it; exact
     `(rev, sha256)` bases (stale -> CONFLICT, nothing written); no new migration (Content Domain I02 coordination);
   - statuses NOT_FOUND / VERIFY / BUSY / UNAVAILABLE kept distinct; never a substitute template or model.
2. `src/ui/bb_shell_subtitle.c` — SUB-02 page: transcript editor (stable word ids, text + timing, monotonic
   validation, undo/redo), Rules analysis + visible overrides + orphan report, Active Word and Emphasis controls
   (independent; FA accent terminology), template/style panel with pins, preview at the playhead, export panel
   (SRT/ASS/VTT) + SRT import, L1 disclosure in Editor and Export (EN + FA).
3. Engineering configuration `-DBB_ENG_SUBTITLE_STUDIO=ON` (default OFF: shared baseline unchanged), route SUB-02.
4. Tests: `ss_studio_ui` (shipped shell headless + real Win32 captures EN/FA x Light/Dark x 1280x720/1600x1000,
   renderer scale 1.0/1.25/1.5), functional SS-01..SS-09 checks, persistence and refusal scenarios.
5. Workflow `phase06-subtitle-studio.yml`: canonical accepted packages (digest-verified), engineering build, functional
   suite, captures, separate deliverable and evidence artifacts.

## Current status (BB-UX03-INT02 adoption note, 2026-12-12)
Superseded by the combined Media + Subtitle integration: PH06-MS-INT02/INT03 (PR #125, merged into `phase03/integration`
as `3e6a2517`) is authoritative for the integrated Subtitle state, including the SS-INT-1 correction (`19164bb4`: a save
while another thread owns the package manager refuses with `ss.reason.packages_busy`, not `template_missing`) and the final
gate set — see [MS_INT02_STATUS.md](../MA-I01/MS_INT02_STATUS.md) § "PH06-MS-INT03 final closure". The PH06-SS-I04 status
below and I04_CLOSURE.md are the author's records at `c711c85f`, kept verbatim as history; where they differ, MS-INT03 wins.

## Status (historical, PH06-SS-I04): READY-FOR-SUBTITLE-FINAL-COMBINED-ACCEPTANCE (PH06-SS-I04), 2026-12-11
Candidate (exact executable source): **`c711c85f8411a8ba29bded39f216017c6fab715d`**; later commits are documentation only
(`[skip ci]`). Contract: the ADMITTED shared transcript contract, PR #115 executable `e76354bf` / records `9703abf2`
(FINAL-COORDINATED-ADMISSION-DELTA-VERDICT; owner decision #79 7618496309). Record: [I04_CLOSURE.md](I04_CLOSURE.md)
(verifier R0a..R14 with rule ids, R12d, R13, R14, whole-source vs requested-range identity, unknown confidence, truthful
timing; CI; open items), [MA06_D1_PLAN.md](MA06_D1_PLAN.md) (final Subtitle checkpoint for MA-06 D1). Author evidence;
independent acceptance open. Forward-integrated onto the promoted `phase03/integration` `d64b27b4`.

CI on `c711c85f` (all success): phase06-subtitle-studio 48778222638 (Windows `ss_tref_conformance` 116/0, `ss_studio_ui`
221 CASE / 0 FAIL; Linux ASan+UBSan+LSan 116/0, 220 CASE / 0 FAIL, 0/0/0 reports; fixture blobs = `e76354bf` on both),
contracts-v1, phase03-build, phase03-e2e, phase03-win-e2e, server-ci, qa-phase03-backend-validation.
Long-transcript editing stays GATED. The combined MA-06 D1 run is Media-owned and not executed here (I04_CLOSURE O-2).

## Status (historical): READY-FOR-SUBTITLE-FINAL-CONFORMANCE-AND-INTEGRATION (PH06-SS-I03), 2026-12-11
Candidate (exact executable source): **`5981aa85a83b4204b25386dc88c6f8d6c37486e5`**. Later commits are documentation only
(`[skip ci]`). Record: [I03_CLOSURE.md](I03_CLOSURE.md) (A QD-1, B IB-1..IB-3 on the PR #115 transcript_ref candidate,
C IB-4/IB-5 + C-1..C-4 + QF-7, D), [MA06_D1_PLAN.md](MA06_D1_PLAN.md). Author evidence; independent acceptance open.
Checkpoints (remote, fast-forward; pushed through the GitHub git-data API, SHAs identical to the local commits):
cp0 `7027b0d5` (merge of promoted `d41a7017`) · cp1 `e6b67c2f` (QD-1 fix, transcript_ref consumer + conformance) ·
cp2 `a06118f5` · cp3 `1f31770f` · candidate cp4 `5981aa85`.

### CI on the candidate
| Gate | Run | Result |
|---|---|---|
| phase06-subtitle-studio: kit (preservation artifact 16431312166, outer + inner identities) | [48754236215](https://github.com/hassan-anari/Blueberry/actions/runs/48754236215) job 149877442223 | success |
| phase06-subtitle-studio: Windows x64 functional + real Win32 + pointer/keyboard | same run, job 149877696639 | `ss_tref_conformance` 58/0; `ss_studio_ui` 204 CASE lines (147 unique case ids), 0 FAIL, 235 checks / 0 failed; Win32 captures + UIA, design comparison, smoke: success |
| phase06-subtitle-studio: Linux x64 sanitizers | same run, job 149877441936 | PR #115 fixture blob identity verified; `ss_tref_conformance` 58/0; `ss_studio_ui` 203 CASE lines, 0 FAIL, 241 checks; ASan 0 / UBSan 0 / LSan 0 (dev linux-x64 packages from unchanged engine sources) |
| contracts-v1 (PR + push) | [48754245855](https://github.com/hassan-anari/Blueberry/actions/runs/48754245855), [48754236292](https://github.com/hassan-anari/Blueberry/actions/runs/48754236292) | success |
| phase03-win-e2e | [48754246009](https://github.com/hassan-anari/Blueberry/actions/runs/48754246009) | success |
| phase03-e2e | [48754246168](https://github.com/hassan-anari/Blueberry/actions/runs/48754246168) | success |
| server-ci | [48754245914](https://github.com/hassan-anari/Blueberry/actions/runs/48754245914) | success |
| qa-phase03-backend-validation | [48754245797](https://github.com/hassan-anari/Blueberry/actions/runs/48754245797) | success |
| phase03-build | [48754245891](https://github.com/hassan-anari/Blueberry/actions/runs/48754245891) | success (release, debug-asserts, stubs) |

Windows has U130–U133 (real window) and not U173–U175 (linked workspace, headless only); Linux the reverse: 204 = 203 - 3 + 4.

### Artifacts of run 48754236215 (deliverable separate from evidence)
| Kind | Artifact | Identity |
|---|---|---|
| Engineering deliverable (NOT a release, unsigned, TEST trust) | `blueberry-subtitle-studio-eng-win64-5981aa85a83b` (id 16504009711) | `sha256:5694b4109e07bf312b2797e64c9da3911173128b8adca980fda64301130ca1a1` |
| Windows evidence | `phase06-subtitle-studio-evidence-windows-1` (id 16504134559) | `sha256:f0b20afe089a9c5fc4c50458184171f72a993c995e96299cbe088f1633e9dcd2` |
| Visual evidence | `phase06-subtitle-studio-visual-evidence-windows-1` (id 16505019470) | `sha256:893d987d5b3641139a65ab2a245ef9e94171d777ad6c215ebbc8484a86e77c78` |
| Sanitizer evidence | `phase06-subtitle-studio-evidence-sanitizers-linux-1` (id 16505485922) | `sha256:6abe134c63c18272e6eb363b2468530eebed2a82f547a421080f79fd1b6846a7` |
| Canonical kit | `phase06-subtitle-studio-kit-1` (id 16505027971) | `sha256:5d8090f107313d01774b6485db912b142422bbc34f030666b77a0b980d922566` |
| Kit identity evidence | `phase06-subtitle-studio-kit-evidence-1` (id 16503933890) | `sha256:e92d3ab3296e5d68a879356c4b8d591a9537b2249570ad010738117d1adbe808` |

### Remaining dependencies (finite)
| # | Dependency | Owner | Blocks |
|---|---|---|---|
| 1 | Formal admission of the PR #115 candidate (CD-1 single-transaction part sets on the producer, CD-2 `subtitle_project.v1`) | owner / Content Domain | admission; long-transcript editing stays gated until combined acceptance |
| 2 | Media forward integration onto `d41a7017`, then the combined MA-06 D1 run with `STUDIO_HEAD = 5981aa85` (MA06_D1_PLAN.md) | Media | combined acceptance |
| 3 | Independent acceptance of `5981aa85` | QA | acceptance |
| 4 | Persian review of the I02/I03 strings (`ss.reason.*`, `ss.legacy_*`, `ss.open_refused`, `ss.import_reopened`) | owner | SS-09 FA sign-off |
| 5 | render@1, FP32 model, physical DPI, `effect.behind_subject`, Issue #89 durability, signing / N-12 | unchanged owners | unchanged, not claimed |

## Status (historical): READY-FOR-SUBTITLE-FINAL-DELTA-ACCEPTANCE (PH06-SS-I02), 2026-12-11
Candidate (exact executable source): **`82f1c41ea6769988c2f8277535eefd10adf5f754`**. Later commits are documentation only
(`[skip ci]`). Record: [I02_REMEDIATION.md](I02_REMEDIATION.md) (QF-1…QF-6, M1–M5, D, E, F),
[STORAGE_DECISION_D_SS_02.md](STORAGE_DECISION_D_SS_02.md) (pending admission). Author evidence; independent targeted
acceptance open.
Checkpoints (remote, fast-forward): cp0 `75aaa9c9` (baseline d16969a0 merged) · cp1 `3cd804a9` (PR #109 foundation
b668ae8d merged) · cp2 `7d321358` · cp3 `44c3b108` · candidate `82f1c41e`.

### CI on the candidate (all success)
| Gate | Run | Result |
|---|---|---|
| phase06-subtitle-studio: kit from preservation artifact 16431312166 | [48675524214](https://github.com/hassan-anari/Blueberry/actions/runs/48675524214) job 149612400647 | outer digest + exact inner 16424446582 / 16427347964 zips + every package/manifest/signature/DLL identity OK; original artifact not downloaded |
| phase06-subtitle-studio: Windows x64 functional + real Win32 | same run, job 149612573733 | `ss_studio_ui` 193 checks / 0 failed = 178 CASE lines, 121 unique case ids (I03 correction: 193 is the check count, not cases), 26 Win32 captures + 4 UIA walks, design comparison, smoke |
| phase06-subtitle-studio: Linux x64 sanitizers | same run, job 149612400967 | ASan + UBSan + LSan: exit 0, 174 CASE lines PASS / 0 FAIL, 0 ASan / 0 UBSan / 0 LSan reports (dev-built linux-x64 packages from unchanged engine sources; not the canonical bytes) |
| phase03-build | [48675531966](https://github.com/hassan-anari/Blueberry/actions/runs/48675531966) | success |
| phase03-win-e2e | [48675532009](https://github.com/hassan-anari/Blueberry/actions/runs/48675532009) | success |
| phase03-e2e | [48675531991](https://github.com/hassan-anari/Blueberry/actions/runs/48675531991) | success |
| server-ci | [48675532159](https://github.com/hassan-anari/Blueberry/actions/runs/48675532159) | success |
| contracts-v1 (PR + push) | [48675531996](https://github.com/hassan-anari/Blueberry/actions/runs/48675531996), [48675524230](https://github.com/hassan-anari/Blueberry/actions/runs/48675524230) | success |
| qa-phase03-backend-validation | [48675532012](https://github.com/hassan-anari/Blueberry/actions/runs/48675532012) | success |

### Artifacts of run 48675524214 (separate; the deliverable is never mixed with evidence)
| Kind | Artifact | Identity |
|---|---|---|
| Engineering deliverable (blueberry.exe + engineering/subtitle kit + licences; NOT a release, unsigned, TEST trust) | `blueberry-subtitle-studio-eng-win64-82f1c41ea676` (id 16470195897) | artifact `sha256:8d59bb348c207f04ebb1764bf2d791d8a96527fa823a38f2901c81cd1b5f4427`; inner zip `5f2bdadeb1d84ba5fca1e08f50320a5ab1a150e0d31a6859b9faadfea379665c`; blueberry.exe `34172774751705a0e400568bb2b9f7b92ba4bc1b65c33305ccdc66d1e0e1dba9` |
| Windows evidence (console, logs, headless snapshots, Win32 captures, UIA, identities) | `phase06-subtitle-studio-evidence-windows-1` (id 16469572666) | `sha256:75b9785502971b52187349a43227efe81ce966c686b901b92947a5a092f406bf` |
| Visual evidence (reference / actual comparisons) | `phase06-subtitle-studio-visual-evidence-windows-1` (id 16469946272) | `sha256:14f1f76dd7fe24009f1e7af6fd70b71c84241502552d15a163d7126be4c03a5a` |
| Sanitizer evidence | `phase06-subtitle-studio-evidence-sanitizers-linux-1` (id 16468034895) | `sha256:62ca77730e71362810379f98ad50999025822506d88c967520ce6461aa0a6420` |
| Canonical kit (accepted packages, TEST key, samples) | `phase06-subtitle-studio-kit-1` (id 16469511730) | `sha256:e46e6775f909f5acf4324f8a113ce64f6f29c69b941edb5ee17345feabf0290c` |
| Kit identity evidence | `phase06-subtitle-studio-kit-evidence-1` (id 16467454697) | `sha256:fa67fb5fc0ff4c394059592a4f6e220901f6e606c533994b08302d894f3a7cce` |

### Remaining dependencies (finite)
| # | Dependency | Owner | Blocks |
|---|---|---|---|
| 1 | D-SS-01 (small project = compose request) + D-SS-02 (range parts, `blueberry.subtitle_project.v1`) formal admission — Content Domain I02 coordinated change | owner / Content Domain | admission of the persistence representation (engineering flag until then) |
| 2 | Independent targeted acceptance of `82f1c41e` (QA01 probe needs one adaptation: the inspector tile's accessible name is now the template's display name, its id is the value — M2) | QA | acceptance |
| 3 | Persian review of L1 text / new I02 strings (`ss.reason.*`, `ss.stage.*`) | owner (Persian speaker) | SS-09 FA sign-off |
| 4 | render@1 admission: burn-in and "preview equals export render" stay gated | contract owner | SS-07 sub-criterion |
| 5 | Media: combined #101 × #93 handoff run (Media's D1) on this candidate; video under the preview | Media | video-backed preview |
| 6 | Shared editable text-field direction rule (M3 remainder) with PR #67 | shared bidi owner | none (cosmetic) |
| 7 | Issue #89: archive / FriBidi route before 2027-03-10, or re-preserve by 2027-02-24 | owner | durability after 2027-03-10 |
| 8 | Two templates need renderer capability `effect.behind_subject` (shown "Needs a newer renderer") | engine owner (future renderer) | those two templates only |
| 9 | Physical DPI validation | owner physical test | none for engineering acceptance |
Unchanged and preserved: SS-01…SS-09, accepted bb.subtitle 1.1.0 identity, RS-1…RS-8, Rules default, FP32 semantic model
not enabled (#69/#105), Media operations gated, production signing, N-12 activation, merge.

## Status (historical): READY-FOR-SUBTITLE-STUDIO-I01-ACCEPTANCE (PH06-SS-I01-CONT), 2026-12-10
Candidate (exact executable source): **`0f41f4624f73d989e7d9f0ceae2faa8b2a1ba87f`**. Later commits on the branch are
documentation only (`[skip ci]`). Author evidence; independent acceptance, D-SS-01 and the FA language review are open.
SS matrix, evidence and findings: [SS_ACCEPTANCE.md](SS_ACCEPTANCE.md). Persistence finding: [PERSISTENCE_DECISION.md](PERSISTENCE_DECISION.md).
FA L1 text for review: [L1_FA_REVIEW.md](L1_FA_REVIEW.md).

Recovery check (continuation): the handover commit `b69cbd60` contained the functional suite, `make_kit_samples.py`, the
catalog lease consumer fix, the build configuration (`cmake/BBEngSubtitleStudio.cmake`, `ss_targets.cmake`, from
checkpoint 2) and the interrupted a11y/tab edits. Everything was **recovered from the remote**; nothing was reconstructed.

### CI on the candidate (all success)
| Gate | Run |
|---|---|
| phase06-subtitle-studio (kit identities + Windows functional + Win32 captures) | [48636033732](https://github.com/hassan-anari/Blueberry/actions/runs/48636033732) — ss_studio_ui 106/0, 12/12 captures, 4/4 UIA |
| phase03-build (release / debug-asserts / stubs) | [48636046949](https://github.com/hassan-anari/Blueberry/actions/runs/48636046949) |
| phase03-win-e2e | [48636046934](https://github.com/hassan-anari/Blueberry/actions/runs/48636046934) |
| phase03-e2e | [48636046876](https://github.com/hassan-anari/Blueberry/actions/runs/48636046876) |
| server-ci | [48636046878](https://github.com/hassan-anari/Blueberry/actions/runs/48636046878) |
| contracts-v1 (PR + push) | [48636046961](https://github.com/hassan-anari/Blueberry/actions/runs/48636046961), [48636033908](https://github.com/hassan-anari/Blueberry/actions/runs/48636033908) |
| qa-phase03-backend-validation | [48636046836](https://github.com/hassan-anari/Blueberry/actions/runs/48636046836) |

### Artifacts of run 48636033732 (separate; deliverable never mixed with evidence)
| Kind | Artifact | Identity |
|---|---|---|
| Engineering deliverable (blueberry.exe + `engineering/subtitle` kit + licences; NOT a release, unsigned, TEST trust) | [`blueberry-subtitle-studio-eng-win64-0f41f4624f73`](https://github.com/hassan-anari/Blueberry/actions/runs/48636033732/artifacts/16451326181) (id 16451326181) | artifact digest `sha256:23aa44d27e60c89e4a3eeb9495bed30c45589b99741285a0032109b6565aba67`; inner zip `7b71553cc3c84ca83bd0d2dab2e3c4e8a180103af951491e26226f0c8b003815`; blueberry.exe `f9dfe3e7f98ac43e22794eb0ae2df7bfbaa2df9883b2e8e0bd966aeb6d5dc6f3` |
| Windows evidence (console, logs, 52 headless snapshots, 12 Win32 captures, UIA TSVs, identities, SHA256SUMS) | [`phase06-subtitle-studio-evidence-windows-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48636033732/artifacts/16451496001) (id 16451496001) | `sha256:ed551f569b7ba067ea4f89de5929f93ddd5c10ced672d41d69d6134f6aac3953` |
| Canonical kit (accepted packages, TEST key, samples) | [`phase06-subtitle-studio-kit-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48636033732/artifacts/16449489563) (id 16449489563) | `sha256:e05d6a2e309da25999aad1c8e7a04070e040ec498e5c7ab577b277f6ff9e6a02` |
| Kit identity evidence | [`phase06-subtitle-studio-kit-evidence-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48636033732/artifacts/16449324615) (id 16449324615) | `sha256:1eaf05b1c64ee767410adf947e98bd32b9e435fac120724a41cf4cbbd5fd2458` |

### Defects fixed in this continuation (genuine, no acceptance assertion weakened)
1. Tab restructuring completed: `BB_SEM_NAV_BACK`, `ss.back_to_studio` EN/FA, suite navigates the real router; an
   imported/opened project lands on SUB-02.
2. `jcs_sha` used the JSON text after freeing it (`bj_parse` does not copy) → nondeterministic `transcript_sha256`
   → compose refused VERIFY/ARG. Fixed.
3. compose requires `transcript.content_id == input.content_id`: the project's transcript copy is bound to the project
   content item (source document and source file unchanged).
4. Playhead slider re-snapped every frame (10 ms step vs word midpoints) → endless preview re-queue (livelock); and the
   slider undid a word-navigation seek in the same frame. Fixed.
5. Word deletion / undo left the playhead on the gap → selection follows the replacing word.
6. SRT import produced a transcript without the required `created_at` → compose refused. Fixed.
7. Windows: narrow `argv` cannot carry the Persian scratch root → UTF-16 command line.
8. Real window showed an empty preview (texture of the destroyed headless context) → reloaded into the new context.
9. Active cue / pinned template rows on `ACCENT_SOFT` (strong tint) → low contrast in Light; now elevated + accent border.
10. `-Werror` Release: UTF-8-safe bounded copy, export path length refused instead of truncated.
Suite corrections: U119 was vacuous (`|| 1`) → asserts the model row and its UNAVAILABLE value; U131 also asserts the
window preview texture; the drop-orphans control is revealed before its click; the emphasis frame-change assertion moved
to off → colour (bb.outline has no `states.highlight`, so template vs off is truthfully the same frame) with an
emphasised neighbour on screen.

### Remaining dependencies (finite)
| # | Dependency | Owner | Blocks |
|---|---|---|---|
| 1 | D-SS-01 `subtitle_doc` body schema (A recommended) — Content Domain I02 coordinated contract change | owner / Content Domain | admission of the persistence representation (engineering flag until then) |
| 2 | Persian review of the L1 text and Studio terminology (L1_FA_REVIEW.md) | owner (Persian speaker) | SS-09 FA sign-off |
| 3 | render@1 admission (RS-6): burn-in export and "preview equals export render" stay gated / NOT RUN | contract owner | SS-07 sub-criterion |
| 4 | Media integration: no video under the preview (stated in the UI) | Media workstream | video-backed preview |
| 5 | F-2 shared text-input paragraph direction (paths with Persian segments) — coordinate with Agent PR #67 | shared bidi owner | none (cosmetic) |
| 6 | Physical DPI validation (only renderer scale 1.25/1.5 headless was run) | owner physical test | none for engineering acceptance |
| 7 | Independent targeted acceptance of this candidate | QA | acceptance |
Unchanged and preserved: RS-1..RS-8 (INTEGRATION_IJ_INT01.md), Rules default, optional FP32 model not enabled (#69),
production signing, N-12 activation, merge.

## Status (historical): STOPPED BY OWNER (handover), 2026-12-10 22:05 +03:30
Implementation and validation were stopped on owner instruction. Everything below is UNVERIFIED: no Windows CI has run,
no SS item is DONE (SUBTITLE_STUDIO_TRACKING.md unchanged: all OPEN). Incomplete code and failing tests are preserved
as they were; nothing was fixed or re-run after the stop.

## Checkpoints (remote, fast-forward only)
| # | Remote SHA | Content |
|---|---|---|
| 1 | `4b550226495327519deb946a766ed284486f6243` | branch, plan, handoff [skip ci] |
| 2 | `bb6cdac4f105b23b500585f74a0999d5ba4fcab3` | model + host binding, SUB-01/02/04 view, engineering configuration, EN/FA strings, `cmake/BBEngSubtitleStudio.cmake`, `tests/subtitle_studio/ss_targets.cmake` [skip ci] |
| 3 | `b69cbd60ebb4c3af60656cfce15cca259098ac9e` | functional suite `ss_studio_ui.c`, `make_kit_samples.py`, catalog lease consumer fix, in-progress a11y + tab restructuring (interrupted) [skip ci] |
| 4 | `6eca3a50c153614da7fb1ec09f8629a63c1269bc` | CONT: tab restructuring completed, jcs use-after-free, content_id binding [skip ci] |
| 5 | `e3766dc63cd1e3ebe595273068f7c40eddbe25a7` | CONT: SUB-02 landing, workflow `phase06-subtitle-studio.yml` |
| 6 | `f86a1e729a07fc0553d7fb701d5c7e0e66131bab` | CONT: -Werror fixes (Windows run 48628412539 failed: narrow argv) |
| 7 | `ac052126cb628133f54e981fdf90567455ef9076` | CONT: livelock, created_at, UTF-16 argv; Windows run 48634547380 106/0 |
| 8 | `0f41f4624f73d989e7d9f0ceae2faa8b2a1ba87f` | CONT: **candidate** — real-window preview texture, contrast, U119/U131; Windows run 48636033732 106/0 |

## Files (this task)
| Path | State |
|---|---|
| `src/ui/bb_subtitle.{c,h}` | Studio model + host binding (compose/render_preview/export/import_srt through `bbf_host_engine_call` on host jobs; catalog via verified asset lease; persistence as `document` entities; undo/redo; overrides/orphans; Active Word / Emphasis; pins). Compiles (Linux). |
| `src/ui/bb_shell_subtitle.c` | SUB-01/02/04 view. Compiles at checkpoint 2; the handover edits (below) were NOT compiled. |
| `src/ui/bb_shell.c`, `bb_shell_priv.h`, `bb_router.c`, `bb_shell_packages.c`, `CMakeLists.txt` | `#ifdef BB_ENG_SUBTITLE_STUDIO` hooks only (route dispatch, routes available, quiesce on destroy / handle replacement, self-test wait); option default OFF |
| `cmake/BBEngSubtitleStudio.cmake` | engineering configuration (TEST trust, Studio sources, deferred test targets) |
| `tests/subtitle_studio/ss_targets.cmake`, `ss_studio_ui.c` | functional suite (~70 cases U000-U140) + Win32 captures; NOT passing (see results) |
| `tests/subtitle_studio/make_kit_samples.py` | kit samples: make_fixtures.py output + `not_a_transcript.json` + `markup_l1.srt` |
| `assets/i18n/en.json`, `fa.json` | 172 `ss.*` keys incl. L1 text (FA pending Persian-speaker review). NOTE: the handover view uses `ss.back_to_studio`, which is NOT yet in the catalogs (missing key) |

## Interrupted work (historical, at the stop — all resolved in PH06-SS-I01-CONT, see Status)
1. **Catalog lease consumer correction (done, compiled, locally verified):** `bbf_pkg_lease_asset` consumer changed from
   "bb.subtitle-studio" to `SS_MODULE` ("bb.subtitle"); the package manager requires an installed engine consumer. U021
   (13 templates from the verified lease) passed locally after it.
2. **Accessibility correction (applied, NOT compiled / NOT re-run):** every `bb_a11y(sh, 0, CUI_A11Y_TEXT, ...)` placed
   after `cui_alert` / `cui_text` was removed from `bb_shell_subtitle.c`. Cause: `bb_a11y` with id 0 annotates the
   PREVIOUS component; after a non-component (alert/text) it renamed the preceding button (the L1 notice renamed
   "Import sample transcript", so U023 and every later case failed with "control not found").
3. **Tab restructuring (INTERRUPTED, applied by script, NOT compiled / NOT re-run):** the shell already draws the module
   tab rail for SUB-01/02/04 (Projects / Studio / Export), so the Studio's own `cui_tabs` bar duplicated it (visible in
   the local snapshot SS03). Edits made: internal tab bar removed from `header()`; `g_sv.tab` is now derived every frame
   from the route (SUB-01 projects, SUB-02 studio or catalog, SUB-04 export); "Browse templates" sets
   `g_sv.templates_open` (catalog inside SUB-02) with a back button keyed `ss.back_to_studio`; `bb_ss_view_set_tab()`
   now only toggles `templates_open`. NOT done: (a) `ss.back_to_studio` EN/FA strings (the generator's key-parity check
   passes, but `bb_t` will show the key); (b) leftover locals in `header()` (`items`, `k`, `tab`) may now be unused or
   undeclared - first compile will tell; (c) the test still calls `bb_ss_view_set_tab(1/3/0)` expecting tab switches:
   it must instead navigate the router (`bb_router_navigate_id(&g_st.router, "SUB-02"|"SUB-04"|"SUB-01", ...)`; SUB-02
   takes the project id as its parameter); (d) projects-list "Open" navigates SUB-02 with the id (kept).

## Reproduction (Linux arm64 local development; NOT Windows evidence)
```
# toolchain (Debian): gcc g++ cmake ninja-build pkg-config libharfbuzz-dev libfreetype-dev libfribidi-dev zlib1g-dev libass-dev; pip meson
# 1) local engine + TEST packages (dev only; NOT the canonical bytes)
cmake -S engines/subtitle -B /tmp/sub -G Ninja -DCMAKE_BUILD_TYPE=Release -DBBS_WERROR=OFF && ninja -C /tmp/sub bb_subtitle
bash engines/subtitle/deps/fetch_fonts.sh /tmp/lpk/fonts; mkdir -p /tmp/lpk/lic; echo x > /tmp/lpk/lic/README.txt; echo dev > /tmp/lpk/SOURCES.txt
cp /tmp/sub/bb_subtitle.so /tmp/lpk/bb_subtitle.dll
python3 engines/subtitle/packaging/make_packages.py --dll /tmp/lpk/bb_subtitle.dll --fonts /tmp/lpk/fonts --licenses /tmp/lpk/lic \
  --sources /tmp/lpk/SOURCES.txt --out /tmp/lpk/out --platform linux-arm64        # or linux-x64
# 2) kit: test_key.json + packages/ + samples/
mkdir -p /tmp/kit && cp /tmp/lpk/out/test_key.json /tmp/kit/ && cp -r /tmp/lpk/out/import /tmp/kit/packages
python3 -m venv /tmp/cv && /tmp/cv/bin/pip install jsonschema pyyaml rfc3339-validator   # (CI: tools/contracts/requirements.txt, hash-pinned x64)
/tmp/cv/bin/python tests/subtitle_studio/make_kit_samples.py /tmp/kit/samples
# 3) engineering build + suite
cmake -S . -B /tmp/be -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON -DBB_BUILD_TESTS=ON -DBB_WERROR=OFF -DBB_ENG_SUBTITLE_STUDIO=ON -DBB_DEPS_DIR=<cache>
ninja -C /tmp/be blueberry ss_studio_ui
/tmp/be/ss_studio_ui "/tmp/ssroot پوشه" /tmp/kit /tmp/ssev      # SS_DEBUG=1 dumps the a11y tree when a control is not found
```
Windows (intended, not yet written): kit from the CANONICAL artifact 16424446582 (`dist/packages/*`,
`evidence/test_key.json`, digest `d92e3513…22f2` verified) + `make_kit_samples.py`; engineering build as above with
MSYS2 UCRT64 (`tools/ci/msys2-ucrt64.lock`), `ss_studio_ui.exe ROOT KIT EVIDENCE` (Win32 captures under EVIDENCE/window).

## Local test results (historical, before the continuation; current: Linux headless 102/102, Windows 106/106)
PASS: U000, U000b, U001 (gate size 112), U002, U010, U011, U012, U013, U014 (canonical-layout kit installed by the page
action, engine resolved through the host), U020, U021 (13 templates, bb.tpl.core 1.0.0, verified lease), U022 (non-
transcript refused BBF_E_FORMAT, nothing stored), U034 (vacuous), U041 (vacuous).
FAIL: U023 onward - root cause item 2 above (mislabelled import button), so no project was created and every later case
failed or ran on an empty model. The full suite has never run to completion. Snapshot SS03 (projects page, EN dark
1600x1000) rendered correctly apart from the duplicated tab bar (item 3).

## Outstanding issues (historical list of the stop; current list: Status → Remaining dependencies)
1. Compile and re-run after items 2-3; fix test navigation (item 3c) and add `ss.back_to_studio` strings.
2. Workflow `phase06-subtitle-studio.yml` not written: canonical artifact download + digest check, kit, engineering
   build, `ss_studio_ui`, real Win32 captures (EN/FA x Light/Dark x 1280x720 / 1600x1000, UIA), smoke, separate
   deliverable and evidence artifacts; shared regressions (phase03-build, phase03-win-e2e, phase03-e2e, server-ci,
   contracts-v1) on the exact head.
3. Unverified assumptions to check on the first real run: transcript `content_id` differing from the project
   `content_id` is accepted by compose; template colour parameter format `#rrggbbaa` (lowercase) accepted; SRT-import
   language detection (Arabic-script bytes) and interpolated word timing (`word_timing: "none"`).
4. Renderer scale 1.25/1.5 is headless renderer scaling only; physical DPI is NOT validated.
5. Owner decisions / dependencies: project persistence as `document` doc_kind `subtitle_doc` with schema
   `blueberry.subtitle_compose_request.v1` (coordinate with Content Domain I02; no migration added); render@1 (burn-in,
   SS-07 "preview equals export render") gated in the UI; no Media/ASR (no video under the preview); FA L1 text needs
   Persian-speaker review; RS-1..RS-8 unchanged; optional semantic model not enabled (#69).

## R01 design fidelity correction (2026-12-11)
- Owner rejected the visual fidelity of `0f41f462`. Deviation matrix and disposition: `DESIGN_FIDELITY_R01.md`
  (D01–D14 fixed or truthfully gated; O1–O8 submitted for owner approval; raster differences not counted).
- Code: `src/ui/bb_shell_subtitle.c` rewritten to the SUB-01..04 references; gated hooks in `bb_shell.c` (Studio top
  bar title/actions, shell tab rail suppressed for SUB-0x); `bb_subtitle.c` SUB-04 spot check (3 real
  `render_preview` frames, J_SPOT); diagnostic `bb_ss_pending_dbg` removed; EN/FA catalog keys added, FA Active Word
  «واژهٔ فعال». Engine bytes untouched.
- Suite: 1280x800 rail-collapsed (minimum-size references) added to the headless matrix; text-escape checks on
  SUB-01/03/04; Win32 shots for SUB-01/02/03/04 (28 captures, 4 UIA walks); U133 template-catalog window run.
- CI: `make_design_compare.py` writes reference | actual comparisons into the separate artifact
  `phase06-subtitle-studio-visual-evidence-windows-N` (18 comparisons + all actual captures + SHA256SUMS).
- Status: READY-FOR-SUBTITLE-DESIGN-AND-FUNCTIONAL-ACCEPTANCE on the final R01 head (see PR body).
