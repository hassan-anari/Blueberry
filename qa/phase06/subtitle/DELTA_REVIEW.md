# PH06-I-QA02 — Independent targeted delta acceptance of PH06-I02 (subtitle@1)

Scope: finite delta review of the PH06-I02 remediation of QA findings F1–F8 (and the author regression F2-R1), not a new
full component audit. The PH06-I-QA01 verdict and its failed evidence (`REVIEW.md`, `evidence/run-48389180892/`) are kept
unchanged as the record of the PH06-I01 binary.

**FINAL-TARGETED-DELTA-VERDICT: CONDITIONAL GO (component engineering acceptance of `bb.subtitle` 1.0.2).**
Product integration and activation: **NO-GO** until the host/product obligations in §8 are closed.

## 1. Reviewed candidate (exact identities, verified by QA)
| Item | Value | How verified |
|---|---|---|
| PR #51 HEAD | `74a829efdc0b714fe30678a4927d56d98812c398` (`phase06/subtitle`, remote ref) | `git ls-remote` |
| Tested executable source | `6e6747caad0d2dc36b2becf9b9a58ee7e73bacf6` | artifact API `workflow_run.head_sha`; `evidence/toolchain.txt` in the artifact; source SHA embedded in the DLL (A13) |
| Author Windows run | 48404629407 — https://github.com/hassan-anari/Blueberry/actions/runs/48404629407 (success) | Actions API |
| Windows artifact | 16336091584 `phase06-subtitle-windows-x64-1`, zip SHA-256 `f18c30d3ed04d7723388108c6314944d39bc92de1e764041bce99a421a711625` (16 245 645 B) | API digest = QA download hash (sandbox and Windows runner) |
| `bb_subtitle.dll` | 2 828 509 B, SHA-256 `0cf73832cd450ad47ac689fb34253b8bab32041cdc460ff6745e36ce13a038a7` | A12 (store payload) |
| `bb.subtitle-1.0.2.zip` | SHA-256 `175e10b2fcaa4d262973608a6e19f2f7a582c8a56de76350e93b9ae85f7b0e2a`; manifest `abc859fc…e1f1`, sig `5362cd25…5de4` | A03, A08–A11 (independent Ed25519, signed inventory 11/11) |
| `font.base-1.0.0` / `bb.tpl.core-1.0.0` | zip `6a8db242…faa61` / `e34e7d08…95fc4`; manifests `0993ecd5…ff3` / `e3a06a25…cc3`; sigs `d5e4db92…747a` / `4ce404d2…4a94` | **byte-identical to the PH06-I01 values QA pinned in `tools/qa_artifacts.py`** (zip, manifest and signature) |
| Author validation run | 48406171455 — https://github.com/hassan-anari/Blueberry/actions/runs/48406171455; report 16336358273 (`d4c58e96…f626`), Windows 16336323141 (`26975eb7…991f`) | API digests = QA download hashes |

