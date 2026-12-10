# Finite closure plan — #52, #58, #69, #82 (PH06-J-MODEL03 E)

No merge, activation or shared-baseline change is performed by this plan; each step names its owner decision.

| # | Item | State now | Finite exit | Owner decision / action |
|---|---|---|---|---|
| #52 | PR PH06-J01 Semantic engine (`a308d232`, draft) | Rules-only adopted via #51 → promoted `8fbe9f6d`; model path carried by #82 | close as **superseded**: Rules part promoted, model part continued in #82 | Close #52 with a pointer to `8fbe9f6d` (Rules) and #82 (model); no merge |
| #58 | PR PH06-J-QA01 independent QA (`0fc56e0b`, draft) | QA of #52 complete (DELTA_REVIEW, run 48418243871); human Persian quality open | close after the **human Persian quality** record is filed (owner/linguist review of FP32 outputs on the frozen corpus) | Owner names reviewer; QA files the review, then close #58 |
| #69 | Issue: Semantic adoption | N1–N3 done (`8fbe9f6d`); FP32 policy recorded (comment 7593865922) | close when (a) FP32 targeted acceptance is accepted or rejected and (b) the model's gated status is recorded in the product | Owner accepts/rejects J-MODEL03 evidence; physical gates scheduled |
| #82 | PR optional model (draft, do not merge) | READY-FOR-OPTIONAL-FP32-TARGETED-ACCEPTANCE | **Either** owner acceptance → a separate integration PR (below) **or** rejection → close #82 keeping evidence | Owner decisions D1–D6 |

## Integration path after acceptance (not started)
1. New integration branch from the then-current promoted baseline; apply the trial consolidation recipe
   (`trial/ph06-j-model03-consolidation`, `ef6a5521`): `engines/semantic` from #82, Rules-only files blob-identical
   to the promoted tree, `bbs_semantic_rules` unchanged (model still `E_UNAVAILABLE` inside bb.subtitle).
2. Product composition gets the services route only behind the activation switch (product build keeps refusing until
   D6); Studio implements the handoff (`FP32_INSTALL_HANDOFF.md`) in its own PR.
3. Independent QA of the integration PR; then owner activation decision.

## Remaining owner decisions (finite)
- **D1** Accept the absolute budget evidence (M1 1 563.7 / M3 1 571.1 MiB on CI-W) as the FP32 engineering result.
- **D2** Physical acceptance: run J-MODEL03 `j3` on RD-A (8 GB) and RD-B; owner-run, reported as found.
- **D3** Redistribution: model weights (G11, upstream Apache-2.0, training-data rights unverified) and static MSVC
  runtime terms.
- **D4** Production pins: one signed build of `bbss_ort.dll` + `bb_onnxruntime_mt.dll` (plugin rebuilds are not
  byte-reproducible; ORT rebuild I2 differs only in `.rdata` + timestamp) — or authorise a `/Brepro` deterministic rebuild as a new identity and the model package manifest.
- **D5** Human Persian quality acceptance (#58).
- **D6** Signing, production trust, activation, public capability (none authorised).
