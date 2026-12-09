# Phase 02 — progress register (F-01)

A-owned. Maps every frozen inventory row with `phase: 2` (`docs/freeze/FEATURE_INVENTORY.json`, 31 rows) to its Phase 02
disposition. The frozen inventory is **not** edited: every row stays `NOT_IMPLEMENTED` there until owner acceptance.
Owners may not expand scope beyond this table without an owner decision recorded in `DECISION_LOG.md`.

**Scheduling, not acceptance (owner instruction 2026-12-08).** The dispositions below only say *when* a row is
worked on. They are **not** acceptance waivers: no P0 requirement is waived, reduced or accepted as partial by this
table. A row marked CONTRACT-ONLY, UI-UNAVAILABLE or DEFERRED-OWNER stays an open requirement with its frozen
acceptance text; a row marked IMPLEMENT is accepted only on E evidence against its full acceptance text. The 16 P0
rows that are not fully IMPLEMENT in Phase 02 have **no** owner decision approving a reduced acceptance (OPEN-OWNER).
The frozen inventory (`docs/freeze/FEATURE_INVENTORY.json`) is unchanged.

Dispositions: **IMPLEMENT** (in G1–G3 scope, evidence required), **CONTRACT-ONLY** (interface/local part only, the
feature is not claimed), **UI-UNAVAILABLE** (route present, renders an honest unavailable state), **DEFERRED-OWNER**
(outside Phase 02; owner re-scopes). Progress status per row is tracked in `TASK_BOARD.md` and owner handoffs.

| ID | Title | Pri | Phase 02 owner | Disposition | Boundary |
|---|---|---|---|---|---|
| BB-CORE-001 | Windows x64 desktop shell | P0 | A+B | IMPLEMENT (G2/G3) | Windows x64 portable engineering artifact; clean-machine launch evidence by E |
| BB-CORE-002 | C99/CUI application boundary | P0 | A+B | IMPLEMENT | C99 core + CUI shell; no browser runtime |
| BB-CORE-003 | Bilingual interface | P0 | B | IMPLEMENT | FA/EN UI, RTL/LTR |
| BB-CORE-004 | Persian text input and editing | P0 | B | IMPLEMENT (P0, no partial acceptance) | IME inline composition and UIA are P0 acceptance items (TB-001/TB-002/G07); gaps are reported as BLOCKED, never accepted — plan: contracts/INTEGRATION_ENABLEMENT.md |
| BB-CORE-005 | Design system and navigation | P0 | B | IMPLEMENT | design tokens, shell, router, components |
| BB-CORE-006 | Workspace identity and switching | P0 | C+B | IMPLEMENT (local) | local workspace create/open/switch; account-backed workspaces are ACC scope |
| BB-CORE-007 | Local project database | P0 | C | IMPLEMENT | SQLite WAL store, scope, revisions, migrations |
| BB-CORE-008 | Offline workflow | P0 | C+A | IMPLEMENT (local) | offline start/reopen, no startup network |
| BB-CORE-009 | Sync and conflicts | P0 | C | CONTRACT-ONLY | local transactional outbox only; server sync/conflict = Phase 03 (TB-009); UI shows sync unavailable |
| BB-CORE-010 | Crash recovery and autosave | P0 | C+A | IMPLEMENT | crash recovery for DB/package/log; autosave scope per feature in later phases |
| BB-CORE-011 | Notifications and job center | P0 | A+B | IMPLEMENT | jobs/events (A) + job center OV-03 / notifications (B) |
| BB-CORE-012 | Global search | P1 | B | UI-UNAVAILABLE | search entry renders NOT_IMPLEMENTED; content index needs Phase 03 entities (owner may re-scope) |
| BB-CORE-013 | Accessibility and scaling | P0 | B | IMPLEMENT (P0, no partial acceptance) | scaling/DPI/keyboard; screen reader gaps explicit |
| BB-CORE-014 | Diagnostics and privacy controls | P0 | A+B | IMPLEMENT | logs/rotation/diagnostics panel; no telemetry upload |
| BB-CORE-015 | Safe update mechanism | P0 | D | IMPLEMENT (fixtures only) | update detection/stage/apply against controlled fixtures; no live release (Phase 09) |
| BB-CORE-016 | Platform capability registry | P0 | A | IMPLEMENT | capability registry + truthful states |
| BB-CORE-017 | Shared signed package manager | P0 | D | IMPLEMENT (test trust only) | signed transactional package manager; production trust empty (DEC-009) |
| BB-CORE-018 | Versioned optional native module lifecycle | P0 | A+D | IMPLEMENT | host load/unload lifecycle with injectable test module only; no engines |
| BB-CORE-019 | Operational language packs | P1 | D | CONTRACT-ONLY | language-pack kind/packaging contract; no operational language pack shipped |
| BB-ACC-001 | Register and authenticate | P0 | — | UI-UNAVAILABLE / DEFERRED-OWNER | AUTH-01 renders unavailable; "continue local" path; no auth server in Phase 02 |
| BB-ACC-002 | Password recovery and session management | P0 | — | UI-UNAVAILABLE / DEFERRED-OWNER | AUTH-02 unavailable |
| BB-ACC-003 | Multiple brand workspaces | P0 | C+B | IMPLEMENT (local brands only) | multiple brands inside a local workspace with isolation; account-level workspaces deferred |
| BB-ACC-004 | Team invitations and roles | P1 | — | DEFERRED-OWNER | team/roles need account server |
| BB-ACC-005 | Role-scoped publishing approval | P0 | — | DEFERRED-OWNER | role-scoped approval needs roles |
| BB-ACC-006 | Assignments and accountability | P1 | — | DEFERRED-OWNER | assignments need team model |
| BB-ACC-007 | Plan entitlements and quotas | P0 | — | DEFERRED-OWNER | entitlements/quotas need commerce (G13) |
| BB-ACC-008 | Subscription purchase and renewals | P0 | — | DEFERRED-OWNER | commerce gated (G13) |
| BB-ACC-009 | Billing and usage history | P1 | — | DEFERRED-OWNER | commerce gated (G13) |
| BB-ACC-010 | Public website and downloads | P0 | — | DEFERRED-OWNER | WEB-01/02 are deferred external surfaces |
| BB-ACC-011 | Account deletion and retention | P0 | — | DEFERRED-OWNER | account deletion needs account server; local data deletion is C scope |
| BB-ACC-012 | Admin console and support | P0 | — | DEFERRED-OWNER | OPS-01/02 deferred external surfaces |

Closure state of every row (E class, owner scheduling r1, remaining obligations, owner manual evidence): [`PHASE02_DISPOSITION_REGISTER.md`](PHASE02_DISPOSITION_REGISTER.md) (PH02-DEC-025), evidence in [`G3_HANDOFF.md`](G3_HANDOFF.md). The dispositions below are the original scheduling and are unchanged. **The "16 P0 rows" statement above is withdrawn: the reconciled, enumerated count is 15 (register §2), and all 15 now have an owner-approved schedule. None is accepted or waived.**

Counts: 17 IMPLEMENT (some partial/local), 2 CONTRACT-ONLY, 3 UI-UNAVAILABLE, 9 DEFERRED-OWNER. Total 31.
Note: ACC rows and BB-CORE-012 dispositions are A's scheduling proposal to keep Phase 02 inside the approved G1 scopes;
the owner can change any of them. They schedule work and waive nothing.
