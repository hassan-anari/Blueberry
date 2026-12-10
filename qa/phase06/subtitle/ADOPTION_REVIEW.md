# PH06-IJ-QA03 — FINAL-SUBTITLE-RULES-ADOPTION-VERDICT

**Verdict: ACCEPTED (engineering integration of the Rules-only Subtitle adoption).** No blocker for Rules-only
integration. Product activation, release signing, optional Semantic model and render@1 remain NO-GO (gates below).
Targeted acceptance only; the completed Subtitle (PH06-I-QA01/QA02) and Semantic (#58) audits are not reopened.
The reviewed implementation was not modified. Draft PR #57 stays Draft; no merge.

## 1. Exact identities
| Item | Value |
|---|---|
| Implementation PR #51 docs/validation head | `9d3a2d70a68f82d4d64b4813a39e72cab84ce80a` (exec→docs: evidence, docs, validation pins only) |
| Executable candidate | `5a83c716fcfbb142a3f01d8df75b3754bb35872c`, `bb.subtitle` 1.1.0 (new immutable version) |
| Author run / artifact | 48585974197 / 16424446582 `phase06-subtitle-windows-x64-1`, zip `d92e35132517f2d31dd26b2baf16fdc92912eb5e7550705433d9ea99815622f2` |
| Fixtures artifact | 16423804433, zip `bc66f36df8d871ceaef5ab97034abd91dedef30d67e4c2358334baeeae7493c8` |
| Engine package / DLL | zip `ac5dd6362a06e67d1817166875076365976fe56e05cfaaf6e01e03bb2fe710c9`; manifest `d30b4706…317b`; sig `709c0cc8…2f00`; DLL `05a79857dc848f5dd7af2358e50ebe8d98da14d1cec2ede52e772692ebc3afc3` (2 918 816 B); provenance.source_sha `5a83c71`; fixture test key only |
| Harness | `bbsub_harness.exe` `4d77fb4b73ca2d8f06e717cf99bafcb34ab8420c5d19df022c1c9821faf2166f` (from the artifact, not rebuilt) |
| Data packages (unchanged) | `font.base` 1.0.0 `6a8db242…faa61`; `bb.tpl.core` 1.0.0 `e34e7d08…95fc4` |
| Author QA-copy run / artifacts | 48587398337 (`c6e4c27` = `5a83c71` + pins); report 16425716898 `b8bafb04…9dd9`; Windows 16426202757 `d3925116…fac` |
| **QA-owned targeted run (C1)** | **48594681419**, workflow `.github/workflows/phase06-qa-subtitle-adopt.yml`, QA source `d7264310856914bf6e558dc83f000d242fb6e099`, windows-2025 (`win25-vs2026 20261207.335.1`), attempt 1, success |
| QA evidence artifact | 16427347964 `phase06-qa-subtitle-adopt-evidence-1`, zip `a9ab9272df1fb1e5e5ee4632f060ec0e418dfaeac59b10d078f0f9e6da72feb6`; copy in `evidence/adopt-run-48594681419/` |
| Target pin | `adopt/TARGET_ADOPT01.json` |

## 2. C1 — QA-owned targeted Windows probes (run 48594681419) — RESOLVED
Method: both artifacts downloaded by the job token; artifact run id and head_sha checked (48585974197 / `5a83c71`);
zip, engine package, harness, data packages, DLL inside the signed package and fixtures verified against the pins
before use. The signed packages were installed with the real package manager (Foundation 1.5.0, built from the exact
candidate tree, unchanged vs `c2572623`); the installed DLL (`pmroot/…/bb.subtitle/1.1.0/payload/bb_subtitle.dll`) and
the product host's installed DLL (`phroot/…`) both hash `05a79857…`. Only test programs were compiled
(`bbsub_product_host.exe` `f97ccc48…1b86`, `bbsub_pkg_import.exe` `e53be273…c5fd7`); the module was not rebuilt.

| Probe | Result | Observation |
|---|---|---|
| P02 | PASS | real host `bbf_host_new` + 1.5.0 trust gate (size 112) loads bb.subtitle from the signed installed package |
| P10 | PASS | font.base removal during a running call (lease held) → `BBF_E_BUSY`, nothing changed; call `BBF_OK` |
| P12 | PASS | installed template bytes altered → `BBF_E_VERIFY` (signed inventory mismatch, version marked broken) |
| Q7b | PASS | F7-R1 + O3: up/down shadow × top/center/bottom × portrait/landscape all inside the safe area |
| Q1c | PASS | O1 exact 256 px accepted / just above refused (blur, outline, offset 16384); O2 1e300/1e301/1e308 → UNSUPPORTED |
| SEM4 | PASS | D1 coincidence rule: active px 4277 in all four cases; emphasis other-word 1851; not-active 1279/1279; active+emphasised == plain active |

The executables run their whole sequences (product host P01–P13: RESULT pass=14 fail=0; harness selftest on the
installed DLL: pass=84 fail=0 not_run=1, the not_run being golden comparison without a golden path, as in the author's
`selftest_installed`); only the six probes above are claimed as the QA-owned targeted evidence.

## 3. C2 — QA record continuation — RESOLVED
This file, `adopt/TARGET_ADOPT01.json`, the workflow and `evidence/adopt-run-48594681419/` are forward history on
`phase06/qa-subtitle` (PR #57). Earlier PH06-I-QA01/QA02 files are unchanged.

## 4. Accepted from the preliminary review (not repeated)
Provenance; native 1.5.0 adoption via canonical DLL; exact pin enforcement and NOT_FOUND/VERIFY/BUSY/UNAVAILABLE/tamper
refusals; compose/preview/export/import through the product host; F7-R1/O3, O1, O2; E1 (QA-copy PM 33/0, gate fails on
missing PM, PM FAIL, blocking NOT_RUN or undispositioned checker FAIL); private Rules parity (rules/input/text/sha256
sources identical to `a308d23`), digest v2, manual-override precedence; no public `semantic@1`, model refused
(host UNSUPPORTED / engine UNAVAILABLE); N1–N3 closed; 5 changed golden frames are pure vertical translations
(1–6 rows, 0 differing px) attributable only to the safe-area correction, 13/18 unchanged; SEM4 final form, the
withdrawn weakened form not revived; negative controls on 1.0.2 FAIL as required.

## 5. L1 — preserved
QA-copy report (run 48587398337): 1 001/1 001 executed, PASS 3 358, INFO 131, **FAIL 1**: `D2R1_rt_literal |
roundtrip_exact` (SRT import strips `<b>` markup). Owner-dispositioned engine limitation (Issue #68 L1,
OWNER_DISPOSITION_IQA02 L1, DISPOSITIONS.json). It stays a visible FAIL; it is not counted as a pass. Required: Editor
and Export help text (§8).

## 6. C3 — validation-hardening requirement (finite, non-blocking)
The QA-copy disposition gate matches `case|check` only. Requirement: bind each disposition to the expected detail so
that only the documented markup-only loss is accepted, i.e. for `D2R1_rt_literal|roundtrip_exact` accept exactly
when expected and got differ solely by removal of SRT markup tags (`<b>`, `</b>`, …) and fail on any other
difference. Done = gate change + one negative self-test (a non-markup difference on the same check fails the gate).
Owner: I-SUBTITLE validation copy, at the next adoption/integration revision; no re-audit.

## 7. Dependency for PH06-J-MODEL02 (not a Rules-only blocker)
Consolidating PR #82 (optional model) with the Rules-only adoption gives 11 add/add conflicts in `engines/semantic`
and J-SEMANTIC docs, and after taking #82's `bbsem_core.c` a Rules-only link fails on undefined
`bbsem_model_open_services` (#51's `bbsem_model_none.c` does not define it). PH06-J-MODEL02 must provide a Rules-only
definition returning `BBSEM_E_UNAVAILABLE` under `BBSEM_RULES_ONLY` (stub link verified), keep #51's Rules-only guards
in `bbsem_plat.c` / `bbsem_cli.c`, and rerun the Subtitle Rules-only gates on the consolidated head. **PR #82 is not
merged into Subtitle**; Rules-only integration proceeds without it.

## 8. Subtitle Studio handoff
- Transcript editing: edits keep word ids; manual emphasis/highlight/break overrides shown as overrides, survive Rules
  re-analysis; orphaned overrides reported, non-blocking.
- Independent controls: **Active Word** (template `states.active`) and **Semantic Emphasis** (`Style.highlight`:
  absent = template, null = off, value = colour). Coincidence: the active style shows while a word is spoken; its
  emphasis reappears after.
- Template/style: installed `bb.tpl.core` by exact version + content pin; missing → not installed (NOT_FOUND), altered →
  verification error (VERIFY); never substitute.
- Preview: `render_preview` via the host; surface BUSY / UNAVAILABLE / VERIFY.
- Export: SRT / ASS / VTT.
- SRT disclosure (L1, required in Editor and Export): "SRT keeps plain text only. Styling tags such as <b> are removed
  when an SRT file is imported, so formatting does not survive an SRT round trip. Use ASS to keep styling."
- Not in V1 UI: Semantic model provider.

## 9. Integration plan (finite)
1. Merge #51 (`9d3a2d7`) into `phase03/integration` (trial on `1b9270d`: 0 conflicts, 0 shared paths).
2. #53 independent (clean, no shared paths). Director/Agent streams: no shared paths with #51 (#67/#48 `src/ui`
   conflicts pre-exist on the baseline).
3. Post-merge: phase06-subtitle gates on the integration head (golden 18/18, Q7b/Q1c/SEM1–4, P01–P13) and this QA
   workflow retargeted only if DLL bytes change (then new immutable version + targeted delta QA).
4. C3 at the next validation-copy revision. #82 via PH06-J-MODEL02 (§7).

## 10. Gates still open (unchanged)
CR-002/N-12 combined acceptance, IR-01–IR-06 remainder, FriBidi licensing, production signing and runtime trust,
render@1, product acceptance, optional Semantic model (F2/F4/memory/quality/redistribution/activation), GPU.
