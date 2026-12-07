# Screen interaction specifications

Generated from the editable screen definitions in `prototype/src/screens/*.mjs` and the official mapping in `SCREEN_INVENTORY.json`. Status per screen follows APPROVAL_REGISTER.json (design frozen 2026-12-08; design approval is not implementation acceptance). Shared navigation: persistent sidebar (collapsible to a 68 px icon rail), top bar with page title or editor breadcrumb, global search (OV-02), Job Center (OV-03), notifications, help and account; contextual Agent dock (OV-01) on the trailing edge. Minimum supported window: 1280 × 720 logical px (sidebar collapses automatically below 1440 px for editor screens). All metrics are logical px at 100 % scaling; layouts are validated at 1600 × 1000 and must scale to 200 % DPI without layout changes beyond the documented collapses.

## HOME-01

**Overview** — desktop · route `home` · status: Owner-approved · [image](../layouts/HOME-01-Overview.png) · rendered in EN/FA × Dark/Light · [minimum-size render](../layouts/min-size/en-dark/HOME-01-Overview.png)

- **Primary workflow:** The workspace dashboard opened after sign-in: resume in-progress content in the module where it stopped, clear blockers, see this week’s production and publication dates, stage counts, plan progress, recent results with denominators, Agent suggestions and running jobs. Every card opens a real destination with the same content ID.
- **Contextual actions:** Continue → SUB-02 / DIR-01 / PLAN-05 (same content ID); Resolve blocker → OV-04, OV-11 (SOC-02), SOC-01, OV-06 (MEDIA-01); Open week → PLAN-02; stage count → PLAN-01 filtered; Plan progress → PLAN-03; Results → ANL-01; post → ANL-02; Agent suggestion → OV-01 / AGENT-01; Jobs → OV-03; New content → PLAN-04 (new ID)
- **States designed or specified:** Empty workspace → onboarding checklist (AUTH-04 / BRAND-01); Offline: cached counts with “as of” time; cloud cards show OV-07 state; Analytics unavailable → “—” with reason, never 0; No blockers → calm “All clear” row; Agent unavailable → suggestions panel hidden behind retry
- **Minimum-size behaviour:** Below 1440 px the right column moves under “Continue working”; continue cards 3 → 2; week strip scrolls horizontally below 1280 px.
- **Mapped requirements (5):** BB-WORK-013 Dashboard and alerts; BB-PLAN-005 Publishing cadence; BB-PLAN-009 Production vs publication dates; BB-AGT-010 Scheduled analytics review; BB-ANL-004 Dashboard and date ranges

## AUTH-01

**Sign in / Register** — desktop · route `auth` · status: Owner-approved · [image](../layouts/AUTH-01-Sign-in-Register.png)

- **Primary workflow:** Sign in with email + password or register; or continue offline to local projects. Cloud features list what requires an account.
- **Contextual actions:** Sign in; Register tab; Continue offline (local work); Forgot password → AUTH-02; Language / theme switch before sign-in
- **States designed or specified:** Invalid credentials inline error; Offline: sign-in disabled with reason, Continue offline primary; Account verification pending; Provider outage
- **Minimum-size behaviour:** Below 1100 px width the visual column collapses; form column keeps 440 px minimum.
- **Mapped requirements (1):** BB-ACC-001 Register and authenticate

## AUTH-02

**Recovery / Session** — desktop · route `auth/recovery` · status: Owner-approved · [image](../layouts/AUTH-02-Recovery-Session.png)

- **Primary workflow:** Session expired or password forgotten → verify email code → set new password → review and revoke signed-in devices → return to the prior context.
- **Contextual actions:** Resend code (rate-limited); Verify code; Set password; Revoke selected devices / sign out all others; Return to last context
- **States designed or specified:** Expired or reused code error; Rate-limited resend with countdown; Offline: recovery unavailable, local work available; Success with return target
- **Minimum-size behaviour:** Stepper collapses to a compact header under 1100 px width.
- **Mapped requirements (1):** BB-ACC-002 Password recovery and session management

## AUTH-03

**Workspace Chooser** — desktop · route `workspaces` · status: Owner-approved · [image](../layouts/AUTH-03-Workspace-Chooser.png)

- **Primary workflow:** Choose a workspace/brand to open, or create a new one. Each workspace has isolated settings, accounts, memory and assets.
- **Contextual actions:** Open workspace; Create workspace; Search/sort workspaces; Leave/archive (menu); Sign out
- **States designed or specified:** Pending invitation; Offline: local copies open, cloud-only workspaces disabled with reason; Sync conflict badge; Empty: first workspace prompt → AUTH-04
- **Minimum-size behaviour:** Grid reflows 4 → 3 → 2 columns; minimum 2.
- **Mapped requirements (2):** BB-CORE-006 Workspace identity and switching; BB-ACC-003 Multiple brand workspaces

## AUTH-04

**Brand Onboarding** — desktop · route `onboarding` · status: Owner-approved · [image](../layouts/AUTH-04-Brand-Onboarding.png) · rendered in EN/FA × Dark/Light

- **Primary workflow:** Wizard: business → optional website assist → audience → goals → voice → visual kit → pillars → products → equipment → constraints → editable summary confirmation. Website facts require per-fact approval before memory update.
- **Contextual actions:** Continue / Back / Skip step; Fetch website facts (optional); Approve / edit / reject each extracted fact; Save draft and exit
- **States designed or specified:** Website unreachable or blocked → manual entry; Offline: website assist disabled, manual path kept; Extracted fact uncertain (low confidence); Validation error on required field
- **Minimum-size behaviour:** Step rail collapses to numbered dots below 1200 px; assist panel moves below the form.
- **Mapped requirements (10):** BB-BRAND-001 Guided brand onboarding; BB-BRAND-002 Website-assisted profile; BB-BRAND-003 Audience and customer personas; BB-BRAND-004 Business goals and KPIs; BB-BRAND-005 Voice and tone profile; BB-BRAND-007 Brand visual kit; BB-BRAND-008 Content pillars; BB-BRAND-009 Products and services; BB-BRAND-010 Equipment and crew; BB-BRAND-011 Budget and schedule constraints

## BRAND-01

**Brand Profile & Strategy** — desktop · route `brand/profile` · status: Owner-approved · [image](../layouts/BRAND-01-Brand-Profile-Strategy.png)

- **Primary workflow:** Review and edit the brand strategy that every plan, script and caption uses: goals, pillars and allocation, audience personas, voice, visual kit, offers and constraints.
- **Contextual actions:** Edit section (inline or tab); Reorder ranked goals; Adjust pillar allocation; Ask Agent to review consistency (proposal only); View revision history
- **States designed or specified:** Unapproved Agent proposal badge; Pillar allocation not 100% warning; Expired product price validity; Read-only for Contributor role
- **Minimum-size behaviour:** Two columns collapse to one below 1240 px; tabs scroll horizontally.
- **Mapped requirements (9):** BB-BRAND-001 Guided brand onboarding; BB-BRAND-002 Website-assisted profile; BB-BRAND-003 Audience and customer personas; BB-BRAND-004 Business goals and KPIs; BB-BRAND-005 Voice and tone profile; BB-BRAND-007 Brand visual kit; BB-BRAND-008 Content pillars; BB-BRAND-009 Products and services; BB-BRAND-011 Budget and schedule constraints

## BRAND-02

**Resources & Equipment** — desktop · route `brand/resources` · status: Owner-approved · [image](../layouts/BRAND-02-Resources-Equipment.png)

- **Primary workflow:** Maintain cameras, audio, lighting, crew and linked locations so shot plans and batch filming only use what is actually available.
- **Contextual actions:** Add equipment / crew member; Set availability and blocked dates; Link location from DIR-02; See upcoming usage before removing
- **States designed or specified:** Item booked for conflicting session; Unavailable (repair) item; Location missing measurements; Empty category prompt
- **Minimum-size behaviour:** Inspector collapses into a drawer below 1280 px.
- **Mapped requirements (4):** BB-BRAND-010 Equipment and crew; BB-DIR-005 Location library; BB-DIR-006 Visual location assessment; BB-DIR-007 Location selection

## BRAND-03

**Memory & Persona** — desktop · route `brand/memory` · status: Owner-approved · [image](../layouts/BRAND-03-Memory-Persona.png)

- **Primary workflow:** Inspect what the Agent remembers about this brand, approve or reject proposals, correct, disable or delete facts, and manage the consented transcript-derived persona.
- **Contextual actions:** Approve / reject proposed memory; Edit fact (creates revision); Disable from retrieval; Delete / redact (OV-09 confirmation); Toggle transcript persona consent
- **States designed or specified:** Proposed vs approved vs disabled; Source = user / website / transcript / inference; Deleted facts never retrievable; Agent unavailable: memory still viewable and editable
- **Minimum-size behaviour:** Detail inspector becomes a drawer below 1280 px.
- **Mapped requirements (5):** BB-BRAND-005 Voice and tone profile; BB-BRAND-006 Transcript-derived persona; BB-BRAND-012 Memory review and versioning; BB-AGT-007 Long-term memory retrieval; BB-AGT-012 Source-grounded recommendations

