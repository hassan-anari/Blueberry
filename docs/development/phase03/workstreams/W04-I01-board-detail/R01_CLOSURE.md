# PH03-W04-R01 — Planning final product closure (record)

**Return: `READY-FOR-PLANNING-FINAL-CLOSURE`** (implementer self-verification; independent acceptance is separate).
Engineering-only. No merge, no contract admission, no contract-version change, no activation.

| | |
|---|---|
| PR | #108 `phase03/plan-board-detail-w04` (Draft, do not merge) |
| Started from | `2a41a133f531292c908f608b76e8596f7354e969` (PH03-W04-QA01 verdict head) |
| **Final candidate** | `ecfc27e775dbe1667b7d644f5cf2b8e7668fb21a` |
| Promoted baseline merged | `phase03/integration` @ `07efc78e` (Calendar W03-A promotion) |
| Shared UX foundation merged | PR #109 (BB-UX02) @ `bfe92ae3` (the #109 head has since moved to `78a8c23f`: docs + evidence only, no source delta) |
| Inputs | QA01 FINAL-PLANNING-BOARD-DETAIL-VERDICT (D-1, F-1..F-4, O-1..O-6, conditions 1..3); BB-UX01 #106 PLAN-01-1..4 / PLAN-04-1..3, S-02 / S-03 / S-07; Issue #79; PLAN-01 / PLAN-04 references |

## A — D-1 (mandatory): restore confirmation text
- Cause: `restore_confirm` built the success note from a C literal holding double-encoded UTF-8 (`C3 A2 C2 86 C2 92`
  instead of `E2 86 92`, "→"), so every restore showed "Restored r2 â r8".
- Fix: the sentence comes from the i18n table — `cnt.restored_fmt` ("Restored %s as new revision %s" /
  "%s به‌عنوان نسخهٔ تازهٔ %s بازگردانی شد") and `cnt.undone_fmt` — filled by `bb_tpl2` (no printf on translated text);
  revision labels are LRI…PDI isolated so they keep their order in RTL. `cnt.restored_msg` / `cnt.undone_msg` removed.
  `src/ui/bb_shell_content.c` now contains no non-ASCII byte.
- Regression (`test_ui_plan_w04` P06): after a real page restore in **EN** and **FA** the note equals the localized
  template exactly, is valid UTF-8 with no `C3 A2` / C1 bytes, is drawn on the restored page (a11y tree), is not the EN
  string in FA; Undo returns the exact head. Evidence lines `W04R-D1 en|fa note=…`; captures
  `W04_PLAN-04_restored_en-dark_1600x1000`, `W04_PLAN-04_restored_fa-dark_1600x1000` (headless: these show the
  localized success note with Undo on the same row).
- **Correction (PH03-W04-INT01, QA02 Q2-2):** the Win32 window captures `W04-PLAN-04_restored_{en,fa}-dark_1600x1000`
  and `_fa-dark_1280x720` do **not** show the D-1 success note or the Undo control. The window fixture applies the
  restore through storage before it navigates to the page, so those captures show only the restored revision list
  ("Restored from rN" as the current revision). The D-1 evidence is the headless restored captures above plus the P06
  a11y-tree assertions on the real page (EN and FA). Earlier wording that listed the window captures as D-1 evidence
  overstated them.

