# PH03-W02-I02-R01 — Owner decision D-1 (cached-authority ceiling) — OPEN, NOT ADMITTED

This record keeps the ceiling separately reviewable. R01 does **not** change it.

| Item | Value |
|---|---|
| Constant | `BB_AUTHORITY_MAX_AGE_MS` (`src/storage/bb_stg_policy.h`, one `#ifndef` define) |
| Value in the R01 candidate | 30 days: the value carried by the I02 candidate `7f96d37`, itself a proposal (G-03), unchanged here |
| Proposal awaiting the owner | 7 days (QA02 VERDICT §6 D-1 option b; Issue #79 follow-up). Not approved: not applied |
| Effect of a change | one-line constant change + `test_storage_stage` AU-06 (uses the constant, no literal) + this record; no schema, wire or ABI change |

Independent of the ceiling (implemented in R01 because the task requires them, not a product policy choice):
- a future-dated record is refused when set and fails closed when read (`future_dated`);
- a detected clock rollback (device time more than 5 minutes below the highest time already seen with the cached
  authority, `authority/clock`) fails closed (`clock_rollback`) until the server confirms the role again (`/me`);
- D-2 is applied in its fail-closed form as instructed: a linked workspace is unknown/read-only until `/me`.

Owner options: (a) keep 30 days; (b) 7 days; (c) other N days. The decision lands as its own commit referencing this file.
