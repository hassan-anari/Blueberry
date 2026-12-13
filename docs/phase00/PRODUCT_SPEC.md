# Blueberry — Product Specification
Revision 0.1.0 | 2026-12-04 | DRAFT FOR OWNER REVIEW

## 1. Product and positioning
Blueberry (temporary name) is a Persian-first, bilingual native Windows desktop workspace for Instagram content creators and small content teams. It joins research, strategy, production management, practical direction, local subtitles, publishing, engagement automation and learning from performance. The unit of value is one content item from discovery to measured result, not a collection of unrelated tools. References: Jupitrr AI (research and production workflow), Captiono (subtitle experience), NovinHub (Instagram operations). The personal agent uses approved brand context and executes validated product tools. No promise of viral growth, sales or causal attribution.

## 2. Scope authority
Confirmed: Windows x64, C99/CUI desktop, Persian and English, Instagram V1, local video rendering, server for AI and unattended scheduled tasks, full editor V2, YouTube and TikTok disabled in V1. Content recording remains physical/external. Feature inventory includes proposed requirements and priorities; owner must approve non-confirmed choices. Feature parity is a target conditional on evidence, platform terms and rights, not a claim of compatibility with all competitor plans. No social network other than Instagram gets functional V1 integration. Native Windows 10/11, backend stack, site scope, template counts, pricing and hardware baseline are proposed, not frozen.

### V1 boundaries
In scope: profile, discovery, 30-day planning, board/calendar, direction, asset management, limited one-source subtitle preparation, local transcription/preview/export, templates, Instagram connection, publishing, inbox, automation, analytics, agent, account/support/site. V1 permits subtitle text overlays, position, audio cleanup, format fit/crop and bounded trim only insofar as required for subtitle preparation; no full NLE, multi-clip assembly, auto B-roll insertion, transitions, effects timeline or general editor. Owner review of this narrow trim boundary required. V1 can import existing edited files. Editor and future platform entries must not expose active routes or simulated success. Mobile recording companion, YouTube/TikTok and other integrations deferred; no mobile app required to film.

### V2 — AI Production Studio (owner-approved future direction, 2026-12-13)

AI Production Studio introduces an optional AI-driven content production pipeline alongside the existing human production workflow. It is a second major V2 workstream alongside the non-destructive Video Editor, not a replacement for Director Studio or a V1 deliverable.

V1 manages content strategy, research, planning, scripting, direction and bounded post-production; original content recording remains the user's responsibility. V2 extends this workflow by enabling the Agent to coordinate original visual and audiovisual content generation through specialized production tools and authorized AI providers.

Proposed capabilities (BB-FUT-013 through BB-FUT-022):

- Agent-controlled 3D scene creation, animation, lighting and rendering through Blender MCP or equivalent interfaces; Blender is optional rather than a mandatory dependency for every production workflow.
- Script-to-scene and storyboard-to-video production, with editable shot lists, reference images and reusable scene assets.
- AI-generated images, video, animation, voice, music and sound effects through provider-agnostic adapters. GPT, Claude or equivalent orchestrators coordinate specialized generation tools; their exact selection and capabilities require future feasibility validation.
- Human, AI and hybrid production paths sharing the same Brand, Workspace, approved script, Content Item identity and lifecycle. Preserve independent manual production.
- Integrate generated assets with Media Library, V2 Video Editor, Subtitle Studio, Publishing and Analytics without duplicating canonical data.
- Support scene-level regeneration, revision history, user approval, manual asset replacement, continuity checks for brand/character/product identity and truthful execution reporting. Do not promise perfect generative consistency.
- Estimate and authorize generation costs; enforce resource budgets, provider permissions, content and voice rights, provenance, explicit consent for external transfer, workspace isolation, bounded MCP access and validated tool execution. Support progress, cancel, retry and recovery.

AI Production Studio is an optional independently managed module, with on-demand acquisition and lazy initialization under the existing package/resource policy. A separate V2 specification, technical feasibility validation and owner-approved acceptance criteria are required before implementation. This record approves the future product direction only, not a particular provider, cost, release date or implementation sequence.

Explicitly outside V1 and the current corrective wave: no production implementation, active routes, generation services, Blender installation, provider calls, contracts or simulated functionality. The existing V1 Agent scope and human production path remain unchanged.

## 3. Users and primary jobs
Primary: Persian-speaking solo creators and business owners making short Instagram videos regularly (education, services, retail). Secondary: small content teams, social managers, freelancers and agencies with multiple brands. Prioritize individual workflow, then multi-user governance. Validate personas and willingness to pay with interviews; Jupitrr demonstrates comparable workflows, not Iranian product-market fit. Target measurable goals: less active work, fewer redundant uploads, less tool switching, reliable Persian captions, consistent posting and actionable analytics. Measure end-to-end before/after on paired content tasks rather than claiming a prevalidated time saving.