## B — BB-UX02 adoption (no new local components, no new features)
| Finding | Change | Verified by |
|---|---|---|
| Board columns (PLAN-01-2, S-07) | fixed-height `cnt-board` scroll + local width rule replaced by `bb_board_measure / begin / column_begin / column_end / end`; columns size to content (page scrolls vertically) | P09 `bb_content_board_layout` (240–320 px); window captures |
| Card timestamp + action row (F-1) | one card frame (border, radius, surface) wraps the open control and its footer (local time + stage menu); the open control and the menu stay separate focusables | P09 geometry: menu inside the card width, directly under the open control; captures |
| Responsive horizontal overflow | shared scroll only when the columns cannot fit; edge fade added to `bb_board_begin` (the only change to a #109 file, proposed back to BB-UX02; keeps accepted W01 D-7) | captures 1600×1000 / 1280×720 EN + FA |
| Local timestamps (F-3, S-03) | `when_text` = BB-UX02 `bb_fmt_when` (local zone, relative, UI digits, user calendar); forced LTR removed so FA reads in page direction | P09 "no ` UTC`" on board + detail, EN + FA |
| Workspace display names (S-02) | page shows no workspace / brand id; W04 fixtures now bind the composition root's read-only workspace ops so captures show "Kooch Travel Studio / Kooch Travel" as the product does | P09: name present, no id, no "Untitled workspace" fallback |
| Redundant page title (PLAN-04-3) | PLAN-04 top bar keeps the page title "Content detail" + `bb_shell_context` crumb "Content board › <title>"; the item title is shown once as the hero heading (was "Content board / <title>" + hero) | P09 `bb_content_header(PLAN-04)` returns no title; captures |
| Compare + Undo reachability (F-2) | comparison drawn at the top of Revisions (under the tabs); the single Undo sits on the success-note row near the stepper | P06: Undo on screen at 1600×1000, exactly one Undo control; capture `PLAN-04_compare` |

Information hierarchy, controls, routes and every action path are unchanged.

## C — Accepted behaviour preserved (unchanged code paths)
Exact-base transitions, approval binding/invalidation, revoke, restore, Undo (compare-and-apply), stale-base refusal +
re-read, scope isolation, authority (7-day ceiling, read-only/unknown), linked approval unavailable (W-5): no storage,
policy or service change in R01; the original P01..P08 assertions all still run and pass. Issue #90: exact-id B05
unchanged — `issue90 … same=1` on every leg. N-1..N-13 not admitted; `BBF_CONTRACT_VERSION` 1.5.0; no `contracts/` change.

## D — Gates on the candidate
| Gate | Head | Result |
|---|---|---|
| phase03-w01-content (W01 + W04, Windows release + debug-asserts) | `ecfc27e7` | PASS 48689410372 — W01+W04 8/8 release and 8/8 debug-asserts; `test_ui_plan_w04` 132/132, `test_ui_plan_w04_window` 63/63, UIA PASS, `issue90 same=1` |
| phase03-build (Windows release / debug-asserts / stubs) | `ecfc27e7` | PASS 48689410233 — release 158/158, debug-asserts 158/158, stubs 67/67 |
| phase03-build PR merge ref (candidate on `07efc78e`) | `ecfc27e7` | PASS 48689419623 (merge `7531ad2f`) — release 158/158, debug-asserts 158/158, stubs PASS |
| phase03-win-e2e / phase03-e2e / server-ci / qa-phase03-backend-validation / contracts-v1 | `ecfc27e7` | PASS 48689419750 / 48689419635 / 48689419672 / 48689419786 / 48689419666 (+ contracts-v1 push 48689410232) |
| phase03-cr002-linux (gcc ASan+UBSan, full CTest, heavy excluded) — QA01 O-4 | `c69d3b57` (source = candidate; candidate adds only fixture wiring) | PASS 48686021972 |
| phase03-cr002-linux | `ecfc27e7` | PASS 48689431069 — strict native 152/152; ASan+UBSan 151/152 with the sole failure `qa_dll` DLL-13 classified SANITIZER-DIAGNOSTIC by the existing G-4 gate (pre-existing, not a W04 test); every W04/W01 suite passes under sanitizers |
| Previous candidate `c69d3b57` | — | all green: 48686006067 (W01+W04 8/8 ×2), 48686006064 (158/158 ×2, stubs 67/67), 48686015901 |
| Local Linux gcc 14 Debug + asserts + Werror, full CTest | `e8eeff44` (= `ed654e67`) | 152/153; only `test_file` fails (sandbox hard-link semantics; fails identically on an unrelated branch; passes on Windows) |
| Local ASan + UBSan (LSan on) | `e8eeff44` | `test_ui_plan_w04` 130/130, `test_ui_content_bounds` 1280/1280, `test_ui_content` 154/154, `test_storage_policy_api` 36/36, `test_ui_foundation` 47/47, `test_ui_present` 170/170; zero reports |

`test_ui_plan_w04` is 132/132 at the final candidate (P09 adds the display-name checks); `test_ui_plan_w04_window`
63/63 + UIA PASS.

### Artifacts (final candidate `ecfc27e7`)
| Artifact | Run | Id | Digest |
|---|---|---|---|
| **Runnable** `blueberry-ph03-win64-ecfc27e775db` | phase03-build push 48689410233 | 16476822271 | `sha256:8fcf57f5444e4aed5646308b4b9f6996c3f7dc0cb7e8b1006cc21ea5e5ec438c` |
| Runnable (W01 workflow) `blueberry-w01-win64-ecfc27e775db` | 48689410372 | 16477042165 | `sha256:45c4035fd93cabc57c29dfecdf3a04770e626f7dc4831aa33493d1d796ecb058` |
| Evidence `blueberry-w01-evidence-release-1` (`ui-window-w04/`: 13 Win32 window PNG captures + 3 UIA TSVs + manifest; corrected in INT01, previously stated as 15 captures) | 48689410372 | 16476897398 | `sha256:d075678397d7b73b7fb8ad82402c117b8afe389f368052af98abb602729936d6` |
| Evidence `blueberry-w01-evidence-debug-asserts-1` | 48689410372 | 16477515722 | `sha256:95edad9028620d15be7c4c314d8eb4ee713b24a1d6f50b24fc4ec70978ff0bf6` |
| Evidence `blueberry-ph03-evidence-release-1` | 48689410233 | 16475934674 | `sha256:176e245b639dbea15a43d5726746414ab835285c3d4aa34d091cf30dd5d6516b` |
| Evidence `blueberry-ph03-evidence-debug-asserts-1` | 48689410233 | 16476712244 | `sha256:5d089207a9e9f40092b55c57dfab94d0fcadc13dc6c6a21bc501deadaa5e1bcc` |
| Sanitizer evidence `cr002-linux-sanitizers-1` / `cr002-linux-native-1` | 48689431069 | 16477128957 / 16475653889 | `sha256:f8952348…` / `sha256:397ddb0f…` |

### Housekeeping after the candidate
Checkpoint 9 (`ed654e67`, carried into `ecfc27e7`) accidentally added three local build logs at the repository root
(`build.build.log`, `build.configure.log`, `build-san.configure.log`). The records commit after the candidate deletes
them (`[skip ci]`). They are not referenced by any build, test or packaging rule, so every gate result above applies
unchanged to the post-cleanup tree (source, tests, assets and workflows are byte-identical to `ecfc27e7`).

## Open — for owners, not conditions of this slice
1. **Board width at 1600×1000 (BB-UX02 owner).** The shared rule floors columns at 240 px. PLAN-01 shows 6 columns;
   with the sidebar expanded the canvas at 1600 is ~1295 px, so 6 × 240 + gaps (1500 px) does not fit and Scheduled sits
   behind the faded edge / horizontal scroll (I01 fitted 6 columns with its local 200 px rule). Fitting 6 at 1600 needs a
   floor of ≤ 205 px in `bb_layout_board_column`, or the owner accepts scroll at 1600. No local override was added.
2. `bb_board_begin` `.fade_edges = true` — one-line proposal for #109 to take identically (avoids a merge delta).
3. F-4 (progress, assignee, due dates, column actions, extra filters, checklist/files) stays out of scope as accepted.
4. Obligations O-1..O-6 (ADMISSION_PROPOSAL.md §5), O-7 / schema-9 / m0009 release decisions, PLAN-03 batch option
   (a/b), linked approval until W-5, PLAN-04 module entries to exact-UUID launch after #86 / #93 — all unchanged, open.
5. Sequencing: #109 is merged into this branch at `bfe92ae3`; if #109 lands first this branch needs no further merge of
   it; if #108 lands first, #109 inherits its own commits unchanged plus the fade line above.
