# BB-UX03-INT02 — Final Shared UX integration and promotion (record)

Verdict: **SHARED-UX-INTEGRATED** (promotion figures in §6).

## 1. Identities
| Item | SHA |
|---|---|
| Promoted baseline before (PR #125 merge, PH06-MS-INT03) | `3e6a251760f2e2cc28b5b74516d53533f934c375` |
| Accepted Shared UX executable / records (BB-UX03-I02) | `ae72f2ef6cf71cb6451898cbaefa6805a3aabe9c` / `d5e43e5995b0733232693ceb9dd39aba8e2b11f6` |
| PR #126 branch `ux/ux03-shared-corrections` (source-identical copy, not merged) | code `742419e9`, records `6116506f6bcaad53a74c9043ccd4c54cd51037ee` |
| PR #93 records-only head (`phase06/subtitle-studio`) | `1a2712c55c704f068b46d2901df9a51ab349e731` (executable `c711c85f` already in `3e6a2517`) |
| **Final gated executable** (branch `integration/ux03-final-delta-int02`) | **`4308e5bba0aee50ceaa7aa3c3844a75daa11b57b`** |
| Records commit (this file, `[skip ci]`) | the child of `4308e5bb` on the same branch; promoted as the new `phase03/integration` head |

Commits over `3e6a2517` on the final line (first parent = the accepted UX line `d5e43e59`):
| Commit | Content |
|---|---|
| `7346cc98` | merge `d5e43e59` + `3e6a2517`, clean (no conflict). Delta over `3e6a2517` is line-identical to the accepted UX03 delta over `3c5b00ea` (`git diff` +/- lines compared; same 20 files). One implementation; the PR #126 copy `742419e9` is not merged. |
| `fe6cf447` | merge `1a2712c5` (PR #93 remaining records). Docs only: `I-SUBTITLE-STUDIO/{HANDOFF,I04_CLOSURE,MA06_D1_PLAN}.md`. These three files were unchanged on the promoted line since `c711c85f`, so nothing newer was overwritten. No executable delta (diff of the merge vs its first parent = these 3 files). |
| `5d0ca5cd` | Subtitle HANDOFF: "Current status" note pointing to PH06-MS-INT03 (`MS_INT02_STATUS.md`, SS-INT-1 correction `19164bb4`) as authoritative; the SS-I04 status is labelled historical. |
| `bc389d81` | CI trigger only: `phase03-w05-brand` push trigger includes `integration/ux03-final-delta-int02` (as PH06-MS-INT02 `3933bb15`). |
| `4308e5bb` | combined-tree correction of the Media keyboard self-test oracle (§3). |

Media, Subtitle (incl. SS-INT-1), #127 st_shot, Director and Agent sources are those of `3e6a2517`; the only non-UX03 executable
change is §3 (Media self-test evidence path + its checker). Pins, packages and contracts unchanged; no package issued.

## 2. Focus-name lifetime on the combined tree
`bb_note_focus` callers re-checked on the merged tree: no new caller in Media/Subtitle/Director/Agent code; callers remain
`bb_shell.c`, `bb_shell_chrome.c`, `bb_shell_calendar.c`, `bb_shell_settings.c` (all covered by the shell-owned buffer).

## 3. Combined-tree finding and correction (INT02-F1)
- First candidate `bc389d81`: 16/17 gates green; `phase06-ma-i01` **48960755390 FAIL**, Windows MA-08 keyboard,
  `K4_shift_tab_reverse` only, on MEDIA-02 at 1280x720 (en/fa x dark/light) and OV-03 (en-dark, fa-light). All other checks
  (K1-K3, K5-K9, coverage) ok; MEDIA-01 and MEDIA-02 at 1600 PASS.
- Cause: the accepted UX03 correction reveals the keyboard-focused sidebar item inside the `sidebar-nav` scroll (the very
  Media finding I05-F1, PR #117 comment 7621115917). A sidebar stop's rectangle therefore depends on the reveal direction
  (Tab reveals at the bottom, Shift+Tab at the top). The Media oracle identified shell stops by name + rectangle. The
  Shift+Tab ORDER was already the exact reverse (tree indices identical). The Media self-test already declared a sidebar
  layer `"sv"` and recorded a `sidebar_view` viewport but never assigned the layer.
- Correction `4308e5bb` (no product behaviour change; `BB_MA_SELFTEST` evidence path only): `src/ui/bb_shell_media.c` marks a
  keyboard stop whose centre lies in the sidebar viewport as `"sv"`; `tests/media_workflow/ma_keyboard.py` identifies `"sv"`
  stops by name + tree index, exactly as it already does for `"cv"` (page scroll) and `"jcl"` (drawer list). Replay on the
  failing run's own TSVs with the relabel: 10/10 PASS. On `4308e5bb`: `phase06-ma-i01` 48964435908 PASS (10 traversals).
- This is an oracle adaptation of a Media-owned gate to the accepted UX03 behaviour; it is recorded here for the Media owner.

## 4. Gates on the exact final executable `4308e5bb` (head-exact; dispatch on `integration/ux03-final-delta-int02`, `inputs.ref` = SHA where the workflow has it)
| Gate | Run | Result |
|---|---|---|
| phase03-build (Shared Windows release / debug-asserts / stubs; UX03 UIA + keyboard; focus lifetime) | 48964380606 | success: release 178/178, debug-asserts 178/178 (`test_ui_ux03`, `test_ui_focus_lifetime` Passed), stubs 75/75 |
| phase03-cr002-linux (ASan+UBSan; native strict) | 48964413526 | success: native 171/171; sanitizers 170/171, sole failure `qa_dll` DLL-13, classified SANITIZER-DIAGNOSTIC by the workflow's existing rule (unchanged disposition, no new failure) |
| phase06-ma-i01 (Media; MA-06 D1 `ma_ss_handoff` 32/0) | 48964435908 | success |
| phase06-subtitle-studio | 48964442677 | success |
| phase05-director-studio | 48964405838 | success |
| phase04-agent-ui | 48964421418 | success |
| phase04-win-agent-e2e | 48964428626 | success |
| phase04-m1-r01 | 48964464286 / 48967892562 | first run: 11/12 jobs, "real backend over TLS, independent run 4 of 5" FAIL (`test_e2e_backend` 174/1: `httpx.ReadTimeout` in the remote-update helper, `test_e2e_backend.c:583`); the same tree minus §3 passed 5/5 on `bc389d81` (48960789302). Fresh full dispatch on the same SHA 48967892562: **success, 12/12 jobs, TLS independent runs 5/5**. The first run's failure is recorded, not waived or reclassified |
| qa-phase04-agent-backend-validation | 48964457057 | success |
| phase03-w03a-calendar | 48964471720 | success |
| phase03-w05-brand (Brand + Planning regression) | 48964345969 | success |
| phase03-w01-content | 48964479213 | success |
| phase03-e2e | 48964389000 | success |
| phase03-win-e2e | 48964397531 | success |
| contracts-v1 | 48964345941 | success |
| server-ci | 48964345970 | success |
| qa-phase03-backend-validation | 48964449875 | success |

## 5. Branch hygiene note
A first replication attempt to `integration/ux03-final-delta-int01` re-created the 91 promoted baseline commits under new
SHAs (identical trees) and moved that branch to `fd979ed1`. That branch was not force-reset; its three push runs were
cancelled; it is not part of the promoted history. The gated line is `integration/ux03-final-delta-int02` only.
`ae72f2ef` / `d5e43e59` are ancestors of the promoted head.

## 6. Promotion
- Expected baseline verified unchanged immediately before promotion: `phase03/integration` = `3e6a251760f2e2cc28b5b74516d53533f934c375`.
- Fast-forward only (ref update with `force: false`): **before `3e6a2517` -> after = the records commit that adds this file**
  (child of `4308e5bb`; its exact SHA is reported in the PR #126 / #93 closing comments).
- PR #126: complete accepted delta verified present: every file of its delta over `33631e17` is byte-identical in the
  promoted tree except `src/ui/bb_shell.c` / `bb_shell_priv.h`, whose +/- lines are identical to the promoted delta over
  `3e6a2517` (the baseline changed other parts of those files). Its unique QA records (REVIEW.md §1-8, Windows
  `ux03_checks` TSVs for `6a772acd` and negative control `37a8c9ba`, HANDOFF checkpoints 3-4 and final status) are adopted
  verbatim in this records commit. Closed as incorporated, not merged.
- PR #93: records `1a2712c5` is an ancestor of the promoted head; closed as incorporated, not merged.
- Not done (out of scope): merge to main, production activation, signing, public release, package issuance.
- Branches left in place as evidence: `ux/ux03-shared-corrections`, `ux/ux03-negctl`, `phase06/subtitle-studio`,
  `integration/ux03-final-delta-int01` (see §5), `integration/ux03-final-delta-int02`.

## 7. Disposition of `integration/ux03-final-delta-int01` (BB-PRODUCT-INT03, 2026-12-12)
Deleted by owner authorization (branch deletion only; never reset or force-pushed). Checked immediately before deletion:
- head = `fd979ed1551f1686b7d411fd034e212127a5fc4c` (expected);
- no open PR with that head; no queued or in-progress run; no workflow trigger in the promoted tree names it;
- no unique implementation or acceptance evidence: its accepted commits `2a6b77d8`, `ae72f2ef`, `d5e43e59` are ancestors of
  the promoted `phase03/integration` (`bbbab5af`); its other 96 commits are the §5 replication copies, whose head tree differs
  from the gated `4308e5bb` only by the int01 trigger line and the absence of INT02-F1;
- int02 history and records preserved (`integration/ux03-final-delta-int02`, promoted head `bbbab5af`).
Workflow run history is kept by GitHub (e.g. I02 gates 48949379276, 48949381904; blocking run 48836839604; cancelled
48960494367/-379/-421 on `fd979ed1`).

## 8. Follow-on promotion (BB-PRODUCT-INT04)

`phase03/integration` moved again by fast-forward from `bbbab5af` (this record's promotion) to the combined Package
Distribution + Product Navigation records head; INT02-F1 independently confirmed (PR #126 comment 7651919615) and
re-verified there (phase06-ma-i01 48979723953, ma_keyboard 10 traversals PASS). See
`docs/development/product/bb-product-i01/INT04_COMBINED_PROMOTION.md`.

