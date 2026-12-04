# Blueberry — Feature Inventory
Revision 0.1.0 | 2026-12-04 | DRAFT, public-source baseline

Total: 248 requirements; V1 235, V2 9, Future 4. Each row is a proposed independently traceable requirement, not evidence of implementation. P0 = core/required gate; P1 = parity/valuable V1 target, not silently optional; P2 = deferred. External gates block claims of parity until tested. Dependencies are module-level prerequisites (not a finalized task DAG); Phase 01 contains technical spikes; SOC delivery Phase 07. Per-feature phase overrides are in JSON. See SOURCE_REGISTER.md for origin codes; U = owner request, B = Blueberry proposed requirement. All statuses NOT_IMPLEMENTED.


| Module | Total | V1 | Gated V1 | Deferred |
|---|---:|---:|---:|---:|
| CORE — Platform foundation | 16 | 16 | 0 | 0 |
| ACC — Account, teams and commerce | 12 | 12 | 1 | 0 |
| BRAND — Brand profile and memory | 12 | 12 | 0 | 0 |
| DISC — Discovery and research | 16 | 16 | 3 | 0 |
| PLAN — Strategy and content planning | 13 | 13 | 0 | 0 |
| WORK — Production workflow and media library | 14 | 14 | 0 | 0 |
| AGT — Personal AI agent | 15 | 15 | 1 | 0 |
| DIR — Director studio and filming | 17 | 16 | 0 | 1 |
| MEDIA — Local media engine | 17 | 17 | 0 | 0 |
| SUB — Subtitle studio | 26 | 26 | 0 | 0 |
| TPL — Template and font library | 6 | 6 | 1 | 0 |
| SOC — Instagram connection and platform adapters | 8 | 8 | 4 | 0 |
| PUB — Publishing studio | 17 | 17 | 10 | 0 |
| AUTO — Automation studio | 21 | 21 | 10 | 0 |
| INBOX — Inbox and moderation | 12 | 12 | 5 | 0 |
| ANL — Analytics and adaptive strategy | 14 | 14 | 3 | 0 |
| FUT — Deferred capabilities | 12 | 0 | 0 | 12 |

## CORE — Platform foundation

| ID | Feature | Origin | Target / priority | Phase | Gate | Acceptance criterion |
|---|---|---|---|---|---|---|
| BB-CORE-001 | Windows x64 desktop shell | U | V1/P0 | 2 | none | Install and launch on clean supported Windows; no browser runtime required. |
| BB-CORE-002 | C99/CUI application boundary | U | V1/P0 | 2 | none | Build pinned CUI and C core with reproducible CI; isolate third-party C++ behind C ABI. |
| BB-CORE-003 | Bilingual interface | U | V1/P0 | 2 | none | Switch FA/EN and RTL/LTR without losing active project state; persisted on restart. |
| BB-CORE-004 | Persian text input and editing | U | V1/P0 | 2 | none | Verify mixed-script multiline selection, cursor, clipboard, undo, half-space, IME and rendering on Windows. |
| BB-CORE-005 | Design system and navigation | B | V1/P0 | 2 | none | Shared tokens, component states, dark/light themes and keyboard paths across modules. |
| BB-CORE-006 | Workspace identity and switching | B | V1/P0 | 2 | none | Switch brands without cross-brand state or data leakage. |
| BB-CORE-007 | Local project database | B | V1/P0 | 2 | none | Transactions, migrations and integrity checks preserve records after forced termination. |
| BB-CORE-008 | Offline workflow | U | V1/P0 | 2 | none | Create and edit local projects while disconnected; clearly mark online-only operations. |
| BB-CORE-009 | Sync and conflicts | B | V1/P0 | 2 | none | Outbox replays after reconnect; concurrent edits surface conflicts without silent overwrite. |
| BB-CORE-010 | Crash recovery and autosave | B | V1/P0 | 2 | none | Recover last committed edits after forced process exit; corrupt file never replaces valid state. |
| BB-CORE-011 | Notifications and job center | B | V1/P0 | 2 | none | Show progress, completion, cancellation and actionable errors per job. |
| BB-CORE-012 | Global search | B | V1/P1 | 2 | none | Search authorized local content, scripts, assets and tags by Persian/English query. |
| BB-CORE-013 | Accessibility and scaling | B | V1/P0 | 2 | none | Test keyboard navigation, focus, contrast and 100–200% DPI; document screen-reader gaps and release decision. |
| BB-CORE-014 | Diagnostics and privacy controls | B | V1/P0 | 2 | none | Opt-in diagnostics redact secrets and content; export and delete local data. |
| BB-CORE-015 | Safe update mechanism | B | V1/P0 | 2 | none | Reject tampered release; failed update keeps prior executable/data usable. |
| BB-CORE-016 | Platform capability registry | U | V1/P0 | 2 | none | Instagram enabled only when configured; editor, YouTube and TikTok routes disabled without callable operations. |

Baseline dependencies: None; per-feature additions in JSON.


## ACC — Account, teams and commerce

| ID | Feature | Origin | Target / priority | Phase | Gate | Acceptance criterion |
|---|---|---|---|---|---|---|
| BB-ACC-001 | Register and authenticate | B | V1/P0 | 2 | none | Verify account, expire sessions and revoke access; offline local editing follows documented entitlement policy. |
| BB-ACC-002 | Password recovery and session management | B | V1/P0 | 2 | none | Expired or reused recovery tokens fail; user can revoke devices. |
| BB-ACC-003 | Multiple brand workspaces | N1, B | V1/P0 | 2 | none | Owner can create brands with isolated settings, accounts and assets. |
| BB-ACC-004 | Team invitations and roles | N1 | V1/P1 | 2 | none | Invite and revoke members; server denies unauthorized cross-role operations. |
| BB-ACC-005 | Role-scoped publishing approval | N1, B | V1/P0 | 2 | none | Contributor cannot publish when approval is required; reviewer action is audited. |
| BB-ACC-006 | Assignments and accountability | N1, B | V1/P1 | 2 | none | Assign task or conversation; show current owner and history. |
| BB-ACC-007 | Plan entitlements and quotas | B | V1/P0 | 2 | none | Server enforces AI credits, seats and connected account limits without blocking export of owned data. |
| BB-ACC-008 | Subscription purchase and renewals | C1, B | V1/P0 | 2 | payment/provider eligibility | Sandbox and live approved gateway callbacks reconcile once; refunds and failures are visible. |
| BB-ACC-009 | Billing and usage history | B | V1/P1 | 2 | none | Show itemized usage and subscription state; retry does not charge twice. |
| BB-ACC-010 | Public website and downloads | U, B | V1/P0 | 2 | none | Provide product, onboarding, signed installer download, support and privacy pages. |
| BB-ACC-011 | Account deletion and retention | B | V1/P0 | 2 | none | Revoke tokens and remove user data according to published retention and legal obligations. |
| BB-ACC-012 | Admin console and support | B | V1/P0 | 2 | none | Restricted administrators can investigate service state with redacted logs; actions audited. |