Target pin used by QA: `delta/TARGET_I02.json` (values from the task statement, cross-checked against the API and the
download before commit; not copied from the author's `EXPECT_I02.json`, which carries the same values).

## 2. Independent QA runs (PH06-I-QA02)
Same QA tooling as PH06-I-QA01, retargeted with `QA_TARGET` / `QA_ENGINE_VERSION` (PH06-I01 defaults unchanged), the 869
original cases plus targeted group **D**; workflow `.github/workflows/phase06-qa-subtitle-delta.yml`. Nothing of the module
was rebuilt; the DLL and packages come from artifact 16336091584 and are verified before use (A00–A14, `fail=0`).

| Run | QA source | Result | Artifacts (SHA-256) |
|---|---|---|---|
| **48413261090** (authoritative) — https://github.com/hassan-anari/Blueberry/actions/runs/48413261090 | `67b9aabc1ef5c4c7487d75507bbeca572e300fd5` | 1 001/1 001 cases executed; **PASS 3 351, FAIL 5, INFO 131**; native suite 23/23 (N01–N16); package manager **33/33**; seek forward vs reverse 600/600 identical; clean env PASS; all Windows steps success | Windows 16338822515 `7aaf8954…f420`; report 16339102010 `9313589d…3a7b` |
| 48411194268 (run 1, kept) — https://github.com/hassan-anari/Blueberry/actions/runs/48411194268 | `267d87afa630bd5369e7e19f174bd7b0e9f27874` | 963 cases; 53 FAIL = the same 5 findings + 48 `checker_exception` rows (QA-tooling defect: colour parser required `#RRGGBBAA`) | Windows 16338736155 `6e790cbf…ebba`; report 16338381957 `09a4dc38…ea52` |

Run 1 and run 2 outputs are byte-identical (809 PNG/SRT/ASS/VTT files). The workflow conclusion is `failure` because the
check job gates on checker FAILs; the 5 FAILs are the findings below. Of the 869 original cases: all executed, **0 FAIL**.
QA binaries (run 2): `qa_sub_host.exe` `53671c89…aef4`, `qa_pm_probe.exe` `31008d51…3980` (MSVC 19.52.37029).
Evidence: `evidence/delta-run-48413261090/`, `evidence/delta-run-48411194268/` (Windows-produced files kept byte-exact, CRLF
included, as of `005abfd`). Note on the PH06-I-QA01 evidence (unchanged): some Windows-produced text files in
`evidence/run-48389180892/` (e.g. `pm_probe.txt`, `step_outcomes.txt`) were committed with LF line endings; their content
equals the artifact files with CR removed. The artifact hashes in `REVIEW.md` §3 remain the reference.

## 3. Provenance and evidence integrity
| Check | Result |
|---|---|
| Artifact/DLL/package identities (§1) | **PASS** |
| Later implementation commits do not change the tested executable | **PASS** — `git diff 6e6747c 74a829e` touches only `docs/**`, `.github/workflows/phase06-subtitle-qa-validation.yml` and `engines/subtitle/qa_validation/**` (excluded from the author build trigger); no `engines/subtitle/src`, `include`, `contracts`, CMake or packaging change |
| Contracts frozen | **PASS** — no change under `contracts/`, `include/`, root `src/` between `9e4c1d3` and `74a829e` |
| Immutable package versioning | **PASS** — executable bytes changed → `bb.subtitle` 1.0.2 (1.0.1 at `5919ce0` superseded, never activated); data packages stay 1.0.0 and are byte-identical to PH06-I01 (zip, manifest, signature) |
| Built-in default style pin | **PASS** — QA recomputed SHA-256 of `k_static_template` (`bbsc_scene.c` @ `6e6747c`, 673 B) = `5b765f4e…e07c`; the bytes are inside the reviewed DLL. Nit: the comment above it still says "used when the StyleRef has no resolvable package" (pre-F3 wording) |
| Golden frames | **PASS** — `engines/subtitle/tests/golden/windows-x64.json` unchanged `9e4c1d3`→`6e6747c`; author run selftest `V02 compared=18 mismatched=0` (artifact `evidence/selftest.txt`). Independently: 725 of 731 PNGs common to QA runs 48389180892 (I01 DLL) and 48413261090 (I02 DLL) are byte-identical, incl. all 600 seek frames and the 170 default-style frames; the 6 differences are all explained (F7 ×2, F8 ×2, word-buffer correction ×2) — `frame_compare_I01_vs_I02.txt` |

### 3.1 Author validation copy (V1–V7) — `validation_copy_integrity.txt`, `author_validation_recheck.txt`
- Pristine hashes in CORRECTIONS.md equal QA's files at `883e36a` (11/11); `qa_check.py`, `qa_jcs.py`, `qa_png.py`,
  `qa_sheet.py`, `qa_pm_probe.c` and both CMake files are unchanged; every changed line is a marked V1–V7 retarget.
- QA regenerated both generators: same **869 case ids**; expectations/checks differ only in the two V4 ASS family cases;
  170 requests differ only by the V3 `style_ref`. **V3 accepted** (QA's own P04 requires `NOT_FOUND` for a pin that is not
  installed; QA's delta run makes the same substitution and the 170 frames are byte-identical to I01). **V4 accepted, not
  a weakening in effect** (`BBF_OK` would still fail `no_file`/`error_envelope`); QA's delta run instead keeps the full ASS
  structure + injection checks for `BBF_OK` and admits only the documented refusal. V1/V2/V5/V6/V7 are pure retargets.
- **Evidence defect (author validation, not the module):** in run 48406171455 the package-manager probe never built —
  the unchanged copy of `qa_pm_target.cmake` names `qa/phase06/subtitle/host/qa_pm_probe.c`, which does not exist on
  `phase06/subtitle` (`No SOURCES given to target: qa_pm_probe`); `pm_build=failure`, `pm=failure`, `pm_probe.txt` empty.
  QA's checker then reported nothing for PM (QA-tooling gap, fixed now: an empty probe log is `NOT_RUN`). The published
  2 127/0/45 is reproduced exactly by QA's checker, with `NOT_RUN PM`. TEST_EVIDENCE §I02.2 ("real package manager …
  success") overstates the validation; the author's own CI probe (`pm_pin_probe.txt`, `pkg_reinstall.txt`) and QA's runs
  (PM 33/33) cover it. Correction of the author evidence text is a condition (§7).
- No original acceptance criterion was weakened; all 869 original ids are accounted for and pass in QA's run.

## 4. F1–F8 and F2-R1 dispositions (QA run 48413261090 unless stated)
| ID | Sev. (I01) | Independent result | Disposition |
|---|---|---|---|
| F1 | Critical | B01–B11 all bounded, no crash (B03 1e6 and B04 1e300 refused in < 1 ms, 4 MB; I01: 0xC0000005 / 13.7 s). Limits at the boundary: blur radius 256 OK / 257 refused (s = 1 and exact s = 2), offset 16 384 OK / 16 385 refused, scaled font 597 px OK / 602 px refused, scaled outline 256 OK / 260 refused, template scale 512 × 1.6 OK (72 ms). Largest accepted frames 8192² ≈ 1.5 s, 263–265 MB peak WS; B09 64 × 200-letter words 413 ms; N14/N16 plateau | **RESOLVED.** Residual observations (Minor, non-blocking): **O1** at a non-binary scale the radius check rounds against the user: blur 120 at 8192×8192 (s = 4.2667, radius 256.000…) is refused with the self-contradicting message "radius of 256 px … limit is 256 px"; **O2** `blur ≥ 1e300` returns `BBF_E_ARG` (model range) rather than the documented `BBF_E_UNSUPPORTED` (refused, bounded) |
| F2 | Major | ASS: `,`, controls/U+2028, leading `@` refused `BBF_E_UNSUPPORTED`, no file; Persian `وزیرمتن` and `Vazir "x" {y} \ z` written verbatim as Fontname, one Style line, no injected section/event. VTT: one STYLE block, CSS string unescapes exactly to the family (Persian, quotes/braces/backslash, newline, U+2028, `@`); original X injection cases PASS | **RESOLVED** |
| F2-R1 | regression | Literal `-->`, `a-->b`, `x-->` exact in SRT and exact through `import_srt`; timing-shaped text neutralised with U+2060 (0 text lines parse as timing; 2 cues for 2); QA's X_srt_mixed / X_rt_import PASS | **RESOLVED.** Documented transformations (not defects): U+2060 stays in the imported text of a timing-shaped line; line-structure controls inside a word become spaces |
| SRT markup | limitation | `<b>x</b>` is written literally (players render it as markup) and `import_srt` strips it (`a-->b <b>x</b>` → `a-->b x`) | **Documented SRT limitation L1**, outside the admitted criteria (QA's original round-trip checks exclude `<`/`{` words). Not expanded; product note in §8 |
| F3 | Major | P03/P04/P06 and other-version pins → `BBF_E_NOT_FOUND`; wrong SHA → `BBF_E_VERIFY`; built-in pin exact → OK, other version/SHA/param → NOT_FOUND/VERIFY/ARG. Real manager: PM15a remove → **PM15b `BBF_E_NOT_FOUND`, no file** (I01 FAIL) → PM15c re-import, identical frame; PM16 font removal → `BBF_E_UNAVAILABLE`; PM13 tamper → VERIFY | **RESOLVED** |
| F4 | Moderate | Empty `words` → `BBF_E_ARG` and non-null `style_override` → `BBF_E_UNSUPPORTED` in render_preview, export_srt, export_ass, export_vtt; no file | **RESOLVED** |
| F5 | Minor | Last cue ending exactly 2^53−1 → OK, end = 9 007 199 254 740 991; +1 µs → `BBF_E_UNSUPPORTED`; C29 → UNSUPPORTED | **RESOLVED** |
| F6 | Minor | cancel_all during a 4096² render: returned 3.0 ms after the flag (I01 +515 ms), no file; deadline 1 ms → TIMEOUT after 13–15 ms (I01 overshoot ~1 005 ms), no output, no temp file; host flag at every stage (N08a–e) → CANCELLED, nothing written; compose cancel 22–108 ms, compose deadline 5 ms → 140–150 ms (all < 250 ms contract target) | **RESOLVED** |
| F7 | Minor | top_center ink inside the safe area for plain text with marks above the ascent, outline 10 px, shadow up 12 px, shadow blur 8, shadow down, background — portrait and landscape; T_wrap PASS. **Outline 10 + shadow dy −12 + blur 8 together: ink top 183 vs safe top 192 (1080×1920) and 99 vs 108 (1920×1080), 9 px outside** | **PARTIALLY RESOLVED → F7-R1 (Minor):** the overshoot fit does not compose outline + shadow offset + blur; each alone fits |
| F8 | Minor | S cases PASS (null clears outline/shadow/background/highlight incl. state overlays; value wins). Colour census over 8 templates × act/hl/hlp × absent/null/value (`f8_colour_census.txt`): Style highlight value replaces the template highlight colour on the `CueWord.highlight` word; `null` removes it; the Style highlight colour never appears on the active word; the active-word colour is identical in absent/null/value (e.g. bb.outline #FF4D6D 8 116 px) | **RESOLVED for absent/null/value precedence as documented.** Active-word colour: see §5 |
| Golden | — | §3 | **Unchanged (18/18)** |

QA self-correction: the PH06-I01 128/200-letter word truncation (author CORRECTIONS, word buffer) was not detected by
PH06-I-QA01 (T_long cases checked ink only); the I01 frames for 128 and 200 letters are byte-identical, the I02 frames are not.

## 5. F8 semantic distinction (active-word animation vs semantic highlight)
**Frozen contract.** `subtitle.v1.json`: `Style.highlight` = nullable `#rrggbbaa` with no description; `CueWord.highlight` =
boolean with no description; `Style` = "Resolved style (template + overrides)". The schema does not define whether
`Style.highlight` colours the active word. Product texts in the frozen tree use "highlight" for the **active word**:
`FEATURE_INVENTORY` BB-SUB-011 "Dynamic word highlighting — Highlight active word from exact timeline"; capability
feature `word_highlight` (`operations.v1.json`); prototype preset `"highlight": {"mode": "active-word", …}`. The approved
SUB-02 inspector, however, has **two separate controls** under "Highlight & emphasis": *Active word: colour change* and
*Emphasis: rules + manual* — i.e. the product already distinguishes the two.

**Template definitions (bb.tpl.core 1.0.0, immutable).** Active-word colour is `states.active` and is exposed as a template
parameter (bb.outline `accent` binds `states.active.fill` + `states.active.stroke`); semantic emphasis is
`states.highlight` (kinetic-energy, viral-bold, word-pop, phrase-stacking, product-price, subject-depth). Nit: bb.outline's
`accent` label is fa "رنگ تأکید" ("emphasis colour") / en "Accent colour" although it drives the active word.

**Actual behaviour (measured colours, not green/magenta only).** `Style.highlight` governs `states.highlight` exactly
(absent → template colour, null → none, value → Style colour) on visible highlighted words in all templates; it never
touches the active word; the active word keeps the template colour in all three modes. Consequences worth recording:
in bb.kinetic-energy and bb.viral-bold the active and highlight colours are the same (#FFF03B, #FFE14D), so with
`highlight: null` a user still sees that yellow on the spoken word; in bb.karaoke the `past` sweep colour wins over a
Style highlight value on an already spoken highlighted word (0 px of the Style colour), whereas on bb.outline the Style
highlight wins over `past`; in bb.kinetic-energy a Style highlight value replaces the fill but keeps the template's
highlight stroke accent (#7A00FF).

**Resolution.** The proposed interpretation (semantic highlight = emphasis of selected words via `CueWord.highlight`;
active-word animation = currently spoken word, owned by the template; disabling semantic highlight does not disable
template animation) is **supported** by the template definitions, the module documents and the SUB-02 two-control
design, and **does not conflict with the frozen schema**, which is silent. The retained active-word colour (bb.outline
#FF4D6D with `highlight: null`, 1 457 px in the author output; 8 116 px in QA's act scene) is therefore classified
**conforming: template animation, not a Style-precedence defect**.
Discrepancy to record (terminology, not schema): BB-SUB-011 / `word_highlight` / the prototype preset call the
active-word effect "highlight". **Smallest decision required (owner, no contract change):** a one-line interpretation
note binding (a) `Style.highlight` = colour of `CueWord.highlight` emphasis, (b) active-word colour = template
animation, set through the template's colour parameter (e.g. `accent`), (c) BB-SUB-011 is met by the template active
state. Optional follow-ups for a future template version / UI: rename the bb.outline `accent` fa label, and define in the
host UI which control maps to `Style.highlight` vs the template parameter. COMPOSITOR_INTERFACE §4 ("Style always wins
for … highlight colour; templates contribute animation … only") should cite that note.

## 6. Findings of this delta review
| ID | Sev. | Finding | Required |
|---|---|---|---|
| F7-R1 | Minor | top_center overshoot fit does not compose outline + upward shadow + blur (9 px above the safe top, both orientations) | fix in a later engine version, or owner accepts as a known limitation |
| O1 | Minor | limit check at non-binary scales refuses a value whose radius is mathematically 256 (rounding), message "256 … limit 256" | fix or document a tolerance |
| O2 | Minor | `blur ≥ 1e300` → `BBF_E_ARG`, documented as `BBF_E_UNSUPPORTED` | align document or code |
| E1 | Evidence | author validation run 48406171455 did not run the package-manager scenarios (§3.1); TEST_EVIDENCE §I02.2 overstates | correct the text (author docs only) |
| L1 | Limitation | SRT markup: literal on export, stripped on import (§4) | product note; no engine change required for acceptance |
| D1 | Decision | F8 interpretation note (§5) | owner |

None is Critical or Major; no admitted acceptance criterion fails.

## 7. Verdict
**Component engineering acceptance of `bb.subtitle` 1.0.2 (source `6e6747c`, artifact 16336091584): CONDITIONAL GO.**
F1–F6 and F8 (precedence) and F2-R1 resolved; F7 partially resolved (F7-R1 Minor); golden frames unchanged; provenance
and immutability verified; 869/869 original cases PASS with QA's own tooling and the real package manager.
Conditions: (1) owner records the F8 interpretation note (D1); (2) owner accepts or schedules F7-R1, O1, O2;
(3) the author corrects the validation evidence statement (E1). None requires rebuilding the accepted binary for this
acceptance; any engine fix produces a new immutable version and needs its own delta check.

**Product integration and activation: NO-GO** (unchanged obligations, §8). This verdict is not a merge approval.

## 8. Remaining host and product obligations (kept open)
- IR-01…IR-06 (proposals; owner decisions), incl. IR-04 host template/asset resolution and **CR-002 host asset
  resolution**; runtime trust (fixture test key only; production trust store empty, fail-closed).
- FriBidi LGPL distribution decision, release licence, signing authority (DEPENDENCY_LICENSE_INVENTORY).
- Production signing, catalogue publication, `render@1` integration of the compositor, product activation.
- Product: F8 terminology/UI mapping (§5); SRT markup behaviour (L1) in the editor/export UI.
- Not covered by this delta: physical owner machine, GPU, soak beyond N14/N16, low-end CPUs. Measured preview p50 49 ms
  (1080×1920) on this runner vs 33 ms in QA I01 and 37 ms in the author validation — within budget; runner variance not
  separated (observation only).

FINAL-TARGETED-DELTA-VERDICT: CONDITIONAL GO (component engineering); product integration/activation NO-GO.
