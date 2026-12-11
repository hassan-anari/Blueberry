# PH04-DISC-I01 — Discovery Workspace and Research Foundation — PLAN

Task PH04-DISC-I01 (engineering). Branch `phase04/discovery-i01`, Draft PR to `phase03/integration`.
Do not merge, promote, deploy, activate a provider or admit a public contract.

Resume (2026-12-11): every item below is implemented and verified on `d623304d` (CI run 48791527692); the
UIA-interaction window test, rollback cases and the interface delta were completed in the resume. Functional
foundation accepted (PR #121 comment 7623748332).

PH04-DISC-INT01 (2026-12-11): forward-integrated onto the promoted baseline `phase03/integration` @ `33631e17`
(W04 Board/Detail + W05 Brand Profile), restore records corrected (B-2), finite improvements C-1..C-4, C-7, O-1,
O-3, O-4 closed (verified on `0d9c196b`, run 48823508332); then forward-integrated again onto `3c5b00ea` (Native 1.6.0 +
Director). Final executable `e6953cc61aaf55761d12f1d6757baeef0200aa4d`, CI run 48830404732. See HANDOFF.md.

## Base

Now (PH04-DISC-INT01): `phase03/integration` @ `3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb` (after `33631e17`), merged into
the branch (0 behind). The original base is kept below for the record.

`phase03/integration` @ `d64b27b4919062ade047cfb8a4f85ea6c2b34fd3` (2026-12-11 14:20 +0330): newest promotion record on the
branch is PH04-AB-INT03 (`docs/development/phase04/agent-bridge/int03/INT03.md`, AGENT-INTEGRATED on gated candidate
`0d6fe26e`), on top of BB-UX02-INT01 (Shared UX foundation, `d41a7017`), Calendar W03-A (`07efc78e`) and Content Domain
W02-INT01. Brand Profile W05 (PR #110 / #114) and W04 Board/Detail (#108) / W06 Plan Builder (#119) are **not** on this
baseline: they are open Draft PRs. This slice therefore links Discovery to the workspace and brand **scope** the
baseline already has (`bbf_scope` workspace + brand UUIDs, the `brand` entity) and does not read the BRAND-01 profile.

## Inputs read

- AGENTS.md, docs/freeze (ARCHITECTURE_FREEZE "Discovery: authorized sources, missing metrics null, timestamp/provenance
  … no platform-wide search claim", F12, EVIDENCE_AND_GATES G01 BLOCKED, TECHNICAL_BACKLOG TB-011), docs/phase00
  (ROADMAP Phase 04, DEVELOPMENT_DECISIONS DD-011 OPEN), docs/backend-v1/IMPLEMENTATION_ROADMAP (Phase 04 Discovery).
- Design: DISC-01 / DISC-02 / DISC-03 layouts (owner-approved 2026-12-07, APPROVAL_REGISTER), SCREEN_SPECIFICATIONS
  DISC-01..03, prototype `docs/design/prototype/src/screens/04-discovery-ai.mjs`, VISUAL_DIRECTION, THEME_AND_BRANDING.
- Provider feasibility: `origin/feasibility/phase01-c-intelligence` @ `520adf1c` — `docs/phase01/agent-c/DISCOVERY_PROVIDER_MATRIX.md`
  (G01 **BLOCKED**, all 14 Persian live queries NOT RUN, §7 transparent fallback = user-provided references only,
  §8 capabilities that cannot be delivered) and `GATE_REGISTER.md`; `origin/feasibility/phase01-b-instagram` @ `b35a95e8`
  (Instagram capability matrix: no live operation; Business Discovery / Hashtag Search need eligibility and app review).
- Agent bridge: `docs/development/phase04/agent-bridge/TOOL_MATRIX.md` (`discovery.search` = unavailable (G01), never
  fabricates; `discovery.add_reference` = server tool, URL must come from the user), INT03 record.

## Scope (finite exit)

Local Discovery and research workspace on the user's own workspace database:

1. **Research sessions** — create, reopen (archive / reopen), rename, list, open by id; restored after restart.
2. **Sources** (user-provided references) — URL + label + author label + media type + note + optional user-entered
   observed metrics; basis is always `user_provided`; availability and verification are the user's own statements
   (`not_checked` / `user_reported_reachable` / `user_reported_unreachable`; `unverified` / `user_verified`). Nothing is
   fetched, scraped or downloaded. Canonical source identity: one live source per (workspace, brand, canonical URL key).
3. **Findings** — organised by topic and content intent (hook, format, story, fact, audience, cta, observation, other),
   each bound to one session and citing sources of the same scope; draft / ready.
4. **Explicit links** — every record carries its workspace and brand ids (scope enforced by storage: other workspace =
   NOT_FOUND, other brand = FORBIDDEN); a session may name one content item (planning target) of the same brand.
5. **Planning handoff** — a session's ready findings are prepared as a structured `BriefData` delta (topic, hook,
   audience, cta, references) and applied only through the existing Content Workspace brief write (`bb_brief_save`,
   exact base, existing authority), never a second planning store.
6. **Truthful unavailability** — Topic / Hashtag / Watchlist / Web research, public Reels search, provider metrics,
   outlier scores, pattern analysis and the Format library stay visibly unavailable in EN and FA with the G01 reason
   and the manual alternative. No mock data in the product.

## Mechanisms reused

- Workspace database + the ordered, checksummed migration registry (new step **10**, `0010_research`: additive tables,
  one transaction, pre-migration backup by the existing engine).
- Identity: workspace / brand UUID scope (`bbf_scope`, `bb_stg_check_scope`), UUID ids from the storage RNG.
- Revision: head + immutable revision history, RFC 8785 (JCS) SHA-256 digest of the data, exact base rev + sha256
  compare-and-write (stale base = `BBF_E_CONFLICT`, never retried), tombstones, no resurrection — the same rules and
  helpers as `bb_stg_entity_write`, in separate local-only tables because `research_*` is not an admitted
  `EntityKind` (entity_head has a CHECK on the admitted kinds; sync/outbox never carries Discovery data).
- Authority: the store authority check (`bb_stg_authz`) on every write + the UI rule the Calendar uses (writes only on an
  unlinked local workspace; linked = read-only until the coordinated authority lands).
- UI: shared shell, router availability, BB-UX02 presentation helpers, CUI kit, EN/FA i18n.

## Contract position

New native functions `bbf_research_*` (`include/bbf/bbf_storage_research.h`) and the `blueberry.research.v1` data
shapes are a **CANDIDATE** (not admitted). No change to `bbf_storage_sync.h`, the wire, `contracts/v1`, the outbox,
the server or the Agent tool catalogue.

## Verification plan

- `tests/storage/test_storage_research.c`: persistence, workspace isolation, brand isolation, source identity,
  exact-base conflicts, missing data, restart recovery (close/reopen, crash point between revision and head), migration.
- `tests/ui/test_ui_discovery.c`: model (URL canonical key, handoff builder), page actions, EN/FA headless captures.
- `tests/ui/test_ui_discovery_window.c`: real Win32 window captures (EN/FA x dark/light x 1600x1000 / 1280x800 /
  1280x720) and UIA Invoke interaction (Prepare brief, Apply to brief, Archive, Reopen (FA), Mark verified) with the
  durable results read back from storage, on the Windows runner.
- `tests/storage/test_storage_research.c` RS-D: crash inside the step-10 transaction, downgrade of an empty step 10,
  pre-migration backup restore with data.
- `.github/workflows/phase04-discovery-i01.yml`: Linux ASan+UBSan, Windows x64 release + debug-asserts, separate
  build and evidence artifacts with SHA-256.