## BRAND-04

**Team & Approvals** — desktop · route `brand/team` · status: Owner-approved · [image](../layouts/BRAND-04-Team-Approvals.png)

- **Primary workflow:** Invite members, assign roles, define which actions need approval (publish, schedule changes, automation activation) and review audit history.
- **Contextual actions:** Invite member; Change role; Revoke access; Edit approval policy; Filter audit log
- **States designed or specified:** Pending invitation with expiry; Seat limit reached; Own role cannot be removed; Policy change itself requires Owner
- **Minimum-size behaviour:** Policy column moves below the member table under 1280 px.
- **Mapped requirements (3):** BB-ACC-004 Team invitations and roles; BB-ACC-005 Role-scoped publishing approval; BB-ACC-006 Assignments and accountability

## PLAN-01

**Content Board** — desktop · route `work/board` · status: Owner-approved · [image](../layouts/PLAN-01-Content-Board.png) · rendered in EN/FA × Dark/Light

- **Primary workflow:** See every content item by stage; drag to the next valid stage. Transitions that miss prerequisites (approved script, checklist, approval) are refused with the reason. Cards open PLAN-04 with the same content ID.
- **Contextual actions:** Drag card between stages; Filter by pillar / assignee / format / due; Quick add idea; Stage settings (labels, optional steps); Archive / show archived
- **States designed or specified:** Invalid drop target with reason; Blocked card; Dependent draft needs review (upstream changed); Empty column; Offline: board editable, sync pending badge
- **Minimum-size behaviour:** Columns keep 210 px; below 1360 px the board scrolls horizontally; sidebar may collapse to icons.
- **Mapped requirements (6):** BB-WORK-002 Kanban board; BB-WORK-003 Configurable workflow stages; BB-WORK-006 Checklists and task dependencies; BB-WORK-012 Content archive and recovery; BB-ACC-006 Assignments and accountability; BB-PLAN-010 Content series and dependencies

## PLAN-02

**Calendar** — desktop · route `work/calendar` · status: Owner-approved · [image](../layouts/PLAN-02-Calendar.png) · rendered in EN/FA × Dark/Light

- **Primary workflow:** Month/week/list views over the same content records. Separate production (film, edit, approval) and publication dates; drag to move with dependency warnings. Jalali or Gregorian primary with the other as secondary; publication times stored as UTC instant + IANA zone.
- **Contextual actions:** Switch Month / Week / List; Toggle Jalali ⇄ Gregorian primary; Show/hide occasions and date types; Drag event (warns about dependencies); Block dates
- **States designed or specified:** Blocked day; Cadence deviation warning; Occasion with source metadata; Publication status: queued / processing / sent / failed / unknown; DST/zone conflict note
- **Minimum-size behaviour:** Month cells keep 120 × 96 px; below that the view switches to week or list automatically.
- **Mapped requirements (7):** BB-PLAN-005 Publishing cadence; BB-PLAN-006 Calendar views; BB-PLAN-007 Solar Hijri and Gregorian calendar; BB-PLAN-008 Official and custom occasions; BB-PLAN-009 Production vs publication dates; BB-PLAN-011 Batch filming planner; BB-PUB-013 Publication queue and calendar

## PLAN-03

**Plan Builder / Review** — desktop · route `work/plan` · status: Owner-approved · [image](../layouts/PLAN-03-Plan-Builder-Review.png)

- **Primary workflow:** Set horizon, goals and publishing days → Agent or template generates dated proposals → review diff against the current plan (new / changed / conflict / unchanged) → accept selected items atomically. Approved content is never replaced silently; the prior plan revision is preserved.
- **Contextual actions:** Change horizon (week / 30 days / custom); Generate / regenerate proposals; Select & accept subset; Edit proposal inline; Instantiate from plan template; Compare with prior revision
- **States designed or specified:** Conflict with blocked date or crew availability; Pillar mix deviation; Agent unavailable → template / manual planning; Generation in progress with cancel
- **Minimum-size behaviour:** Parameter column collapses into a header sheet below 1300 px.
- **Mapped requirements (9):** BB-PLAN-001 30-day action plan; BB-PLAN-002 Editable planning horizon; BB-PLAN-003 Content brief structure; BB-PLAN-004 Goal and pillar balancing; BB-PLAN-010 Content series and dependencies; BB-PLAN-011 Batch filming planner; BB-PLAN-012 Plan version and approval; BB-PLAN-013 Reusable plan templates; BB-AGT-009 Proposal diff and undo

## PLAN-04

**Content Detail** — desktop · route `work/content/:id` · status: Owner-approved · [image](../layouts/PLAN-04-Content-Detail.png)

- **Primary workflow:** One page per canonical content ID: brief, workflow stage, tasks/dependencies, revisions, files and publication/metrics links. Each stage opens its module (Director, Subtitles, Publish) on the same ID — never a duplicated project.
- **Contextual actions:** Open in Director / Subtitle Studio / Composer; Edit brief (creates revision); Compare / restore revision; Register externally edited master; Relink missing file; Export project bundle; Archive
- **States designed or specified:** Missing media file; Upstream series change needs review; Gated transition blocked by checklist; Video Editor (V2) disabled placeholder; Read-only for Contributor
- **Minimum-size behaviour:** Activity column becomes a tab below 1300 px.
- **Mapped requirements (13):** BB-WORK-001 Unified content ID and project detail; BB-WORK-004 External editing path; BB-WORK-005 Status and activity history; BB-WORK-006 Checklists and task dependencies; BB-WORK-007 Draft revisions and comparison; BB-WORK-008 Asset import; BB-WORK-009 Media relink and missing files; BB-WORK-012 Content archive and recovery; BB-WORK-014 Project export and backup; BB-PLAN-003 Content brief structure; BB-PLAN-010 Content series and dependencies; BB-DIR-016 Take notes and footage association; BB-ANL-005 Content metadata linkage

## PLAN-05

**Batch Filming** — desktop · route `work/batches` · status: Owner-approved · [image](../layouts/PLAN-05-Batch-Filming.png)

- **Primary workflow:** Group shots from several contents into filming sessions by location, setup, equipment and crew. On the day: work through setups, mark takes and attach footage back to each content/scene.
- **Contextual actions:** Create session from selected contents; Reorder setups; Mark take (good / selected / redo); Attach footage (OV-06); Print/export call sheet; Resolve equipment/crew conflict
- **States designed or specified:** Crew or equipment conflict; Missing location permission; Scene without selected take; Session completed with missing scenes
- **Minimum-size behaviour:** Session list collapses to a dropdown below 1300 px.
- **Mapped requirements (4):** BB-PLAN-011 Batch filming planner; BB-DIR-012 Filming checklist; BB-DIR-013 Batch session and shot grouping; BB-DIR-016 Take notes and footage association

## DISC-01

**Research / Search** — desktop · route `discovery` · status: Owner-approved · [image](../layouts/DISC-01-Research-Search.png)

- **Primary workflow:** Search a topic, hashtag or watchlist across permitted sources; compare results visually with source, collection date and only observed metrics; save references to the library or hand off to a brief. Unsupported providers are shown as unavailable with the manual fallback.
- **Contextual actions:** Search mode: Topic / Hashtag / Watchlist / Web; Filter (language, date, format, metric); Sort by known metric; Save to collection; Open reference detail; Import link manually
- **States designed or specified:** Provider unavailable (gate G01/G10) with manual import; Filter disabled because source lacks the field; Unknown metric shown as “—” not 0; Outlier score hidden when baseline < 20 posts; Offline: library only
- **Minimum-size behaviour:** Grid 4 → 3 → 2 columns; filter rail collapses into a chip row below 1300 px.
- **Mapped requirements (12):** BB-DISC-001 Niche/topic search; BB-DISC-002 Instagram viral-video search at scale; BB-DISC-003 Competitor watchlist; BB-DISC-004 Hashtag/topic discovery; BB-DISC-005 Search filters; BB-DISC-006 Outlier scoring; BB-DISC-007 Sort by observed metrics; BB-DISC-011 Content format library; BB-DISC-012 Web research with citations; BB-DISC-013 Local market and occasion research; BB-DISC-014 Repurpose articles and own content; BB-DISC-016 Discovery data quality controls

## DISC-02

**Inspiration Library** — desktop · route `discovery/saved` · status: Owner-approved · [image](../layouts/DISC-02-Inspiration-Library.png)

- **Primary workflow:** Collect saved references and manually imported links into collections with notes and tags; reuse original format structures; start a brief from any saved item. Library works offline once metadata is saved.
- **Contextual actions:** Add link manually (URL + author label + your notes); Create collection; Tag / note / move; Start brief from reference; Browse format library
- **States designed or specified:** Manual entry (no scraped data); Source link no longer reachable; Offline available; Empty collection
- **Minimum-size behaviour:** Collection rail collapses below 1280 px; grid reflows 4 → 2.
- **Mapped requirements (4):** BB-DISC-008 Inspiration library; BB-DISC-009 Manual link/reference import; BB-DISC-011 Content format library; BB-DISC-014 Repurpose articles and own content

## DISC-03

