# J-SEMANTIC handoff — PH06-J01

Status: IN PROGRESS (checkpoint 0, plan only, unverified).

## Frozen inputs
- Accepted baseline: `001b5419ecad1b202c7d56b09a9263e18f31ed44`
- Branch: `phase06/semantic`; Draft PR base `phase03/integration`
- Feasibility PR #8 final HEAD `62cd866b592a4f49ebb7b83bdc9583dce03d8d0a`; tested executable `9cceb5dea7b0da5ddbd0b10956ed58e78a5429a7`
- Windows evidence run 47663681173
- ShenavaSanj model revision `c1f2c771b50e3febf38c095d2c2093063128e195`

## Plan
J1 interface → J2 Rules → J4 tokenizer parity → J3 ShenavaSanj (Tract) → J5 overrides → J7 lifecycle → J6 Tract vs ORT → J8 packaging → J9 Windows CI.

## Completed
- Branch created from baseline; docs directory initialised.

## Next action
Recover feasibility semantic source (spikes/subtitle_intelligence/src/semantic.c, engines/shenavasanj_tract, ci/tokenizer_parity.py, shenavasanj/PIN.txt) and record pins.
