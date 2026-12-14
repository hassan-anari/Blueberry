# Reconciled feature inventory — 0.2.0-freeze

277 requirements: 251 V1, 19 V2, 7 Future. All 248 original IDs retained, 29 new IDs (14 Director + 5 cross-cutting + 10 AI Production Studio V2 requirements). All production statuses NOT_IMPLEMENTED. Native feasibility evidence is separate. Original Phase 00 register remains unchanged. V1 includes gated targets, not a shipping guarantee. BB-SUB-019 moved to Future per prior addendum, subject to owner reconfirmation; no other existing version changes. New priority assignments are proposed. Four Agent C proposals below are excluded from count pending review.

Owner-approved future direction (2026-12-13): BB-FUT-013–022 define optional AI Production Studio alongside Video Editor in V2. All ten are disabled and NOT_IMPLEMENTED; no V1 or current corrective-wave scope change. Separate feasibility and approved V2 specification required. See `docs/phase00/PRODUCT_SPEC.md` and `docs/phase00/ROADMAP.md`.

| ID | Title | Target | Priority | Phase | Gate | Acceptance |
|---|---|---|---|---|---|---|
| BB-CORE-001 | Windows x64 desktop shell | V1 | P0 | 2 | none | Install and launch on clean supported Windows; no browser runtime required. |
| BB-CORE-002 | C99/CUI application boundary | V1 | P0 | 2 | none | Build pinned CUI and C core with reproducible CI; isolate third-party C++ behind C ABI. |
| BB-CORE-003 | Bilingual interface | V1 | P0 | 2 | none | Switch FA/EN and RTL/LTR without losing active project state; persisted on restart. |
| BB-CORE-004 | Persian text input and editing | V1 | P0 | 2 | none | Verify mixed-script multiline selection, cursor, clipboard, undo, half-space, IME and rendering on Windows. |
| BB-CORE-005 | Design system and navigation | V1 | P0 | 2 | none | Shared tokens, component states, dark/light themes and keyboard paths across modules. |
| BB-CORE-006 | Workspace identity and switching | V1 | P0 | 2 | none | Switch brands without cross-brand state or data leakage. |
| BB-CORE-007 | Local project database | V1 | P0 | 2 | none | Transactions, migrations and integrity checks preserve records after forced termination. |
| BB-CORE-008 | Offline workflow | V1 | P0 | 2 | none | Create and edit local projects while disconnected; clearly mark online-only operations. |
| BB-CORE-009 | Sync and conflicts | V1 | P0 | 2 | none | Outbox replays after reconnect; concurrent edits surface conflicts without silent overwrite. |
| BB-CORE-010 | Crash recovery and autosave | V1 | P0 | 2 | none | Recover last committed edits after forced process exit; corrupt file never replaces valid state. |
| BB-CORE-011 | Notifications and job center | V1 | P0 | 2 | none | Show progress, completion, cancellation and actionable errors per job. |
| BB-CORE-012 | Global search | V1 | P1 | 2 | none | Search authorized local content, scripts, assets and tags by Persian/English query. |
| BB-CORE-013 | Accessibility and scaling | V1 | P0 | 2 | none | Test keyboard navigation, focus, contrast and 100–200% DPI; document screen-reader gaps and release decision. |
| BB-CORE-014 | Diagnostics and privacy controls | V1 | P0 | 2 | none | Opt-in diagnostics redact secrets and content; export and delete local data. |
| BB-CORE-015 | Safe update mechanism | V1 | P0 | 2 | none | Reject tampered release; failed update keeps prior executable/data usable. |
| BB-CORE-016 | Platform capability registry | V1 | P0 | 2 | none | Instagram enabled only when configured; editor, YouTube and TikTok routes disabled without callable operations. |
| BB-ACC-001 | Register and authenticate | V1 | P0 | 2 | none | Verify account, expire sessions and revoke access; offline local editing follows documented entitlement policy. |
| BB-ACC-002 | Password recovery and session management | V1 | P0 | 2 | none | Expired or reused recovery tokens fail; user can revoke devices. |
| BB-ACC-003 | Multiple brand workspaces | V1 | P0 | 2 | none | Owner can create brands with isolated settings, accounts and assets. |
| BB-ACC-004 | Team invitations and roles | V1 | P1 | 2 | none | Invite and revoke members; server denies unauthorized cross-role operations. |
| BB-ACC-005 | Role-scoped publishing approval | V1 | P0 | 2 | none | Contributor cannot publish when approval is required; reviewer action is audited. |
| BB-ACC-006 | Assignments and accountability | V1 | P1 | 2 | none | Assign task or conversation; show current owner and history. |
| BB-ACC-007 | Plan entitlements and quotas | V1 | P0 | 2 | none | Server enforces AI credits, seats and connected account limits without blocking export of owned data. |
| BB-ACC-008 | Subscription purchase and renewals | V1 | P0 | 2 | payment/provider eligibility | Sandbox and live approved gateway callbacks reconcile once; refunds and failures are visible. |
| BB-ACC-009 | Billing and usage history | V1 | P1 | 2 | none | Show itemized usage and subscription state; retry does not charge twice. |
| BB-ACC-010 | Public website and downloads | V1 | P0 | 2 | none | Provide product, onboarding, signed installer download, support and privacy pages. |
| BB-ACC-011 | Account deletion and retention | V1 | P0 | 2 | none | Revoke tokens and remove user data according to published retention and legal obligations. |
| BB-ACC-012 | Admin console and support | V1 | P0 | 2 | none | Restricted administrators can investigate service state with redacted logs; actions audited. |
| BB-BRAND-001 | Guided brand onboarding | V1 | P0 | 3 | none | Capture business, field, offering, expertise and profile language; user confirms editable summary. |
| BB-BRAND-002 | Website-assisted profile | V1 | P1 | 3 | none | Extract accessible website facts with source URL; user approves before memory update. |
| BB-BRAND-003 | Audience and customer personas | V1 | P0 | 3 | none | Store segment, needs, geography, objections and preferred channels separately. |
| BB-BRAND-004 | Business goals and KPIs | V1 | P0 | 3 | none | Set ranked goals and measurable conversion proxies with target dates. |
| BB-BRAND-005 | Voice and tone profile | V1 | P0 | 3 | none | Save style samples, tone constraints and prohibited claims; generated script uses selected profile. |
| BB-BRAND-006 | Transcript-derived persona | V1 | P1 | 4 | none | With consent, derive proposed style patterns from prior transcripts and permit correction/deletion. |
| BB-BRAND-007 | Brand visual kit | V1 | P0 | 3 | none | Store authorized fonts, colors, logos and subtitle presets with per-brand defaults. |
| BB-BRAND-008 | Content pillars | V1 | P0 | 3 | none | Define pillars, audience intent and desired frequency; monthly plan respects allocation. |
| BB-BRAND-009 | Products and services | V1 | P0 | 3 | none | Maintain fact sheet, pricing validity and approved CTAs; agent flags unknown facts. |
| BB-BRAND-010 | Equipment and crew | V1 | P0 | 3 | none | Store cameras, microphones, lighting, operators and capabilities; shot plan respects availability. |
| BB-BRAND-011 | Budget and schedule constraints | V1 | P0 | 3 | none | Record budget, blocked dates, filming time and travel limits; planner avoids conflicts. |
| BB-BRAND-012 | Memory review and versioning | V1 | P0 | 3 | none | User can inspect, correct, disable and delete remembered facts; history distinguishes source and inference. |
| BB-DISC-001 | Niche/topic search | V1 | P0 | 4 | none | Search user-entered topics in authorized datasets; results display source and collection date. |
| BB-DISC-002 | Instagram viral-video search at scale | V1 | P0 | 4 | discovery-data-access | Prove authorized commercial data source supports relevant public Reels search with legal retention and coverage; otherwise disabled. |
| BB-DISC-003 | Competitor watchlist | V1 | P1 | 4 | discovery-data-access | Retrieve only permitted account/media metrics; unsupported account types show limitations. |
| BB-DISC-004 | Hashtag/topic discovery | V1 | P1 | 4 | discovery-data-access | Return authorized results with data age and source; no synthetic engagement values. |
| BB-DISC-005 | Search filters | V1 | P0 | 4 | none | Filter available results by topic, language, date and metric; unavailable filter is disabled. |
| BB-DISC-006 | Outlier scoring | V1 | P1 | 4 | none | Compute documented relative metric only with adequate baseline; show sample count and missing values. |
| BB-DISC-007 | Sort by observed metrics | V1 | P0 | 4 | none | Sort only known view/engagement values; unknowns remain unknown. |
| BB-DISC-008 | Inspiration library | V1 | P0 | 4 | none | Save reference URL, author label, notes, permitted metrics and tags to workspace. |
| BB-DISC-009 | Manual link/reference import | V1 | P0 | 4 | none | Import link and user-entered context without scraping protected data; usable offline after metadata save. |
| BB-DISC-010 | Reference pattern analysis | V1 | P0 | 4 | none | Extract hook, format, CTA and structure from authorized text/media; distinguish observations and hypotheses. |
| BB-DISC-011 | Content format library | V1 | P1 | 4 | none | Provide original reusable educational, comparison, FAQ and storytelling structures. |
| BB-DISC-012 | Web research with citations | V1 | P0 | 4 | none | Every external factual claim links to source and date or is marked unverified. |
| BB-DISC-013 | Local market and occasion research | V1 | P1 | 4 | none | Use Persian search sources and curated calendar events; no invented trend ranking. |
| BB-DISC-014 | Repurpose articles and own content | V1 | P1 | 4 | none | Create fresh briefs from authorized source URL/text and preserve provenance. |
| BB-DISC-015 | Research-to-brief handoff | V1 | P0 | 4 | none | Save selected reference to new content brief; no duplicate project on retry. |
| BB-DISC-016 | Discovery data quality controls | V1 | P0 | 4 | none | Track coverage, freshness, license, confidence, missingness and provider outages. |
| BB-PLAN-001 | 30-day action plan | V1 | P0 | 4 | none | Generate N dated content proposals honoring goals, resources and publishing days; show conflicts before commit. |
| BB-PLAN-002 | Editable planning horizon | V1 | P0 | 3 | none | Plan week/month/custom period; existing approved content remains unchanged unless selected. |
| BB-PLAN-003 | Content brief structure | V1 | P0 | 3 | none | Save topic, goal, audience, reference, hook, format, CTA and target length under unique ID. |
| BB-PLAN-004 | Goal and pillar balancing | V1 | P0 | 4 | none | Display planned mix; flag deviations from agreed content strategy. |
| BB-PLAN-005 | Publishing cadence | V1 | P0 | 3 | none | Respect holidays, blocked days, frequency and timezone; permit explicit override. |
| BB-PLAN-006 | Calendar views | V1 | P0 | 3 | none | Month/week/list views use same underlying project records and reflect drag changes. |
| BB-PLAN-007 | Solar Hijri and Gregorian calendar | V1 | P0 | 3 | none | Convert date round trips including leap years; persist UTC instant plus IANA zone. |
| BB-PLAN-008 | Official and custom occasions | V1 | P1 | 3 | none | Show sourced occasion metadata; allow custom date and hide irrelevant events. |
| BB-PLAN-009 | Production vs publication dates | V1 | P0 | 3 | none | Track separate filming, edit, approval and publication dates; date moves warn about dependencies. |
| BB-PLAN-010 | Content series and dependencies | V1 | P1 | 3 | none | Link follow-up content; changing upstream project marks dependent drafts for review. |
| BB-PLAN-011 | Batch filming planner | V1 | P1 | 3 | none | Group by location, equipment and crew; conflicts and estimated sessions visible. |
| BB-PLAN-012 | Plan version and approval | V1 | P0 | 3 | none | Show diff, accept/reject selected proposals and preserve prior plan. |
| BB-PLAN-013 | Reusable plan templates | V1 | P1 | 3 | none | Instantiate new drafts without changing template or duplicating existing IDs. |
| BB-WORK-001 | Unified content ID and project detail | V1 | P0 | 3 | none | One stable ID connects research, script, media, subtitles, publishing and metrics. |
| BB-WORK-002 | Kanban board | V1 | P0 | 3 | none | Drag validated content transitions; invalid or blocked steps explain missing prerequisites. |
| BB-WORK-003 | Configurable workflow stages | V1 | P1 | 3 | none | Allow stage labels and optional steps without bypassing publish approval or losing history. |
| BB-WORK-004 | External editing path | V1 | P0 | 3 | none | Register externally edited file and revision; editor placeholder cannot render or mutate media. |
| BB-WORK-005 | Status and activity history | V1 | P0 | 3 | none | Show who changed state, when and why; audit events append-only. |
| BB-WORK-006 | Checklists and task dependencies | V1 | P1 | 3 | none | Track required shot/approval tasks; incomplete items prevent gated transition. |
| BB-WORK-007 | Draft revisions and comparison | V1 | P0 | 3 | none | Compare and restore previous script/brief/subtitle revisions without overwriting original assets. |
| BB-WORK-008 | Asset import | V1 | P0 | 3 | none | Import local video/audio/image; capture codec, orientation, duration and path; originals remain unchanged. |
| BB-WORK-009 | Media relink and missing files | V1 | P0 | 3 | none | Detect moved files and validate relink against media identity; no silent substitution. |
| BB-WORK-010 | Asset tagging and search | V1 | P1 | 3 | none | Filter by content ID, location, date and type; show reference usage before removal. |
| BB-WORK-011 | Local cache and storage controls | V1 | P0 | 3 | none | Clear generated caches without deleting source assets; disk space checked before render. |
| BB-WORK-012 | Content archive and recovery | V1 | P0 | 3 | none | Archive/restore with associations intact; destructive deletion requires confirmation. |
| BB-WORK-013 | Dashboard and alerts | V1 | P0 | 3 | none | Show counts by stage, upcoming deadlines, blocked tasks and sync status from actual records. |
| BB-WORK-014 | Project export and backup | V1 | P0 | 3 | none | Export portable manifest and selected owned assets; restore into isolated test workspace. |
| BB-AGT-001 | Provider-independent AI gateway | V1 | P0 | 4 | AI provider eligibility | At least one legally available provider passes text/image structured output and cost/error tests. |
| BB-AGT-002 | Context-aware chat | V1 | P0 | 4 | none | Agent sees active project and allowed brand data only; user can change context explicitly. |
| BB-AGT-003 | Structured tool calling | V1 | P0 | 4 | none | Validate typed inputs and authorization before executing; malformed tool call causes no mutation. |
| BB-AGT-004 | Model routing and budget | V1 | P0 | 4 | none | Route by capability and per-workspace quota; report usage and degrade gracefully. |
| BB-AGT-005 | Agent task plan and progress | V1 | P0 | 4 | none | Show task steps and execution outcomes; cancellation prevents uncommitted actions. |
| BB-AGT-006 | Multimodal analysis | V1 | P0 | 4 | none | Accept authorized images/audio summaries; show evidence and uncertainty; no automatic raw video upload. |
| BB-AGT-007 | Long-term memory retrieval | V1 | P0 | 4 | none | Retrieve relevant approved facts; deleted or other-brand facts never returned. |
| BB-AGT-008 | Tool permissions and approval | V1 | P0 | 4 | none | External send/publish, major schedule change and destructive operations require configured approval. |
| BB-AGT-009 | Proposal diff and undo | V1 | P0 | 4 | none | Apply approved revision atomically; revert internal changes; external sends cannot claim undo. |
| BB-AGT-010 | Scheduled analytics review | V1 | P0 | 4 | none | Generate periodic review from available metrics; notify without unsupervised cancellation of content. |
| BB-AGT-011 | Prompt-injection defenses | V1 | P0 | 4 | none | Treat web pages, messages and transcripts as untrusted; attempts to expose secrets or invoke tools fail. |
| BB-AGT-012 | Source-grounded recommendations | V1 | P0 | 4 | none | Show sources, assumptions and confidence; unsupported data marked unavailable. |
| BB-AGT-013 | Conversation history | V1 | P1 | 4 | none | Search, rename, export and delete own chats; retention visible. |
| BB-AGT-014 | Service outage fallback | V1 | P0 | 4 | none | Local workspace remains usable; failed AI requests are retryable without duplicate charges or actions. |
| BB-AGT-015 | Agent evaluation suite | V1 | P0 | 4 | none | Run fixtures for Persian, grounding, constraints, tool permission, isolation and regression. |
| BB-DIR-001 | Personalized script generation | V1 | P0 | 5 | none | Produce original Persian/English hook, body and CTA respecting approved facts and duration. |
| BB-DIR-002 | Script editor and variants | V1 | P0 | 5 | none | Edit, shorten, rewrite angle and compare versions; preserve selected approved script. |
| BB-DIR-003 | Estimated speaking duration | V1 | P0 | 5 | none | Estimate from word count and user pace; show as estimate and allow manual calibration. |
| BB-DIR-004 | Scene decomposition | V1 | P0 | 5 | none | Break script into timed scenes with dialogue and purpose; scene durations reconcile with target. |
| BB-DIR-005 | Location library | V1 | P0 | 5 | none | Store user-authorized images, descriptions and availability per location. |
| BB-DIR-006 | Visual location assessment | V1 | P0 | 5 | none | Identify visible features, uncertainties and missing measurements; no invented dimensions or lighting guarantees. |
| BB-DIR-007 | Location selection | V1 | P0 | 5 | none | Recommend feasible indoor/outdoor location from budget, resources and user-approved candidates. |
| BB-DIR-008 | Shot list and camera directions | V1 | P0 | 5 | none | For each scene output framing, angle, movement, props, audio and practical setup. |
| BB-DIR-009 | Lighting and sound guidance | V1 | P0 | 5 | none | Recommendations tied to visible conditions or stated equipment; request verification when uncertain. |
| BB-DIR-010 | B-roll and insert shot plan | V1 | P0 | 5 | none | Suggest feasible extra shots, timestamps and purpose without automatic timeline editing in V1. |
| BB-DIR-011 | Storyboard | V1 | P1 | 5 | none | Scene cards show shot description and optional licensed/user-approved references; export shot sheet. |
| BB-DIR-012 | Filming checklist | V1 | P0 | 5 | none | Generate gear, location, permissions and scene completion checklist. |
| BB-DIR-013 | Batch session and shot grouping | V1 | P1 | 5 | none | Group shots by setup to reduce changes; retain project-scene mapping. |
| BB-DIR-014 | Teleprompter desktop | V1 | P1 | 5 | none | Show approved script with scroll speed, font size, mirror mode and pause; no camera capture required. |
| BB-DIR-015 | Filming handoff export | V1 | P0 | 5 | none | Export script/shot list as text or printable HTML; includes revision and project ID. |
| BB-DIR-016 | Take notes and footage association | V1 | P0 | 5 | none | Attach recorded file to scene/take, mark selected take and identify missing scenes. |
| BB-DIR-017 | Mobile camera recording companion | Future | P2 | Future | disabled | Placeholder only; V1 cannot claim mobile recording support. |
| BB-MEDIA-001 | Media probing and format validation | V1 | P0 | 6 | none | Probe common supported inputs and reject corrupt/unsupported formats with clear errors. |
| BB-MEDIA-002 | Local decode and playback | V1 | P0 | 6 | none | Play reference 1080p footage with synchronized audio and video; seek accurate to defined tolerance. |
| BB-MEDIA-003 | Frame/timebase model | V1 | P0 | 6 | none | Use rational timestamps; VFR, rotation and frame-rate fixtures retain timing. |
| BB-MEDIA-004 | Preview pipeline | V1 | P0 | 6 | none | Render subtitle overlays in same coordinate/time model as export; golden frames agree within tolerance. |
| BB-MEDIA-005 | Proxy preview | V1 | P1 | 6 | none | Generate low-resolution proxy linked to originals; export reads originals. |
| BB-MEDIA-006 | Audio extraction and waveform | V1 | P0 | 6 | none | Generate local waveform/audio without altering source; timeline seek aligns with speech. |
| BB-MEDIA-007 | Volume adjustment | V1 | P0 | 6 | none | Adjust gain and preview clipping warnings; export matches approved levels. |
| BB-MEDIA-008 | Noise reduction | V1 | P0 | 6 | none | Compare original/processed audio; bypass available; tests verify no severe speech distortion. |
| BB-MEDIA-009 | Aspect ratio and fit controls | V1 | P0 | 6 | none | Output 9:16, 16:9, 1:1 with crop/fit; no multi-clip editing. |
| BB-MEDIA-010 | Overlay text and bottom gradient | V1 | P0 | 6 | none | Place non-destructive text, shadow and gradient overlays; preview/export match. |
| BB-MEDIA-011 | Bounded trim for subtitle preparation | V1 | P1 | 6 | none | Optional single-source in/out selection; no clip assembly or general timeline editing. |
| BB-MEDIA-012 | Render job management | V1 | P0 | 6 | none | Local render supports cancel, progress and temporary output cleanup; atomic finalization. |
| BB-MEDIA-013 | Hardware encoding and CPU fallback | V1 | P0 | 6 | none | Detect supported encoder at runtime; unsupported hardware falls back with explicit profile. |
| BB-MEDIA-014 | MP4 export profiles | V1 | P0 | 6 | none | Export H.264/AAC compatible profiles including 1080p and capability-gated 4K; validate output by decode. |
| BB-MEDIA-015 | Quality and bitrate controls | V1 | P0 | 6 | none | Expose resolution, bitrate/quality and expected size; no promise of lossless re-encoding. |
| BB-MEDIA-016 | Asset fingerprint and reproducibility | V1 | P0 | 6 | none | Render manifest records source identity, revisions, font versions and export settings. |
| BB-MEDIA-017 | Resumable upload of final export | V1 | P0 | 7 | none | Interrupted transfer resumes from acknowledged chunks and verifies checksum; raw file not uploaded by default. |
| BB-SUB-001 | Local Persian transcription | V1 | P0 | 6 | none | Transcribe rights-cleared Persian benchmark clips locally using selected tinyasr family; report WER/CER, timing, correction effort, RTF/memory; unsupported languages explicit. |
| BB-SUB-002 | Persian default and language-pack capability | V1 | P0 | 6 | none | Persian operational default; explicit unsupported language; naturally mixed-script names/numbers retained as quality cases; no mandatory English ASR or auto detection in V1. |
| BB-SUB-003 | Word-level timings | V1 | P0 | 6 | none | Store aligned words with confidence and timestamp bounds; low-confidence segments highlighted. |
| BB-SUB-004 | Script-assisted alignment | V1 | P0 | 6 | none | Align spoken transcript to approved script for hints; preserve deviations, omissions and actual speech. |
| BB-SUB-005 | Regenerate with alternate model | V1 | P0 | 6 | none | Switch installed model or approved hybrid provider and compare revisions; retain manual edits unless user chooses replacement. |
| BB-SUB-006 | Hybrid audio-only transcription | V1 | P1 | 6 | G10 permitted provider and explicit consent | Explicit consent sends only extracted audio to permitted provider; no raw video transfer. |
| BB-SUB-007 | Model downloads and offline mode | V1 | P0 | 6 | none | Shared signed package manager checks hashes, installs/removes/pins versioned models, resumes download, supports offline import and inference after installation. |
| BB-SUB-008 | Transcript editor | V1 | P0 | 6 | none | Edit/insert/delete words, Persian half-space and punctuation; undo/redo persists valid revisions. |
| BB-SUB-009 | Subtitle timeline | V1 | P0 | 6 | none | Drag/split/merge cues and align to waveform; invalid overlaps/bounds prevented or explained. |
| BB-SUB-010 | Words per cue and line count | V1 | P0 | 6 | none | Reflow to configured words/lines while preserving source timings and manual locks. |
| BB-SUB-011 | Dynamic word highlighting | V1 | P0 | 6 | none | Highlight active word from exact timeline; seeking and export produce same state. |
| BB-SUB-012 | Animated captions | V1 | P0 | 6 | none | Template animation supports timing, easing and deterministic seek/export. |
| BB-SUB-013 | Per-word emphasis | V1 | P0 | 6 | none | Apply manual or agent-suggested emphasis without modifying spoken words. |
| BB-SUB-014 | Typography controls | V1 | P0 | 6 | none | Adjust licensed fonts, fallback, size, weight, tracking, line height, color and alignment. |
| BB-SUB-015 | Outline, shadow and background | V1 | P0 | 6 | none | Tune stroke/shadow/box/opacity; preview and rendered pixels agree. |
| BB-SUB-016 | Position and safe area | V1 | P0 | 6 | none | Drag overlay, snap and show configurable Instagram UI-safe guides. |
| BB-SUB-017 | Ready-made templates | V1 | P0 | 6 | none | Ship original templates with Persian previews; initial quantity approved after audit, not claimed parity. |
| BB-SUB-018 | Save custom template | V1 | P0 | 6 | none | Save editable style as versioned reusable preset without including private transcript. |
| BB-SUB-019 | Translation and bilingual output | Future | P0 | Future | none | Deferred language expansion: translate selected cues via approved service/model; retain original and timings; support stacked languages. |
| BB-SUB-020 | Glossary and names | V1 | P0 | 6 | none | Apply brand terms as hints and suggestions; display changes before confirmation. |
| BB-SUB-021 | SRT import and export | V1 | P0 | 6 | none | Round-trip UTF-8 cue text and timing within format precision. |
| BB-SUB-022 | ASS/VTT exports | V1 | P1 | 6 | none | Export valid files and document style/animation limitations by format. |
| BB-SUB-023 | Burned-in video export | V1 | P0 | 6 | none | Render approved transcript/style locally into MP4; inspect beginning/middle/end and sync. |
| BB-SUB-024 | Caption and hashtag generation | V1 | P0 | 6 | none | Generate publication copy from approved transcript and brand; user edits before scheduling. |
| BB-SUB-025 | Music/lyric alignment | V1 | P1 | 6 | none | Test rights-cleared singing samples; report uncertain words and no guaranteed accuracy. |
| BB-SUB-026 | Batch style application | V1 | P1 | 6 | none | Apply preset to selected projects with preview; no source mutation. |
| BB-TPL-001 | Font library and fallback | V1 | P0 | 6 | none | Install and preview licensed Persian/Latin fonts; missing glyphs fallback consistently. |
| BB-TPL-002 | Commercial redistribution review | V1 | P0 | 6 | asset licensing | Every bundled font/template/asset has recorded license and redistribution rights; unapproved assets excluded. |
| BB-TPL-003 | Template catalog and filters | V1 | P0 | 6 | none | Browse original style presets by language, content type and visual style. |
| BB-TPL-004 | Template package updates | V1 | P1 | 6 | none | Shared signed immutable versioned packs independently install/update/rollback; keep referenced template version; no executable data-pack payload. |
| BB-TPL-005 | Template import/export | V1 | P1 | 6 | none | Validate schema, assets and size limits; reject executable content and missing rights metadata. |
| BB-TPL-006 | Brand preset defaults | V1 | P0 | 6 | none | Select per-brand default style; explicit per-project override retained. |
| BB-SOC-001 | Official Instagram OAuth | V1 | P0 | 7 | Meta/API entitlement and live validation | Connect an approved professional test account through official login; no password collection. |
| BB-SOC-002 | Capability and scope negotiation | V1 | P0 | 7 | Meta/API entitlement and live validation | Detect actual grants, account type and API version; disable operations without required scope. |
| BB-SOC-003 | Token storage and renewal | V1 | P0 | 7 | none | Encrypt server-side tokens; refresh or reauthorize safely; never expose tokens in logs/client. |
| BB-SOC-004 | Disconnect and revocation | V1 | P0 | 7 | none | Stop scheduled/automation actions after revocation; mark dependent jobs blocked. |
| BB-SOC-005 | Webhook verification | V1 | P0 | 7 | Meta/API entitlement and live validation | Verify signed events, reject invalid signatures and deduplicate replayed events. |
| BB-SOC-006 | Multiple Instagram accounts | V1 | P0 | 7 | Meta/API entitlement and live validation | Connect authorized distinct accounts; actions use explicitly selected target and brand. |
| BB-SOC-007 | Rate limits and error mapping | V1 | P0 | 7 | none | Backoff on provider limits; show actionable auth/policy/quota failures without duplicate effects. |
| BB-SOC-008 | Platform capability placeholders | V1 | P0 | 7 | none | Display future YouTube/TikTok as disabled; server rejects calls and has no OAuth endpoints enabled for them. |
| BB-PUB-001 | Instagram image publishing | V1 | P0 | 7 | Meta/API entitlement and live validation | Publish approved image to test professional account and reconcile returned post ID. |
| BB-PUB-002 | Instagram Reel publishing | V1 | P0 | 7 | Meta/API entitlement and live validation | Validate and publish final Reel; poll processing and reconcile external ID. |
| BB-PUB-003 | Instagram carousel publishing | V1 | P0 | 7 | Meta/API entitlement and live validation | Validate ordered supported media and publish exactly one carousel; reconcile IDs. |
| BB-PUB-004 | Instagram Stories publishing | V1 | P0 | 7 | Meta/API entitlement and live validation | Verify eligible account type and supported media; publish and reconcile within approved API. |
| BB-PUB-005 | Draft and preview | V1 | P0 | 7 | none | Save caption, selected account, media, cover and publication settings; preview labeled approximate. |
| BB-PUB-006 | Caption editor and AI suggestions | V1 | P0 | 7 | none | Compose/edit caption, CTA and hashtags with length validation and explicit approval. |
| BB-PUB-007 | Cover image selection | V1 | P1 | 7 | Meta/API entitlement and live validation | Test supported cover mechanism and show unsupported placements before scheduling. |
| BB-PUB-008 | First comment scheduling | V1 | P1 | 7 | Meta/API entitlement and live validation | Verify supported comment operation after publication; avoid duplicate first comments on retry. |
| BB-PUB-009 | Publication time and timezone | V1 | P0 | 7 | none | Convert selected local time to UTC; show timezone, past-time policy and DST conflicts. |
| BB-PUB-010 | Server-side scheduler | V1 | P0 | 7 | Meta/API entitlement and live validation | Publish approved ready asset while desktop offline; retry and reconcile ambiguous provider response. |
| BB-PUB-011 | Recurring posts | V1 | P1 | 7 | Meta/API entitlement and live validation | Explicit repeat rules create separate approved occurrences; enforce platform policy and deduplication. |
| BB-PUB-012 | Timed deletion | V1 | P1 | 7 | Meta/API entitlement and live validation | Selected Instagram Login does not support media deletion; provide manual reminder, never claim deletion. Enable actual timed deletion only after eligible live proof and owner approval. |
| BB-PUB-013 | Publication queue and calendar | V1 | P0 | 7 | none | Show draft, approved, queued, processing, sent, failed and unknown outcomes with history. |
| BB-PUB-014 | Reschedule and cancel | V1 | P0 | 7 | none | Cancel or reschedule before irreversible dispatch; in-flight state clearly reported. |
| BB-PUB-015 | Publication readiness checks | V1 | P0 | 7 | none | Validate asset hash, metadata, permission, approval and durable availability before queueing. |
| BB-PUB-016 | Manual publishing fallback | V1 | P0 | 7 | none | Export final media and copy caption; mark manual completion only with confirmed external reference. |
| BB-PUB-017 | Post-publication reconciliation | V1 | P0 | 7 | Meta/API entitlement and live validation | Map remote post ID and timestamp to approved revision; missing result enters UNKNOWN rather than blind retry. |
| BB-AUTO-001 | Keyword-triggered comment-to-DM | V1 | P0 | 7 | Meta/API entitlement and live validation | On approved post, normalize Persian/English keyword and send one eligible private reply; duplicate events do not resend. |
| BB-AUTO-002 | Public comment auto-reply | V1 | P0 | 7 | Meta/API entitlement and live validation | Send configured public reply when permitted; respect per-rule cooldown and moderation. |
| BB-AUTO-003 | Incoming DM keyword response | V1 | P0 | 7 | Meta/API entitlement and live validation | Match configured inbound message and respond only within allowed messaging policy. |
| BB-AUTO-004 | Rule scope and matching modes | V1 | P0 | 7 | none | Scope by account/post; exact/contains/normalized match and priority resolve deterministic conflicts. |
| BB-AUTO-005 | Persian keyword normalization | V1 | P0 | 7 | none | Normalize Arabic/Persian letter variants, spaces and half-spaces without altering logged original. |
| BB-AUTO-006 | Response library | V1 | P0 | 7 | none | Create reusable text and supported media templates with version history. |
| BB-AUTO-007 | Rich replies and buttons | V1 | P1 | 7 | Meta/API entitlement and live validation | Validate text, image, audio, link, buttons and supported limits against real provider responses. |
| BB-AUTO-008 | FAQ / icebreakers | V1 | P1 | 7 | Meta/API entitlement and live validation | Verify eligible configuration and display on actual account; unsupported menu entry disabled. |
| BB-AUTO-009 | Persistent menu | V1 | P1 | 7 | Meta/API entitlement and live validation | Configure permitted menu elements and test selection events. |
| BB-AUTO-010 | Product and service carousel | V1 | P1 | 7 | Meta/API entitlement and live validation | Render approved catalog cards via supported messaging format; fallback links explicit. |
| BB-AUTO-011 | Conditional follow check | V1 | P1 | 7 | Meta/API entitlement and live validation | Verify official authorized follow-status access and interaction context; unknown status must not be treated as not following. |
| BB-AUTO-012 | Form builder | V1 | P0 | 7 | Meta/API entitlement and live validation | Create consented form with typed fields, validation and branching; test completed authorized conversation flow. |
| BB-AUTO-013 | Form response storage and export | V1 | P0 | 7 | none | Persist authorized submissions with consent metadata, role restrictions and CSV export. |
| BB-AUTO-014 | Lead capture and deduplication | V1 | P0 | 7 | none | Extract explicitly supplied contact data, validate and deduplicate; allow deletion and retention control. |
| BB-AUTO-015 | Reminder and follow-up | V1 | P1 | 7 | Meta/API entitlement and live validation | Check consent, allowed window and approved message type at execution; suppress outside policy. |
| BB-AUTO-016 | Flow branching and actions | V1 | P0 | 7 | none | Execute deterministic conditions, next steps and terminal states; no infinite loops. |
| BB-AUTO-017 | Test simulator | V1 | P0 | 7 | none | Simulate inbound events and rule path with no actual sends; show blocked permission conditions. |
| BB-AUTO-018 | Rule activation and versioning | V1 | P0 | 7 | none | Draft, test, approve and activate a version; running events use recorded version. |
| BB-AUTO-019 | Human handoff and pause | V1 | P0 | 7 | none | Assigned agent pauses automation for conversation; explicit resume and audit. |
| BB-AUTO-020 | Automation delivery audit | V1 | P0 | 7 | none | Record trigger, rule, action, result and suppression reason with masked personal data. |
| BB-AUTO-021 | Anti-spam and loop safeguards | V1 | P0 | 7 | none | Cap replies per user/rule; reject self-generated/replayed events; obey provider policies. |
| BB-INBOX-001 | Unified Instagram inbox | V1 | P0 | 7 | Meta/API entitlement and live validation | Show eligible authorized conversations and comments, with sync freshness and pagination. |
| BB-INBOX-002 | Conversation history | V1 | P0 | 7 | Meta/API entitlement and live validation | Load provider-permitted history; distinguish inaccessible historical messages. |
| BB-INBOX-003 | Manual message replies | V1 | P0 | 7 | Meta/API entitlement and live validation | Send allowed reply from selected account; show policy window and outcome. |
| BB-INBOX-004 | Manual comment replies | V1 | P0 | 7 | Meta/API entitlement and live validation | Reply to eligible comments and reconcile external response ID. |
| BB-INBOX-005 | Comment moderation | V1 | P1 | 7 | Meta/API entitlement and live validation | Verify hide/unhide/delete capabilities separately; confirmation before irreversible actions. |
| BB-INBOX-006 | Unread and follow-up filters | V1 | P0 | 7 | none | Filter local read/replied/assigned states without falsely claiming provider read status. |
| BB-INBOX-007 | Tags and categorization | V1 | P0 | 7 | none | Create and apply tags with search and filtering; no cross-tenant exposure. |
| BB-INBOX-008 | Conversation assignment and notes | V1 | P1 | 7 | none | Assign to teammate and save internal notes, never transmitted to customer. |
| BB-INBOX-009 | AI reply drafting | V1 | P0 | 7 | none | Suggest response using approved product facts; user approves or explicitly configured policy sends. |
| BB-INBOX-010 | Export conversations/comments | V1 | P0 | 7 | none | Export authorized fields for selected scope with privacy/role controls. |
| BB-INBOX-011 | Inbox notifications | V1 | P0 | 7 | none | Notify new eligible interactions; repeated webhook triggers one notification. |
| BB-INBOX-012 | Conversation search | V1 | P1 | 7 | none | Search authorized cached messages by text/tag, show sync completeness. |
| BB-ANL-001 | Account-level insights | V1 | P0 | 8 | Meta/API entitlement and live validation | Retrieve eligible account metrics with provider time window, granularity and freshness. |
| BB-ANL-002 | Media-level insights | V1 | P0 | 8 | Meta/API entitlement and live validation | Fetch actual supported metrics for linked Instagram content and media type; missing values null. |
| BB-ANL-003 | Historical metric snapshots | V1 | P0 | 8 | none | Store timestamped snapshots without rewriting prior observations; handle revised metrics. |
| BB-ANL-004 | Dashboard and date ranges | V1 | P0 | 8 | none | Show authorized series, comparisons and explicit denominators; empty data not rendered as zero. |
| BB-ANL-005 | Content metadata linkage | V1 | P0 | 8 | none | Link metrics to exact script, hook, goal, style, location and publication revision. |
| BB-ANL-006 | Age-normalized comparisons | V1 | P0 | 8 | none | Compare same media type/goal and similar post age; expose sample count and uncertainty. |
| BB-ANL-007 | Retention and watch-time metrics | V1 | P1 | 8 | Meta/API entitlement and live validation | Use only metrics returned by eligible API; missing retention never fabricated. |
| BB-ANL-008 | Conversion attribution | V1 | P1 | 8 | none | Link eligible form/keyword outcomes to source content with attribution limits; no inferred sales claims. |
| BB-ANL-009 | Content pillar and format report | V1 | P0 | 8 | none | Aggregate actual results by approved classification; show counts and missingness. |
| BB-ANL-010 | Periodic AI performance review | V1 | P0 | 8 | none | Summarize evidence, caveats, goal alignment and recommendations without inferring causality from correlation. |
| BB-ANL-011 | Adaptive content plan proposal | V1 | P0 | 8 | none | Propose retain/replace/reschedule experiments with rationale and diff; no unilateral changes to approved posts. |
| BB-ANL-012 | Experiment tracking | V1 | P1 | 8 | none | Track hypothesis, comparison cohort and observed outcome; no claim of randomized A/B if absent. |
| BB-ANL-013 | Export reports | V1 | P1 | 8 | none | Export authorized data and readable reports with source timestamps and calculation definitions. |
| BB-ANL-014 | Metrics quality and audit | V1 | P0 | 8 | none | Handle stale, revoked, incomplete and deprecated metrics; reproduce calculations from snapshots. |
| BB-FUT-001 | Non-destructive multitrack video timeline | V2 | P2 | V2 | disabled | Future specification only; disabled in V1. |
| BB-FUT-002 | Clip splitting, assembly and ripple editing | V2 | P2 | V2 | disabled | Future specification only; disabled in V1. |
| BB-FUT-003 | Transitions, color correction and keyframes | V2 | P2 | V2 | disabled | Future specification only; disabled in V1. |
| BB-FUT-004 | Auto jump-cut and silence removal | V2 | P2 | V2 | disabled | Future specification only; not silently enabled in subtitle module. |
| BB-FUT-005 | AI B-roll insertion and stock search | V2 | P2 | V2 | disabled | Future specification only; asset licensing gate remains. |
| BB-FUT-006 | Stock images, GIFs and green screen | V2 | P2 | V2 | disabled | Future specification only; asset rights and compositing tests required. |
| BB-FUT-007 | Long video clipping and audio-to-video | V2 | P2 | V2 | disabled | Future specification only; disabled in V1. |
| BB-FUT-008 | Music, sound effects and advanced audio mix | V2 | P2 | V2 | disabled | Future specification only; license and audio processing gates. |
| BB-FUT-009 | Agent-driven video editing | V2 | P2 | V2 | disabled | Future specification only; typed tools and reversible edits required. |
| BB-FUT-013 | AI Production Studio | V2 | P2 | V2 | disabled | Optional production module; separate approved V2 specification and explicit capability availability. |
| BB-FUT-014 | Agent-controlled Blender MCP integration | V2 | P2 | V2 | disabled | Authorized scene creation, modification, animation and rendering through validated tools; Blender is optional, not mandatory. |
| BB-FUT-015 | Script-to-storyboard and scene generation | V2 | P2 | V2 | disabled | Transform approved scripts into editable production scenes and shot sequences. |
| BB-FUT-016 | Generative image and video production | V2 | P2 | V2 | disabled | Generate original visual assets through authorized provider adapters with reusable reference assets. |
| BB-FUT-017 | AI animation and character production | V2 | P2 | V2 | disabled | Generate controlled animated content with reusable character and scene references; assess continuity without promising perfect consistency. |
| BB-FUT-018 | AI voice and audio production | V2 | P2 | V2 | disabled | Generate authorized narration, dialogue, music and sound effects; require applicable voice and asset rights. |
| BB-FUT-019 | Human, AI and hybrid production workflows | V2 | P2 | V2 | disabled | Share the same Content Item lifecycle without duplicating project data; retain the independent human production path. |
| BB-FUT-020 | Agent-orchestrated production pipeline | V2 | P2 | V2 | disabled | Coordinate generation tools, revisions, jobs, approvals, cancellation and verified results through authorized product operations. |
| BB-FUT-021 | Generated asset post-production integration | V2 | P2 | V2 | disabled | Transfer generated assets into the Media Library, V2 Video Editor and Subtitle Studio, preserving provenance and content identity. |
| BB-FUT-022 | Generation cost, permissions and provenance | V2 | P2 | V2 | disabled | Enforce user-authorized budgets, provider permissions, asset rights and generation history; refuse unsupported operations and unauthorized data transfer. |
| BB-FUT-010 | YouTube publishing and analytics | Future | P2 | Future | disabled | Disabled adapter and UI; no operational integration. |
| BB-FUT-011 | TikTok publishing and analytics | Future | P2 | Future | disabled | Disabled adapter and UI; no operational integration. |
| BB-FUT-012 | Other social networks | Future | P2 | Future | disabled | No V1 adapter implementation; requires separate owner approval. |
| BB-3D-001 | Versioned scene schema | V1 | P1 | 5 | none | Validate version, units, axes, object IDs, cameras, lights, actors and shot IDs. |
| BB-3D-002 | Agent-generated editable scene | V1 | P1 | 5 | G10 for live AI; manual path independent | Generate validated editable scene from approved script/equipment; reject invalid or untrusted parameters. |
| BB-3D-003 | Approximate photo-informed location | V1 | P1 | 5 | G10 for live AI; manual path independent | Use consented photos and owner measurements; explicit uncertainty, no exact reconstruction claim. |
| BB-3D-004 | Reusable asset and material library | V1 | P1 | 5 | none | Licensed low-poly assets incl camera/phone/tripod/ring light/softbox/mannequin/furniture/mic, versioned GLB and shared materials; optional packs. |
| BB-3D-005 | Interactive viewport | V1 | P1 | 5 | none | Orbit/pan/zoom/select; no continuous processing when inactive; CPU default and optional safe GPU fallback. |
| BB-3D-006 | Editable camera transforms | V1 | P1 | 5 | none | Edit camera position, FOV, framing and distance with consistent coordinates. |
| BB-3D-007 | Portrait camera preview | V1 | P1 | 5 | none | 9:16 preview consistent with editable scene data. |
| BB-3D-008 | Illustrative light placement | V1 | P1 | 5 | none | Edit placement/orientation; explicitly illustrative rather than calibrated photometry. |
| BB-3D-009 | Scene-to-content linkage | V1 | P1 | 5 | none | Link scene revisions and shots to approved script and canonical content ID. |
| BB-3D-010 | Scene revisions and approval | V1 | P1 | 5 | none | Manual edits and agent proposals preserve revisions and user approvals. |
| BB-3D-011 | Storyboard still export | V1 | P1 | 5 | none | Export still storyboard and shot setup images. |
| BB-3D-012 | Planned camera path | V1 | P1 | 5 | none | Show planned movement path without mandatory animation engine. |
| BB-3D-013 | Character rigging and animation | Future | P2 | Future | none | Evaluate rigging and animation in separately approved later phase. |
| BB-3D-014 | Animated scene playback | Future | P2 | Future | none | Evaluate animated scene playback/previs in separately approved later phase. |
| BB-CORE-017 | Shared signed package manager | V1 | P0 | 2 | none | Validate manifest/signature/hashes/trust class/ABI/dependencies; atomic install/update/rollback; pin exact versions; offline import; reject tamper/path traversal/replay; resumable downloads and cancellation. |
| BB-CORE-018 | Versioned optional native module lifecycle | V1 | P0 | 2 | none | Lazy load, capability ABI, synchronized jobs, non-destructive busy probe, explicit cancel/timeout, safe unload and shared dependencies; no idle processing. |
| BB-CORE-019 | Operational language packs | V1 | P1 | 2 | none | Separate UI locale from Persian V1 processing; shared language capability manifest; downloadable future language resources without bundling or activating other languages. |
| BB-SUB-027 | Optional semantic emphasis | V1 | P1 | 6 | none | Rules default; optional ShenavaSanj model independently scores stable word IDs, separates ASR confidence/semantic scores/manual overrides; edit invalidation, cancel/unload; representative human review and latency acceptance. |
| BB-TPL-007 | Central template factory and publication | V1 | P1 | 6 | none | Validate declarative template schema and capabilities, render previews and fixtures, publish signed version; install without rebuilding executable for supported primitives; no third-party sales. |

## Pending proposals (not admitted)
- BB-BRAND-013: Tunable voice dimensions (V1/P1), PR #3, owner scope decision pending.
- BB-AGT-016: External agent access (MCP) (V2/P2), PR #3, owner scope decision pending.
- BB-DISC-017: Discovery source transparency label (V1/P0), PR #3, owner scope decision pending.
- BB-AGT-017: Non-model-callable sensitive tools (V1/P0), PR #3, owner scope decision pending.
