# PH08-ANL-I02 — contract proposals ANL-CR-01 / ANL-CR-02, revision 2 (NOT ADMITTED)

These proposals supersede the I01 text in `../anl-i01/CONTRACT_PROPOSALS.md`.

Nothing changes in `contracts/v1/**`, `include/bbf/**`, `BBF_CONTRACT_VERSION` or the domain/compat versions. No DocumentKind is added. Records are still carried by the admitted `document` entity (`domain.v1 DocumentData`, `doc_kind: "note"`).

The machine-readable proposals are:
- `schemas/performance_record.v1.schema.json` (ANL-CR-01)
- `schemas/analytics_findings.v1.schema.json` (ANL-CR-02)

Both are JSON Schema 2020-12. The validation fixtures are `examples/valid/*` and `examples/invalid/<name>.<storage reason>.json`.

The fixtures are checked in three ways:
1. `validate_examples.py` checks the schema layer (CI job `schema-fixtures`).
2. `test_storage_anl` AS-09 runs every record example through the real storage policy. Every invalid example must be refused with the reason in its file name. Cross-member identity rules that a schema cannot express are only in storage.
3. `test_anl_metrics` AM-08 compares `examples/valid/findings-cohort.json` byte for byte with the deterministic model output.

## ANL-CR-01 r2 — `blueberry.performance_record.v1`

Changes from r1 are in **bold**.

| Member | Rule | Enforced by |
|---|---|---|
| `doc_kind` | `"note"` (**no new DocumentKind**) | storage `analytics_record_shape` |
| `content_id` | the measured content item: **same workspace and brand** (another brand: FORBIDDEN); **live on create** | storage `analytics_content_*` |
| `body.content` | `{id = content_id, rev ≥ 1, sha256}`; **on create it must name a stored revision of that content item**; **immutable across revisions**, together with `content_id`, `doc_kind`, `schema` and `body.platform` (F08) | storage `analytics_identity`, `analytics_identity_immutable` |
| `schema` | **a document never changes into or out of this schema** | storage `analytics_schema_immutable` |
| `body.provenance` | `source = "manual_entry"`, `verified_by_user = true`, **`provider_fetched = false` required**; anything else is refused at storage (F02/F05) and, for history written before I02, excluded from every figure (METRIC_RULES R1) | storage `analytics_provenance`; model R1 |
| `body.metrics` | each `null` (not provided) or an integer `0..10¹²`; at least one integer | storage `analytics_metrics`; model R4/R6 |
| `body.publication.remote_media_id` | printable ASCII ≤ 128; **when several content items' selected records share one, none of them is counted** (F04) | model R3 |
| sync | **classified `local_only` by storage** (`bb_stg_anl.h`): written only in a never-linked workspace; never queued, linked, claimed or pushed (F01) | storage emission checkpoint (see `EMISSION_ADOPTION.md`) |
| record vs deliverable | **an observation, not a deliverable**: it neither demotes approved content nor is refused for scheduled/published content | storage policy |

Unknown members are still preserved byte for byte (example `record-limit-unknown-member.json`).

Open for admission (unchanged): a dedicated DocumentKind, a server `PublicationRef` link, and provider snapshots once DD-011 clears.

## ANL-CR-02 r2 — `blueberry.analytics_findings.v1`

Additive to r1. A consumer of r1 reads r2 unchanged.

- `method.inclusion`: rules R1, R3, R5 and R6 in words, and the counts they produced (`entries`, `counted`, `duplicate_entries`, `excluded_records`, `engagement_pooled`, `engagement_zero_reach`, `engagement_missing_part`).
- `findings[].comparison.cohort_members[]` (F07): the exact members a cohort median was taken over. Each member has `content_id`, `content_recorded_rev`, `content_recorded_sha256`, `content_head_rev`, `record_id`, `record_rev`, `record_sha256`, `value` and `post_age_days`. Members are ordered by content id, then record id. `comparison.cohort_median` is **`null`** when there are no members (never `0`).
- New kinds:
  - `duplicate_remote_media`: `remote_media_id`, `members[]` with the same identities, and a `treatment`.
  - `excluded_record`: the `record` (`id`, `rev`, `sha256`, `content_id`), a `reason` (`unfit` | `unverified` | `provider_fetched` | `unsupported_source`) and a `treatment`.
- `calculation.reason` may be `out_of_range` (R6).
- Findings are **never stored by the product**. A document carrying this schema is classified `local_only`, the same as a record.