**Reference Detail / Brief** — desktop · route `discovery/ref/:id` · status: Owner-approved · [image](../layouts/DISC-03-Reference-Detail-Brief.png)

- **Primary workflow:** Inspect one reference: provenance, observed metrics and missingness, outlier context, pattern analysis (hook, structure, CTA) separating observations from hypotheses; then create or update a content brief. Retrying never creates a duplicate content item.
- **Contextual actions:** Open source; Re-run analysis; Edit extracted hook/structure; Create brief (or open existing linked brief); Save to collection
- **States designed or specified:** Metric not available vs zero; Outlier hidden (insufficient baseline); Analysis from caption/transcript only (no raw video upload); Already linked to CNT-xxxx; Agent unavailable → manual brief
- **Minimum-size behaviour:** Brief column moves under analysis below 1320 px.
- **Mapped requirements (6):** BB-DISC-006 Outlier scoring; BB-DISC-010 Reference pattern analysis; BB-DISC-012 Web research with citations; BB-DISC-015 Research-to-brief handoff; BB-DISC-016 Discovery data quality controls; BB-PLAN-003 Content brief structure

## AGENT-01

**AI Agent Workspace** — desktop · route `agent` · status: Owner-approved · [image](../layouts/AGENT-01-AI-Agent-Workspace.png)

- **Primary workflow:** Converse with the brand-scoped Agent; watch its task plan and tool calls; inspect cited sources and assumptions; review proposals as diffs and approve, edit or reject. External sends and major schedule changes always require approval.
- **Contextual actions:** New chat / search / rename / export / delete history; Change context scope explicitly; Approve / reject proposal (exact digest); Cancel running task; Retry failed request (no duplicate effect)
- **States designed or specified:** Tool running with cancel; Proposal pending approval; Budget near limit / degraded model; Service outage → local workspace stays usable; Malformed tool call rejected without mutation
- **Minimum-size behaviour:** History collapses to an icon rail below 1360 px; context panel becomes a toggle.
- **Mapped requirements (10):** BB-AGT-002 Context-aware chat; BB-AGT-003 Structured tool calling; BB-AGT-004 Model routing and budget; BB-AGT-005 Agent task plan and progress; BB-AGT-006 Multimodal analysis; BB-AGT-008 Tool permissions and approval; BB-AGT-009 Proposal diff and undo; BB-AGT-012 Source-grounded recommendations; BB-AGT-013 Conversation history; BB-AGT-014 Service outage fallback

## DIR-01

**Director Project / Script** — desktop · route `director/:id/script` · status: Owner-approved · [image](../layouts/DIR-01-Director-Project-Script.png)

- **Primary workflow:** Write or generate the Persian/English script within approved facts and target duration; break it into timed scenes; compare variants; approve a version that drives scenes, shot list and teleprompter. Contextual Agent dock proposes edits as diffs.
- **Contextual actions:** Generate / rewrite angle / shorten (Agent proposal); Compare & restore versions; Calibrate speaking pace; Split into scenes; Approve script version; Open scene in editor
- **States designed or specified:** Duration over target warning; Unknown fact flagged (not in brand memory); Unsaved changes / autosaved; Agent unavailable → manual editing; Approved version locked; edits create new version
- **Minimum-size behaviour:** Agent dock collapses to an icon tab below 1440 px; scene list becomes a dropdown below 1200 px.
- **Mapped requirements (8):** BB-DIR-001 Personalized script generation; BB-DIR-002 Script editor and variants; BB-DIR-003 Estimated speaking duration; BB-DIR-004 Scene decomposition; BB-DIR-010 B-roll and insert shot plan; BB-DIR-012 Filming checklist; BB-DIR-016 Take notes and footage association; BB-3D-009 Scene-to-content linkage

## DIR-02

**Location Library** — desktop · route `director/locations` · status: Owner-approved · [image](../layouts/DIR-02-Location-Library.png)

- **Primary workflow:** Collect filming locations from consented photos and owner measurements; review the visual assessment (features, uncertainties, missing measurements); pick a feasible location for a scene and open it as an approximate room in the Scene Editor.
- **Contextual actions:** Add location (OV-06 consent); Enter measurements; Request assessment; Mark availability; Use in scene (approximate); Compare candidates for a scene
- **States designed or specified:** Photos without consent cannot be analysed; Measurements missing → dimensions shown as unknown; Assessment uncertain; Location unavailable on date; Offline: library viewable, assessment queued
- **Minimum-size behaviour:** Grid 3 → 2 columns; inspector becomes a drawer below 1300 px.
- **Mapped requirements (4):** BB-DIR-005 Location library; BB-DIR-006 Visual location assessment; BB-DIR-007 Location selection; BB-3D-003 Approximate photo-informed location

## DIR-03

**Director Scene Editor** — desktop · route `director/:id/scene/:scene` · status: Owner-approved · [image](../layouts/DIR-03-Director-Scene-Editor.png) · rendered in EN/FA × Dark/Light · [minimum-size render](../layouts/min-size/en-dark/DIR-03-Director-Scene-Editor.png)

- **Primary workflow:** Edit one scene of the approved script as an approximate, editable 3D set: place talent, cameras, lights and props from the asset library; frame Camera A against the 9:16 portrait preview; draw a planned camera path (no animation engine); save as a new scene revision and submit for approval; push shots and stills to the storyboard (DIR-04). Same project, content, scene and revision IDs as Script, Shot list and Teleprompter.
- **Contextual actions:** Select / move / rotate (W E R), orbit / pan / zoom; View: Perspective · Top · Camera A/B; Add asset from library (missing pack → OV-05); Edit transforms, FOV, framing, light placement; Draw planned path waypoints; Set storyboard still → DIR-04 shot 2A; Save revision s7 · Submit for approval (OV-04); Agent: propose layout from script & equipment (diff, approval); Prev / next scene; Collapse hierarchy, library, inspector (focus viewport)
- **States designed or specified:** CPU renderer active · GPU optional not installed / installed / unavailable; Viewport idle (no continuous rendering); Approximate room from consented photos + owner measurements (uncertainty shown); Asset pack missing → OV-05; Unsaved changes · autosaved; Revision approved (locked) vs draft; Agent proposal pending; Scene engine not installed → OV-05 before entry
- **Minimum-size behaviour:** Viewport keeps ≥ 640 × 400; at < 1440 px library collapses into the hierarchy as a tab; at < 1280 px inspector becomes a drawer and the portrait preview a floating thumbnail. All side panels collapsible (Ctrl+B). 3D coordinates and the gizmo are never mirrored in RTL.
- **Mapped requirements (15):** BB-3D-001 Versioned scene schema; BB-3D-002 Agent-generated editable scene; BB-3D-003 Approximate photo-informed location; BB-3D-004 Reusable asset and material library; BB-3D-005 Interactive viewport; BB-3D-006 Editable camera transforms; BB-3D-007 Portrait camera preview; BB-3D-008 Illustrative light placement; BB-3D-009 Scene-to-content linkage; BB-3D-010 Scene revisions and approval; BB-3D-012 Planned camera path; BB-DIR-006 Visual location assessment; BB-DIR-007 Location selection; BB-DIR-008 Shot list and camera directions; BB-DIR-009 Lighting and sound guidance

## DIR-04

**Shot List / Storyboard** — desktop · route `director/:id/shots` · status: Owner-approved · [image](../layouts/DIR-04-Shot-List-Storyboard.png) · rendered in EN/FA × Dark/Light

- **Primary workflow:** Review every shot per scene as a storyboard (reference still + top-down setup from the editable scene) or a table; give practical camera, audio and light directions; group by setup; export a printable shot sheet or stills; attach takes after filming.
- **Contextual actions:** Toggle Storyboard / Table; Edit shot (framing, angle, movement, audio, props); Add B-roll insert; Group by setup; Export text / printable HTML / stills; Attach take & select best
- **States designed or specified:** Shot proposal from Agent pending; Scene revision changed after approval → needs review; Missing take; Lighting guidance marked illustrative; Export in progress
- **Minimum-size behaviour:** Storyboard 3 → 2 columns; inspector becomes a drawer below 1340 px.
- **Mapped requirements (12):** BB-DIR-008 Shot list and camera directions; BB-DIR-009 Lighting and sound guidance; BB-DIR-010 B-roll and insert shot plan; BB-DIR-011 Storyboard; BB-DIR-012 Filming checklist; BB-DIR-013 Batch session and shot grouping; BB-DIR-015 Filming handoff export; BB-DIR-016 Take notes and footage association; BB-3D-009 Scene-to-content linkage; BB-3D-010 Scene revisions and approval; BB-3D-011 Storyboard still export; BB-3D-012 Planned camera path

## DIR-05

**Teleprompter** — desktop · route `director/:id/teleprompter` · status: Owner-approved · [image](../layouts/DIR-05-Teleprompter.png)

