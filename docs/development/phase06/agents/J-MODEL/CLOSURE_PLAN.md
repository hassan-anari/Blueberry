# Finite closure plan — #52, #58, #69, #82 (updated PH06-J-MODEL-INT01; executed at promotion, see `PROMOTION_J_MODEL_INT01.md`)

No merge, activation or shared-baseline change is performed by this plan. Each exit names the event that closes the
item; nothing closes on author verification alone. Independent QA records stay separately attributed
(`QA03_INDEPENDENT_VERDICT.md`, #57, #58).

| # | Item | State now | Finite exit | Action at exit |
|---|---|---|---|---|
| #52 | PR PH06-J01 Semantic engine (`a308d232`, draft) | Rules part promoted (`8fbe9f6d` ⊂ `ac7f57bf`); model part carried by #82 and consolidated in `integration/semantic-fp32-int01` | **at INT01 promotion**: close as superseded, no merge | Comment: Rules → `8fbe9f6d`, model → #82 / INT01 promotion commit; close |
| #82 | PR optional model (draft, do not merge) | independent QA03: accepted for the CI-establishable engineering scope only; consolidated as INT01 candidate (`400f8436` executable) | **at INT01 promotion**: close as integrated via the promotion commit, no direct merge; evidence and tags kept | Comment with promotion SHA, identities (§4 of `INTEGRATION_J_MODEL_INT01.md`), open gates; close |
| #58 | PR PH06-J-QA01/QA02 independent QA of #52 (`0fc56e0b`, draft) | QA of #52 complete (DELTA_REVIEW, run 48418243871). Human Persian quality not yet filed | **when the human Persian quality record is filed** by the owner-named reviewer (frozen corpus, FP32 outputs) — independent of promotion | QA files the record on its own branch; close #58 (no merge) |
| #69 | Issue: Semantic adoption | N1–N3 done; FP32 policy recorded (7593865922); FP32 engineering accepted (QA03) | **finite**: close when (a) INT01 is promoted and (b) the remaining product gates are moved to a product-activation tracking issue (physical 8 GB, cold load, peak commit, measured full-app concurrency, installation peak, uninstall, offline, human quality, licensing/redistribution, signing/trust, activation) | Owner opens the activation tracking issue (or approves the author opening it); #69 closes with pointers; FP32 stays unavailable |

## Order
1. Owner approves the scoped promotion of `integration/semantic-fp32-int01` (records head; executable `400f8436`).
2. Promotion into `phase03/integration` (re-verify the baseline is still `ac7f57bf`; else re-run the consolidation and §3 CI).
3. Close #52 and #82 (superseded / integrated) with the promotion SHA.
4. Open the product-activation tracking issue for the outstanding gates; close #69 with pointers.
5. #58 closes independently when the human Persian quality record is filed.

## Remaining owner decisions (finite)
- **D1** Done by QA03 for the engineering scope (CI evidence accepted); physical gates remain.
- **D2** Physical acceptance on RD-A (8 GB) and RD-B: J3 harness + cold load, peak commit, full-app concurrency,
  installation peak, uninstall, offline — owner-run, reported as found.
- **D3** Redistribution: model weights (G11, upstream Apache-2.0, training-data rights unverified) and static MSVC runtime.
- **D4** **PINNED (owner, PH06-SEM-INT06, 2026-12-12; engineering identity only)**: plugin `bbss_ort.dll`
  `2b90e559…1b00`, runtime `bb_onnxruntime_mt.dll` `67beeb1e…1b11e` (`/Brepro` rebuild, new identity, PR #131),
  `runtime.semantic-ort` 1.32.0-bb.2 manifest `83129ba3…630d` (TEST trust; PH06-SEM-INT07 corrected identity of the same
  DLLs, draft 479658993; 1.32.0-bb.1 `da8b6079…` superseded, not PM-installable), model content pin `189cd1a5…f3e6c2`
  unchanged (`D4_PIN_DECISION.md`, `bbsem_pins.h`). The historical example identities (`e9cb84df…b3ca`,
  `5ce3f3fa…3794`) are unrecoverable and never substituted. Still OPEN under D4/D6: the production-signed runtime
  manifest and the production model package (new identities).
- **D5** Human Persian quality acceptance (#58).
- **D6** Signing, production trust, activation, public capability (none authorised).
