# PH03-W05-I01 — finite admission proposal (NOT ADOPTED)

Status: proposal for the contract owner. Nothing here changes `contracts/v1`, `BBF_CONTRACT_VERSION`, any admitted
native signature, storage schema or migration. The implementation uses only admitted representations; this document
records (a) the member shapes it writes inside admitted *open* sections and (b) the gaps it found, each with a closure
condition, so that the shapes can be admitted (or corrected) explicitly instead of silently becoming a second schema.

## 1. What is admitted and used unchanged

| Representation | Source | Use in W05 |
|---|---|---|
| `brand` entity, `BrandData {name, locale, archived_at}` | domain.v1, native 1.4.0 `bbf_entity_get_json` | read only (title, profile language). Rename not admitted (OD-7). |
| `brand_profile` entity, singleton, id == brand_id | domain.v1 `BrandProfileData`, SPEC §scope | created on first save (`bbf_entity_create`), updated with exact base (`bbf_entity_update(base_rev, base_sha256)`), history (`bbf_entity_history_json`) |
| `pillars[] {id, name, weight 0..100}` (closed, additionalProperties false) | domain.v1 | written exactly; no extra member |
| `content_item.pillar_id` | domain.v1 | read: "plan" share per pillar on BRAND-01 |
| authority `write` for every non-brand kind, `manage_brand` for `brand` | `bb_stg_entity_write` / roles.v1 | unchanged; storage is the gate |

## 2. Proposed member shapes inside the admitted open sections (P-1)

Sections are typed `object` / `array of object (maxProperties 64)`; the contract leaves their members to "Phase 03
brand features". W05 writes only the members below. Empty values are omitted. Readers keep unknown members: an
edit of one section rewrites only that section, and inside an edited object or list item (matched by `id`) every
unknown key is kept.

```
summary                 string  <= 2000 cp in this editor (LongText 65536 admitted; longer stored text = read-only)
extensions.identity     { tagline <= 200, industry <= 200, website <= 200 }            (all optional strings)
goals[] (<= 20, order = rank)
                        { id uuid, title 1..200 (required), kpi <= 200, target <= 200, due "YYYY-MM-DD" }
audience[] (<= 20)      { id uuid, name 1..200 (required), description <= 2000, channel <= 200, objection <= 2000 }
voice                   { tone <= 200, traits [<= 12 strings <= 40 cp], sample <= 2000, prohibited <= 2000 }
visual_kit              { colors [<= 8 "#RRGGBB"], font <= 200, subtitle_preset <= 200, logo_note <= 200 }
products[] (<= 100)     { id uuid, kind "product"|"service"|"offer" (required), name 1..200 (required),
                          description <= 2000, price <= 200 (display text), cta <= 200, valid_until "YYYY-MM-DD" }
constraints             { filming_hours_max int 0..24, travel_days_max int 0..31, blocked_dates <= 2000,
                          budget { amount int 0..999999999999999, currency "IRT"|"IRR"|"USD"|"EUR",
                                   period "week"|"month"|"quarter"|"year" }, notes <= 2000 }
equipment[]             not written (BRAND-02); kept verbatim
```

Validation is enforced by the UI model before storage (`bb_brand_validate`); storage itself validates only identity,
scope and size for `brand_profile` (unchanged). Closure: contract owner admits P-1 as `BrandProfileData` member schemas
(coordinated minor) or returns corrections; W05 then aligns `bb_brand.c`. Until then P-1 is an engineering shape.

## 3. Gaps found (finite, each with a closure condition)

| # | Gap | Current behaviour (truthful) | Closure condition |
|---|---|---|---|
| G-1 | Pillar *role* (Inspire / Educate / Connect / Trust in the design) has no place: `pillars[]` is closed | not stored; the editor says so | contract owner adds `role` to the pillar item, or moves roles to `extensions` |
| G-2 | Spec "Read-only for Contributor role" vs roles.v1: Contributor (= editor, OD-PO-01) has `write`, storage gates `brand_profile` by `write` | editors can save the profile; viewer / reviewer / unknown authority are refused (tested) and the page turns read-only | owner decides: storage gate `manage_brand` for `brand_profile` (policy change) or spec text corrected |
| G-3 | No admitted UI read of the store's authority (N-12 `bbf_store_get_authority` is an unadmitted engineering candidate, PR #108) | read-only is derived from the storage refusal of a write, not shown before the first attempt | N-12 admitted in the coordinated 1.6.0 change; BRAND-01 then shows read-only up front |
| G-4 | Brand rename (OD-7) and brand language change | brand name / language shown read-only | OD-7 amendment |
| G-5 | Website-assisted facts with per-fact approval (BB-BRAND-002), Agent consistency review (proposal badge) | disabled with reason; nothing fetched or proposed | provider / Agent bridge admission (PH04) and BRAND-03 memory |
| G-6 | Equipment & crew (onboarding step 9) belongs to BRAND-02 | step shown, skipped with reason; `equipment[]` preserved | BRAND-02 workstream |
| G-7 | AUTH-03 "create workspace → AUTH-04" automatic handoff | AUTH-04 is entered from BRAND-01's empty state and finishes on BRAND-01; AUTH-03 unchanged | AUTH-03 owner adds the entry once workspace_ops create returns the new scope |
