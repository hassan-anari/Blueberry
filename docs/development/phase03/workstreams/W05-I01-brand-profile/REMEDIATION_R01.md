# PH03-W05-R01 — Final Brand Profile Remediation (QA-F1, QA-F2)

Branch `phase03/brand-profile-w05`, Draft PR #110 (do not merge). Continued from records head
`6803d88df9e9db4b963f9d9b74477664b84a76f5`. Input: the PH03-W05-QA01 verdict on PR #110 and Issue #112.
Executable head of this delta: **`61452a976f38c74e8bf5a97ef37f7721e49bf8b5`** (`6af341fd` code + `61452a97` MinGW -O3
initialisation fix). Base unchanged: `d16969a004430fc753ccf3b46e1718fb75f12ea0`.

Boundaries kept: no schema admission, no change under `contracts/`, `include/`, `src/storage/`, `src/core/`; role
policy, exact-base persistence, unknown-member preservation and local-first behaviour unchanged; BRAND-01 / AUTH-04
layouts unchanged (the only visible change is the text of the existing read-only status line and the disabled Edit
tooltip). No merge, activation or new tracking record: QA-O1..O3, D-A1..D-A3, D-B1/D-B2, P-1 and G-1..G-7 stay where
Issue #112, ADMISSION_PROPOSAL.md and HANDOFF.md record them.

## QA-F1 — numeric values validated before any conversion
| Path | Before | Now |
|---|---|---|
| Read: `take_int` (pillar weight, hours, days, budget amount) | `(long long)valuedouble` cast before the range check (UB at 1e300) | `bb_br_json_int`: finite, integral, `lo <= v <= hi` checked on the double first; weight 0..100, others 0..999999999999999 (exact in a double); else the section is unfit (`BB_BR_UNFIT_NUMBER`) |
| Read: envelope `rev` | cast unchecked | 1..2^53-1, else not an envelope (0 would mean "create") |
| Read: envelope `local.pending_ops` | cast to int unchecked | 0..INT_MAX, else not an envelope |
| Read: `bb_brand_info_load` rev | cast unchecked | 1..2^53-1, else 0 |
| Write: `put_int` / `num_ok` | `atoll` / `atoi` | `bb_br_text_int`: 1..15 ASCII digits, value <= hi, no sign / space / exponent; `bb_brand_build` refuses (BBF_E_ARG, BB_BR_BAD_NUMBER) instead of writing |
| Derived: pillar total, shell target bar | `atoi` | `bb_brand_pillar_weight` (0..100, invalid = 0) |

## QA-F2 — list items without a valid identity
- goals[], audience[], products[], pillars[]: an item whose `id` is absent, null, not a string, not a canonical UUID, or
  a duplicate of an earlier item's id makes its section unfit (`BB_BR_UNFIT_IDENTITY`). The parse never mints an id.
- The section is shown, read-only, with `brand.unfit_identity` (EN/FA): the item was saved without a valid, unique ID,
  editing could replace that ID or drop details another app saved, and it is kept exactly as stored. Out-of-range
  numbers show `brand.unfit_number`; any other unfit value keeps `brand.unfit`. Same line on BRAND-01 (panel and tab)
  and AUTH-04 (step).
- `bb_brand_build` refuses to rebuild a list section whose stored list has such an item (BB_BR_BAD_IDENTITY), so no
  caller can re-identify it; saving another section keeps it byte-for-byte (original stored document preserved).
- New draft items still get a fresh UUID on first save (unchanged).

## Verification
| Check | Result |
|---|---|
| `test_ui_brand` (existing, unchanged) | 214/214 — Linux Debug, Linux ASan+UBSan (local and CI), Windows release + debug-asserts |
| `test_ui_brand_bounds` (new, W05R-B01..B05) | 261/261 — Linux Debug, Linux Release -O3, Linux ASan+UBSan (local and CI), Windows release + debug-asserts |
| Pre-fix probe (old `take_int` cast restored, sanitizer build) | UBSan `1e+300 is outside the range of representable values of type 'long long int'` at bb_brand.c take_int: the regression catches QA-F1 |
| Local ASan+UBSan (`-fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all`, LSan on, GCC 14) | test_ui_brand, test_ui_brand_bounds, test_ui_router 351/351, test_ui_i18n 3297/3297, test_ui_content 155/155: no report |
| phase03-w05-brand run [48676940372](https://github.com/hassan-anari/Blueberry/actions/runs/48676940372) (push, head `61452a97`) | Windows release PASS, debug-asserts PASS (8/8 suites each: brand 214, bounds 261, brand_window 29 + 12/12 captures + UIA 2/2, content 155, router 351, i18n 3297, storage_sync 151, storage_d1 63); new Linux ASan+UBSan job PASS (4/4 suites, no sanitizer report) |
| phase03-build run [48676948358](https://github.com/hassan-anari/Blueberry/actions/runs/48676948358) (PR merge ref) | release, debug-asserts, stubs PASS |
| All check-runs on `61452a97` | 13/13 success |

Earlier attempt `6af341fd`: Windows release failed only on MinGW -O3 `-Wmaybe-uninitialized` in `put_int` (false
positive); fixed in `61452a97` by initialising the checked-conversion outputs.

Artifacts (separate; never combined), run 48676940372:
- Runnable engineering build `blueberry-w05-win64-61452a976f38` (artifact 16470936328, zip
  `sha256:2139a4bebbc6aeed8835b9aff8c29f4034766a0ce0948c664dbe6a6aea833eef`; blueberry.exe sha256
  `3da02ed0158fd44077c4ee24384be5cf0f25652fbd54f22e4ea1775d9b508527`). Unsigned, not a release.
- Evidence release `blueberry-w05-evidence-release-1` (16470941417, `sha256:efb106c72f04bc98ab983e5d79f81b301037ae874d000560add47fed2e298d4c`).
- Evidence debug-asserts `blueberry-w05-evidence-debug-asserts-1` (16469943229, `sha256:0f0ed0b885469d88a7081cf04bf6f438a7663de8b74713aebd6c940f48687da6`).
- Evidence Linux sanitizers `blueberry-w05-evidence-linux-sanitizers-1` (16469866150, `sha256:de4eafbde931626384d75184e616a51ceb58793b6afe8e8bed063678b211afd2`).

## Files changed (vs `6803d88d`)
`src/ui/bb_brand.{h,c}`, `src/ui/bb_shell_brand.c`, `assets/i18n/{en,fa}.json` (+2 keys each),
`tests/ui/test_ui_brand_bounds.c` (new), `tests/ui/CMakeLists.txt`, `.github/workflows/phase03-w05-brand.yml`
(8 Windows suites; Linux ASan+UBSan job), this record.

## Delivery
READY-FOR-BRAND-PROFILE-FINAL-DELTA-ACCEPTANCE (executable head `61452a97`; the commit adding this record is docs only).
