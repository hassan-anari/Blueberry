# J-MODEL handoff — PH06-J-MODEL01 Optional Semantic Model V1 closure

## PH06-J-MODEL-INT01 update (latest) — READY-FOR-SEMANTIC-FP32-ENGINEERING-PROMOTION
Candidate `integration/semantic-fp32-int01` = PR #82 (`2242120e` + records `a07ec4cf`) × promoted `phase03/integration`
`ac7f57bf`; executable `400f8436` (QA03 F2: explicit resource admission mandatory in product variants). Record:
`INTEGRATION_J_MODEL_INT01.md`; independent verdict (attributed, owner-supplied): `QA03_INDEPENDENT_VERDICT.md`; closure:
`CLOSURE_PLAN.md`. Engineering scope only; FP32 unavailable in product builds; not promoted; outstanding gates listed in
the record §7.

## PH06-J-MODEL03 update — READY-FOR-OPTIONAL-FP32-TARGETED-ACCEPTANCE
Owner policy: #69 comment 7593865922 / #82 comment 7593867189 (FP32 optional, Rules default, QA4 history FAIL kept,
absolute resource budget). Details: `J-MODEL03_CRITERIA.md` (declared `24fca13`, A1 `2242120`), `J-MODEL03_RESULTS.md`,
`FP32_INSTALL_HANDOFF.md`, `CLOSURE_PLAN.md`.
- Executable `2242120e`; FP32 run 48616018911 (job fp32 success, 26/26 J3 checks + Q1/Q2/I1 PASS on CI-W).
- FP32 services route, static CRT, no VC++ package: model peak 1 563.7 MiB (≤ 1 700), loaded 660.2 MiB (≤ 800), process
  peak 1 571.1 MiB (≤ 1 900), M4 1 749.1 MiB (≤ 2 100, CALCULATED, not measured); 8 w p50 14.4 ms, 220 w p50 365.3 ms; load 8.95 s,
  unload 26 ms; 20 cycles growth 3.4 MiB; cancel 0.1 ms; admission refusal E_NOMEM; explicit model never substituted.