Baseline dependencies: CORE; per-feature additions in JSON.


## BRAND — Brand profile and memory

| ID | Feature | Origin | Target / priority | Phase | Gate | Acceptance criterion |
|---|---|---|---|---|---|---|
| BB-BRAND-001 | Guided brand onboarding | U, J1 | V1/P0 | 3 | none | Capture business, field, offering, expertise and profile language; user confirms editable summary. |
| BB-BRAND-002 | Website-assisted profile | J1 | V1/P1 | 3 | none | Extract accessible website facts with source URL; user approves before memory update. |
| BB-BRAND-003 | Audience and customer personas | U, J1 | V1/P0 | 3 | none | Store segment, needs, geography, objections and preferred channels separately. |
| BB-BRAND-004 | Business goals and KPIs | U | V1/P0 | 3 | none | Set ranked goals and measurable conversion proxies with target dates. |
| BB-BRAND-005 | Voice and tone profile | J1 | V1/P0 | 3 | none | Save style samples, tone constraints and prohibited claims; generated script uses selected profile. |
| BB-BRAND-006 | Transcript-derived persona | J1 | V1/P1 | 4 | none | With consent, derive proposed style patterns from prior transcripts and permit correction/deletion. |
| BB-BRAND-007 | Brand visual kit | J2, U | V1/P0 | 3 | none | Store authorized fonts, colors, logos and subtitle presets with per-brand defaults. |
| BB-BRAND-008 | Content pillars | J1 | V1/P0 | 3 | none | Define pillars, audience intent and desired frequency; monthly plan respects allocation. |
| BB-BRAND-009 | Products and services | U, N2 | V1/P0 | 3 | none | Maintain fact sheet, pricing validity and approved CTAs; agent flags unknown facts. |
| BB-BRAND-010 | Equipment and crew | U | V1/P0 | 3 | none | Store cameras, microphones, lighting, operators and capabilities; shot plan respects availability. |
| BB-BRAND-011 | Budget and schedule constraints | U | V1/P0 | 3 | none | Record budget, blocked dates, filming time and travel limits; planner avoids conflicts. |
| BB-BRAND-012 | Memory review and versioning | B | V1/P0 | 3 | none | User can inspect, correct, disable and delete remembered facts; history distinguishes source and inference. |

Baseline dependencies: ACC, CORE; per-feature additions in JSON.


## DISC — Discovery and research

| ID | Feature | Origin | Target / priority | Phase | Gate | Acceptance criterion |
|---|---|---|---|---|---|---|
| BB-DISC-001 | Niche/topic search | J3 | V1/P0 | 4 | none | Search user-entered topics in authorized datasets; results display source and collection date. |
| BB-DISC-002 | Instagram viral-video search at scale | J3 | V1/P0 | 4 | discovery-data-access | Prove authorized commercial data source supports relevant public Reels search with legal retention and coverage; otherwise disabled. |
| BB-DISC-003 | Competitor watchlist | U, J3 | V1/P1 | 4 | discovery-data-access | Retrieve only permitted account/media metrics; unsupported account types show limitations. |
| BB-DISC-004 | Hashtag/topic discovery | J3, B | V1/P1 | 4 | discovery-data-access | Return authorized results with data age and source; no synthetic engagement values. |
| BB-DISC-005 | Search filters | J3 | V1/P0 | 4 | none | Filter available results by topic, language, date and metric; unavailable filter is disabled. |
| BB-DISC-006 | Outlier scoring | J3 | V1/P1 | 4 | none | Compute documented relative metric only with adequate baseline; show sample count and missing values. |
| BB-DISC-007 | Sort by observed metrics | J3 | V1/P0 | 4 | none | Sort only known view/engagement values; unknowns remain unknown. |
| BB-DISC-008 | Inspiration library | J3 | V1/P0 | 4 | none | Save reference URL, author label, notes, permitted metrics and tags to workspace. |
| BB-DISC-009 | Manual link/reference import | B | V1/P0 | 4 | none | Import link and user-entered context without scraping protected data; usable offline after metadata save. |
| BB-DISC-010 | Reference pattern analysis | J3 | V1/P0 | 4 | none | Extract hook, format, CTA and structure from authorized text/media; distinguish observations and hypotheses. |
| BB-DISC-011 | Content format library | J4 | V1/P1 | 4 | none | Provide original reusable educational, comparison, FAQ and storytelling structures. |
| BB-DISC-012 | Web research with citations | J1, B | V1/P0 | 4 | none | Every external factual claim links to source and date or is marked unverified. |
| BB-DISC-013 | Local market and occasion research | U, B | V1/P1 | 4 | none | Use Persian search sources and curated calendar events; no invented trend ranking. |
| BB-DISC-014 | Repurpose articles and own content | J5 | V1/P1 | 4 | none | Create fresh briefs from authorized source URL/text and preserve provenance. |
| BB-DISC-015 | Research-to-brief handoff | J1, J3 | V1/P0 | 4 | none | Save selected reference to new content brief; no duplicate project on retry. |
| BB-DISC-016 | Discovery data quality controls | B | V1/P0 | 4 | none | Track coverage, freshness, license, confidence, missingness and provider outages. |