## 4. Core journey and state model
1. User establishes brand, audience, objectives, resources, calendar constraints and source permissions.
2. Discovery collects permitted references; user or agent creates original ideas and briefs. A plan proposes 30 days; user reviews and commits.
3. Agent drafts script, scenes, camera directions, feasible location, filming checklist and batch schedule; creator approves.
4. Creator records outside app; associates footage or externally edited master with project. Video Studio is visible but disabled. Existing workflow remains valid.
5. Subtitle Studio extracts audio, transcribes, aligns actual speech with script, edits style/timing, previews, renders locally and exports approved revision. Publication caption is distinct from burned-in subtitle text.
6. User configures publishing and optional automation, approves payload, uploads final asset only, schedules on server. Scheduler operates when desktop closed; incomplete upload means NOT READY. Manual publishing fallback permitted.
7. Provider confirmation attaches remote ID. Metrics arrive on supported cadence and automation handles eligible interactions. Agent proposes new strategy grounded in observed outcomes, user accepts changes. Historical results remain attached to exact revision.

Suggested content stages: IDEA → BRIEF → SCRIPT_DRAFT → SCRIPT_APPROVED → READY_TO_FILM → FILMED → EXTERNAL_EDIT (optional) → SUBTITLE_REVIEW → READY_TO_PUBLISH → SCHEDULED → PUBLISHED → REVIEWED. Branches: BLOCKED, ARCHIVED; a post can be PUBLISHED while insights remain pending. Content workflow, media/render job, publication, upload and automation are separate state machines; approval invalidated when approved asset/caption/account is changed. Cancel and reschedule only when safe; provider ambiguity remains UNKNOWN. Permit image/carousel/story content to skip video-specific steps with validation.

## 5. Agent behavior
One orchestrator initially, provider-agnostic. Explicit brand/project context, permissioned tools, typed outputs, source attribution and user-editable memory. All AI output is a proposal unless authorized by configured workflow. Forbid automatic publishing, messaging-rule activation, destructive actions, or replacement of already approved content without applicable approval. Previously approved rule executions may proceed within configured bounds and platform policy. External data is untrusted; no secret exposure or cross-tenant retrieval. Do not treat script as transcript; actual speech and timing remain authoritative. Location recommendations label observed vs inferred; ask for missing measurement or access permission rather than inventing. Feedback loop considers goals, age of posts, media type, sample size, metrics availability, paid vs organic when available, attribution limitations and uncertainty. Provide original content rather than plagiarizing reference creators.

## 6. Localization and UX
FA/EN UI with RTL/LTR switching; Persian and Latin digits, half-space, mixed Unicode, clipboard, keyboard, locale dates, Solar Hijri/Gregorian views, timezone-aware scheduling. Original typography and assets with licenses. Navigation proposed: Overview, Discovery, Content Board, Calendar, Director, Media Library, Subtitles, Video Editor (disabled), Publishing, Automation, Inbox, Analytics, Brand, Settings. Agent available contextually. Common loading/empty/error/offline/permission states; distinguish unsupported vs disabled vs disconnected. Desktop-first; website for download/account/billing/support and public forms if needed, not full web workspace in V1. System theme and accessibility targets subject to technical validation.

## 7. Data, privacy and trust
Original assets local by default. AI text, authorized location imagery, optional extracted audio, final upload and metadata synchronization require explicit purpose and controls. Token secrets encrypted server-side; official OAuth only. Separate workspaces/roles; never require Instagram password. Data export/delete/retention, minimal logs, explicit opt-in for diagnostics and no unauthorized training reuse. Only legally authorized provider/data access. Never claim unsupported metrics or private platform features.

## 8. Proposed release acceptance
- Complete real Instagram path using approved scopes: discovery/brief → approved script → imported master → edited Persian captions → local export → verified scheduled Reel while desktop closed → eligible comment/DM automation → linked insights → approved adaptive plan. Repeat with image/carousel path when supported.
- Persian/English switching, mixed-script input, subtitle timing, low-end benchmark and recovery verified on reference Windows hardware; target 8 GB RAM, idle CPU near zero, idle UI RAM <100 MB and cold launch <2 s provisional until Phase 01.
- No loss of originals or approved changes on crash/network interruption; resumable final uploads; no duplicate external sends on duplicate events or retry; known/unknown outcomes distinguished.
- No cross-brand reads/writes; role, token, webhook, license, privacy and policy acceptance passed. All target V1 features either verified or explicitly owner-approved scope changes, not silently dropped.
- Measure actual active time per content, completion rate, correction time, render real-time factor, upload bytes, publishing reliability, automation suppression/error rate and user feedback. Numerical thresholds frozen after baseline and pilot, not fabricated now.

## 9. Open decisions
Target minimum hardware and OS lifecycle; initial AI/data/payment providers and legal eligibility; acceptable Discovery coverage and fallback; licensed font/style inventory; team depth, V1 trim scope, website depth, data retention and subscription policy. No pricing, performance or date commitment. Phase 00 is a public-source baseline; live competitor and provider acceptance remain outstanding.
