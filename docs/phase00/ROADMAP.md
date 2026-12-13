# Blueberry — Development Roadmap and Gates
Revision 0.1.0 | 2026-12-04 | DRAFT

No calendar estimates before feasibility and staffing evidence. Progress is verified feature IDs, not percentage based on code volume. Every phase uses cloud coding agents, GitHub, Draft PRs, CI, independent review and explicit merge approval. No production deployment by default. Features have dependencies at module level; implementation task DAG finalized after Phase 01. Manual planning and brand profile foundation precede agent-based planning. Phase 01 spikes do not represent feature implementation or approval to deploy.

| Phase | Deliverable | Exit gate |
|---|---|---|
| 00 — Specification | Scope, public competitor feature register, initial requirements/risks/architecture/roadmap | Owner review, decide open product boundaries; paid competitor audit plan and blockers recorded. Baseline not parity-certified. |
| 01 — Feasibility | Parallel Discovery access, Meta API, AI provider, CUI Persian, local media/ASR, license, hosting spikes | Real test evidence or explicit blocked status; architecture ADRs, exact dependencies, reference devices, validated scope; no claims of unavailable APIs. G01–G11 evidence/decision required. |
| 02 — Foundation | Reproducible Windows build, CUI shell, translations, DB/migrations, account, backend contracts, security baseline | Clean VM install, locale and persistence checks, tenant isolation, CI green; signed release plan and approved architecture. |
| 03 — Workspace | Manual brand profiles, content IDs, Kanban, calendar, asset catalog, external edit path | Create/edit/recover content offline, sync conflicts, manual plan and schedule metadata; no active editor or future platforms. |
| 04 — AI and Discovery | Provider adapter, approved brand memory/persona, discovery, tools, structured briefs, 30-day plan | Approved source coverage, Persian eval, permissions and prompt-injection tests; plan constraints validated; no hallucinated metrics. |
| 05 — Director | Location library, scene/shot sheets, script and filming workflow | End-to-end real creator script → shot list → imported take, feasibility and approvals tested; uncertainty marked. |
| 06 — Local Subtitle and Media | Local decode/ASR, timeline, templates, typography, preview, export | Real Windows benchmarks, Persian manual reference checks, offline local render, golden frames, loss/cancel/crash cases, license review. No NLE feature creep. |
| 07 — Instagram | Official account connection, final upload, publishing, scheduler, automation, inbox | App review/required scopes for commercial operation; test scheduled Reel while desktop off; duplicate webhook/retry and messaging eligibility; feature-specific outcomes documented. |
| 08 — Analytics | Insights snapshots, linkage, analysis, adaptive plan and reporting | Actual test-post insights with missingness, deterministic metrics, safe recommendation and approved plan diff; no causal overclaims. |
| 09 — Release | Pilot, website/account/billing, installer/update, support, security and recovery | Owner-approved V1 scope, all required acceptance criteria verified, pilot measurements, access/licensing/legal review, restore and release gates green. No unresolved P0/P1 release blockers unless scope formally changed. |
| 10+ — V2 / future | Non-destructive video editor first; optional AI Production Studio (Blender MCP or equivalent, generative image/video/animation/audio, human/AI/hybrid workflows) as a separate V2 workstream; future platform adapters separately | Separate specifications, feasibility, performance validation, permissions, asset/voice rights, generation cost controls, feature acceptance and owner-approved priorities. No V1 implementation. |

## CI and change policy
PR contains explicit in-scope feature IDs, exact base/head SHA, changed files, tests, fixture provenance, known gaps, build artifacts and reproducible commands. Unit tests for C core, domain state transitions, localization, media math; sanitizer/fuzz where supported; Windows x64 builds, golden-frame render and installed smoke; backend integration with PostgreSQL, contract tests, webhook replay, unauthorized access, migration/backup tests. Run local fixtures without live network/secrets in ordinary CI. Real provider checks gated, with test accounts and consent. Actual Windows interactive validation by owner/pilot when CI cannot demonstrate it. CI green alone does not establish UI quality or platform grants. Never silently skip tests; report NOT RUN separately. Cancel superseded runs when safe, fail fast where dependencies permit. No merge or deploy without approved review.

## Next actionable work package: Phase 01A (proposed)
1. Create private repository after owner approval, commit Phase 00 docs without production implementation. Record scope decisions and open items.
2. Source benchmark audit: obtain legitimate trial/paid accounts; create evidence register per feature; reconcile current public inventory. Do not buy accounts without approval.
3. Run Discovery and Meta spikes first: official data/provider matrix, actual queries, permission path, test account and legal eligibility; document blockers before promising parity.
4. Run CUI/Windows, local video and Persian ASR spikes with pinned dependencies; publish unsigned prototype artifact only for controlled test, benchmark report and license inventory.
5. Confirm AI/hosting/payment candidates, choose minimum reference device and V1 scope/UX; update ADRs and feature acceptance thresholds. Obtain owner sign-off before foundation.

## Proposed launch metrics
Baseline and pilot should measure active production time, tools crossed, uploaded bytes, median correction time, WER/CER and timing accuracy, render speed/peak memory, content completion, posting success/unknown rates, automation eligibility and errors, monthly retention and willingness to pay. No measured baselines yet. Phase 01 defines measurement setup, Phase 09 evaluates target values. Keep targets distinct from verified results.