Baseline dependencies: ACC, BRAND, CORE; per-feature additions in JSON.


## PLAN — Strategy and content planning

| ID | Feature | Origin | Target / priority | Phase | Gate | Acceptance criterion |
|---|---|---|---|---|---|---|
| BB-PLAN-001 | 30-day action plan | U, J1 | V1/P0 | 4 | none | Generate N dated content proposals honoring goals, resources and publishing days; show conflicts before commit. |
| BB-PLAN-002 | Editable planning horizon | B | V1/P0 | 3 | none | Plan week/month/custom period; existing approved content remains unchanged unless selected. |
| BB-PLAN-003 | Content brief structure | J2, U | V1/P0 | 3 | none | Save topic, goal, audience, reference, hook, format, CTA and target length under unique ID. |
| BB-PLAN-004 | Goal and pillar balancing | U, J1 | V1/P0 | 4 | none | Display planned mix; flag deviations from agreed content strategy. |
| BB-PLAN-005 | Publishing cadence | J1 | V1/P0 | 3 | none | Respect holidays, blocked days, frequency and timezone; permit explicit override. |
| BB-PLAN-006 | Calendar views | J5, N1 | V1/P0 | 3 | none | Month/week/list views use same underlying project records and reflect drag changes. |
| BB-PLAN-007 | Solar Hijri and Gregorian calendar | N1, U | V1/P0 | 3 | none | Convert date round trips including leap years; persist UTC instant plus IANA zone. |
| BB-PLAN-008 | Official and custom occasions | N1, N4 | V1/P1 | 3 | none | Show sourced occasion metadata; allow custom date and hide irrelevant events. |
| BB-PLAN-009 | Production vs publication dates | U | V1/P0 | 3 | none | Track separate filming, edit, approval and publication dates; date moves warn about dependencies. |
| BB-PLAN-010 | Content series and dependencies | U, B | V1/P1 | 3 | none | Link follow-up content; changing upstream project marks dependent drafts for review. |
| BB-PLAN-011 | Batch filming planner | U, B | V1/P1 | 3 | none | Group by location, equipment and crew; conflicts and estimated sessions visible. |
| BB-PLAN-012 | Plan version and approval | U, B | V1/P0 | 3 | none | Show diff, accept/reject selected proposals and preserve prior plan. |
| BB-PLAN-013 | Reusable plan templates | B | V1/P1 | 3 | none | Instantiate new drafts without changing template or duplicating existing IDs. |

Baseline dependencies: AGT, BRAND, CORE, DISC; per-feature additions in JSON.


## WORK — Production workflow and media library

| ID | Feature | Origin | Target / priority | Phase | Gate | Acceptance criterion |
|---|---|---|---|---|---|---|
| BB-WORK-001 | Unified content ID and project detail | U | V1/P0 | 3 | none | One stable ID connects research, script, media, subtitles, publishing and metrics. |
| BB-WORK-002 | Kanban board | U | V1/P0 | 3 | none | Drag validated content transitions; invalid or blocked steps explain missing prerequisites. |
| BB-WORK-003 | Configurable workflow stages | U, B | V1/P1 | 3 | none | Allow stage labels and optional steps without bypassing publish approval or losing history. |
| BB-WORK-004 | External editing path | U | V1/P0 | 3 | none | Register externally edited file and revision; editor placeholder cannot render or mutate media. |
| BB-WORK-005 | Status and activity history | U | V1/P0 | 3 | none | Show who changed state, when and why; audit events append-only. |
| BB-WORK-006 | Checklists and task dependencies | U, B | V1/P1 | 3 | none | Track required shot/approval tasks; incomplete items prevent gated transition. |
| BB-WORK-007 | Draft revisions and comparison | B | V1/P0 | 3 | none | Compare and restore previous script/brief/subtitle revisions without overwriting original assets. |
| BB-WORK-008 | Asset import | U | V1/P0 | 3 | none | Import local video/audio/image; capture codec, orientation, duration and path; originals remain unchanged. |
| BB-WORK-009 | Media relink and missing files | B | V1/P0 | 3 | none | Detect moved files and validate relink against media identity; no silent substitution. |
| BB-WORK-010 | Asset tagging and search | B | V1/P1 | 3 | none | Filter by content ID, location, date and type; show reference usage before removal. |
| BB-WORK-011 | Local cache and storage controls | B | V1/P0 | 3 | none | Clear generated caches without deleting source assets; disk space checked before render. |
| BB-WORK-012 | Content archive and recovery | B | V1/P0 | 3 | none | Archive/restore with associations intact; destructive deletion requires confirmation. |
| BB-WORK-013 | Dashboard and alerts | B | V1/P0 | 3 | none | Show counts by stage, upcoming deadlines, blocked tasks and sync status from actual records. |
| BB-WORK-014 | Project export and backup | B | V1/P0 | 3 | none | Export portable manifest and selected owned assets; restore into isolated test workspace. |

Baseline dependencies: ACC, CORE; per-feature additions in JSON.


## AGT — Personal AI agent

