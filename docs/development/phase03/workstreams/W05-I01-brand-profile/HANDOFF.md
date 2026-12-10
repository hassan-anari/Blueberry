# PH03-W05-I01 — Brand Profile and Strategy (BRAND-01, AUTH-04 entry) — HANDOFF

Branch `phase03/brand-profile-w05`, Draft PR (do not merge). Base: promoted `phase03/integration`
`d16969a004430fc753ccf3b46e1718fb75f12ea0`. Inputs: BRAND-01 / AUTH-04 layouts, prototype `02-access-brand.mjs`,
SCREEN_SPECIFICATIONS.md (BRAND-01, AUTH-04), DESIGN_TOKENS.json, BB-UX01 PR #106 (S-01..S-14 shared findings; BRAND-01
and AUTH-04 were "not implemented" there).

Boundaries: no contract admission (BBF_CONTRACT_VERSION and every admitted signature unchanged), no provider/engine
activation, no merge, signing or deployment. Website-assisted profile, live Agent proposals, team operations
(BRAND-04) and Resources (BRAND-02) stay truthfully unavailable.

## Inspection result (contracts and storage, before implementation)
- `brand` entity (domain.v1 BrandData: name, locale, archived_at) — admitted; brand rename is NOT admitted (OD-7), so the
  brand name is shown read-only.
- `brand_profile` entity (domain.v1 BrandProfileData, singleton id == brand_id) — admitted in native contract 1.4.0/1.5.0
  through `bbf_entity_create/update/get/history_json` with exact base (rev + sha256). Sections summary, audience, goals,
  voice, visual_kit, pillars (closed shape id/name/weight 0..100), products, equipment, constraints, extensions exist;
  the member shapes inside the open sections are "owned by Phase 03 brand features".
- No new entity kind, schema or public native function is needed. The member shapes this workstream writes inside the
  admitted open sections are recorded as a finite proposal (ADMISSION_PROPOSAL.md), not adopted as contract.

## Plan (finite)
| Step | Scope | State |
|---|---|---|
| A | Plan + inspection record, Draft PR | checkpoint 1 |
| B | `bb_brand` model: parse/validate/build BrandProfileData sections (unknown members preserved), exact-base save, history | pending |
| C | BRAND-01 page (Overview + 8 section tabs), pillar allocation warning, editing, refusals | pending |
| D | AUTH-04 manual onboarding entry/handoff on the same model | pending |
| E | Tests: persistence/restart, multiple brands, stale base, unauthorized write, invalid values; Windows captures | pending |
| F | CI workflow (separate runnable + evidence artifacts), records, READY | pending |