- **Primary workflow:** Focused full-window reading of the approved script on a second display or laptop. Control scroll speed, font size, mirror mode and pause; jump between scenes and return to the shot list. No camera capture.
- **Contextual actions:** Play / pause (Space); Speed −/+ (↑ ↓); Font size; Mirror horizontally; Previous / next scene; Exit to shot list (Esc)
- **States designed or specified:** Script not approved → shows latest approved version with notice; Paused; Mirror on; Window below 1024 px: controls collapse to a bottom bar
- **Minimum-size behaviour:** Works from 1024 × 640; text column max 960 px; controls auto-hide after 3 s of playback.
- **Mapped requirements (1):** BB-DIR-014 Teleprompter desktop

## MEDIA-01

**Media Library** — desktop · route `media` · status: Owner-approved · [image](../layouts/MEDIA-01-Media-Library.png)

- **Primary workflow:** Browse imported local footage, audio, images and externally edited masters by content, scene, location, date and type; see where each asset is used; relink missing files by identity; manage generated caches without touching originals.
- **Contextual actions:** Import (OV-06); Filter by content ID / location / type / status; Select → tag, attach to content, relink, remove (with usage warning); Clear generated cache; Open asset detail
- **States designed or specified:** Missing / moved file; Unsupported or corrupt format; Proxy generating; Externally edited master (registered revision); Low disk space before render
- **Minimum-size behaviour:** Grid 5 → 3 columns; filter rail collapses below 1300 px.
- **Mapped requirements (6):** BB-WORK-008 Asset import; BB-WORK-009 Media relink and missing files; BB-WORK-010 Asset tagging and search; BB-WORK-011 Local cache and storage controls; BB-MEDIA-001 Media probing and format validation; BB-MEDIA-016 Asset fingerprint and reproducibility

## MEDIA-02

**Asset Detail / Preview** — desktop · route `media/:asset` · status: Owner-approved · [image](../layouts/MEDIA-02-Asset-Detail-Preview.png) · rendered in EN/FA × Dark/Light

- **Primary workflow:** Play and inspect one asset: synchronized preview with waveform, probe metadata (codec, rational timebase, VFR, rotation), fingerprint, proxy state, usage across contents, aspect fit preview and relink. Timeline axis always runs left→right in both locales.
- **Contextual actions:** Play / scrub / frame step; Switch proxy ⇄ original; Preview 9:16 / 16:9 / 1:1 fit or crop; Copy fingerprint; Relink; Open in Subtitle Studio
- **States designed or specified:** Decoding with proxy; Unsupported codec error; Missing file → relink; Waveform generating; Large file playback warning
- **Minimum-size behaviour:** Metadata column becomes a tab below 1300 px; waveform keeps ≥ 80 px height.
- **Mapped requirements (9):** BB-MEDIA-001 Media probing and format validation; BB-MEDIA-002 Local decode and playback; BB-MEDIA-003 Frame/timebase model; BB-MEDIA-004 Preview pipeline; BB-MEDIA-005 Proxy preview; BB-MEDIA-006 Audio extraction and waveform; BB-MEDIA-009 Aspect ratio and fit controls; BB-MEDIA-016 Asset fingerprint and reproducibility; BB-WORK-009 Media relink and missing files

## SUB-01

**Subtitle Project Chooser** — desktop · route `subtitles` · status: Owner-approved · [image](../layouts/SUB-01-Subtitle-Project-Chooser.png)

- **Primary workflow:** Pick an existing content item (same canonical ID) or import a local video; see transcription and template package needs before starting; follow running jobs. Nothing downloads until the user confirms.
- **Contextual actions:** Open in Studio; Import video (OV-06); Start transcription (OV-10 model choice); Install subtitle engine / Persian model (OV-05); Cancel running job; Batch-apply style to selected
- **States designed or specified:** Engine not installed (Core-only first launch); Model installed / missing / update available; Transcribing with progress & cancel; Unsupported language; Media missing → relink
- **Minimum-size behaviour:** Grid 4 → 2 columns; package panel stacks above the grid below 1300 px.
- **Mapped requirements (4):** BB-WORK-001 Unified content ID and project detail; BB-WORK-008 Asset import; BB-SUB-001 Local Persian transcription; BB-SUB-007 Model downloads and offline mode

## SUB-02

**Subtitle Studio** — desktop · route `subtitles/:id` · status: Owner-approved · [image](../layouts/SUB-02-Subtitle-Studio.png) · rendered in EN/FA × Dark/Light · [minimum-size render](../layouts/min-size/en-dark/SUB-02-Subtitle-Studio.png)

- **Primary workflow:** Edit the locally transcribed Persian transcript word by word against the synced 9:16 preview and a single-source timeline; style it with the brand template and inspector; then export through SUB-04. Opens from SUB-01 (standalone import or existing content) or from Content detail with the same content ID; never requires planning or Director first.
- **Contextual actions:** Play / pause / frame step / J K L; Edit word, insert, delete, half-space (ZWNJ), punctuation; Split / merge / drag cue edges, snap to waveform; Reflow words per cue / lines (keeps manual locks); Mark emphasis (manual) · run semantic emphasis (optional model); Align to approved script (hints only); Re-transcribe with installed model (OV-10) · compare revisions; Templates → contextual browser drawer (SUB-03 / OV-08) without leaving the project; Bounded single-source trim (in / out); Export → SUB-04 with project + media revision
- **States designed or specified:** Transcribing with progress / cancel; Low-confidence words highlighted; Script deviation hints; Semantic model not installed → OV-05; Font missing glyph → fallback warning; Invalid cue overlap prevented with message; Unsupported language (non-Persian) explicit; Unsaved revision / autosaved; Source media missing → relink (OV-06)
- **Minimum-size behaviour:** At < 1440 px the transcript and inspector become tabs beside the preview; timeline keeps ≥ 150 px height; at < 1280 px the inspector is a drawer. The timeline and waveform stay left→right in RTL; transcript text is always RTL.
- **Mapped requirements (38):** BB-SUB-001 Local Persian transcription; BB-SUB-002 Persian default and language-pack capability; BB-SUB-003 Word-level timings; BB-SUB-004 Script-assisted alignment; BB-SUB-005 Regenerate with alternate model; BB-SUB-007 Model downloads and offline mode; BB-SUB-008 Transcript editor; BB-SUB-009 Subtitle timeline; BB-SUB-010 Words per cue and line count; BB-SUB-011 Dynamic word highlighting; BB-SUB-012 Animated captions; BB-SUB-013 Per-word emphasis; BB-SUB-014 Typography controls; BB-SUB-015 Outline, shadow and background; BB-SUB-016 Position and safe area; BB-SUB-017 Ready-made templates; BB-SUB-018 Save custom template; BB-SUB-020 Glossary and names; BB-SUB-021 SRT import and export; BB-SUB-022 ASS/VTT exports; BB-SUB-023 Burned-in video export; BB-SUB-025 Music/lyric alignment; BB-SUB-026 Batch style application; BB-SUB-027 Optional semantic emphasis; BB-MEDIA-002 Local decode and playback; BB-MEDIA-003 Frame/timebase model; BB-MEDIA-004 Preview pipeline; BB-MEDIA-005 Proxy preview; BB-MEDIA-006 Audio extraction and waveform; BB-MEDIA-007 Volume adjustment; BB-MEDIA-008 Noise reduction; BB-MEDIA-009 Aspect ratio and fit controls; BB-MEDIA-010 Overlay text and bottom gradient; BB-MEDIA-011 Bounded trim for subtitle preparation; BB-MEDIA-012 Render job management; BB-MEDIA-013 Hardware encoding and CPU fallback; BB-MEDIA-014 MP4 export profiles; BB-MEDIA-015 Quality and bitrate controls

## SUB-03

**Template Catalog** — desktop · route `templates` · status: Owner-approved · [image](../layouts/SUB-03-Template-Catalog.png)

- **Primary workflow:** Browse original first-party subtitle style presets with real Persian previews; filter by language, content type and visual style; install, update, pin a version or set a brand default; customize and save as your own versioned preset. Catalog is a centralized signed resource catalog, not a third-party marketplace. The same browser opens inside the Studio.
- **Contextual actions:** Filter / search; Install / update / roll back pack; Pin version for project; Set as brand default; Customize → save custom preset; Import / export preset (validated, data-only)
- **States designed or specified:** Installed / not installed / update available / pinned; Font missing glyphs → fallback shown; Offline: installed templates only; Import rejected (executable content, missing rights metadata)
- **Minimum-size behaviour:** Grid 4 → 3 → 2; detail pane becomes a sheet (OV-08) below 1360 px.
- **Mapped requirements (8):** BB-TPL-001 Font library and fallback; BB-TPL-003 Template catalog and filters; BB-TPL-004 Template package updates; BB-TPL-005 Template import/export; BB-TPL-006 Brand preset defaults; BB-SUB-017 Ready-made templates; BB-SUB-018 Save custom template; BB-SUB-026 Batch style application

## SUB-04

**Export Review** — desktop · route `subtitles/:id/export` · status: Owner-approved · [image](../layouts/SUB-04-Export-Review.png)

