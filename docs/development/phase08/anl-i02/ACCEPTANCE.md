# PH08-ANL-I02 — closure matrix (self-verification)

Executable source: `cb8bfb7cf2529335a8d3d8e30de83ab24e37158b`, on promoted baseline `3c5b00ea` (forward-integration merge `f33913d`).

Every metric value in the tests is a SYNTHETIC, labelled fixture. Nothing is fetched and no provider is called.

## Findings closed

| Finding | Required | Change | Evidence (suite: cases) | Negative control (fix disabled, tests unchanged) |
|---|---|---|---|---|
| **F01** sync (ADMISSION04 AN-D1) | Records and unadmitted findings stay local-only across linking, reconnecting, restarting and push generation. Use the canonical storage boundary, with no competing outbox filter. | `src/storage/bb_stg_anl.{h,c}`: module classification `BB_STG_ANL_LOCAL_ONLY_SQL` (record and findings schemas) plus one fail-closed checkpoint `bb_stg_anl_emission_check`, called by `bb_sync_link` (refused while a live record exists), `bb_sync_resume`, `bb_sync_push_begin` and `bbf_outbox_claim` (refused while a held op exists). No claim/push/link query is changed. See `EMISSION_ADOPTION.md` for the exact adoption of the storage-owned filter. Also fixes a pre-existing double `sqlite3_finalize` on the link refusal path (same hunk as PUB-INT01). | `test_storage_anl`: AS-01 (link refused, nothing queued; after removal, link succeeds and no op, payload or schema of a record or findings document is queued or pushed), AS-03 (restart), AS-04 (a pre-I02 op is held at push, claim and resume, kept, and survives restart) | AS-01/03/04 fail (link succeeds with the record queued, push sends it) |
| **F02** authority and provenance at the service/storage boundary | Enforced in storage, not only in the UI | `bb_stg_anl_policy_write` (called by `bb_stg_policy_write` for every local writer): writes only when `link_state == 'local'` (`local_only`), provenance `manual_entry` + `verified_by_user:true` + `provider_fetched:false`, metrics shape, content in this workspace and brand. The existing `bb_stg_authz` still runs first. | AS-02 (linked, paused and findings writes refused, nothing written or queued), AS-05 (6 provenance variants), AS-07 (metrics), ANL-T08 (model + UI) | AS-02/05/07 fail |
| **F03** zero reach | Undefined rates are excluded from pooled calculations | R5: the pool covers counted entries with a defined rate only; zero-reach entries and missing parts are counted separately; zero-reach only gives an unavailable pool | `test_anl_metrics` AM-01 (pool 100/1000 = 10.00%, not 15%) | AM-01 fails |
| **F04** duplicate remote media | Duplicates are detected and never silently double-counted | R3: a shared remote id across content items leaves every member uncounted, and one finding names all members (snapshots of one item are exempt) | AM-02; UI quality line `anl-q-dup` | AM-02 fails |
| **F05** provenance | Unverified or unsupported provider data is excluded | R1: excluded from every figure, named per record with its reason (storage also refuses such writes, AS-05) | AM-03 | AM-03 fails |
| **F06** overflow / missing | No overflow in the supported range; missing data is never a fabricated 0 | R6: exact portable 128-bit `ppm`, checked sums, `OVERFLOW` states; display rounding without intermediate overflow; `cohort_median: null`. I01's `a > 4·10¹²` cap, which surfaced as −1 ppm, is removed | AM-04 (ppm over the int64 grid against a 128-bit reference; 600 records at the 10¹² limit), AM-05 | AM-04 fails (12 grid points plus the limit case) |
| **F07** cohort identities | Findings carry exact cohort member identities and revision references | `comparison.cohort_members[]` (content id + recorded rev/sha256 + head rev, record id/rev/sha256, value, age), ordered deterministically; `members[]` for duplicates | AM-06; AM-07 (byte-identical across input orders); AM-08 (golden example, also on Windows) | AM-06 fails |
| **F08** immutable identity | Content identity is immutable within a record | Storage refuses changes to `content_id`, `doc_kind`, `schema`, `body.platform` and `body.content`. On create, `body.content` must name a stored revision. A document never moves into or out of the schema. | AS-06 | AS-06 fails |
| ANL-F01 (I01 cosmetic) | FA: Latin title in an RTL row | Row titles are isolated (FSI…PDI, `bb_fmt_user_name`) and follow the row direction | Win32 `ANL-01_overview_fa-*` captures | — |
| ANL-F02 (I01 cosmetic) | The fifth KPI card wrapped at 1280 px | KPI cards are `CUI_GROW(1)`, min 150 px | `ANL-01_overview_en-dark_1280x720` (five cards in one row) | — |
| Product fix | Records of published/scheduled content were refused, and records demoted approved content (deliverable rule) | A classified document is an observation, not a deliverable | AS-08 (published accepted; an ordinary child is still protected) | AS-08 fails |

## Contract evidence (C)

- `CONTRACT_PROPOSALS.md` (ANL-CR-01/02 r2) and `schemas/*.schema.json` (JSON Schema 2020-12): proposals only. `contracts/v1/**`, `include/bbf/**` and the contract version are unchanged, and no DocumentKind is added (`git diff 3c5b00ea -- contracts include` is empty).
- The fixtures are `examples/valid` (3 records + 1 findings document) and `examples/invalid` (13 files, named `<case>.<storage reason>.json`). They are checked three ways:
  - `validate_examples.py` (CI `schema-fixtures`): 17/17.
  - `test_storage_anl` AS-09: every example goes through the real storage policy; valid ones are accepted with unknown members preserved, and invalid ones are refused with the named reason.
  - `test_anl_metrics` AM-08: golden findings comparison.

## Negative controls

`evidence/linux-local/NEGCTL.patch` disables each I02 fix while leaving the tests unchanged:
- emission checkpoint and record policy return OK;
- zero reach is counted in the pool;
- duplicate detection is off;
- provenance exclusion is off;
- the I01 `ppm` cap is restored;
- cohort members are dropped.

Under ASan+UBSan this gives `test_storage_anl` 41 passed / **63 failed** and `test_anl_metrics` 106 passed / **53 failed** (logs beside the patch). With the fixes in place: 159/0 and 162/0.