| ID | Feature | Origin | Target / priority | Phase | Gate | Acceptance criterion |
|---|---|---|---|---|---|---|
| BB-AGT-001 | Provider-independent AI gateway | U, B | V1/P0 | 4 | AI provider eligibility | At least one legally available provider passes text/image structured output and cost/error tests. |
| BB-AGT-002 | Context-aware chat | U, J1 | V1/P0 | 4 | none | Agent sees active project and allowed brand data only; user can change context explicitly. |
| BB-AGT-003 | Structured tool calling | U, J6 | V1/P0 | 4 | none | Validate typed inputs and authorization before executing; malformed tool call causes no mutation. |
| BB-AGT-004 | Model routing and budget | B | V1/P0 | 4 | none | Route by capability and per-workspace quota; report usage and degrade gracefully. |
| BB-AGT-005 | Agent task plan and progress | U, B | V1/P0 | 4 | none | Show task steps and execution outcomes; cancellation prevents uncommitted actions. |
| BB-AGT-006 | Multimodal analysis | U | V1/P0 | 4 | none | Accept authorized images/audio summaries; show evidence and uncertainty; no automatic raw video upload. |
| BB-AGT-007 | Long-term memory retrieval | U, J1 | V1/P0 | 4 | none | Retrieve relevant approved facts; deleted or other-brand facts never returned. |
| BB-AGT-008 | Tool permissions and approval | U, B | V1/P0 | 4 | none | External send/publish, major schedule change and destructive operations require configured approval. |
| BB-AGT-009 | Proposal diff and undo | U, B | V1/P0 | 4 | none | Apply approved revision atomically; revert internal changes; external sends cannot claim undo. |
| BB-AGT-010 | Scheduled analytics review | U | V1/P0 | 4 | none | Generate periodic review from available metrics; notify without unsupervised cancellation of content. |
| BB-AGT-011 | Prompt-injection defenses | B | V1/P0 | 4 | none | Treat web pages, messages and transcripts as untrusted; attempts to expose secrets or invoke tools fail. |
| BB-AGT-012 | Source-grounded recommendations | U, B | V1/P0 | 4 | none | Show sources, assumptions and confidence; unsupported data marked unavailable. |
| BB-AGT-013 | Conversation history | B | V1/P1 | 4 | none | Search, rename, export and delete own chats; retention visible. |
| BB-AGT-014 | Service outage fallback | B | V1/P0 | 4 | none | Local workspace remains usable; failed AI requests are retryable without duplicate charges or actions. |
| BB-AGT-015 | Agent evaluation suite | B | V1/P0 | 4 | none | Run fixtures for Persian, grounding, constraints, tool permission, isolation and regression. |

Baseline dependencies: ACC, BRAND, CORE, WORK; per-feature additions in JSON.


## DIR — Director studio and filming

| ID | Feature | Origin | Target / priority | Phase | Gate | Acceptance criterion |
|---|---|---|---|---|---|---|
| BB-DIR-001 | Personalized script generation | U, J1 | V1/P0 | 5 | none | Produce original Persian/English hook, body and CTA respecting approved facts and duration. |
| BB-DIR-002 | Script editor and variants | J1 | V1/P0 | 5 | none | Edit, shorten, rewrite angle and compare versions; preserve selected approved script. |
| BB-DIR-003 | Estimated speaking duration | U, B | V1/P0 | 5 | none | Estimate from word count and user pace; show as estimate and allow manual calibration. |
| BB-DIR-004 | Scene decomposition | U | V1/P0 | 5 | none | Break script into timed scenes with dialogue and purpose; scene durations reconcile with target. |
| BB-DIR-005 | Location library | U | V1/P0 | 5 | none | Store user-authorized images, descriptions and availability per location. |
| BB-DIR-006 | Visual location assessment | U | V1/P0 | 5 | none | Identify visible features, uncertainties and missing measurements; no invented dimensions or lighting guarantees. |
| BB-DIR-007 | Location selection | U | V1/P0 | 5 | none | Recommend feasible indoor/outdoor location from budget, resources and user-approved candidates. |
| BB-DIR-008 | Shot list and camera directions | U | V1/P0 | 5 | none | For each scene output framing, angle, movement, props, audio and practical setup. |
| BB-DIR-009 | Lighting and sound guidance | U | V1/P0 | 5 | none | Recommendations tied to visible conditions or stated equipment; request verification when uncertain. |
| BB-DIR-010 | B-roll and insert shot plan | U, J7 | V1/P0 | 5 | none | Suggest feasible extra shots, timestamps and purpose without automatic timeline editing in V1. |
| BB-DIR-011 | Storyboard | U | V1/P1 | 5 | none | Scene cards show shot description and optional licensed/user-approved references; export shot sheet. |
| BB-DIR-012 | Filming checklist | U | V1/P0 | 5 | none | Generate gear, location, permissions and scene completion checklist. |
| BB-DIR-013 | Batch session and shot grouping | U | V1/P1 | 5 | none | Group shots by setup to reduce changes; retain project-scene mapping. |
| BB-DIR-014 | Teleprompter desktop | J2, B | V1/P1 | 5 | none | Show approved script with scroll speed, font size, mirror mode and pause; no camera capture required. |
| BB-DIR-015 | Filming handoff export | B | V1/P0 | 5 | none | Export script/shot list as text or printable HTML; includes revision and project ID. |
| BB-DIR-016 | Take notes and footage association | U, B | V1/P0 | 5 | none | Attach recorded file to scene/take, mark selected take and identify missing scenes. |
| BB-DIR-017 | Mobile camera recording companion | J2 | Future/P2 | Future | disabled | Placeholder only; V1 cannot claim mobile recording support. |

Baseline dependencies: AGT, BRAND, DISC, PLAN, WORK; per-feature additions in JSON.


## MEDIA — Local media engine