- **Primary workflow:** Before export, check beginning/middle/end frames for sync and style, pick outputs (burned-in MP4, SRT, ASS, VTT), resolution, quality/bitrate, encoder and destination; see expected size; render locally with progress/cancel; the manifest records exact source and revision fingerprints.
- **Contextual actions:** Toggle outputs; Choose profile 1080p / 4K (capability-gated); Quality vs bitrate; Encoder: hardware or CPU fallback; Choose path; Export / cancel; Open in folder / send to Composer
- **States designed or specified:** Insufficient disk space; Hardware encoder unavailable → CPU profile shown; 4K disabled (source < 4K or unsupported); Rendering with cancel; Failed with log; Done with decode-verified output
- **Minimum-size behaviour:** Preview strip wraps to two rows below 1300 px.
- **Mapped requirements (8):** BB-SUB-021 SRT import and export; BB-SUB-022 ASS/VTT exports; BB-SUB-023 Burned-in video export; BB-MEDIA-012 Render job management; BB-MEDIA-013 Hardware encoding and CPU fallback; BB-MEDIA-014 MP4 export profiles; BB-MEDIA-015 Quality and bitrate controls; BB-MEDIA-016 Asset fingerprint and reproducibility

## SOC-01

**Connections** — desktop · route `social/accounts` · status: Owner-approved · [image](../layouts/SOC-01-Connections.png)

- **Primary workflow:** Connect Instagram professional accounts through the official login (no passwords), review the actual granted scopes and account type, and see which publishing, inbox, automation and insights capabilities are enabled. Disconnect stops scheduled and automated actions. YouTube and TikTok are visible but disabled.
- **Contextual actions:** Connect Instagram (official OAuth); Reconnect / grant missing permission; Set default account per brand; Disconnect (blocks dependent jobs, OV-09); View webhook status
- **States designed or specified:** Connected; Token expiring / reauthorization required; Scope missing → feature disabled with reason; Rate-limited with retry time; Platform not available in V1
- **Minimum-size behaviour:** Account cards stack vertically below 1280 px.
- **Mapped requirements (8):** BB-SOC-001 Official Instagram OAuth; BB-SOC-002 Capability and scope negotiation; BB-SOC-003 Token storage and renewal; BB-SOC-004 Disconnect and revocation; BB-SOC-005 Webhook verification; BB-SOC-006 Multiple Instagram accounts; BB-SOC-007 Rate limits and error mapping; BB-SOC-008 Platform capability placeholders

## SOC-02

**Publishing Queue** — desktop · route `publish` · status: Owner-approved · [image](../layouts/SOC-02-Publishing-Queue.png)

- **Primary workflow:** See every publication by day and state — draft, approved, queued, uploading, processing, sent, failed, unknown — with history. Reschedule or cancel before irreversible dispatch; reconcile unknown results instead of blind retry; use manual fallback and reminders where the API cannot act (e.g. deletion).
- **Contextual actions:** Filter by state / account; Reschedule / cancel (before dispatch); Retry failed upload (resumes); Reconcile unknown; Mark published manually with external link; Open delivery details (OV-11)
- **States designed or specified:** Server scheduler publishes while desktop is offline; Uploading with resumable progress; UNKNOWN outcome; Failed with actionable reason; Manual deletion reminder (no timed delete)
- **Minimum-size behaviour:** Detail pane becomes a drawer below 1300 px.
- **Mapped requirements (9):** BB-PUB-009 Publication time and timezone; BB-PUB-010 Server-side scheduler; BB-PUB-011 Recurring posts; BB-PUB-012 Timed deletion; BB-PUB-013 Publication queue and calendar; BB-PUB-014 Reschedule and cancel; BB-PUB-016 Manual publishing fallback; BB-PUB-017 Post-publication reconciliation; BB-MEDIA-017 Resumable upload of final export

## SOC-03

**Post Composer** — desktop · route `publish/:id` · status: Owner-approved · [image](../layouts/SOC-03-Post-Composer.png) · rendered in EN/FA × Dark/Light · [minimum-size render](../layouts/min-size/en-dark/SOC-03-Post-Composer.png)

- **Primary workflow:** Compose one Instagram post from approved final media: choose type (Reel, image, carousel, story), cover, caption/CTA/hashtags (AI suggestions require explicit acceptance), first comment, account and local time; pass readiness checks; then request approval, schedule, or export for manual publishing.
- **Contextual actions:** Choose media type and final export; Pick cover frame; Edit caption · accept suggestion; First comment; Select account & time (timezone shown); Request approval / Schedule / Save draft / Manual export & copy caption
- **States designed or specified:** Readiness failing item; Contributor: schedule disabled until approved; Past time or DST conflict warning; Cover placement unsupported for type; Upload resuming
- **Minimum-size behaviour:** Preview column narrows to 300 px; readiness collapses into a header badge below 1300 px.
- **Mapped requirements (15):** BB-PUB-001 Instagram image publishing; BB-PUB-002 Instagram Reel publishing; BB-PUB-003 Instagram carousel publishing; BB-PUB-004 Instagram Stories publishing; BB-PUB-005 Draft and preview; BB-PUB-006 Caption editor and AI suggestions; BB-PUB-007 Cover image selection; BB-PUB-008 First comment scheduling; BB-PUB-009 Publication time and timezone; BB-PUB-015 Publication readiness checks; BB-PUB-016 Manual publishing fallback; BB-PUB-017 Post-publication reconciliation; BB-SUB-024 Caption and hashtag generation; BB-ACC-005 Role-scoped publishing approval; BB-MEDIA-017 Resumable upload of final export

## AUTO-01

**Automation Rules** — desktop · route `automation` · status: Owner-approved · [image](../layouts/AUTO-01-Automation-Rules.png)

- **Primary workflow:** Overview of every automation rule: trigger, scope, active version vs draft, eligibility, recent outcomes and safeguards. Activate or pause; open a rule in the builder; see why a rule cannot run.
- **Contextual actions:** New rule (from template or blank); Activate / pause; Open builder; Duplicate; Filter by account / status; View audit for rule
- **States designed or specified:** Active version vN with draft vN+1; Blocked by eligibility (permission / account type); Paused by human handoff; Cap reached (anti-spam); Account disconnected
- **Minimum-size behaviour:** Eligibility panel moves below the list under 1300 px.
- **Mapped requirements (9):** BB-AUTO-001 Keyword-triggered comment-to-DM; BB-AUTO-002 Public comment auto-reply; BB-AUTO-003 Incoming DM keyword response; BB-AUTO-004 Rule scope and matching modes; BB-AUTO-005 Persian keyword normalization; BB-AUTO-018 Rule activation and versioning; BB-AUTO-019 Human handoff and pause; BB-AUTO-020 Automation delivery audit; BB-AUTO-021 Anti-spam and loop safeguards

## AUTO-02

**Rule / Flow Builder** — desktop · route `automation/:rule` · status: Owner-approved · [image](../layouts/AUTO-02-Rule-Flow-Builder.png) · rendered in EN/FA × Dark/Light

- **Primary workflow:** Build a rule as a visual flow — trigger → conditions → actions → branches → terminal states — with a readable inspector for each node. Simulate inbound events with no real sends, then submit the version for approval and activate it. Running events always use the version they started with.
- **Contextual actions:** Add node from palette; Connect / reorder; Edit node in inspector; Simulate event; Compare with active version; Submit for approval / activate; Discard draft
- **States designed or specified:** Node blocked by eligibility (dashed); Invalid flow (loop, missing terminal) explained; Simulation path highlighted; Draft vs active version; Approval pending
- **Minimum-size behaviour:** Palette collapses to icons below 1360 px; simulator docks as a bottom sheet; canvas pans. Canvas direction stays LTR in RTL locales (flow reads left→right); node contents are localized.
- **Mapped requirements (18):** BB-AUTO-001 Keyword-triggered comment-to-DM; BB-AUTO-002 Public comment auto-reply; BB-AUTO-003 Incoming DM keyword response; BB-AUTO-004 Rule scope and matching modes; BB-AUTO-005 Persian keyword normalization; BB-AUTO-006 Response library; BB-AUTO-007 Rich replies and buttons; BB-AUTO-008 FAQ / icebreakers; BB-AUTO-009 Persistent menu; BB-AUTO-010 Product and service carousel; BB-AUTO-011 Conditional follow check; BB-AUTO-012 Form builder; BB-AUTO-015 Reminder and follow-up; BB-AUTO-016 Flow branching and actions; BB-AUTO-017 Test simulator; BB-AUTO-018 Rule activation and versioning; BB-AUTO-019 Human handoff and pause; BB-AUTO-021 Anti-spam and loop safeguards

## AUTO-03

**Response Library** — desktop · route `automation/responses` · status: Owner-approved · [image](../layouts/AUTO-03-Response-Library.png)

- **Primary workflow:** Maintain reusable replies — text, supported media, link and buttons, product/service cards — with version history; configure FAQ/ice-breakers and persistent menu only where the account is eligible. Preview approximates the Instagram DM rendering.
- **Contextual actions:** New response; Edit (creates version); Add buttons within provider limits; Attach product card from brand offers; See usage in rules; Configure ice-breakers / menu (if eligible)
- **States designed or specified:** Limit exceeded (e.g. > 3 buttons) explained; Unsupported media type; Menu not verified → disabled; Response used by active rule → edit creates new version
- **Minimum-size behaviour:** Preview column collapses into a tab below 1300 px.
- **Mapped requirements (6):** BB-AUTO-006 Response library; BB-AUTO-007 Rich replies and buttons; BB-AUTO-008 FAQ / icebreakers; BB-AUTO-009 Persistent menu; BB-AUTO-010 Product and service carousel; BB-AUTO-012 Form builder

