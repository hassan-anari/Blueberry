# PH08-ANL-I02 — Analytics inclusion and arithmetic rules

These rules are normative for `src/ui/bb_analytics.c` (`bb_anl_select`, `bb_anl_compare`, `bb_anl_cohort_members`,
`bb_anl_findings`, `bb_anl_findings_json`). They are checked by `tests/ui/test_anl_metrics.c` (AM-01..AM-08) and by
`tests/ui/test_ui_analytics.c` (ANL-T01..T11, unchanged foundation).
Every figure is observational. No rule infers a cause, fetches a value or fills a gap.

## Order of application

| # | Rule | Applies to | Finding (ANL-CR-02 `kind`) | Closes |
|---|---|---|---|---|
| R1 | **Provenance.** A record counts only if `provenance.source == "manual_entry"`, `verified_by_user == true` and `provider_fetched == false`. A record with an unreadable stored member is not counted either. The first failed condition names the reason: `unsupported_source`, `provider_fetched` (also when the flag is absent), `unverified`, `unfit`. | every figure | `excluded_record` (one per record: id, rev, sha256, content id, reason) | F05 |
| R2 | **Range.** For each live content item of the scope, take the latest eligible record whose period lies **entirely** inside `[from, to]` (inclusive). "Latest" is observed date, then period end, then revision, then id. Periods that cross a boundary are excluded and counted. | entries | `no_record` (count) | I01 |
| R3 | **Remote identity.** If the selected records of two or more content items name the same `remote_media_id`, all entries of the group are **not counted**. No member is preferred, because no stored fact says which binding is right. Snapshots of one content item that share an id are not duplicates. | totals, medians, pooled rate, cohorts (as subject and as member) | `duplicate_remote_media` (one per group: the id and every member's identities) | F04 |
| R4 | **Missing.** A metric that was not provided (`null`) is left out of its total, median and pool, and the figure states `n of N`. An observed `0` is a value. A figure with no contributor is unavailable (`—` on screen, `null` in JSON), never `0`. | totals, medians, cohort median, comparison ratio | — | F06 |
| R5 | **Pooled engagement.** `Σ(likes + comments + shares + saves) / Σ reach` runs over counted entries whose own rate is **defined**: every part is provided and reach > 0. Reach 0 (undefined rate) and missing parts are excluded and counted separately (`engagement_zero_reach`, `engagement_missing_part`). If only zero-reach entries remain, the pool is unavailable (zero denominator). | pooled rate | `rate_unavailable` per entry | F03 |
| R6 | **Arithmetic range.** All arithmetic uses integers. Every sum is checked. A parts-per-million ratio (`ppm`) is `floor((a·10⁶ + ⌊b/2⌋) / b)` (round half up), computed exactly in portable 128-bit arithmetic (`u128` multiply and long division; no `__int128`, no floating point). If a sum or result does not fit in int64, it is **unavailable** (`BB_ANL_R_OVERFLOW` / `BB_ANL_K_OVERFLOW`). It is never clipped, wrapped or shown as negative. Display rounding (`%`, `x`) uses no intermediate addition, so it cannot overflow. | every figure | `rate_unavailable` with reason `out_of_range` | F06 |
| R7 | **Cohort.** The cohort is the other counted entries of the same format that have a publication date, a post age at observation within ±3 days, and the metric reported. The ratio needs at least 3 members and a non-zero median. Members are listed in the order content id, then record id. | comparisons | `above_cohort` / `below_cohort` / `small_cohort` with `cohort_members` | F07 |

## Supported range

Each metric is an integer `0 … 10¹²` (storage refuses anything else, `analytics_metrics`). Inside that range:

- **Single-record rates** are always exact: the numerator is at most 4·10¹², the result at most 4·10¹⁸ ppm.
- **Pooled rates** are exact until the summed numerator exceeds 9.22·10¹⁸, which takes more than 2.3 million records at the maximum. Beyond that point R6 reports them unavailable.
- I01 refused any numerator above 4·10¹² in `bb_anl_ppm` and showed the resulting `-1` as a value. AM-04 checks the case of 600 records at the limit: the pool is `2.4·10¹⁵ / 600`, which gives 4·10¹⁸ ppm exactly.
- **Cohort ratios** use `2·value / median×2`, both at most 2·10¹², so they are always exact.

## Exact identities in findings (F07)

Every comparison finding carries the subject's `content` (`id`, `recorded_rev`, `recorded_sha256`, `head_rev`) and `record` (`id`, `rev`, `sha256`, period, observed date, post age). It also carries `comparison.cohort_members[]`, one entry per member the median was taken over: `content_id`, `content_recorded_rev`, `content_recorded_sha256`, `content_head_rev`, `record_id`, `record_rev`, `record_sha256`, `value` and `post_age_days`. Duplicate groups list the same identities in `members[]`.

## Determinism

The same records, in any input order, give a byte-identical `blueberry.analytics_findings.v1` document (AM-07). The example `examples/valid/findings-cohort.json` is the exact output of AM-06, and the test compares against it (AM-08).