| ID | Feature | Origin | Target / priority | Phase | Gate | Acceptance criterion |
|---|---|---|---|---|---|---|
| BB-MEDIA-001 | Media probing and format validation | U, B | V1/P0 | 6 | none | Probe common supported inputs and reject corrupt/unsupported formats with clear errors. |
| BB-MEDIA-002 | Local decode and playback | U | V1/P0 | 6 | none | Play reference 1080p footage with synchronized audio and video; seek accurate to defined tolerance. |
| BB-MEDIA-003 | Frame/timebase model | B | V1/P0 | 6 | none | Use rational timestamps; VFR, rotation and frame-rate fixtures retain timing. |
| BB-MEDIA-004 | Preview pipeline | B | V1/P0 | 6 | none | Render subtitle overlays in same coordinate/time model as export; golden frames agree within tolerance. |
| BB-MEDIA-005 | Proxy preview | B | V1/P1 | 6 | none | Generate low-resolution proxy linked to originals; export reads originals. |
| BB-MEDIA-006 | Audio extraction and waveform | C2, B | V1/P0 | 6 | none | Generate local waveform/audio without altering source; timeline seek aligns with speech. |
| BB-MEDIA-007 | Volume adjustment | C2 | V1/P0 | 6 | none | Adjust gain and preview clipping warnings; export matches approved levels. |
| BB-MEDIA-008 | Noise reduction | C1, C2 | V1/P0 | 6 | none | Compare original/processed audio; bypass available; tests verify no severe speech distortion. |
| BB-MEDIA-009 | Aspect ratio and fit controls | C1, J2 | V1/P0 | 6 | none | Output 9:16, 16:9, 1:1 with crop/fit; no multi-clip editing. |
| BB-MEDIA-010 | Overlay text and bottom gradient | C2 | V1/P0 | 6 | none | Place non-destructive text, shadow and gradient overlays; preview/export match. |
| BB-MEDIA-011 | Bounded trim for subtitle preparation | C1, B | V1/P1 | 6 | none | Optional single-source in/out selection; no clip assembly or general timeline editing. |
| BB-MEDIA-012 | Render job management | U | V1/P0 | 6 | none | Local render supports cancel, progress and temporary output cleanup; atomic finalization. |
| BB-MEDIA-013 | Hardware encoding and CPU fallback | U, B | V1/P0 | 6 | none | Detect supported encoder at runtime; unsupported hardware falls back with explicit profile. |
| BB-MEDIA-014 | MP4 export profiles | C1 | V1/P0 | 6 | none | Export H.264/AAC compatible profiles including 1080p and capability-gated 4K; validate output by decode. |
| BB-MEDIA-015 | Quality and bitrate controls | C1, B | V1/P0 | 6 | none | Expose resolution, bitrate/quality and expected size; no promise of lossless re-encoding. |
| BB-MEDIA-016 | Asset fingerprint and reproducibility | B | V1/P0 | 6 | none | Render manifest records source identity, revisions, font versions and export settings. |
| BB-MEDIA-017 | Resumable upload of final export | U | V1/P0 | 7 | none | Interrupted transfer resumes from acknowledged chunks and verifies checksum; raw file not uploaded by default. |

Baseline dependencies: CORE, WORK; per-feature additions in JSON.


## SUB — Subtitle studio

| ID | Feature | Origin | Target / priority | Phase | Gate | Acceptance criterion |
|---|---|---|---|---|---|---|
| BB-SUB-001 | Automatic multilingual transcription | C1 | V1/P0 | 6 | none | Local multilingual engine transcribes benchmark Persian and English clips; unsupported language/model explicit. |
| BB-SUB-002 | Language selection and detection | C1 | V1/P0 | 6 | none | User chooses or confirms detected language; mixed Persian/English benchmark included. |
| BB-SUB-003 | Word-level timings | U, C1 | V1/P0 | 6 | none | Store aligned words with confidence and timestamp bounds; low-confidence segments highlighted. |
| BB-SUB-004 | Script-assisted alignment | U | V1/P0 | 6 | none | Align spoken transcript to approved script for hints; preserve deviations, omissions and actual speech. |
| BB-SUB-005 | Regenerate with alternate model | C1 | V1/P0 | 6 | none | Switch installed model or approved hybrid provider and compare revisions; retain manual edits unless user chooses replacement. |
| BB-SUB-006 | Hybrid audio-only transcription | U, B | V1/P1 | 6 | none | Explicit consent sends only extracted audio to permitted provider; no raw video transfer. |
| BB-SUB-007 | Model downloads and offline mode | U, B | V1/P0 | 6 | none | Verify model checksums, resume downloads and allow offline inference after installation. |
| BB-SUB-008 | Transcript editor | C1 | V1/P0 | 6 | none | Edit/insert/delete words, Persian half-space and punctuation; undo/redo persists valid revisions. |
| BB-SUB-009 | Subtitle timeline | C1, C2 | V1/P0 | 6 | none | Drag/split/merge cues and align to waveform; invalid overlaps/bounds prevented or explained. |
| BB-SUB-010 | Words per cue and line count | C2 | V1/P0 | 6 | none | Reflow to configured words/lines while preserving source timings and manual locks. |
| BB-SUB-011 | Dynamic word highlighting | C1 | V1/P0 | 6 | none | Highlight active word from exact timeline; seeking and export produce same state. |
| BB-SUB-012 | Animated captions | C1 | V1/P0 | 6 | none | Template animation supports timing, easing and deterministic seek/export. |
| BB-SUB-013 | Per-word emphasis | U, C1 | V1/P0 | 6 | none | Apply manual or agent-suggested emphasis without modifying spoken words. |
| BB-SUB-014 | Typography controls | C1, C2 | V1/P0 | 6 | none | Adjust licensed fonts, fallback, size, weight, tracking, line height, color and alignment. |
| BB-SUB-015 | Outline, shadow and background | C1, C2 | V1/P0 | 6 | none | Tune stroke/shadow/box/opacity; preview and rendered pixels agree. |
| BB-SUB-016 | Position and safe area | C1 | V1/P0 | 6 | none | Drag overlay, snap and show configurable Instagram UI-safe guides. |
| BB-SUB-017 | Ready-made templates | C2, U | V1/P0 | 6 | none | Ship original templates with Persian previews; initial quantity approved after audit, not claimed parity. |
| BB-SUB-018 | Save custom template | C1 | V1/P0 | 6 | none | Save editable style as versioned reusable preset without including private transcript. |
| BB-SUB-019 | Translation and bilingual output | C1 | V1/P0 | 6 | none | Translate selected cues via approved service/model; retain original and timings; support stacked languages. |
| BB-SUB-020 | Glossary and names | U, B | V1/P0 | 6 | none | Apply brand terms as hints and suggestions; display changes before confirmation. |
| BB-SUB-021 | SRT import and export | C1 | V1/P0 | 6 | none | Round-trip UTF-8 cue text and timing within format precision. |
| BB-SUB-022 | ASS/VTT exports | B | V1/P1 | 6 | none | Export valid files and document style/animation limitations by format. |
| BB-SUB-023 | Burned-in video export | C1 | V1/P0 | 6 | none | Render approved transcript/style locally into MP4; inspect beginning/middle/end and sync. |
| BB-SUB-024 | Caption and hashtag generation | C1, N1 | V1/P0 | 6 | none | Generate publication copy from approved transcript and brand; user edits before scheduling. |
| BB-SUB-025 | Music/lyric alignment | C1 | V1/P1 | 6 | none | Test rights-cleared singing samples; report uncertain words and no guaranteed accuracy. |
| BB-SUB-026 | Batch style application | U, B | V1/P1 | 6 | none | Apply preset to selected projects with preview; no source mutation. |