## AUTO-04

**Forms & Leads** — desktop · route `automation/forms` · status: Owner-approved · [image](../layouts/AUTO-04-Forms-Leads.png)

- **Primary workflow:** Design a consented conversational form with typed, validated fields and simple branching; review submissions with consent metadata; deduplicate leads, export CSV within role permissions, and enforce retention and deletion.
- **Contextual actions:** Add / reorder field; Set validation & branching; Preview / test in simulator; Filter submissions; Merge duplicates; Export CSV; Delete lead / set retention
- **States designed or specified:** Consent missing → submission not stored; Invalid phone format; Possible duplicate; Role without export permission; Retention expiry upcoming
- **Minimum-size behaviour:** Form editor becomes a tab beside submissions below 1300 px.
- **Mapped requirements (3):** BB-AUTO-012 Form builder; BB-AUTO-013 Form response storage and export; BB-AUTO-014 Lead capture and deduplication

## AUTO-05

**Delivery Audit** — desktop · route `automation/audit` · status: Owner-approved · [image](../layouts/AUTO-05-Delivery-Audit.png)

- **Primary workflow:** Trace every automation event: trigger, rule and exact version, action, outcome (sent, suppressed with reason, failed, unknown), provider error mapping and handoffs — with personal data masked. Use it to explain behaviour and resolve unknowns.
- **Contextual actions:** Filter by rule / version / outcome / time; Open event trace; Resume automation after handoff; Export audit (role-restricted)
- **States designed or specified:** Suppressed (cap / cooldown / duplicate / outside window); Rate-limited with backoff; Unknown outcome under reconciliation; Handoff pause active
- **Minimum-size behaviour:** Trace pane becomes a drawer below 1300 px.
- **Mapped requirements (5):** BB-AUTO-018 Rule activation and versioning; BB-AUTO-019 Human handoff and pause; BB-AUTO-020 Automation delivery audit; BB-AUTO-021 Anti-spam and loop safeguards; BB-SOC-007 Rate limits and error mapping

## INBOX-01

**Unified Inbox** — desktop · route `inbox` · status: Owner-approved · [image](../layouts/INBOX-01-Unified-Inbox.png)

- **Primary workflow:** Three panes: eligible Instagram conversations and comments with filters → the thread with policy window, internal notes and AI-drafted replies that need approval → customer context (tags, assignment, automation handoff, related content and lead data).
- **Contextual actions:** Filter (unread locally, assigned, tags, comments/DMs); Reply (manual) within policy window; Use / edit AI draft; Add internal note; Assign / tag; Hide / delete comment (confirm); Pause / resume automation; Export (role-restricted)
- **States designed or specified:** Outside messaging window → reply disabled with reason; Older history inaccessible; Sync freshness / partial sync; Automation paused by handoff; Moderation capability unavailable
- **Minimum-size behaviour:** Context pane collapses to a toggle below 1360 px; list narrows to 280 px.
- **Mapped requirements (13):** BB-INBOX-001 Unified Instagram inbox; BB-INBOX-002 Conversation history; BB-INBOX-003 Manual message replies; BB-INBOX-004 Manual comment replies; BB-INBOX-005 Comment moderation; BB-INBOX-006 Unread and follow-up filters; BB-INBOX-007 Tags and categorization; BB-INBOX-008 Conversation assignment and notes; BB-INBOX-009 AI reply drafting; BB-INBOX-010 Export conversations/comments; BB-INBOX-011 Inbox notifications; BB-INBOX-012 Conversation search; BB-AUTO-019 Human handoff and pause

## ANL-01

**Analytics Overview** — desktop · route `analytics` · status: Owner-approved · [image](../layouts/ANL-01-Analytics-Overview.png)

- **Primary workflow:** Account-level results for a chosen range with explicit denominators, provider freshness and missing data; pillar and format comparisons normalized by post age; keyword/form outcomes with attribution limits; jump to content insights or the periodic review.
- **Contextual actions:** Date range & comparison; Account select; Metric select; Open content; Export report (sources & definitions); Open review
- **States designed or specified:** Metric unavailable → “—” with reason, never 0; Stale or revised snapshot; Revoked account → data frozen at last snapshot; Small sample warning
- **Minimum-size behaviour:** Two-column layout stacks below 1300 px; charts keep 320 px minimum width.
- **Mapped requirements (9):** BB-ANL-001 Account-level insights; BB-ANL-003 Historical metric snapshots; BB-ANL-004 Dashboard and date ranges; BB-ANL-006 Age-normalized comparisons; BB-ANL-007 Retention and watch-time metrics; BB-ANL-008 Conversion attribution; BB-ANL-009 Content pillar and format report; BB-ANL-013 Export reports; BB-ANL-014 Metrics quality and audit

## ANL-02

**Content Insights** — desktop · route `analytics/content/:id` · status: Owner-approved · [image](../layouts/ANL-02-Content-Insights.png)

- **Primary workflow:** Results for one published post tied to its exact remote ID and publication revision: timestamped snapshots, comparison with a similar-age cohort of the same type and goal, retention only if the API returns it, keyword/form outcomes with attribution limits, and the creative metadata (hook, script, location, template) that produced it.
- **Contextual actions:** Switch metric; Change cohort definition; Open source content (PLAN-04); Export with definitions; Add to review
- **States designed or specified:** Retention not provided → explicit empty state; Snapshot revised by provider; Small cohort warning; Post deleted / account revoked → frozen history
- **Minimum-size behaviour:** Metadata column moves below charts under 1300 px.
- **Mapped requirements (9):** BB-ANL-002 Media-level insights; BB-ANL-003 Historical metric snapshots; BB-ANL-004 Dashboard and date ranges; BB-ANL-005 Content metadata linkage; BB-ANL-006 Age-normalized comparisons; BB-ANL-007 Retention and watch-time metrics; BB-ANL-008 Conversion attribution; BB-ANL-013 Export reports; BB-ANL-014 Metrics quality and audit

## ANL-03

**Review & Experiments** — desktop · route `analytics/review` · status: Owner-approved · [image](../layouts/ANL-03-Review-Experiments.png)

- **Primary workflow:** Periodic AI performance review summarises evidence, caveats and goal alignment; experiments track a hypothesis, comparison cohort and observed outcome (never claimed as randomized A/B); resulting plan changes are proposed as a diff and only applied after approval.
- **Contextual actions:** Generate / schedule review; Open evidence; Create experiment; Close experiment with outcome; Approve / reject plan proposal; Export report
- **States designed or specified:** Review generated from incomplete data (caveat); Experiment underpowered; Proposal pending approval; Agent unavailable → manual review notes
- **Minimum-size behaviour:** Proposal column stacks below review under 1300 px.
- **Mapped requirements (7):** BB-ANL-009 Content pillar and format report; BB-ANL-010 Periodic AI performance review; BB-ANL-011 Adaptive content plan proposal; BB-ANL-012 Experiment tracking; BB-ANL-013 Export reports; BB-AGT-010 Scheduled analytics review; BB-PLAN-012 Plan version and approval

## SET-01

**General & Appearance** — desktop · route `settings/general` · status: Owner-approved · [image](../layouts/SET-01-General-Appearance.png) · rendered in EN/FA × Dark/Light

- **Primary workflow:** Choose interface language (FA/EN, RTL/LTR) and operational language, theme mode (Dark / Light / System), and independently customise the Dark and Light palettes with live preview, contrast validation, Apply / Cancel / Reset. Scaling, keyboard and motion preferences live here too. Changes never reset editor state or reload engines.
- **Contextual actions:** Switch UI language; Theme mode Dark / Light / System; Edit palette role (picker / hex); Preview → Apply / Cancel; Reset current palette / Reset all; UI scale 100–200%; Calendar default Jalali / Gregorian; Keyboard shortcuts
- **States designed or specified:** Contrast below 4.5:1 → warning with suggested fix; Invalid hex; Unsaved preview; Custom palette active; Operational language pack unavailable (future)
- **Minimum-size behaviour:** Preview column moves below editors under 1300 px.
- **Mapped requirements (5):** BB-CORE-003 Bilingual interface; BB-CORE-004 Persian text input and editing; BB-CORE-005 Design system and navigation; BB-CORE-013 Accessibility and scaling; BB-CORE-019 Operational language packs

## SET-02

**Packages & Resources** — desktop · route `settings/packages` · status: Owner-approved · [image](../layouts/SET-02-Packages-Resources.png)

