# PH06-SEM-ACT01 / ACT02 — Results: activation regressions closed

> **Superseded for the current state by PH06-SEM-ACT03** (`../act03/ACT03_RESULTS.md`): executable `8c480f4a`, verdict
> SEMANTIC-ENGINEERING-ACTIVATION-COMPLETE (real Option A provider path, RA02 integration, L2 mechanics, owner decision
> package). Everything below is the ACT02 record, kept unchanged.

**Verdict: SEMANTIC-ACTIVATION-REGRESSIONS-CLOSED** (engineering trust, targeted acceptance). Not admitted, not
promoted, not signed, not published, not merged. ACT01 acceptance stays an owner decision.

| | SHA |
|---|---|
| Promoted baseline (not reopened) | `c0de64948a03d074f7ad5817adcf0e39ba2f88e2` |
| ACT01 executable that failed (input) | `8e680fb89f901bc0381eb3042f233f2ce14cbaca` |
| **ACT02 executable (head-exact CI below)** | **`63bb0b5fa400a047d3187750744c51e6e3d10b66`** |
| Records | the commit that adds this file (docs only, `[skip ci]`); see the Draft PR |

Record recovery: the previous agent's reported unpushed local documents were **not** available in this session; they
are not claimed as recovered. Recovered from the persistent workspace: only two uncommitted code edits
(`bbsem_install.c`, `sem_act_probe.c`), reviewed, completed and committed in ACT02. `SEMANTIC_ACQUISITION.md`,
`RA_SEMANTIC_INTEGRATION.md`, `PHYSICAL_AND_PERSIAN_ACCEPTANCE_PROCEDURE.md` and this file are **reconstructions** from
the committed implementation and CI evidence.

## B1 — Subtitle Studio regression (run 49035165554)

- Symptom: U023 `control not found: Import sample transcript`; U024–U028 FAIL (no project); ASan SEGV at `0x100`
  (U030 read `d->w[2]` of an empty document); Windows same, exit 139.
- Reproduction with SS_DEBUG (debug branch `ci/act02-b1-ssdebug-repro` = `8e680fb` + `SS_DEBUG=1` only, run
  **49037203020**): the tree's node 64 was role TEXT, name "Semantic emphasis model", rect `1250,841 212x36` — the
  exact rect of the Import sample button (screenshot SS03b); the real card row was node 72 at y 1299.
- Root cause: `bb_semopt_card` annotated its state row with `bb_a11y(sh, 0, …)`; id 0 means cui `last_id`, and the row's
  icon/text/badge carry no id, so the note renamed the last control with an id — the Import card's "Import sample
  transcript" button. Layout and pixels were unchanged; only the accessibility tree lost the control.
- Fix (commits `2ea0ee8`, `0098e2b`, `957a90d` — one change pushed in three parts —, comments `2a5ec26`, U119 page `63bb0b5`): the row gets its own id (`sem-model-row`) and is annotated
  by that id; Optional card stays below the Import card, collapsed by default. Tests: **U022f** (new) proves the model
  row and the Import sample button are different nodes and the row is one line; **U029z** stops with an explicit FAIL
  instead of dereferencing an empty document; U028 guarded on `ncues`; U119 now reads the card on the page that draws
  it (Projects, SUB-01) and **U119d** keeps the pre-ACT01 Studio inspector assertion (model row shown UNAVAILABLE,
  never enabled). No assertion removed or weakened, no control hidden, accessibility coverage increased.

## B2 — Windows process-lifetime runtime removal (run 49035140741, job 150828087424)

- Finding: the old R21 "restart" was `bbf_host_free` in the **same process**. Leases were 0, but `bb_onnxruntime_mt.dll`
  stays mapped for the process lifetime (`host_interop_free`), so `pkg_removal_finish` could not delete the files; the
  package manager had already **committed** the removal (version unregistered) and returned `BBF_E_BUSY` "retried at
  the next start". The fixture was not a fresh process and never exercised the open-time recovery.
- Fix: `bbsem_install_remove` tells the two `BBF_E_BUSY` outcomes apart from the registry (still active → "remove again
  after a restart"; committed, files mapped → "deleted when Blueberry next starts"), clears its message on entry. Probe:
  R21 asserts the committed in-process state (leases 0, DLL mapped, not active, store dir present); R22 writes a
  hand-off; a **separate process** `sem_act_probe real-restart` asserts R30 different pid and no runtime DLL mapped,
  R31 removal pending on disk, R32 package-manager recovery report "completed removal of
  runtime.semantic-ort@1.32.0-bb.2" and store dir gone, R33 nothing installed/active/leased, further removal BBF_OK.
  Package leases and runtime trust unchanged.

## E — Targeted acceptance on `63bb0b5f` (head-exact)

| Suite | Run | Result |
|---|---|---|
| Semantic activation unit (Linux, Windows) | 49038966217 | 17/0, 17/0 |
| Semantic activation host (Linux, Windows) | 49038966217 | 12/0, 12/0 |
| Windows real runtime + removal | 49038966217 | real 10/0; real-restart (fresh process) 4/0; `exit unit=0 host=0 real=0 restart=0` |
| ACT01 restricted artifact + cache boundary | 49038966217 | artifact scan 17 files, 51 restricted digests, 0 hits; workflow check 0 findings; custody audit 0 findings |
| Subtitle Studio functional, Linux ASan+UBSan+LSan | 49038912985 | 270 passed, 0 failed; asan 0, ubsan 0, lsan 0 |
| Subtitle Studio functional, Windows real host | 49038912985 | 264 passed, 0 failed; suite/compare/smoke success |
| Real Windows UI | 49038912985 | 26 real Win32 captures (EN/FA × Light/Dark × 1600×1000 / 1280×800 collapsed / 1280×720) + 4 UIA walks |
| Subtitle Studio restricted boundary | 49038912985 | success |
| Native contract guard (contracts-v1) | 49038906700 | success |

Artifacts (SHA-256 of the downloaded zip): act01-evidence-windows `f8f04e98…ae8e`, act01-evidence-linux `0b779c81…199f`,
act01-evidence-boundary `70caad04…63d1`, studio sanitizers `8ce68619…343c`, studio Windows evidence `d6e4bc2e…103d`.
Intermediate runs (superseded, not acceptance): 49037374432 (B2 first green), 49037819508 (B1 fixed, U119 page defect
found), 49037659674, 49037807153.

Not run (out of scope by instruction): model benchmarks, full integration matrix, unrelated QA. No model weights in
GitHub or CI. **Historical QA4 stays FAIL; M4 1 752.0 MiB stays calculated.**

## Remaining dependencies and decisions

- RA: wiring to BB-CORE-RA01 waits for its acceptance and D-1…D-3 (`RA_SEMANTIC_INTEGRATION.md`); hook absent today.
- Admission: Option A preferred (`SEMANTIC_ADMISSION_PROPOSAL.md` §0). Trust: L2 preferred
  (`SEMANTIC_TRUST_CEREMONY_PROPOSAL.md` §0). Engine signing plan: `BB_SUBTITLE_ENGINE_SIGNING_PLAN.md`.
- Owner gates still closed: E1 keys/ceremony, E2 trust roots, E3 admission, E4 activation, E5 release, C1–C3, #105
  A1–A10 physical, B1 Persian review.
