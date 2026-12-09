# Phase 03 — decision log

**Identity note (PH03-INT02 R4, F-INT-04).** IDs P03-D-05…P03-D-10 were used twice: once for the Phase 03 bootstrap/core
decisions and again for the PH03-INT01 integration decisions. The first (earlier) use keeps its ID. The second use is
renumbered, with its date and text unchanged: second P03-D-05 → **P03-D-18**, second P03-D-06 → **P03-D-19**, second P03-D-07 → **P03-D-20**, second P03-D-08 → **P03-D-21**, second P03-D-09 → **P03-D-22**, second P03-D-10 → **P03-D-23**. References elsewhere were updated to the new IDs; no decision was
removed, merged or reworded.

| ID | Date | Decision | Rationale |
|---|---|---|---|
| P03-D-01 | 2026-12-09 | Integration branch from exact `001b5419ecad1b202c7d56b09a9263e18f31ed44`; remote `main` verified unchanged before branching | AGENTS.md frozen baseline |
| P03-D-02 | 2026-12-09 | Coordination reuses Phase 02 structure; no new architecture spec | owner instruction |
| P03-D-03 | 2026-12-09 | `bbf_api` is adopted as an additive native contract revision (1.3.0 → 1.4.0) via PH03-CR-001; `bbf_net` package API/ABI unchanged | SPEC §8, BE-021, O-23 |
| P03-D-04 | 2026-12-09 | Phase 03 native CI is a successor workflow `phase03-build.yml`; `phase02-build.yml` and `contracts-v1.yml` kept unchanged | preserve accepted checks |
| P03-D-05 | 2026-12-09 | N-11: grants are reference-counted; `bbf_net_authorize` = one implicit legacy grant; the authorised period's epoch aborts in-flight `bbf_net` requests when the last grant ends; `bbf_api` requests also end with their own grant | SPEC §8, G3 N-11 |
| P03-D-06 | 2026-12-09 | N-7: `bbf_net_revoke_all` is the first shutdown step | G3 N-7 |
| P03-D-07 | 2026-12-09 | `BBF_CONTRACT_VERSION` stays 1.3.0 until F (validate.py) and E (qa_cr003 AB-01) move their exact assertions with it; `bbf_api.h` versions itself | avoid breaking accepted checks owned by others |
| P03-D-08 | 2026-12-09 | API client JSON reading uses an internal strict reader (no cJSON) so the stub configuration builds and tests the full client | stubs must stay truthful and complete |
| P03-D-09 | 2026-12-09 | `phase03-build` runs on PRs to `phase03/integration`/`main` and pushes to `phase03/integration` only (no duplicate push+PR runs) | cheap CI, cancel superseded |
| P03-D-10 | 2026-12-09 | Refresh replays only keyed/idempotent requests; since every effectful bearer request must carry an Idempotency-Key, all authenticated requests are replayable once | SPEC §5.1/§8 |
| P03-D-18 | 2026-12-09 | PH03-INT01: candidate `phase03/integration-candidate` assembled by `--no-ff` merges of the six accepted SHAs in plan order (Core → Storage → UI → Packages → Activation → Backend); Draft PR #55; nothing merged into integration/main | INTEGRATION_PLAN §3–4; integration/INTEGRATION_SEQUENCE.md (formerly a second `P03-D-05`, renumbered by PH03-INT02 R4 / F-INT-04; content unchanged) |
| P03-D-19 | 2026-12-09 | Native contract 1.4.0 adopted in one commit (`33d235a`) for owner-approved items only: CR-001, CR-D1/D2/D3, A03 additive, R3 behaviour change; ABI numbers unchanged | CR-001 §version, CR-D123 §1.4.0; integration/CONTRACT_1_4_ADOPTION.md §A (formerly a second `P03-D-06`, renumbered by PH03-INT02 R4 / F-INT-04; content unchanged) |
| P03-D-20 | 2026-12-09 | S-1..S-5, REQ-B-A-01/02/03, REQ-B-C-01 and UI recovery ops are NOT adopted; owner decisions OD-1..OD-9 requested | no recorded owner approval of exact declarations (formerly a second `P03-D-07`, renumbered by PH03-INT02 R4 / F-INT-04; content unchanged) |
| P03-D-21 | 2026-12-09 | INT4 recovery controller kept composition-internal (`src/app/bbf_app_recovery.h`) until OD-9 | no unapproved public contract change (formerly a second `P03-D-08`, renumbered by PH03-INT02 R4 / F-INT-04; content unchanged) |
| P03-D-22 | 2026-12-09 | Owner: **OD-1 APPROVED** as specified — `include/bbf/bbf_storage_sync.h` (S-1) joins native contract 1.4.0 | owner decision on PR #55 (formerly a second `P03-D-09`, renumbered by PH03-INT02 R4 / F-INT-04; content unchanged) |
| P03-D-23 | 2026-12-09 | Owner: **OD-6 APPROVED** — `bbf_ui_workspace_ops` (REQ-B-A-01/02) in 1.4.0 | owner decision (formerly a second `P03-D-10`, renumbered by PH03-INT02 R4 / F-INT-04; content unchanged) |
| P03-D-11 | 2026-12-09 | Owner: **OD-8 APPROVED** — `bbf_ui_account_ops` (REQ-B-A-03) in 1.4.0 | owner decision |
| P03-D-12 | 2026-12-09 | Owner: **OD-9 APPROVED** — `bbf_ui_recovery_ops` + `bbf_app_packages_resume` in 1.4.0 | owner decision |
| P03-D-13 | 2026-12-09 | Owner: **OD-4 APPROVED after OD-1** — `bbf_approval_grant_ref` / `bbf_approval_check_ref` with exact RevisionRef identity enforcement (rev AND sha256) | owner decision |
| P03-D-14 | 2026-12-09 | Owner: **OD-7** — brand listing is OD-1's `bbf_brand_list_json`; the optional `bbf_brand_rename` is NOT introduced | owner decision |
| P03-D-15 | 2026-12-09 | Owner: **OD-2 APPROVED** (F-1 transition semantics); wire-policy amendment, forward migration and storage switch are coordinated; interim behaviour preserved until the coordinated amendment is ready | owner decision; delta in integration/OD2_F1_DELTA.md |
| P03-D-16 | 2026-12-09 | Owner: **OD-3 APPROVED** — opaque idempotency-key clarification (SPEC §4.3 text) | owner decision |
| P03-D-17 | 2026-12-09 | Owner: **OD-5 DEFERRED** — whole-workspace deletion not authorised | owner decision |
