# Jupitrr AI: public-source competitor audit

- **Subject:** Jupitrr AI (https://jupitrr.com/), positioned as "the AI talking-head video editor for business owners and professionals" (coaches, consultants, founders).
- **Date retrieved:** 2026-12-04 (for every row below).
- **Method:** Public pages only, using web_search and web_fetch. No sign-up, login, purchase or account creation.
- **Account-level verification: NOT PERFORMED.** Every claim below is what the vendor or a third party says publicly. None of it has been checked inside a Jupitrr account, so treat every row as **UNVERIFIED at account level**.
- **Evidence levels:** `PUBLIC_DOC` means it is claimed on a public page. `PUBLIC_DEMO` means it was seen in a public video or tutorial text (only video titles and descriptions were read; no video transcripts were pulled). `NOT_FOUND` means the claim was searched for and no public evidence turned up.
- **Platform keys:** YT = YouTube (Shorts and long-form), TT = TikTok, IG = Instagram (Reels), LI = LinkedIn.

---

## Executive summary

1. **Jupitrr has moved from "AI B-roll editor" to a full workflow it markets as VideoOS:** research, AI CMO planning, script, teleprompter, edit, publish and analytics. Its homepage and SEO still lead with the editor.
2. **Discovery and outliers are thin.**
   - "Viral Video Search" searches YT, IG and TT by topic.
   - On YouTube you can filter by views, subscribers, upload date, length and region. On TikTok you can filter by date posted and sort by most liked.
   - One page says you can filter by "outlier score", but **no formula is published anywhere.**
   - The feature page describes the signal only as views compared with channel subscribers. Jupitrr's own how-to guide defines an outlier differently, as a video measured against the creator's own baseline.
   - **The data source (official APIs, scraping or a third-party provider) is not disclosed.**
3. **The AI CMO is the closest match to a strategy agent.**
   - It reads your website (or a typed description), infers your business, ideal customer and tone, and picks content pillars.
   - It "searches TikTok and Instagram" for videos in your niche that are getting views, then writes a hook and script for every posting day on the calendar, in 21 languages.
   - Script cards credit the source as "Inspired by" with the creator and view count.
4. **Personalization uses an "AI Persona" / "voice card" built from your recent transcripts.** You can tune warmth, confidence, humour, directness and formality. A "Setup Persona" entry is in the changelog for 22 May 2026.
5. **Analytics cover YouTube and Instagram only.** Jupitrr says TikTok and LinkedIn analytics are "not in the dashboard yet".
   - Metrics: followers, reach, views per day, and per post: views, likes, comments, shares, saves, watch time, average view duration, retention and traffic source.
   - **Performance-driven recommendations are mostly manual.** The user spots winners and remixes them. No automatic loop from analytics back into the AI CMO is described.
6. **The MCP server is real and broad.**
   - Address: `https://mcp.jupitrr.com/mcp`, over Streamable HTTP.
   - Sign-in: OAuth for Claude, ChatGPT, Claude Code and Codex. A Bearer API key (`jpt_mcp_…`) for Cursor and other clients.
   - Third-party directories list **41 tools** covering research, planning, scripts, publishing, analytics and the voice card. The vendor page lists only the permission scopes.
   - Editing is **not** available through MCP.
7. **Persian and RTL support:**
   - Persian (and Hebrew, Arabic, Urdu) are on the subtitle *transcription* language list.
   - Persian is **not** on the 31-language bilingual translation list (Arabic and Hebrew are).
   - Persian is not named among the AI CMO's 21 script languages.
   - **No public statement about RTL rendering** of subtitles or overlays was found.
8. **Pricing is inconsistent across pages.** /pricing shows Lite $15, Starter $17/mo annual and Pro $34/mo annual. A Team plan ($89/mo annual) appears on many other pages but not on /pricing. Plan contents for AI CMO, Viral Video Search and scripting differ between pages (see the Inconsistencies section).

---

## 1. Discovery and content research

| Field | Finding |
|---|---|
| Public claim | "Viral Video Search" finds the most-viewed videos on YT, IG and TT for any topic. You can filter results, "Remix this video" into a script, and save hooks and topics. The Jupitrr Cut app has an Ideas tab for saving shared Reels, TikToks and YT links. |
| Source URL | https://jupitrr.com/features/viral-video-search ; https://jupitrr.com/features/video-workflow ; https://jupitrr.com/teleprompter |
| Date retrieved | 2026-12-04 |
| Quoted evidence | "a research tool that finds the most-viewed videos on YouTube, Instagram, and TikTok for any topic." / "Pick a platform, search your topic, and turn the video that fits into a script" |
| Platforms | YT (Shorts and long-form), IG Reels, TT. **No LinkedIn research.** |
| Plan / tier | /pricing: Lite not included, Starter 30 searches/mo, Pro 100/mo. The feature page FAQ says it "comes with Pro ($34…) and Team" (conflicts with /pricing). |
| Search mechanics | Keyword or topic search, one platform at a time ("switch platform with one click"). Ranked "by views rather than by recency". |
| Evidence level | PUBLIC_DOC. PUBLIC_DEMO for the existence of a walkthrough video only (YouTube ikX6WH0cxpE, embedded in the IT-language page schema, "uploadDate 2026-04-09"; transcript not reviewed). |
| Account-level | UNVERIFIED |

## 2. Trending content and outlier detection (priority area)

| Field | Finding |
|---|---|
| Public claim | You can filter by "views and outlier score" and spot "breakout videos" by comparing a video's views with its channel's subscribers. |
| Source URL | https://jupitrr.com/features/video-workflow ; https://jupitrr.com/features/viral-video-search ; https://jupitrr.com/how-to/make-talking-head-videos-more-engaging ; https://jupitrr.com/features/mcp |
| Date retrieved | 2026-12-04 |
| Quoted evidence | (workflow) "filter by views and outlier score, and save the hooks and topics worth remaking" · (VVS) "Compare a video's views with its channel's subscribers to find small channels that broke out." · (how-to) "An outlier is a video that performs unusually well relative to that creator's normal content." · (MCP example prompt) "Rank this week's YouTube Shorts about LinkedIn lead gen by views per subscriber" |
| **How the outlier score is defined** | **NOT_FOUND. No formula is published.** Two different ideas appear: (a) views compared with subscribers (feature page, MCP prompt), and (b) views compared with the creator's own normal performance (how-to guide). No baseline window, median versus mean, recency weighting, velocity or threshold is described. The phrase "outlier score" appears only on /features/video-workflow (text and image alt). The Viral Video Search page itself never uses the term. |
| Metrics exposed (public) | Views; channel / subscriber count (YT); upload date; video length; region (YT); likes ("most liked" sort, TT); creator and view count on AI CMO "Inspired by" cards. |
| Filters per platform | YT: view range, subscriber range, upload date, length, region, sort by relevance or view count. TT: date posted ("from yesterday to the last six months"), sort by relevance, most liked or newest. **IG: no filters described.** |
| **Data source** | **NOT_FOUND.** No mention of the YouTube Data API, TikTok Research API, Instagram Graph API, scraping or any third-party data vendor. The MCP scope only says "Search YouTube, Instagram and TikTok, fetch transcripts". Tool names (`research_search_youtube`, `research_search_instagram`, `research_search_tiktok`, `research_get_transcript`) come from third-party directory listings. Freshness or refresh cadence: NOT_FOUND. |
| Trend feed (no query) | NOT_FOUND. Discovery is query-driven. The homepage tile "Find what's trending" is marketing copy with no separate trending feed described. |
| Platforms | YT, IG, TT |
| Plan / tier | Same as area 1 |
| Evidence level | PUBLIC_DOC (claim exists); NOT_FOUND (definition and data source) |
| Account-level | UNVERIFIED |

## 3. Competitor and niche analysis

| Field | Finding |
|---|---|
| Public claim | Search a competitor's name or niche to see their most-viewed videos. Remix a competitor's video. The AI CMO studies what is working "in your industry". |
| Source URL | https://jupitrr.com/features/viral-video-search ; https://jupitrr.com/features/mcp ; https://jupitrr.com/features/ai-cmo |
| Date retrieved | 2026-12-04 |
| Quoted evidence | "Search a competitor's name or niche and see which of their videos pulled the most views." / MCP prompt: "Remix this competitor's video into my take" |
| Platforms | YT, IG, TT (search). The AI CMO's niche research covers **TT and IG only**. |
| Depth | Keyword search only. **NOT_FOUND:** saved competitor lists, competitor tracking over time, share-of-voice, posting-cadence analysis, or account-level competitor dashboards. |
| Plan / tier | Viral Video Search tiers (see area 1) |
| Evidence level | PUBLIC_DOC (basic); NOT_FOUND (dedicated competitor tracking) |
| Account-level | UNVERIFIED |

## 4. AI CMO

| Field | Finding |
|---|---|
| Public claim | Takes a website URL (or a typed business description) and produces a business summary, ideal customer, tone, video language and content pillars. It researches TT and IG videos in the niche, then writes a hook and full script for every chosen posting day. "Generate New Scripts" plans the next weeks. Scripts can be edited with Levio. |
| Source URL | https://jupitrr.com/features/ai-cmo ; https://jupitrr.com/features/content-calendar |
| Date retrieved | 2026-12-04 |
| Quoted evidence | "Add your website and it learns your business, studies what is working in your industry on TikTok and Instagram, and puts a ready-to-record script on every posting day" / "Ideas based on a real video show \"Inspired by\" with the creator and view count" |
| Platforms | Research: TT and IG. Scripts are platform-agnostic; publishing goes to YT, TT, IG and LI. |
| Languages | 21 script languages (English, Spanish, French, German, Portuguese, Japanese, Korean, Hindi, Arabic, Cantonese, Mandarin Traditional/Simplified named). Inspiration source can be your language, English or both. |
| Plan / tier | /pricing: Starter and Pro (not Lite). The AI CMO page says "included on every paid plan, from Starter to Team" (but Lite is a paid plan). |
| MCP equivalents (third-party list) | `planning_infer_strategy`, `planning_get_strategy`, `planning_generate_pillars`, `planning_generate_calendar`, `planning_commit_calendar` |
| Evidence level | PUBLIC_DOC |
| Account-level | UNVERIFIED |

## 5. Creator and brand personalization (website intake, transcript persona)

| Field | Finding |
|---|---|
| Public claim | **Website intake:** the AI CMO reads the site for what you sell, your ideal customer, how you talk, and your language. **Transcript persona:** the "AI Persona" / "Workspace Voice" / "voice card" is built from recent video transcripts, with tunable warmth, confidence, humour, directness and formality. Brand Kit and Branded Styles cover visuals. |
| Source URL | https://jupitrr.com/features/ai-cmo ; https://jupitrr.com/features/ai-script-writer ; https://jupitrr.com/pricing ; https://jupitrr.com/change-log ; https://jupitrr.com/features/mcp |
| Date retrieved | 2026-12-04 |
| Quoted evidence | "once you have recorded videos in Jupitrr it uses your AI Persona, built from your recent transcripts, to match how you actually speak." / "tune warmth, confidence, humor, directness, and formality" / changelog 22 May 2026: "Added Setup Persona for voice and tone." |
| Inputs | Website URL, typed description, past Jupitrr videos/transcripts. **NOT_FOUND:** ingesting a creator's existing social channel history, or uploading external scripts and documents for the persona. Persona appears to use transcripts of videos made in Jupitrr. |
| Platforms | n/a (workspace-level) |
| Plan / tier | /pricing: "AI Persona" and "Branded Styles" are Pro only. The AI CMO (Starter) says it matches website tone and then uses the Persona, so it is unclear whether Starter gets the persona. Brand Kit: Team (homepage FAQ). |
| MCP equivalents | `get_voice_card`, `update_voice_card`, `rebuild_voice_card`, `undo_voice_card` (third-party list); vendor scope: "Profile: Who you are, your workspaces and voice card" |
| Evidence level | PUBLIC_DOC |
| Account-level | UNVERIFIED |

## 6. Script generation and adaptation

| Field | Finding |
|---|---|
| Public claim | Topic, outline or hook goes in; a teleprompter-ready hook, body and CTA comes out in your voice. Other features: several hook options; line-level rewrite with accept or reject (Levio); "Remix Video" from a YT, IG or TT link (pulls the transcript and keeps the structure); Blog-to-Video (URL to several scripts); per-platform captions drafted from the script; a brainstorming notepad. |
| Source URL | https://jupitrr.com/features/ai-script-writer ; https://jupitrr.com/features/viral-video-search ; https://jupitrr.com/features/social-media-publishing ; https://jupitrr.com/change-log |
| Date retrieved | 2026-12-04 |
| Quoted evidence | "Paste a YouTube, Instagram or TikTok link… Jupitrr pulls the transcript, keeps the structure and writes a new script with a hook, body and CTA" / "YouTube Shorts, Instagram Reels and TikToks work on every plan. Pro and Team can also remix full YouTube videos up to 30 minutes." |
| Platforms | Remix sources: YT, IG, TT. Captions are written per platform for YT, TT, IG and LI. |
| Plan / tier | /pricing: AI Scriptwriting is in Starter and Pro; "30 Personalised AI Scripts" is listed as a Pro feature; Video Brief allowance is 3 on Starter and 30 on Pro. The script-writer page says Starter "includes 3 scripts" and Pro "adds the personalised scriptwriter". A free no-signup generator sits on the page. |
| Model disclosure | Levio is described as "ChatGPT-powered" (/faq, /pricing). The underlying LLM for script generation is not named. |
| MCP equivalents | `scripts_generate_script`, `scripts_generate_hooks`, `scripts_generate_caption`, `scripts_regenerate_captions`, `scripts_create_brief_from_url`, `scripts_create_briefs_from_blog`, `scripts_blog_ideas`, `scripts_chat_with_levio`, `scripts_*_brief` CRUD (third-party list) |
| Evidence level | PUBLIC_DOC; PUBLIC_DEMO (changelog: Instagram and TikTok Remix + Research added 20 Mar 2025) |
| Account-level | UNVERIFIED |

## 7. Content calendar and planning

| Field | Finding |
|---|---|
| Public claim | Month and week calendar views. Slots are tagged by content pillar. Each slot holds hook, script, notes, reference video, transcript and captions. Owners and statuses run Draft → Scripting → Ready to Record → Editing → Ready to Post → Scheduled → Published. Drag to reschedule; filter by author; scheduling to YT, TT, IG and LI from the slot. |
| Source URL | https://jupitrr.com/features/content-calendar ; https://jupitrr.com/features/video-workflow |
| Date retrieved | 2026-12-04 |
| Quoted evidence | "Give each script an owner and move it from Draft to Scripting, Ready to Record, Editing, Ready to Post, Scheduled, and Published." |
| Platforms | YT, TT, IG, LI |
| Plan / tier | Pro and Team. Shared team calendar and assignment: Team. |
| Evidence level | PUBLIC_DOC; PUBLIC_DEMO (walkthrough video jE8vMdvJRFk embedded in page schema, upload 2026-04-24; transcript not reviewed); changelog 26 Mar 2025 "Added Calendar View" |
| Account-level | UNVERIFIED |

## 8. Teleprompter and production workflow

| Field | Finding |
|---|---|
| Public claim | **Jupitrr Cut** is a free, open-source (GPL-3.0) mobile app for iOS and Android. It is a line-by-line teleprompter that splits the script into scenes at sentence ends, records scene by scene, allows retakes per scene, auto jump-cuts and trims silence, stitches takes, imports scripts from Jupitrr, uploads in one tap to the editor, and has an Ideas tab. The web app also has free teleprompter and recorder tools. |
| Source URL | https://jupitrr.com/teleprompter ; https://github.com/Jupitrr-ai/JupitrrCut (linked, not fetched) ; App Store id6758755243 ; Play `com.jupitrr.aiteleprompter` |
| Date retrieved | 2026-12-04 |
| Quoted evidence | "a free, open-source (GPL-3.0) line-by-line teleprompter that records your script scene by scene, trims the silence around every take, and stitches it" |
| Platforms | Mobile capture (iOS/Android); output goes to the Jupitrr editor |
| Plan / tier | App is free. /pricing says "Teleprompter App: Not included" on Lite (conflicts with "free"). "AutoCut" is on all plans. "Voice Recording" is Pro only. |
| Limits stated | Does not detect filler words or bad takes automatically; silence removal only (/ai-video-editor FAQ). |
| Evidence level | PUBLIC_DOC |
| Account-level | UNVERIFIED |

## 9. Content analytics

| Field | Finding |
|---|---|
| Public claim | Connect YT channels and IG accounts. Account level: followers, reach, views per day. Per post: views, likes, comments, shares, saves, watch time, average view duration, audience retention curve, and "where viewers found it". Sort by most recent or most viewed. There is also a workspace activity counter (scripts created, videos published, scripts per content theme). |
| Source URL | https://jupitrr.com/features/video-analytics ; https://jupitrr.com/features/mcp |
| Date retrieved | 2026-12-04 |
| Quoted evidence | "Jupitrr can publish to TikTok and LinkedIn as well, but their analytics are not in the dashboard yet" |
| Platforms connected | **YouTube and Instagram only.** TikTok and LinkedIn: NOT available (vendor statement). |
| Plan / tier | Pro and Team |
| MCP equivalents | `analytics_get_youtube_channel`, `analytics_get_youtube_video`, `analytics_get_instagram_insights`, `analytics_get_instagram_media_insights`, `analytics_list_instagram_media` (third-party list). Vendor scope: "YouTube and Instagram performance for connected accounts". |
| API source | Not stated. It is presumably the YouTube Analytics/Data API and the Instagram Graph API via OAuth account connection (inferred, not stated). |
| Evidence level | PUBLIC_DOC |
| Account-level | UNVERIFIED |

## 10. Performance-driven recommendations

| Field | Finding |
|---|---|
| Public claim | "Feed the winning hooks and topics back into your next round of research." In practice the user spots top posts and remixes them or plans a follow-up. Through MCP, the user can ask the LLM to compare posts. |
| Source URL | https://jupitrr.com/features/video-workflow ; https://jupitrr.com/features/video-analytics ; https://jupitrr.com/features/mcp |
| Date retrieved | 2026-12-04 |
| Quoted evidence | "Spot the topics and hooks that held attention, then plan the follow-up on your content calendar or paste the video link into Scripts to remix it." / MCP: "Which of my last 20 YouTube videos kept people watching longest, and what do their hooks have in common?" |
| Automation | **NOT_FOUND:** automatic recommendations from analytics, the AI CMO using the user's own performance data, A/B suggestions, best-time-to-post, or post-mortems. The loop is manual, or LLM-mediated via MCP. |
| Platforms | YT, IG (analytics-dependent) |
| Plan / tier | Pro and Team |
| Evidence level | PUBLIC_DOC (manual loop); NOT_FOUND (automated recommendations) |
| Account-level | UNVERIFIED |

## 11. Agent integration (MCP server)

| Field | Finding |
|---|---|
| Public claim | Official MCP server connecting Claude, ChatGPT, Claude Code, Codex, Cursor and "other MCP apps" to the Jupitrr workspace for research, planning, scripts, publishing and analytics. Editing is not available through MCP ("Editing happens in the Jupitrr editor"). |
| Endpoint | `https://mcp.jupitrr.com/mcp` (Streamable HTTP) |
| Auth | **OAuth** sign-in for Claude, ChatGPT, Claude Code and Codex ("no key needed"). **API key** for Cursor and others: header `Authorization: Bearer jpt_mcp_…`, created in Settings → Connect an App, with per-key permission checkboxes. Third party (agentready.co) reports its own OAuth server, dynamic client registration and CIMD supported. |
| Permission scopes (vendor) | Profile; Research ("Search YouTube, Instagram and TikTok, fetch transcripts"); Read scripts; Write scripts (incl. "chat with Levio"); Planning ("Content strategy, pillars and the monthly calendar"); Analytics ("YouTube and Instagram performance"); Publishing ("Schedule, reschedule and cancel posts"). |
| Safety claims | Publishing tools are marked as real-world actions, so the client asks before posting. Scoped to workspaces the user belongs to. Revocable. Generation uses the plan quota; reads and searches do not. |
| **Exact tool list** | Not on the vendor page. **41 tools per third-party directories** (theopenapps.com and agentready.co, both reading the Claude directory listing; Claude directory "Added Nov 6, 2026"): `analytics_get_instagram_insights`, `analytics_get_instagram_media_insights`, `analytics_get_youtube_channel`, `analytics_get_youtube_video`, `analytics_list_instagram_media`, `fetch`, `get_voice_card`, `list_workspaces`, `planning_commit_calendar`, `planning_generate_calendar`, `planning_generate_pillars`, `planning_get_strategy`, `planning_infer_strategy`, `publishing_cancel_post`, `publishing_list_connected_accounts`, `publishing_list_scheduled_posts`, `publishing_reschedule_post`, `publishing_schedule_post`, `rebuild_voice_card`, `research_get_transcript`, `research_search_instagram`, `research_search_tiktok`, `research_search_youtube`, `scripts_add_brief_source`, `scripts_blog_ideas`, `scripts_chat_with_levio`, `scripts_create_brief_from_url`, `scripts_create_briefs_from_blog`, `scripts_delete_brief`, `scripts_generate_caption`, `scripts_generate_hooks`, `scripts_generate_script`, `scripts_get_brief`, `scripts_list_briefs`, `scripts_regenerate_captions`, `scripts_restore_brief`, `scripts_update_brief`, `search`, `undo_voice_card`, `update_voice_card`, `whoami`. Agentready classifies them as 18 read, 21 change and 2 destructive (`publishing_cancel_post`, `scripts_delete_brief`). Input schemas: NOT_FOUND publicly (server requires sign-in). |
| Source URL | https://jupitrr.com/features/mcp ; https://theopenapps.com/claude/connectors/jupitrr ; https://agentready.co/connectors/jupitrr ; https://jupitrr.com/privacy-policy (MCP section seen in search excerpt only, not fetched) |
| Date retrieved | 2026-12-04 |
| Quoted evidence | "Cursor and other MCP apps use an API key from Settings" / "Any MCP client that supports Streamable HTTP works." |
| Platforms | Research on YT, IG, TT; publishing to connected accounts; analytics on YT and IG |
| Plan / tier | Not stated explicitly. Uses "the same quota as the web app". |
| Evidence level | PUBLIC_DOC (vendor); third-party directory listing for the tool names |
| Account-level | UNVERIFIED |

## 12. Video editing capabilities (DEFERRED: recorded for completeness only)

| Capability | Public claim (short) | Source |
|---|---|---|
| Auto first cut | Transcript-matched B-roll, styled subtitles, AI hook (first 3s), text overlays, emojis, music, SFX, transitions, logo watermark, applied on upload | /ai-video-editor, /faq |
| B-roll / stock | Getty Images and iStock (paid plans; Starter 30 premium/mo, Pro unlimited), Pexels (all plans), Google Images (licence labels "where available"), GIFs (GIPHY), own uploads. Matches existing footage; does not generate it. | /, /faq, /pricing |
| Captions | 64+ languages; Deepgram by default, with Whisper or AWS Transcribe on regenerate; 24 styles; .srt/.txt export; custom vocabulary (up to 20 terms) | /features/ai-subtitle-generator |
| Bilingual subtitles | 31 target languages; sentence-level translation; bilingual .srt | /features/bilingual-subtitles |
| Formats | Tier List, Green Screen, Do & Don't, 2 Column, 3 Column, Logo List, B-roll Grid, Grid & Cut out, Split screen (count stated as 8 or 12; see Inconsistencies) | /ai-video-editor, / |
| AI editing agent | Levio ("ChatGPT-powered"), prompt-based edits applied as a draft you keep or undo; credits 500 / 3,000 / 10,000 by plan | /faq, /pricing, /learn/use-levio |
| Clipping | AI Video Clipping (Starter+) | /pricing |
| Jump cuts / silence | Silence removal on request (Trim & Stitch) and in Jupitrr Cut; no filler-word or bad-take detection | /ai-video-editor FAQ |
| Audio-to-video | MP3 to video with B-roll, subtitles, music | /audio-to-video |
| Music / SFX | AI background music matched to tone; SFX per cut | /ai-video-editor |
| Export | MP4, 9:16 / 16:9 / square ("square" only on /ai-video-editor), "studio" compression, no watermark on paid | /pricing, /faq |
| Not supported (vendor) | Avatars, text-to-video, multicam, advanced motion graphics | / FAQ |

Evidence level: PUBLIC_DOC; PUBLIC_DEMO (YouTube launch videos for Levio and Magic Edit, titles and descriptions only). Account-level: UNVERIFIED.

## 13. Persian / RTL / language support

| Field | Finding |
|---|---|
| Subtitle transcription | **Persian is listed** among the 64+ languages, alongside Arabic, Hebrew and Urdu. Engine: Deepgram by default, with Whisper or AWS Transcribe "for languages Deepgram doesn't cover". |
| Bilingual translation (target) | 31 languages. **Persian NOT listed**; Arabic and Hebrew are listed. |
| AI CMO / script languages | 21 languages; named examples include Arabic. **Persian not named** in public examples; full list NOT_FOUND. |
| Website UI locales | English, Español, Português, Français, Deutsch, 繁體中文, Italiano, Polski. **No Persian or Arabic UI.** |
| RTL rendering (subtitles, overlays, teleprompter, formats) | **NOT_FOUND.** The bilingual page shows an English → Arabic example line, which suggests Arabic-script rendering in subtitles, but there is no explicit RTL statement. A 13 Jan 2025 changelog entry mentions fixing Korean subtitle rendering only. |
| Historic | A 2022 third-party (saasradar.net) noted Farsi among 23 subtitle languages at the time. |
| Source URL | https://jupitrr.com/features/ai-subtitle-generator ; https://jupitrr.com/features/bilingual-subtitles ; https://jupitrr.com/features/ai-cmo ; https://jupitrr.com/ ; https://saasradar.net/jupitrr (search excerpt only) |
| Date retrieved | 2026-12-04 |
| Quoted evidence | Subtitle page list: "…Turkish Arabic Hebrew Persian Hindi…" / AI CMO: "Scripts in English, Spanish, Cantonese, Mandarin, Japanese, Hindi, Arabic, and more." |
| Evidence level | PUBLIC_DOC (Persian transcription); NOT_FOUND (Persian translation target, Persian scripts, RTL handling) |
| Account-level | UNVERIFIED. **Recommend a hands-on test of Persian ASR quality, RTL subtitle burn-in, and Persian script output before relying on this.** |

## 14. Pricing tiers and credits

| Plan | Price (as shown) | Key allowances (from /pricing table unless noted) |
|---|---|---|
| Lite | $15/mo (monthly or yearly) | 3 uploads and 3 exports/mo; 2-min max; 1 GB; unlimited basic (Pexels) B-roll; Levio 500 credits; all formats; 3-min Green Screen; no research, scripts, AI CMO, calendar or analytics; 1 seat |
| Starter | $17/mo billed $204/yr (strikethrough $29); $25 monthly per FAQ text | 5 uploads and 5 exports/mo; 5-min max; 1.5 GB; 30 premium + unlimited basic B-roll; Levio 3,000 credits; Viral Video Search 30/mo; Video Brief 3/mo; AI Scriptwriting; AI CMO; Teleprompter; AI Video Clipping; Audio-to-Video; Social Media Publishing (listed in the Starter card) but "Schedule on Social Media: Not included" in the table; 1 seat |
| Pro | $34/mo billed $408/yr (strikethrough $79); $49 monthly per FAQ text | 30 uploads and 30 exports/mo; 20-min max; 5 GB; unlimited premium B-roll; Levio 10,000 credits; Viral Video Search 100/mo; 30 briefs; 30 personalised AI scripts; Content Calendar; Video Analytics; AI Persona; Branded Styles; Voice Recording; Scheduling; 1 seat |
| Team | $89/mo annual, $149 monthly (**not on /pricing**; stated on /, /faq, feature pages) | Everything in Pro + collaboration, custom brand kit, multi-account publishing, 50 briefs and 50 exports, 5 seats; 60-min uploads (/faq) or 30-min (/learn/edit-long-videos) |
| Custom | Email sales | Extra seats and workspaces (agencies) |

- **Credits:** the only metered "credit" unit published is **Levio Editing Agent credits** (500 / 3,000 / 10,000). Everything else is monthly allowances (briefs, uploads, exports, searches), which **do not roll over**.
- **Free:** "Jupitrr has no free plan". You can try a sample video free. Jupitrr Cut and the /tools free tools are free.
- **Refund:** 7-day money-back guarantee on first purchase.
- **Sources:** https://jupitrr.com/pricing ; https://jupitrr.com/faq ; https://jupitrr.com/ ; feature pages. Retrieved 2026-12-04. PUBLIC_DOC. UNVERIFIED at account level (checkout not opened).

---

## Inconsistencies across pages

1. **Plan lineup.**
   - /pricing shows **Lite / Starter / Pro** only, and its FAQ says "three plans: Lite, Starter and Pro".
   - /, /faq, /features/video-workflow, /features/content-calendar, /features/viral-video-search, /features/social-media-publishing and /features/video-analytics all reference a **Team ($89 annual)** plan.
   - /faq omits Lite entirely and says "plans start at $17".
   - The /pricing page title says "Plans from $17/Month" while Lite is $15.
2. **Monthly prices.** The /pricing strikethroughs are $29 (Starter) and $79 (Pro), but the FAQ text gives monthly prices of $25 and $49.
3. **Viral Video Search tier.**
   - /pricing: Starter 30 searches/mo.
   - /features/viral-video-search FAQ: "comes with Pro… and Team".
   - /features/video-workflow FAQ: "Starter… covers recording and editing only".
   - The homepage FAQ lists viral video search as a Pro addition.
4. **AI CMO tier.**
   - /pricing: Starter and Pro.
   - AI CMO page: "every paid plan, from Starter to Team". Lite is paid and excluded.
5. **Scripting tier.**
   - /pricing: AI Scriptwriting on Starter; "30 Personalised AI Scripts" on Pro.
   - Script-writer page: Starter "includes 3 scripts".
   - Homepage FAQ: AI scriptwriter is a Pro addition.
6. **Social publishing on Starter.** The /pricing Starter card lists "Social Media Publishing", but the comparison table says "Schedule on Social Media: Not included" for Starter. The homepage FAQ puts social publishing in Pro.
7. **Upload limits.**
   - /faq: Starter **10 uploads**/mo. /pricing: 5.
   - Team max length: /faq and /learn/create-your-first-video say **60 min**; /learn/edit-long-videos says **30 min** and also "supports… up to 20 minutes".
8. **Remix "every plan" vs Lite.** "YouTube Shorts, Instagram Reels and TikToks work on every plan", but Lite has no Viral Video Search or AI Scriptwriting.
9. **Teleprompter.** "Free… on iPhone and Android" (/teleprompter), but /pricing marks "Teleprompter App: Not included" on Lite.
10. **Landscape export.** /faq: "Landscape (16:9) is available from Starter up". /pricing: Lite has 9:16 and 16:9. /ai-video-editor also claims square export.
11. **Format count.** Homepage: "8 proven viral formats". /ai-video-editor: "Choose from 12 formats", then "Tier Lists, Green Screen and 6 more" (8), and lists 9 tiles.
12. **Language counts.** Subtitles: 64+ (the on-page list shows about 57 names). AI CMO: 21. Bilingual: "30+" / 31. /audio-to-video: "50+ Languages". Third-party (contentcreators.com): 23+.
13. **Analytics scope.** /features/video-analytics says only YT and IG. /features/video-workflow ("Track views and engagement for every post in one dashboard") and /faq ("track views and engagement across those channels", meaning YT/IG/TT/LI) imply all four platforms.
14. **Outlier definition.** "Outlier score" is a filter on /features/video-workflow, but the Viral Video Search page describes only view and subscriber filters. The how-to guide defines outliers against the creator's own baseline, not subscribers.
15. **AI CMO research platforms vs Viral Video Search.** The AI CMO researches **TT and IG only**. Viral Video Search covers YT, IG and TT.
16. **Changelog coverage.** /change-log has no entries between 26 Mar 2025 and 27 Apr 2026, and none for AI CMO, MCP, Video Analytics or Bilingual Subtitles. The latest entry is 22 May 2026. The MCP appeared in the Claude directory on 6 Nov 2026 (third-party).
17. **Third-party staleness.** contentcreators.com (last updated 21 Mar 2026) describes a Free plan, Pro $49, Team $149, Scale $379+, a 3-day guarantee and 23+ languages. All of this conflicts with current vendor pages; it reflects an older pricing generation.
18. **Product naming drift.** "Jupitrr Agent", "Levio", "AI CMO" and "VideoOS" overlap. /faq says scripts are written by "Jupitrr Agent", not Levio. MCP and the AI CMO page say Levio can reword scripts.

---

## Gaps for the feasibility report (what we could not establish publicly)

- The outlier-score formula, its baseline and thresholds.
- The data provider or API behind YT, IG and TT search, its refresh rate and coverage limits (for example, Instagram filters).
- The LLM vendor behind script generation (only Levio is described as "ChatGPT-powered").
- MCP tool input and output schemas, and MCP plan gating.
- Persian script generation, Persian translation, and RTL rendering behaviour.
- Any automated, analytics-driven recommendation engine.
- Real usage limits and quality. This would need a paid account test, which is out of scope here.

---

## Sources

| # | URL | Fetch status |
|---|---|---|
| 1 | https://jupitrr.com/ | OK |
| 2 | https://jupitrr.com/pricing | OK |
| 3 | https://jupitrr.com/features/ai-cmo | OK |
| 4 | https://jupitrr.com/features/video-workflow | OK |
| 5 | https://jupitrr.com/features/mcp | OK |
| 6 | https://jupitrr.com/features/content-calendar | OK |
| 7 | https://jupitrr.com/features/viral-video-search | OK |
| 8 | https://jupitrr.com/features/video-analytics | OK |
| 9 | https://jupitrr.com/features/ai-script-writer | OK |
| 10 | https://jupitrr.com/change-log | OK |
| 11 | https://jupitrr.com/how-to/make-talking-head-videos-more-engaging | OK |
| 12 | https://jupitrr.com/faq | OK |
| 13 | https://jupitrr.com/learn | OK |
| 14 | https://jupitrr.com/teleprompter | OK |
| 15 | https://jupitrr.com/features/social-media-publishing | OK |
| 16 | https://jupitrr.com/features/ai-subtitle-generator | OK |
| 17 | https://jupitrr.com/features/bilingual-subtitles | OK |
| 18 | https://jupitrr.com/video-formats | OK |
| 19 | https://jupitrr.com/ai-video-editor | OK |
| 20 | https://help.jupitrr.com/ | FAILED (no extractable page; no separate help-centre subdomain found. /learn and /faq serve as the help centre) |
| 21 | https://theopenapps.com/claude/connectors/jupitrr (third party, MCP tool list) | OK |
| 22 | https://agentready.co/connectors/jupitrr (third party, MCP tools and auth) | OK |
| 23 | https://contentcreators.com/tools/jupitrr-review (third party, dated 21 Mar 2026) | OK |
| 24 | https://jupitrr.com/learn/create-your-first-video | Search excerpt only (not fetched) |
| 25 | https://jupitrr.com/learn/edit-long-videos | Search excerpt only (not fetched) |
| 26 | https://jupitrr.com/learn/subtitles, /learn/b-roll, /learn/use-levio, /learn/tier-list-video | Search excerpts only (not fetched) |
| 27 | https://jupitrr.com/privacy-policy (MCP section) | Search excerpt only (not fetched) |
| 28 | https://www.youtube.com/@jupitrr_ai ; launch playlist PLZY-TSeFeRT4WnQZpeKo8DJZ0I4NIyIef ; Levio launch https://www.youtube.com/watch?v=72lIFcRq69A | Search excerpts only (titles and descriptions; transcripts not pulled) |
| 29 | https://www.youtube.com/watch?v=ikX6WH0cxpE (Viral Video Search walkthrough), https://www.youtube.com/watch?v=jE8vMdvJRFk (Content Calendar walkthrough) | Referenced in page schema; not viewed |
| 30 | https://saasradar.net/jupitrr (2022, Farsi mention) | Search excerpt only (not fetched) |
| 31 | https://www.producthunt.com/products/jupitrr (lists MCP server URL) | Search excerpt only (not fetched) |
