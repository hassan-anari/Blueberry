# PH08-ANL-I01 — contract proposals (NOT ADMITTED)

Nothing in `contracts/v1/**`, the public headers or the native contract version changed. The slice stores its data in
the already admitted `document` entity (domain.v1 `DocumentData`, `doc_kind: "note"`) of the content item it measures.
The two schemas below are proposals for the coordinated contract change; until they are admitted, records are written
only in never-linked local workspaces (linked workspaces: read only with the reason), exactly as PUB-CR-01 does.

## ANL-CR-01 — `blueberry.performance_record.v1` (DocumentData.body)

One observation snapshot of one content item, entered and confirmed by the user.

| Member | Type | Rule |
|---|---|---|
| `platform` | `"instagram"` | V1 only |
| `content` | `{id, rev, sha256}` | the exact content revision the record was entered against; set on create, immutable |
| `period` | `{start, end, inclusive: true}` | calendar dates `YYYY-MM-DD`, `start <= end` |
| `observed_on` | date | `>= period.end`, not in the future at entry |
| `publication` | `{published_on: date|null, remote_media_id: string(<=128, printable ASCII)|null, user_provided: true}` | as the user knows them; never looked up |
| `provenance` | `{source: "manual_entry", verified_by_user: true, reference: string(<=500 cp)|null, entered_at: ISO|null, provider_fetched: false}` | a record without `verified_by_user` is refused |
| `metrics` | `{views, reach, likes, comments, shares, saves, profile_visits, follows}` each integer `0..10^12` or `null` | `null` = not provided, never 0; at least one value |

Revisions are ordinary entity updates bound to the exact base (rev + sha256); storage history keeps earlier revisions.
Unknown members are preserved byte for byte on write.

Open questions for admission: a dedicated `DocumentKind` (e.g. `performance_record`) instead of `note`; a server-side
`PublicationRef` link once Phase 07 publication records exist; provider snapshots (`source: "instagram_insights"`) with
their own provenance when DD-011 clears.

## ANL-CR-02 — `blueberry.analytics_findings.v1` (interchange, clipboard / later agent input)

Produced by ANL-03 "Copy findings" (`bb_anl_findings_json`). Deterministic for the same records and range.

- `scope {workspace_id, brand_id}`, `range {from, to, inclusive, selection}`
- `method {metric, cohort, age_tolerance_days, min_cohort, above_ratio, below_ratio, engagement_rate, missing,
  data_source, caveat}` — the calculation definitions every figure follows
- `findings[]` — `kind` (`above_cohort`, `below_cohort`, `small_cohort`, `no_published`, `rate_unavailable`,
  `identity_drift`, `no_record`), the `content` identity (recorded rev/sha256 and head rev), the `record` identity
  (id, rev, sha256, period, observed_on, post age), the comparison (value, cohort n, cohort median, ratio or null) or the
  unavailable calculation with its reason, and `caveat: "observational; not a causal conclusion"`
- `not_available[]` — the gated capabilities

It is the intended input for `analytics.summarize` / `plan.propose_adaptive` (TOOL_MATRIX #50/#51) once those Phase 08
operations are admitted; this slice exposes no agent tool.