- Quality: static FP32 vs frozen PyTorch reference max 5.2e-6 (115 cases); services = path route.
- Sizes: download 609 MB = 581 MiB (model 572.8 + runtime 8.2 MiB), installed 675 MB = 644 MiB (units corrected in PH06-J-MODEL-INT01); packaging byte-reproducible.
- Consolidation trial `ef6a5521` (#82 × promoted `8fbe9f6d`), branch `trial/ph06-j-model03-consolidation`, not for merge:
  phase06-subtitle run 48619578748 success (selftest 85/0, product host 14/0, semantic 24/0, N2, negative control).
- I2 ORT rebuild (47.6 min, no cache): not bit-identical (`ffdff52f…`); code/data sections and imports identical, `.rdata` +
  PE timestamp differ → pin the accepted artefact `5ce3f3fa…`.
- OPEN: physical RD-A/RD-B, human Persian quality, redistribution, production pins/signing/activation (D1–D6).

## PH06-J-MODEL02 update (latest) — FINAL-SEMANTIC-MODEL-ENGINEERING-CLOSURE
Details: `J-MODEL02_CRITERIA.md` (declared first, `3a87938`) and `J-MODEL02_RESULTS.md`.
- Final executable head `543908dc47a6a91df81079357c075c6f43fdbf55`; recorded static-CRT run 48593536597 (head `0e4746dc`).
- Decision 1 ORT format: NOT FEASIBLE (int8w bytes 386.3 MiB > 359.8 MiB cap); no candidate created.
- Decision 2 static-CRT ORT 1.32.0 (`5ce3f3fa…3794`, packaged as `bb_onnxruntime_mt.dll`): provenance PASS, closure PASS,
  Windows package admission PASS without VC++ package (O00–O04), official-vs-static bit-identical, F2 on static PASS
  (99.955 % / 99.688 %). Official ORT + VC++ package still refused by OD-7 (control). Redistribution open.
- Lifecycle: process policy 30 cycles PASS (second-half growth −0.7 MiB); lease 3.0 MiB; long soak NOT RUN.
- QA4: FAIL unchanged (int8w 2.77×/9.26×, peak 337 %; FP32 peak 479 %).
- #51×#82 consolidation: Rules-only `bbsem_model_open_services` stub added; plat.c/bbsem_cli.c blob-identical to #51
  `9d3a2d70`; Rules-only target links with no loader symbols; tests/parity/N2 PASS on Windows (run 48595760385).
- Next: owner decisions on QA4, static-CRT acceptance and redistribution. Do not re-run F2 or the static build.


**Status: READY-FOR-SEMANTIC-MODEL-TARGETED-ACCEPTANCE** (engineering evidence package; gate verdicts below, several
are FAIL/BLOCKED and are reported, not hidden). Draft PR #82 only: no merge, no activation, no public `semantic@1`,
no signing, no deployment, no weights committed or uploaded.

## Identity
- Branch `phase06/semantic-model`, Draft PR [#82](https://github.com/hassan-anari/Blueberry/pull/82), base `phase03/integration`
  (= Foundation 1.5.0 `c2572623458c30697067e02d8f22e0acbda2e91a`). Separate from the Rules adoption work (#68/#69 N1–N3).
- Checkpoints (all published through the GitHub API, fast-forward, remote tree verified equal to the local tree):
  `564271e` import of #52 @ `a308d232` (tree-identical `engines/semantic`, workflows, J-SEMANTIC docs; N1 file not carried) ·
  `29cd8b9` F2 criteria + candidates + CI · `75220dd` amendment A1 (C1 pin = x86_64 CI bytes; F2 dispatch-only) ·
  `5ba318a` Foundation services route + svcprobe · `2023e25` retention diagnosis modes (**final executable source**) ·
  later commits: documentation only.
- Git over HTTPS was not available to this agent (credentials reach only the GitHub API/MCP host).

## Frozen inputs
Foundation `c2572623`; Semantic #52 `a308d232`; accepted executable `48c12484`; QA #58 `0fc56e0b` (DELTA_REVIEW, run
48418243871); Issue #69; CR-002 IMPLEMENTATION_PLAN §4.6; OD-1…OD-12 with Amendments A–C.

## Documents
- `F2_CRITERIA.md` — design and gates declared before any recorded run (+ amendment A1, before any measurement).
- `RESULTS.md` — runs, identities, F2 table, runtime/memory, diagnosis, F4 route, package requirements, gate summary.

## Final delivery (summary; details and evidence in RESULTS.md)
- **Chosen candidate: C1 `int8w`** — weight-only INT8 (MatMulNBits 8-bit, block 32, FP32 compute),
  `a5dfc3e7695f2d881a6b9f4cd120717be32ea093c6ed70c9df0de4a9f2009e50`, 405 067 298 B.
- **Objective quality: PASS** on AMD EPYC 7763 (Zen 3) and Intel Xeon Platinum 8573C (Emerald Rapids): highlight
  99.955 %, strict top-1 99.688 % on both (run 48562110849). C2 `int8pc` FAIL on both. FP32 reference policy, corpus,
  thresholds unchanged; no tie band; no training.
- **Runtime/memory: FAIL against QA4 as declared** — int8w is 2.9–3.1× Tract on 8 words (needs ≥ 10×) and peaks at
  1 104 MiB (337 % of Tract); FP32 passes speed but peaks at 1 570 MiB. 424 MiB INT8 peak = 172 MiB verified buffer +
  ~250 MiB session build; the only F10-safe reduction found (−34 %) needs a new ORT-format artefact (owner decision).
  Retention: per-cycle onnxruntime.dll unload causes the bimodal 30–80 MiB block; a process-pinned runtime
  (`unload_policy: process`) removes it (small drift, long soak NOT RUN).
- **Runtime trust (F4): adopted** in the private component (exact model pin + `runtime_acquire`), proven through the real
  PM/gate/host: fake 17/17 on Linux and Windows, real ORT 5/5 on Linux. **Windows real-runtime route BLOCKED** by the
  OD-4 (shared VC++ runtime package) × OD-7 (no System32 shadowing) conflict on machines with the VC++ runtime installed.
- Rules default, manual overrides, projection digest v2, private architecture and product refusal preserved.

## Remaining genuine blockers (owner)
1. QA4 speed and footprint for the only F2-passing candidate (int8w); no INT8 artefact passes both quality and QA4.
   Options for the owner, not started: accept FP32 (quality reference; speed PASS; 649 MB / 1.57 GiB peak),
   an ORT-format/other artefact with re-measured quality, or revised resource criteria (not proposed here).
2. OD-4 × OD-7 VC++ runtime packaging on Windows (static-CRT ORT build, OD-7 exception, or F15 reversal).
3. Production pin for the chosen variant (engineering-only today), model/runtime/VC++ redistribution (G11/D3),
   human Persian semantic quality, physical-machine benchmark, signing, activation — all open, not engineering gates.

## Exact next action
Independent targeted acceptance of: F2 run 48562110849 (+ criteria commit `29cd8b9`), runtime runs 48563422867 /
48570578348, final component CI on `2023e25` (phase06-semantic, see below); owner decisions on blockers 1–3.

## Final component CI on the final executable source
- `phase06-semantic` (J02 author workflow, unchanged) dispatched on `2023e25`: run
  [48574247578](https://github.com/hassan-anari/Blueberry/actions/runs/48574247578) **SUCCESS** (convert 149250341604,
  Windows 149251521570: component tests, Rules-only, tokenizer/model parity, lifecycle, bundle negatives N1–N4, real PM,
  offline/clean). Artifacts: engineering 16421120728 `sha256:87145ff3…f396`, evidence 16420567158 `sha256:155abf31…87a8`,
  runtime 16420438605 `sha256:a8e022ad…3829`, refs 16418632091 `sha256:68b702a9…bc685`.
- `phase06-semantic-model-runtime` on `2023e25`: run 48570578348 SUCCESS (jobs; the Windows real-ORT route records the
  OD-4×OD-7 refusal as evidence).

## Checkpoint log
- CP0 `564271e` import; CP1 `29cd8b9` (run 48560587453 stopped in convert: C1 pin, nothing measured);
  CP2 `75220dd` A1 + dispatch-only (F2 run 48562110849); CP3 `5ba318a` services route (runtime run 48563422867);
  CP4 `2023e25` retention modes (runtime run 48570578348; component CI 48574247578).
- LOCAL (linux-aarch64 Neoverse-V2 sandbox, development only): FP32/INT8 pins reproduce; C1 bytes differ on aarch64
  (`2f995f7f…5599`, MatMulNBits quantiser is host-dependent), C2 equal; pipeline smoke on ≤ 3 cases (not a
  measurement, not used for choice); svcprobe fake 17/17 and real ORT 5/5; memory probe numbers consistent with CI.