Baseline dependencies: BRAND, MEDIA, WORK; per-feature additions in JSON.


## TPL — Template and font library

| ID | Feature | Origin | Target / priority | Phase | Gate | Acceptance criterion |
|---|---|---|---|---|---|---|
| BB-TPL-001 | Font library and fallback | U, C2 | V1/P0 | 6 | none | Install and preview licensed Persian/Latin fonts; missing glyphs fallback consistently. |
| BB-TPL-002 | Commercial redistribution review | U, B | V1/P0 | 6 | asset licensing | Every bundled font/template/asset has recorded license and redistribution rights; unapproved assets excluded. |
| BB-TPL-003 | Template catalog and filters | C2, U | V1/P0 | 6 | none | Browse original style presets by language, content type and visual style. |
| BB-TPL-004 | Template package updates | U, B | V1/P1 | 6 | none | Download signed versioned packs independently; prior projects keep pinned style version. |
| BB-TPL-005 | Template import/export | B | V1/P1 | 6 | none | Validate schema, assets and size limits; reject executable content and missing rights metadata. |
| BB-TPL-006 | Brand preset defaults | J2, U | V1/P0 | 6 | none | Select per-brand default style; explicit per-project override retained. |

Baseline dependencies: BRAND, CORE, MEDIA; per-feature additions in JSON.


## SOC — Instagram connection and platform adapters

| ID | Feature | Origin | Target / priority | Phase | Gate | Acceptance criterion |
|---|---|---|---|---|---|---|
| BB-SOC-001 | Official Instagram OAuth | U, N1 | V1/P0 | 7 | Meta/API entitlement and live validation | Connect an approved professional test account through official login; no password collection. |
| BB-SOC-002 | Capability and scope negotiation | B | V1/P0 | 7 | Meta/API entitlement and live validation | Detect actual grants, account type and API version; disable operations without required scope. |
| BB-SOC-003 | Token storage and renewal | B | V1/P0 | 7 | none | Encrypt server-side tokens; refresh or reauthorize safely; never expose tokens in logs/client. |
| BB-SOC-004 | Disconnect and revocation | B | V1/P0 | 7 | none | Stop scheduled/automation actions after revocation; mark dependent jobs blocked. |
| BB-SOC-005 | Webhook verification | N3, B | V1/P0 | 7 | Meta/API entitlement and live validation | Verify signed events, reject invalid signatures and deduplicate replayed events. |
| BB-SOC-006 | Multiple Instagram accounts | N1 | V1/P0 | 7 | Meta/API entitlement and live validation | Connect authorized distinct accounts; actions use explicitly selected target and brand. |
| BB-SOC-007 | Rate limits and error mapping | B | V1/P0 | 7 | none | Backoff on provider limits; show actionable auth/policy/quota failures without duplicate effects. |
| BB-SOC-008 | Platform capability placeholders | U | V1/P0 | 7 | none | Display future YouTube/TikTok as disabled; server rejects calls and has no OAuth endpoints enabled for them. |

Baseline dependencies: ACC, CORE; per-feature additions in JSON.


## PUB — Publishing studio

| ID | Feature | Origin | Target / priority | Phase | Gate | Acceptance criterion |
|---|---|---|---|---|---|---|
| BB-PUB-001 | Instagram image publishing | N1 | V1/P0 | 7 | Meta/API entitlement and live validation | Publish approved image to test professional account and reconcile returned post ID. |
| BB-PUB-002 | Instagram Reel publishing | N1 | V1/P0 | 7 | Meta/API entitlement and live validation | Validate and publish final Reel; poll processing and reconcile external ID. |
| BB-PUB-003 | Instagram carousel publishing | N1 | V1/P0 | 7 | Meta/API entitlement and live validation | Validate ordered supported media and publish exactly one carousel; reconcile IDs. |
| BB-PUB-004 | Instagram Stories publishing | N1 | V1/P0 | 7 | Meta/API entitlement and live validation | Verify eligible account type and supported media; publish and reconcile within approved API. |
| BB-PUB-005 | Draft and preview | N1 | V1/P0 | 7 | none | Save caption, selected account, media, cover and publication settings; preview labeled approximate. |
| BB-PUB-006 | Caption editor and AI suggestions | N1, C1 | V1/P0 | 7 | none | Compose/edit caption, CTA and hashtags with length validation and explicit approval. |
| BB-PUB-007 | Cover image selection | U, B | V1/P1 | 7 | Meta/API entitlement and live validation | Test supported cover mechanism and show unsupported placements before scheduling. |
| BB-PUB-008 | First comment scheduling | N4 | V1/P1 | 7 | Meta/API entitlement and live validation | Verify supported comment operation after publication; avoid duplicate first comments on retry. |
| BB-PUB-009 | Publication time and timezone | U, N1 | V1/P0 | 7 | none | Convert selected local time to UTC; show timezone, past-time policy and DST conflicts. |
| BB-PUB-010 | Server-side scheduler | U, N1 | V1/P0 | 7 | Meta/API entitlement and live validation | Publish approved ready asset while desktop offline; retry and reconcile ambiguous provider response. |
| BB-PUB-011 | Recurring posts | N1 | V1/P1 | 7 | Meta/API entitlement and live validation | Explicit repeat rules create separate approved occurrences; enforce platform policy and deduplication. |
| BB-PUB-012 | Timed deletion | N1 | V1/P1 | 7 | Meta/API entitlement and live validation | Prove supported delete operation for selected login/media; otherwise provide manual reminder, never claim deletion. |
| BB-PUB-013 | Publication queue and calendar | N1 | V1/P0 | 7 | none | Show draft, approved, queued, processing, sent, failed and unknown outcomes with history. |
| BB-PUB-014 | Reschedule and cancel | N1, B | V1/P0 | 7 | none | Cancel or reschedule before irreversible dispatch; in-flight state clearly reported. |
| BB-PUB-015 | Publication readiness checks | B | V1/P0 | 7 | none | Validate asset hash, metadata, permission, approval and durable availability before queueing. |
| BB-PUB-016 | Manual publishing fallback | B | V1/P0 | 7 | none | Export final media and copy caption; mark manual completion only with confirmed external reference. |
| BB-PUB-017 | Post-publication reconciliation | B | V1/P0 | 7 | Meta/API entitlement and live validation | Map remote post ID and timestamp to approved revision; missing result enters UNKNOWN rather than blind retry. |