- **Primary workflow:** One signed package manager for optional engines, models, templates, fonts, 3D asset packs and future language packs. See exact installed versions, sizes and dependencies; install, update, remove, pin or roll back each independently; import offline. Nothing installs without explicit confirmation.
- **Contextual actions:** Filter by kind / status; Install (with dependency and size confirmation, OV-05); Update / roll back; Pin version; Remove (shows affected projects); Import package file offline; Pause / cancel download
- **States designed or specified:** Not installed / installing / installed / update / pinned / incompatible ABI / signature failed; Shared dependency reused; In use by running job → remove deferred; Offline → only import available; Future language pack disabled
- **Minimum-size behaviour:** Detail pane becomes a sheet below 1360 px; list hides size column below 1200 px.
- **Mapped requirements (11):** BB-CORE-015 Safe update mechanism; BB-CORE-016 Platform capability registry; BB-CORE-017 Shared signed package manager; BB-CORE-018 Versioned optional native module lifecycle; BB-CORE-019 Operational language packs; BB-SUB-007 Model downloads and offline mode; BB-TPL-001 Font library and fallback; BB-TPL-003 Template catalog and filters; BB-TPL-004 Template package updates; BB-TPL-005 Template import/export; BB-3D-004 Reusable asset and material library

## SET-03

**Storage, Sync & Recovery** — desktop · route `settings/storage` · status: Owner-approved · [image](../layouts/SET-03-Storage-Sync-Recovery.png)

- **Primary workflow:** Understand where data lives and how safe it is: autosave and integrity, cloud sync outbox and conflicts, backups and restore into an isolated workspace, crash-recovery history, generated caches and missing media.
- **Contextual actions:** Change autosave interval; Run integrity check; Sync now / pause sync; Resolve conflict (OV-04); Create backup / export project bundle; Restore into test workspace; Clear caches; Open missing files
- **States designed or specified:** Offline: outbox queued; Conflict needs a decision; Last backup old; Recovered after crash; Low disk space
- **Minimum-size behaviour:** Two columns stack below 1300 px.
- **Mapped requirements (9):** BB-CORE-007 Local project database; BB-CORE-008 Offline workflow; BB-CORE-009 Sync and conflicts; BB-CORE-010 Crash recovery and autosave; BB-CORE-014 Diagnostics and privacy controls; BB-WORK-009 Media relink and missing files; BB-WORK-011 Local cache and storage controls; BB-WORK-012 Content archive and recovery; BB-WORK-014 Project export and backup

## SET-04

**Account, Privacy & Support** — desktop · route `settings/account` · status: Owner-approved · [image](../layouts/SET-04-Account-Privacy-Support.png)

- **Primary workflow:** Manage the signed-in account and devices, see plan entitlements and usage, reach the approved billing portal (external), control diagnostics and data (export, delete local data, delete account) and contact support.
- **Contextual actions:** Sign out / revoke device; Open billing portal (WEB-02, external); View usage history; Export my data; Delete local data; Delete account (OV-09); Toggle diagnostics; Contact support with redacted report
- **States designed or specified:** Quota near limit; Subscription payment failed (from provider); Billing provider not configured → disabled; Offline: account actions unavailable, local data controls available
- **Minimum-size behaviour:** Two columns stack below 1300 px.
- **Mapped requirements (9):** BB-ACC-001 Register and authenticate; BB-ACC-002 Password recovery and session management; BB-ACC-007 Plan entitlements and quotas; BB-ACC-008 Subscription purchase and renewals; BB-ACC-009 Billing and usage history; BB-ACC-011 Account deletion and retention; BB-ACC-012 Admin console and support; BB-CORE-014 Diagnostics and privacy controls; BB-AGT-004 Model routing and budget

## SET-05

**Updates & Diagnostics** — desktop · route `settings/diagnostics` · status: Owner-approved · [image](../layouts/SET-05-Updates-Diagnostics.png)

- **Primary workflow:** See the installed Core version, check the owner-approved GitHub Releases channel, read release notes and size, download and verify in the background, then install and restart when no work is running. Roll back to the last-known-good version if needed. Module compatibility and health diagnostics are shown alongside.
- **Contextual actions:** Check for updates; Download (verify signature & hash); Install & restart (deferred while jobs run); Postpone; Roll back to last-known-good; Export redacted logs; Run health check
- **States designed or specified:** Up to date; Update available; Downloading / verifying; Waiting for running export to finish; Verification failed → rejected, current version kept; Offline / GitHub unreachable / rate-limited; Module needs update for new ABI
- **Minimum-size behaviour:** Diagnostics move below update card under 1300 px.
- **Mapped requirements (4):** BB-CORE-014 Diagnostics and privacy controls; BB-CORE-015 Safe update mechanism; BB-CORE-018 Versioned optional native module lifecycle; BB-SOC-007 Rate limits and error mapping

## OV-01

**Contextual Agent Dock** — shared surface · route `—` · status: Owner-approved · [image](../layouts/shared/OV-01-Contextual-Agent-Dock.png)

- **Primary workflow:** One Agent, available beside any module, scoped to what is on screen. The scope chip shows exactly which records it can read; the user can widen or narrow it. Docks on the trailing edge (right in LTR, left in RTL), resizable 320–480 px, collapsible to an icon tab.
- **Contextual actions:** Open / collapse (Ctrl+J); Change scope; Open full Agent workspace; Act on suggestion (with approval)
- **States designed or specified:** Scoped to current item / list; Agent offline → dock shows retry, module stays usable; Approval pending
- **Minimum-size behaviour:** Overlays content below 1280 px instead of pushing it.
- **Mapped requirements (11):** BB-AGT-002 Context-aware chat; BB-AGT-003 Structured tool calling; BB-AGT-004 Model routing and budget; BB-AGT-005 Agent task plan and progress; BB-AGT-006 Multimodal analysis; BB-AGT-007 Long-term memory retrieval; BB-AGT-008 Tool permissions and approval; BB-AGT-009 Proposal diff and undo; BB-AGT-012 Source-grounded recommendations; BB-AGT-013 Conversation history; BB-AGT-014 Service outage fallback

## OV-02

**Global Search / Workspace Switch** — shared surface · route `—` · status: Owner-approved · [image](../layouts/shared/OV-02-Global-Search-Workspace-Switch.png)

- **Primary workflow:** Ctrl K from anywhere: search content, media, references, locations, settings and commands; results open the exact item. The same overlay switches workspace.
- **Contextual actions:** Type to search; Arrow / Enter; Switch workspace; Run command
- **States designed or specified:** No results → suggestions; Offline → local results only, labelled; Search index building
- **Minimum-size behaviour:** Fixed 720 px width, centred; full-width below 900 px.
- **Mapped requirements (3):** BB-CORE-006 Workspace identity and switching; BB-CORE-012 Global search; BB-ACC-003 Multiple brand workspaces

## OV-03

**Job Center / Notifications** — shared surface · route `—` · status: Owner-approved · [image](../layouts/shared/OV-03-Job-Center-Notifications.png)

- **Primary workflow:** Single place for all long-running work: renders, downloads, transcriptions, uploads, update staging, plus notifications (new inbox items, approvals, failures). Each job shows progress, remaining estimate and cancel/pause where supported.
- **Contextual actions:** Cancel / pause / resume; Open source item; Fix failed job; Switch to notifications; Clear completed
- **States designed or specified:** Running; Paused; Waiting (dependency or idle); Failed with action; Done
- **Minimum-size behaviour:** Popover 440 px; becomes a drawer below 1100 px.
- **Mapped requirements (6):** BB-CORE-011 Notifications and job center; BB-AGT-005 Agent task plan and progress; BB-INBOX-011 Inbox notifications; BB-WORK-013 Dashboard and alerts; BB-MEDIA-012 Render job management; BB-CORE-015 Safe update mechanism

## OV-04

**Approval / Diff / Conflict** — shared surface · route `—` · status: Owner-approved · [image](../layouts/shared/OV-04-Approval-Diff-Conflict.png) · rendered in EN/FA × Dark/Light

- **Primary workflow:** One reusable sheet for revision-aware decisions: Agent proposals, plan diffs, publish approvals and sync conflicts. Shows the exact change, who made it and the digest being approved.
- **Contextual actions:** Choose side / per block; Keep both; Approve exact digest; Reject with note
- **States designed or specified:** Proposal; Conflict; Approval requested; Stale (content changed since request)
- **Minimum-size behaviour:** 980 × 620 dialog; stacks columns below 1100 px.
- **Mapped requirements (6):** BB-AGT-008 Tool permissions and approval; BB-AGT-009 Proposal diff and undo; BB-PLAN-012 Plan version and approval; BB-WORK-007 Draft revisions and comparison; BB-CORE-009 Sync and conflicts; BB-ACC-005 Role-scoped publishing approval

## OV-05

**Resource Install / Missing Pack** — shared surface · route `—` · status: Owner-approved · [image](../layouts/shared/OV-05-Resource-Install-Missing-Pack.png) · rendered in EN/FA × Dark/Light

- **Primary workflow:** Shown the first time a feature needs an optional engine, model or asset pack. Lists required vs optional items, incremental download and disk size (deduplicated), trust information and offline import; nothing downloads without confirmation.
- **Contextual actions:** Choose optional items; Install; Import offline; Not now
- **States designed or specified:** Offline → only import; Not enough disk; Incompatible OS/arch; Downloading → continues in Job Center; Verification failed → nothing activated
- **Minimum-size behaviour:** 640 px dialog.
- **Mapped requirements (6):** BB-CORE-017 Shared signed package manager; BB-CORE-018 Versioned optional native module lifecycle; BB-CORE-019 Operational language packs; BB-SUB-007 Model downloads and offline mode; BB-TPL-004 Template package updates; BB-3D-004 Reusable asset and material library

