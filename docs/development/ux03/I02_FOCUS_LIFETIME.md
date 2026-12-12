# BB-UX03-I02 — Shared focus-name lifetime correction (record)

Verdict: **SHARED-UX-FINAL-DELTA-ACCEPTED** on corrected integration checkpoint **`ae72f2ef6cf71cb6451898cbaefa6805a3aabe9c`**
(branch `integration/ux03-final-delta-int01`). Nothing merged, nothing promoted. Media/Subtitle promotion keeps priority:
this checkpoint is integrated into `phase03/integration` only after (and rebased onto) the Media/Subtitle promotions.

## 1. Identities

| Item | SHA |
|---|---|
| Promoted `phase03/integration` (unchanged during this task) | `3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb` |
| Accepted BB-UX03 functional delta | `6a772acd9552343c001e1fcc6c95db394dd99e4f` |
| Blocked integration checkpoint (QA01 merge) | `2a6b77d854dd0dc7a0c068ea085a8d34a985dea0` — phase03-cr002-linux [48836839604](https://github.com/hassan-anari/Blueberry/actions/runs/48836839604) ASan job FAIL |
| **Corrected integration checkpoint (exact executable)** | **`ae72f2ef6cf71cb6451898cbaefa6805a3aabe9c`** = `2a6b77d8` + this correction |
| Same correction on the PR #126 branch | `ux/ux03-shared-corrections` (see PR body; source-identical patch, verified head-exact only on the integration checkpoint) |

## 2. Defect (run 48836839604)

`ERROR: AddressSanitizer: stack-use-after-return` in `strcmp` ← `tab_to` (`tests/ui/test_ui_ux03.c:91`) ← `nav_checks:196`;
the address was in the frame of `bb_ws_sidebar` (`src/ui/bb_shell_workspace.c:471`). `bb_ws_sidebar` formats a stack-local
`tip[300]` and passes it as the name to `bb_icon_btn` → `bb_icon_btn_px` → `bb_note_focus`, which stored the borrowed pointer
(`sh->focus_name = name`); `bb_shell_focus_name` read it in a later frame. The strict native job passed by luck (dead bytes
not yet reused). The second ASan failure in that run, `qa_dll` DLL-13, was REFUSED by the G-4 classifier only because a
sanitizer report existed.

## 3. Correction (shared shell only)

- `src/ui/bb_shell_priv.h`: `char focus_name[BB_FOCUS_NAME_MAX]` (320 bytes, ≥ every caller buffer: `tip[300]`, `nm[160]`).
- `src/ui/bb_shell.c`: `bb_note_focus` copies (NULL → "", self-assignment no-op, over-long names cut on a UTF-8 code-point
  boundary, always NUL-terminated); `bb_shell_focus_name` returns the shell's bytes. Semantics unchanged: the last focused
  *named* control.
- All callers are covered by the single owning copy: `bb_icon_btn_px` (incl. `bb_ws_sidebar` tip, header/brand/calendar/kit
  icon buttons, Back), `bb_nav_row` (label), the sidebar collapse toggle (`bb_t`), calendar chip (`lab`) and day head (`nm[160]`,
  also stack-local — same latent defect), settings palette inputs (`bb_t`).
- `tests/ui/test_ui_shell.c`: the Tab loop kept the returned pointer as "previous name"; it now keeps a copy (the pointer is
  shell storage). Assertions unchanged.
- Untouched: the three reviewed UX03 corrections (sidebar keyboard reveal, notice/region accessible identity, opt-in 9:16
  frame); no Director/Subtitle/Media/Publishing, contract, engine, route, storage or design-system file.

## 4. Permanent regression `tests/ui/test_ui_focus_lifetime.c` (native UI builds)

DIR: `bb_note_focus` from a function whose stack buffer then dies, stack scribbled, name read back and asserted inside the
shell object. E2E (EN, FA): Tab onto the real workspace switcher (`bb_ws_sidebar` → `bb_icon_btn` → `bb_note_focus`), stack
scribbled outside any frame, `bb_shell_focus_name` equals the UIA tree's focused name, and again after 2 frames. EDGE: NULL,
self-assignment, 2-byte (FA) letters straddling the bound. ASan `detect_stack_use_after_return=1` is set by the test itself.

**Negative control** (old implementation): `2a6b77d8` + this test (`-DBB_FOCUS_NAME_MAX=320`), gcc 13 Debug ASan+UBSan:
`ERROR: AddressSanitizer: stack-use-after-return` in `direct_checks` (`test_ui_focus_lifetime.c:52`), address in the frame of
`note_from_stack`, abort rc=134 — `evidence/linux-headless/test_ui_focus_lifetime_negctl_2a6b77d8_asan.log`.
Fix tree: `PASS test_ui_focus_lifetime: 17 passed, 0 failed` — `evidence/linux-headless/test_ui_focus_lifetime_fix_asan.log`;
local ASan `test_ui_ux03` 233/0 and `test_ui_shell` 101/0 — `evidence/linux-headless/ux03_shell_fix_asan_summary.log`.

## 5. Gates on the exact corrected checkpoint `ae72f2ef` (head-exact `workflow_dispatch`, `ref = ae72f2ef…`; logs show checkout and `source=` of that SHA)

| Workflow / job | Run / job | Result | Key evidence |
|---|---|---|---|
| phase03-cr002-linux — gcc ASan+UBSan | [48949379276](https://github.com/hassan-anari/Blueberry/actions/runs/48949379276) / [150552698545](https://github.com/hassan-anari/Blueberry/actions/runs/48949379276/job/150552698545) | **PASS** | 0 sanitizer reports; `test_ui_ux03` 233/0, `test_ui_focus_lifetime` 17/0; 170/171 with the sole failure `qa_dll` DLL-13 classified `SANITIZER-DIAGNOSTIC` (standing G-4 policy, `g4_controls=17/17 as expected`) |
| phase03-cr002-linux — gcc native strict | same run / [150552698357](https://github.com/hassan-anari/Blueberry/actions/runs/48949379276/job/150552698357) | **PASS** | 171/171, DLL-13 strict PASS |
| phase03-build — Windows x64 release | [48949381904](https://github.com/hassan-anari/Blueberry/actions/runs/48949381904) / [150552707661](https://github.com/hassan-anari/Blueberry/actions/runs/48949381904/job/150552707661) | **PASS** | CTest 178/178 incl. `test_ui_shell`, `test_ui_ux03`, `test_ui_focus_lifetime` 17/0; self-test screenshots 73/73, UIA walks 31/31, **`ui selftest ux03: 34/34 checks PASS`** (keyboard Tab reveal + UIA bounds, UIA notice naming), gui_exit=0 |
| phase03-build — Windows x64 debug-asserts | same run / [150552707641](https://github.com/hassan-anari/Blueberry/actions/runs/48949381904/job/150552707641) | **PASS** | CTest 178/178; 73/73, UIA 31/31, **UX03 34/34 PASS**, gui_exit=0 |
| phase03-build — Windows x64 stubs | same run / [150552707444](https://github.com/hassan-anari/Blueberry/actions/runs/48949381904/job/150552707444) | **PASS** | 75/75, no native UI (gui_exit=3, truthful) |
| contracts-v1, server-ci (auto, push of the branch) | [48949361821](https://github.com/hassan-anari/Blueberry/actions/runs/48949361821), [48949361829](https://github.com/hassan-anari/Blueberry/actions/runs/48949361829) | PASS | not dispatched by this task |

Artifacts (GitHub digests): win64 deliverable `blueberry-ph03-win64-ae72f2ef6cf7` 16606947124 `sha256:03f4fc650bf06026b059c860eadc77c6776c3f5e2ba69697e55b463fda3e8d8a`;
evidence release 16606902303 `sha256:6ba1eee0ebb204f6349afb327de0f1e3a9b5666c5637e3e684dca7b3199b2a4d`; debug-asserts 16606878586
`sha256:79ac61bc661b25f4b79b793b8a493d0d1c19f2a57601be9abd52cbe6c2750888`; stubs 16606467365 `sha256:b6af204d57c539b2b2eda784c1137cb3b6e7135cea95fea35059eefa24829d7c`;
cr002-linux-sanitizers-1 16608450570 `sha256:a4b2b00fd0cd591bc57eb1e64ece165188ed997f9e77aeb2a4e753a4318c0387`; cr002-linux-native-1 16606109860
`sha256:86b8d495d1fec8433b3ffe47421843d46fab1d67fa17ce14932bde2cacef7d8b`.

The complete promotion matrix was **not** dispatched (baseline promotion in motion); only the two required workflows were.

## 6. Limits

- Negative control run locally (aarch64 sandbox, gcc 13 ASan); not re-run in CI to avoid extra matrix load.
- The PR-branch copy of the correction is source-identical to `ae72f2ef`'s delta but was not separately gated (PR is
  `dirty` against `phase03/integration`; the integration checkpoint is the gated object).
- Physical screen-reader test and non-100% DPI: NOT RUN (unchanged from BB-UX03 REVIEW §7).