Baseline dependencies: MEDIA, PLAN, SOC, WORK; per-feature additions in JSON.


## AUTO — Automation studio

| ID | Feature | Origin | Target / priority | Phase | Gate | Acceptance criterion |
|---|---|---|---|---|---|---|
| BB-AUTO-001 | Keyword-triggered comment-to-DM | U, N2 | V1/P0 | 7 | Meta/API entitlement and live validation | On approved post, normalize Persian/English keyword and send one eligible private reply; duplicate events do not resend. |
| BB-AUTO-002 | Public comment auto-reply | N2 | V1/P0 | 7 | Meta/API entitlement and live validation | Send configured public reply when permitted; respect per-rule cooldown and moderation. |
| BB-AUTO-003 | Incoming DM keyword response | N2 | V1/P0 | 7 | Meta/API entitlement and live validation | Match configured inbound message and respond only within allowed messaging policy. |
| BB-AUTO-004 | Rule scope and matching modes | N2, B | V1/P0 | 7 | none | Scope by account/post; exact/contains/normalized match and priority resolve deterministic conflicts. |
| BB-AUTO-005 | Persian keyword normalization | U, B | V1/P0 | 7 | none | Normalize Arabic/Persian letter variants, spaces and half-spaces without altering logged original. |
| BB-AUTO-006 | Response library | N2, N3 | V1/P0 | 7 | none | Create reusable text and supported media templates with version history. |
| BB-AUTO-007 | Rich replies and buttons | N2 | V1/P1 | 7 | Meta/API entitlement and live validation | Validate text, image, audio, link, buttons and supported limits against real provider responses. |
| BB-AUTO-008 | FAQ / icebreakers | N2 | V1/P1 | 7 | Meta/API entitlement and live validation | Verify eligible configuration and display on actual account; unsupported menu entry disabled. |
| BB-AUTO-009 | Persistent menu | N2 | V1/P1 | 7 | Meta/API entitlement and live validation | Configure permitted menu elements and test selection events. |
| BB-AUTO-010 | Product and service carousel | N2, N3 | V1/P1 | 7 | Meta/API entitlement and live validation | Render approved catalog cards via supported messaging format; fallback links explicit. |
| BB-AUTO-011 | Conditional follow check | N2 | V1/P1 | 7 | Meta/API entitlement and live validation | Verify official authorized follow-status access and interaction context; unknown status must not be treated as not following. |
| BB-AUTO-012 | Form builder | N2, N3 | V1/P0 | 7 | Meta/API entitlement and live validation | Create consented form with typed fields, validation and branching; test completed authorized conversation flow. |
| BB-AUTO-013 | Form response storage and export | N2, N3 | V1/P0 | 7 | none | Persist authorized submissions with consent metadata, role restrictions and CSV export. |
| BB-AUTO-014 | Lead capture and deduplication | N3 | V1/P0 | 7 | none | Extract explicitly supplied contact data, validate and deduplicate; allow deletion and retention control. |
| BB-AUTO-015 | Reminder and follow-up | N2 | V1/P1 | 7 | Meta/API entitlement and live validation | Check consent, allowed window and approved message type at execution; suppress outside policy. |
| BB-AUTO-016 | Flow branching and actions | N2, B | V1/P0 | 7 | none | Execute deterministic conditions, next steps and terminal states; no infinite loops. |
| BB-AUTO-017 | Test simulator | B | V1/P0 | 7 | none | Simulate inbound events and rule path with no actual sends; show blocked permission conditions. |
| BB-AUTO-018 | Rule activation and versioning | B | V1/P0 | 7 | none | Draft, test, approve and activate a version; running events use recorded version. |
| BB-AUTO-019 | Human handoff and pause | N1, B | V1/P0 | 7 | none | Assigned agent pauses automation for conversation; explicit resume and audit. |
| BB-AUTO-020 | Automation delivery audit | B | V1/P0 | 7 | none | Record trigger, rule, action, result and suppression reason with masked personal data. |
| BB-AUTO-021 | Anti-spam and loop safeguards | B | V1/P0 | 7 | none | Cap replies per user/rule; reject self-generated/replayed events; obey provider policies. |

Baseline dependencies: ACC, PUB, SOC; per-feature additions in JSON.


## INBOX — Inbox and moderation