## OV-06

**Media Import / Relink / Consent** — shared surface · route `—` · status: Owner-approved · [image](../layouts/shared/OV-06-Media-Import-Relink-Consent.png)

- **Primary workflow:** Shared picker for importing local media, relinking moved files (validated by fingerprint, size and duration) and recording consent. Probes each file before import; unsupported or duplicate files are explained.
- **Contextual actions:** Browse / drop files; Select; Attach to content; Record consent; Relink candidate (match check)
- **States designed or specified:** Probe OK / unsupported / corrupt / duplicate; Relink mismatch → refused; Consent missing → analysis disabled
- **Minimum-size behaviour:** 820 × 640 dialog.
- **Mapped requirements (6):** BB-WORK-008 Asset import; BB-WORK-009 Media relink and missing files; BB-MEDIA-001 Media probing and format validation; BB-MEDIA-016 Asset fingerprint and reproducibility; BB-DIR-006 Visual location assessment; BB-SUB-006 Hybrid audio-only transcription

## OV-07

**Capability Unavailable / Reconnect** — shared surface · route `—` · status: Owner-approved · [image](../layouts/shared/OV-07-Capability-Unavailable-Reconnect.png)

- **Primary workflow:** Honest capability states in one pattern: offline, provider outage, missing permission, unsupported account type and disabled future platform. Always says what still works and offers the single next step.
- **Contextual actions:** Retry; Reconnect / grant permission; Continue offline; Learn why
- **States designed or specified:** Offline; Outage; Permission missing; Unsupported; Not in V1
- **Minimum-size behaviour:** Inline panel 640 px; full width below 900 px.
- **Mapped requirements (8):** BB-CORE-008 Offline workflow; BB-CORE-016 Platform capability registry; BB-SOC-002 Capability and scope negotiation; BB-SOC-007 Rate limits and error mapping; BB-SOC-008 Platform capability placeholders; BB-AGT-014 Service outage fallback; BB-DISC-016 Discovery data quality controls; BB-PUB-016 Manual publishing fallback

## OV-08

**Template Preset / Version Detail** — shared surface · route `—` · status: Owner-approved · [image](../layouts/shared/OV-08-Template-Preset-Version-Detail.png)

- **Primary workflow:** Detail sheet for any template, font or preset: real preview, pack and license, format support, versions with install/update/pin/rollback, and brand default.
- **Contextual actions:** Install / update / roll back; Pin to project; Set brand default; Customize
- **States designed or specified:** Not installed; Update available; Pinned; Missing glyph fallback; Import rejected
- **Minimum-size behaviour:** Drawer 520 px; full-screen sheet below 1100 px.
- **Mapped requirements (6):** BB-TPL-003 Template catalog and filters; BB-TPL-004 Template package updates; BB-TPL-005 Template import/export; BB-TPL-006 Brand preset defaults; BB-SUB-017 Ready-made templates; BB-SUB-018 Save custom template

## OV-09

**Recover / Destructive Confirmation** — shared surface · route `—` · status: Owner-approved · [image](../layouts/shared/OV-09-Recover-Destructive-Confirmation.png)

- **Primary workflow:** Every destructive action explains its exact impact, offers the reversible alternative (archive, disconnect instead of delete), can back up first and requires typed confirmation for permanent loss.
- **Contextual actions:** Archive instead; Back up first; Type to confirm; Delete
- **States designed or specified:** Confirm disabled until typed; Recoverable action (simple confirm); External effect cannot be undone (stated)
- **Minimum-size behaviour:** 600 px dialog.
- **Mapped requirements (4):** BB-CORE-010 Crash recovery and autosave; BB-WORK-012 Content archive and recovery; BB-WORK-014 Project export and backup; BB-ACC-011 Account deletion and retention

## OV-10

**Transcription Setup / Model Selection** — shared surface · route `—` · status: Owner-approved · [image](../layouts/shared/OV-10-Transcription-Setup-Model-Selection.png)

- **Primary workflow:** Before transcribing: confirm Persian speech language, optional script alignment, the installed local model (or an approved audio-only provider when configured, with consent) and brand glossary.
- **Contextual actions:** Pick model; Install / update model; Edit glossary; Start / cancel
- **States designed or specified:** No model installed → OV-05; Provider unavailable / requires consent; Unsupported language
- **Minimum-size behaviour:** 760 px dialog.
- **Mapped requirements (9):** BB-SUB-001 Local Persian transcription; BB-SUB-002 Persian default and language-pack capability; BB-SUB-003 Word-level timings; BB-SUB-004 Script-assisted alignment; BB-SUB-005 Regenerate with alternate model; BB-SUB-006 Hybrid audio-only transcription; BB-SUB-007 Model downloads and offline mode; BB-SUB-020 Glossary and names; BB-SUB-027 Optional semantic emphasis

## OV-11

**Publication Readiness / Delivery Details** — shared surface · route `—` · status: Owner-approved · [image](../layouts/shared/OV-11-Publication-Readiness-Delivery.png)

- **Primary workflow:** Per-publication detail: readiness checks bound to the approved revision, upload state, scheduler status, reconciliation and the manual fallback/reminder path. Reschedule or cancel only before irreversible dispatch.
- **Contextual actions:** Reschedule; Cancel (before dispatch); Manual export & copy caption; Mark published with link; Check now
- **States designed or specified:** Ready; Uploading; Processing; Unknown; Failed; Published (remote ID)
- **Minimum-size behaviour:** Drawer 500 px.
- **Mapped requirements (5):** BB-PUB-012 Timed deletion; BB-PUB-015 Publication readiness checks; BB-PUB-016 Manual publishing fallback; BB-PUB-017 Post-publication reconciliation; BB-MEDIA-017 Resumable upload of final export

## WEB-01

**Public Product / Downloads** — external surface · route `—` · status: Visually acceptable — deferred · [image](../layouts/deferred/external/WEB-01-Public-Product-Downloads.png)

- **Primary workflow:** Public product site and the single initial Core download from an approved GitHub Release. Explains Core-only install, optional packages on demand and in-app updates afterwards.
- **Contextual actions:** Download Core (Windows x64); Verify checksum; Read release notes; Switch FA/EN
- **States designed or specified:** Latest release; Unsupported OS notice; Release unavailable fallback
- **Minimum-size behaviour:** Responsive web; desktop 1280+ shown.
- **Mapped requirements (2):** BB-ACC-010 Public website and downloads; BB-CORE-015 Safe update mechanism

## WEB-02

**Account / Billing Portal** — external surface · route `—` · status: Visually acceptable — deferred · [image](../layouts/deferred/external/WEB-02-Account-Billing-Portal.png)

- **Primary workflow:** Web account portal run with the approved billing provider: plan and renewal, itemized usage, invoices, payment state, privacy requests and account deletion. Desktop SET-04 links here.
- **Contextual actions:** Change plan; Update payment method (provider page); Download invoice; Export data; Delete account
- **States designed or specified:** Payment failed / retry (no double charge); Refund recorded; Provider not configured → read-only; Quota warning
- **Minimum-size behaviour:** Responsive web.
- **Mapped requirements (4):** BB-ACC-007 Plan entitlements and quotas; BB-ACC-008 Subscription purchase and renewals; BB-ACC-009 Billing and usage history; BB-ACC-011 Account deletion and retention

## OPS-01

**Support / Administration** — external surface · route `—` · status: Visually acceptable — deferred · [image](../layouts/deferred/external/OPS-01-Support-Administration.png)

- **Primary workflow:** Role-scoped operator console for support staff: look up an account, see service and job state with redacted logs, perform audited actions (resend verification, unlock, retry webhook) — never content access by default.
- **Contextual actions:** Search account; View redacted diagnostics; Audited action with reason; Escalate
- **States designed or specified:** Access denied by role; Content hidden (privacy); Action requires second approval
- **Minimum-size behaviour:** Operator web console, 1280+.
- **Mapped requirements (2):** BB-ACC-012 Admin console and support; BB-CORE-014 Diagnostics and privacy controls

## OPS-02

**Template Factory** — external surface · route `—` · status: Visually acceptable — deferred · [image](../layouts/deferred/external/OPS-02-Template-Factory.png)

- **Primary workflow:** Internal authoring pipeline for first-party data-only templates: edit preset, validate schema/assets/size/rights, render golden Persian preview frames, sign and publish to the release catalog. Not a seller storefront.
- **Contextual actions:** Edit preset JSON / visual; Validate; Render previews; Request signing; Publish to catalog (separate approval)
- **States designed or specified:** Validation errors; Missing rights metadata; Executable content rejected; Signed / published / revoked
- **Minimum-size behaviour:** Internal web tool, 1280+.
- **Mapped requirements (2):** BB-TPL-002 Commercial redistribution review; BB-TPL-007 Central template factory and publication