| ID | Feature | Origin | Target / priority | Phase | Gate | Acceptance criterion |
|---|---|---|---|---|---|---|
| BB-INBOX-001 | Unified Instagram inbox | N1, N3 | V1/P0 | 7 | Meta/API entitlement and live validation | Show eligible authorized conversations and comments, with sync freshness and pagination. |
| BB-INBOX-002 | Conversation history | N3 | V1/P0 | 7 | Meta/API entitlement and live validation | Load provider-permitted history; distinguish inaccessible historical messages. |
| BB-INBOX-003 | Manual message replies | N1, N3 | V1/P0 | 7 | Meta/API entitlement and live validation | Send allowed reply from selected account; show policy window and outcome. |
| BB-INBOX-004 | Manual comment replies | N1 | V1/P0 | 7 | Meta/API entitlement and live validation | Reply to eligible comments and reconcile external response ID. |
| BB-INBOX-005 | Comment moderation | N1, B | V1/P1 | 7 | Meta/API entitlement and live validation | Verify hide/unhide/delete capabilities separately; confirmation before irreversible actions. |
| BB-INBOX-006 | Unread and follow-up filters | N1 | V1/P0 | 7 | none | Filter local read/replied/assigned states without falsely claiming provider read status. |
| BB-INBOX-007 | Tags and categorization | N1 | V1/P0 | 7 | none | Create and apply tags with search and filtering; no cross-tenant exposure. |
| BB-INBOX-008 | Conversation assignment and notes | N1 | V1/P1 | 7 | none | Assign to teammate and save internal notes, never transmitted to customer. |
| BB-INBOX-009 | AI reply drafting | N1, B | V1/P0 | 7 | none | Suggest response using approved product facts; user approves or explicitly configured policy sends. |
| BB-INBOX-010 | Export conversations/comments | N1 | V1/P0 | 7 | none | Export authorized fields for selected scope with privacy/role controls. |
| BB-INBOX-011 | Inbox notifications | N1, B | V1/P0 | 7 | none | Notify new eligible interactions; repeated webhook triggers one notification. |
| BB-INBOX-012 | Conversation search | N1, B | V1/P1 | 7 | none | Search authorized cached messages by text/tag, show sync completeness. |

Baseline dependencies: ACC, AUTO, SOC; per-feature additions in JSON.


## ANL — Analytics and adaptive strategy

| ID | Feature | Origin | Target / priority | Phase | Gate | Acceptance criterion |
|---|---|---|---|---|---|---|
| BB-ANL-001 | Account-level insights | N1, J5 | V1/P0 | 8 | Meta/API entitlement and live validation | Retrieve eligible account metrics with provider time window, granularity and freshness. |
| BB-ANL-002 | Media-level insights | N1, J2 | V1/P0 | 8 | Meta/API entitlement and live validation | Fetch actual supported metrics for linked Instagram content and media type; missing values null. |
| BB-ANL-003 | Historical metric snapshots | B | V1/P0 | 8 | none | Store timestamped snapshots without rewriting prior observations; handle revised metrics. |
| BB-ANL-004 | Dashboard and date ranges | N1 | V1/P0 | 8 | none | Show authorized series, comparisons and explicit denominators; empty data not rendered as zero. |
| BB-ANL-005 | Content metadata linkage | U | V1/P0 | 8 | none | Link metrics to exact script, hook, goal, style, location and publication revision. |
| BB-ANL-006 | Age-normalized comparisons | U, B | V1/P0 | 8 | none | Compare same media type/goal and similar post age; expose sample count and uncertainty. |
| BB-ANL-007 | Retention and watch-time metrics | U | V1/P1 | 8 | Meta/API entitlement and live validation | Use only metrics returned by eligible API; missing retention never fabricated. |
| BB-ANL-008 | Conversion attribution | U, B | V1/P1 | 8 | none | Link eligible form/keyword outcomes to source content with attribution limits; no inferred sales claims. |
| BB-ANL-009 | Content pillar and format report | U | V1/P0 | 8 | none | Aggregate actual results by approved classification; show counts and missingness. |
| BB-ANL-010 | Periodic AI performance review | U, J5 | V1/P0 | 8 | none | Summarize evidence, caveats, goal alignment and recommendations without inferring causality from correlation. |
| BB-ANL-011 | Adaptive content plan proposal | U | V1/P0 | 8 | none | Propose retain/replace/reschedule experiments with rationale and diff; no unilateral changes to approved posts. |
| BB-ANL-012 | Experiment tracking | U, B | V1/P1 | 8 | none | Track hypothesis, comparison cohort and observed outcome; no claim of randomized A/B if absent. |
| BB-ANL-013 | Export reports | N1, B | V1/P1 | 8 | none | Export authorized data and readable reports with source timestamps and calculation definitions. |
| BB-ANL-014 | Metrics quality and audit | B | V1/P0 | 8 | none | Handle stale, revoked, incomplete and deprecated metrics; reproduce calculations from snapshots. |

Baseline dependencies: AGT, PUB, SOC, WORK; per-feature additions in JSON.


## FUT — Deferred capabilities

| ID | Feature | Origin | Target / priority | Phase | Gate | Acceptance criterion |
|---|---|---|---|---|---|---|
| BB-FUT-001 | Non-destructive multitrack video timeline | U, J7 | V2/P2 | V2 | disabled | Future specification only; disabled in V1. |
| BB-FUT-002 | Clip splitting, assembly and ripple editing | U, J7 | V2/P2 | V2 | disabled | Future specification only; disabled in V1. |
| BB-FUT-003 | Transitions, color correction and keyframes | U, J7 | V2/P2 | V2 | disabled | Future specification only; disabled in V1. |
| BB-FUT-004 | Auto jump-cut and silence removal | J2 | V2/P2 | V2 | disabled | Future specification only; not silently enabled in subtitle module. |
| BB-FUT-005 | AI B-roll insertion and stock search | J7 | V2/P2 | V2 | disabled | Future specification only; asset licensing gate remains. |
| BB-FUT-006 | Stock images, GIFs and green screen | J2, J7 | V2/P2 | V2 | disabled | Future specification only; asset rights and compositing tests required. |
| BB-FUT-007 | Long video clipping and audio-to-video | J2 | V2/P2 | V2 | disabled | Future specification only; disabled in V1. |
| BB-FUT-008 | Music, sound effects and advanced audio mix | J2, J7 | V2/P2 | V2 | disabled | Future specification only; license and audio processing gates. |
| BB-FUT-009 | Agent-driven video editing | J6, J7 | V2/P2 | V2 | disabled | Future specification only; typed tools and reversible edits required. |
| BB-FUT-010 | YouTube publishing and analytics | U | Future/P2 | Future | disabled | Disabled adapter and UI; no operational integration. |
| BB-FUT-011 | TikTok publishing and analytics | U | Future/P2 | Future | disabled | Disabled adapter and UI; no operational integration. |
| BB-FUT-012 | Other social networks | N1, J2 | Future/P2 | Future | disabled | No V1 adapter implementation; requires separate owner approval. |

Baseline dependencies: CORE, MEDIA, SOC; per-feature additions in JSON.

