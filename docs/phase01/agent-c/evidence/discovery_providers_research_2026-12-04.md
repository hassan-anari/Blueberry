# Instagram Content-Discovery Data Sources — Feasibility Review (Persian-first creator tool)

*Research date: 2026-12-04. Method: web_search + web_fetch of official docs, pricing and terms pages only. No sign-ups, purchases, scraping or private APIs were used. No credentials exist, so every live query below is **NOT RUN**.*

> **Not legal advice.** Sanctions and terms-of-service findings quote the documents. Whether a particular business structure is permitted is a question for sanctions counsel.

---

## 0. TL;DR

| Question | Answer |
|---|---|
| Is there an official Meta API for **keyword/niche search** of other people's Reels? | **No.** Meta offers **Hashtag Search** (30 unique hashtags per IG account per rolling 7 days; `recent_media` covers only the last 24 h; **no view counts and no username** on hashtag results) and **Business Discovery** (look up a *known* professional account by username; returns `view_count` for Reels). Neither does free-text search. |
| Is Meta Content Library usable? | **No, not for a commercial product.** Access is only for researchers at academic or not-for-profit institutions, and applicants from US/UK/EU/UN-sanctioned jurisdictions are excluded. |
| Which commercial vendors have real Instagram discovery? | **Modash** (Discovery + Raw API), **HypeAuditor** (Discovery API), **insightIQ/Phyllo** (public search + consented OAuth), plus public-data/scraping APIs (**Data365, EnsembleData, Apify, Bright Data, RapidAPI listings**). Listening suites (**Brandwatch, Sprinklr, Talkwalker**) are limited to hashtags and tracked accounts on Instagram because of Meta's API. **Exolyt** covers TikTok only. **CrowdTangle** shut down on 14 Aug 2024. |
| Does any vendor have documented coverage of Persian content? | Only indirectly: HypeAuditor has Iran category rankings and lists 185 languages; EnsembleData search accepts "non-Latin scripts"; Iranian listening firms (Dataak, LifeWeb, 8tag, Partodata) explicitly collect Persian Instagram. **Persian recall has not been verified with real queries (NOT RUN).** |
| Do Iran sanctions block the vendors? | **Explicitly:** Bright Data (bars customers "located in… any comprehensively sanctioned or embargoed country"), Apify (must comply with US/EU/UN/CZ sanctions), and Meta's own Commercial Terms (no commercial activity from a US-embargoed country unless authorized). **Not explicit:** the Modash, HypeAuditor, Data365, EnsembleData and insightIQ terms pages fetched contain no Iran or embargo clause for customers. Modash only mentions sanctions for payments. Their payment and KYC steps would still apply. |
| Verdict | **If the operator is an Iran-based entity, there is no clean commercial source.** Meta itself bars commercial use from an embargoed country, and the vendors that address the issue exclude Iran. **If the operator is a non-sanctioned legal entity**, the lawful core is **Meta Graph API with creator OAuth** (Business Discovery + per-user Hashtag Search + own-account Insights). It can be enriched with **one licensed creator-database vendor (Modash Discovery API or HypeAuditor API)** for finding accounts. Reel-level "trending/outlier" discovery across the whole platform is only practical through scraping-based vendors, which conflict with Instagram's ToS (see §3). |

---

## A. Meta official sources

### A1. Instagram API setups (Instagram Login vs Facebook Login vs Unified Login)
Source: https://developers.facebook.com/docs/instagram-platform/overview

- There are **three setups**: *Unified Login* (recommended for new integrations), *Instagram Login* (`graph.instagram.com`, no Facebook Page needed) and *Facebook Login* (`graph.facebook.com`, needs a linked Facebook Page).
- **Hashtag search:** Unified Login = Supported; **Instagram Login = Not supported**; Facebook Login = Supported (same page, comparison table).
- All three support Insights and Mentions.
- **Access levels:** Standard Access covers app-role users only. **Advanced Access** is needed to serve accounts you don't own, and it requires **App Review + Business Verification**.
- **Instagram Public Content Access** (the feature behind hashtag search) has these allowed uses, quoted: *"discover content associated with your hashtag campaigns, understand public sentiment around your brand or identify contest, competition and sweepstakes entrants… provide customer support and better understand and manage your audience."* This is a **material App Review risk**: general "trend discovery for creators" is not one of the listed uses.
- **Rate limits:** Business Discovery and Hashtag Search fall under *Platform Rate Limits*. Other endpoints follow the Instagram Business Use Case formula `Calls within 24 hours = 4800 * Number of Impressions`.
- Tokens: short-lived 1 h, long-lived 60 days, refreshable.

### A2. Hashtag Search (`ig_hashtag_search`, `top_media`, `recent_media`)
Sources: https://developers.facebook.com/docs/instagram-platform/instagram-api-with-facebook-login/hashtag-search · https://developers.facebook.com/docs/instagram-platform/instagram-graph-api/reference/ig-hashtag-search · https://developers.facebook.com/docs/instagram-platform/instagram-graph-api/reference/ig-hashtag/recent-media

- **Limit:** "a maximum of **30 unique hashtags** on behalf of an Instagram Business or Creator Account within a rolling, 7 day period." Calls to `recent_media` and `top_media` count against it even when you already hold the hashtag ID.
- `recent_media` returns **only media published within 24 hours**. It is "not always in chronological order", has a max page size of 50, excludes ads/boosted posts, and **"You cannot request the `username` field."**
- Fields returned for `recent_media`: `caption, children, comments_count, id, like_count (omitted if hidden), media_type, media_url, permalink, timestamp`. **No `view_count` or plays.** The IG Media reference says `view_count` is *"Available for Business Discovery API only"*, and `reposts_count`, `total_*` and `shares_count` are "Not accessible through hashtag API endpoints" (https://developers.facebook.com/docs/instagram-platform/reference/instagram-media).
- **`top_media` changes from 16 Feb 2027:** max 200 results per query; a "more modern search algorithm" that may include related posts without the hashtag; adds Reels; refreshes about once an hour.
- Stories hashtags are not supported. **Emojis are not supported.** Sensitive hashtags return a generic error. **Persian-script hashtags are not documented either way (unverified; test needed).**
- `media_url` is omitted for videos with licensed audio and for reels whose owner disabled downloads. Fall back to `permalink`/`thumbnail_url`.
- **History:** none beyond 24 h for `recent_media`. There is no backfill (Sprinklr confirms "Backfill is not supported in Instagram Hashtag Listening", https://www.sprinklr.com/help/articles/introduction/instagram-hashtag-manager-introduction-purpose/6464b07b30f12540268fad21).

### A3. Business Discovery
Source: https://developers.facebook.com/docs/instagram-platform/instagram-api-with-facebook-login/business-discovery

- Reads metadata and media of **other professional (Business/Creator) accounts by username**. It **cannot search**: you must already know the handle. Age-gated accounts are not returned.
- Media fields available through field expansion include `comments_count`, `like_count` and **`view_count` (Reels; "includes both paid and organic")**, plus caption, timestamp, permalink and media_product_type.
- Personal (non-professional) accounts are not covered (IG Media reference: "can not be used to get data for media owned by personal Instagram accounts").
- This is the best **official** basis for outlier detection on a *seed list* of known Persian creators: compare each reel's views with the account's median.

### A4. Own-account insights
- Insights are supported on all three setups. Media Insights are now available with Instagram Login (https://developers.facebook.com/docs/instagram-platform/instagram-api-with-instagram-login). They cover only the connected user's own content.

### A5. Meta Content Library & API (replacement for CrowdTangle)
Source: https://transparency.meta.com/researchtools/meta-content-library (updated 1 Dec 2026)

- Eligibility: *"Affiliation with an academic institution or other non-university organization… which operates as a **not-for-profit** entity and holds scientific or public interest research as a primary purpose… is required."* Applications are reviewed by CASD.
- Sanctions: *"the researcher applicant, and any academic university or institution… must not be in a jurisdiction that is the target of sanctions imposed by the United States, United Kingdom, European Union or United Nations."*
- Free of charge. Supports up to 100,000 results per query, but only inside a cleanroom (Meta Secure Research Environment). Exports are limited to accounts that are verified or have 25k+ followers.
- **Verdict: not usable** for a commercial creator tool, and not usable from Iran.
- CrowdTangle: *"As of August 14, 2024, CrowdTangle is no longer available"* (https://transparency.meta.com/researchtools/other-datasets/crowdtangle).

### A6. Meta Platform Terms: data use, retention, redistribution
Source: https://developers.facebook.com/terms/ (last updated 3 Feb 2026)

- **Prohibited §3.a.iv:** "Selling, licensing, or purchasing Platform Data."
- §3.a.v: no building or augmenting user profiles without valid user consent. §3.a.viii: processing only for the permitted purposes in the docs.
- **Retention §3.d:** delete when no longer necessary for a legitimate business purpose, when the product shuts down, or on user/Meta request.
- **Tech Providers §5.b:** use data only "on behalf of and at the direction of your Client… not for your own purposes or another Client's". Data must be **"maintained separately"** per client. ⇒ **You cannot pool one creator's hashtag-search results to serve other users.** Brandwatch confirms that pooling ended after the Graph API migration (https://www.brandwatch.com/blog/instagram-upcoming-api-changes/).
- Meta may suspend APIs unused for 28 days (§7.e.iii) and may discontinue features (§11.e).
- **Sanctions, Meta Commercial Terms** (https://www.facebook.com/legal/commercial_terms): *"if you are located in a country that is subject to embargo under the laws of the United States… you may not engage in commercial activities on the Meta Products unless authorized by applicable laws."*
- **Instagram Terms of Use §4.2** (https://www.instagram.com/legal/terms, effective 1 Jan 2025): *"You can't attempt to… access or collect information in unauthorized ways. This includes… accessing or collecting information in an automated way without our express permission, regardless of whether such automated access or collection is undertaken while logged-in…"* and *"You can't sell, license, or purchase any account or data obtained from us or our Service, regardless of whether such data was obtained while logged-in."* (text as quoted via https://www.instagram.com/about/legal/terms/updated/ and https://raw.githubusercontent.com/OpenTermsArchive/pga-versions/main/Instagram/Terms%20of%20Service.md)

---

## B. Commercial third-party providers

Legend for **Basis**: **OFF** = official Meta API · **OAuth** = user-authorized consent · **PUB** = collection of public data without login (scraping) · **DB** = vendor's own index (source not fully disclosed; likely PUB).

### B1. Modash (Estonia/Canada)
- **Basis:** DB + PUB. The Raw API is "public data anonymously from Instagram" (https://docs.modash.io/products/raw_api/openapi_doc/raw/instagram-raw-data).
- **Coverage:** 380M+ creators on IG/TikTok/YouTube (https://www.modash.io/influencer-marketing-api).
- **Search:**
  - Discovery API `POST /instagram/search` filters by location, language, followers and `textTags` (hashtags/mentions used). It costs 0.01 credit per result.
  - AI text search costs 0.025 credit per profile, max 1,500 results (https://docs.modash.io/products/discovery_api/openapi_doc/discovery/ai-search/aisearchcontroller_igtextsearch).
  - Hashtag lookup is free (https://docs.modash.io/products/discovery_api/openapi_doc/discovery/instagram).
- **Raw API:** `/raw/ig/search`, `search-hashtags`, `user-feed`, `user-reels`, `hashtag-feed`. The hashtag feed "mirrors Instagram's curated hashtag results" and **`type=recent` "no longer supported"**, so it falls back to top (https://docs.modash.io/products/raw_api/openapi_doc/raw/instagram-raw-data/instagramrawcontroller_hashtagfeed). Access to the Raw API is restricted (contact sales).
- **Metrics:** average likes/views, engagement rate, recent and popular posts. Reel-level plays come through the Raw `user-reels` endpoint.
- **Persian:** a language filter exists, but **Persian support and coverage are not verified** (the coverage page has no Iran/Persian mention).
- **Pricing:** Discovery API from **$16,200/yr**; Raw API from **$10,000/yr**; platform from $299/mo (https://www.modash.io/influencer-marketing-api, https://www.modash.io/influencer-marketing-api/pricing).
- **Trial:** "testing credits" after a sales call.
- **Terms** (https://www.modash.io/legal/terms-of-service):
  - §3.1 grants use "for your internal business purposes" (agencies may serve clients).
  - §10.5 forbids "resell or redistribute the Platform Services or Modash Data except as expressly permitted".
  - §10.7 forbids use "in violation of… applicable third-party platform terms". This flows Instagram ToS risk down to you.
  - **Redistribution to end users of a SaaS needs an API/white-label contract** (the API page markets "white-label platform" use).
- **Sanctions:** only §8.6 (it can refuse payments "to comply with… sanctions"). There is **no explicit customer-country ban** in the fetched terms.

### B2. HypeAuditor
- **Basis:** DB (public accounts "including those that never connected to your app", https://hypeauditor.com/api-integration/instagram-api/).
- **Coverage:** 228.2M+ creators; 96–97M IG; 195 countries; **185 languages**; history back to 2018; core metrics refreshed daily (https://hypeauditor.com/api-integration/data-coverage/, https://hypeauditor.com/discovery/instagram-influencer-database/).
- **Search:** Discovery API with 50 filters, keyword search in descriptions, 10,000 results per query, 20 per page; 1 call per page (https://hypeauditor.readme.io/reference/general_discovery).
- **Persian evidence:** public Iran category rankings, e.g. the @iran page "Category rank: 1 in Nature & landscapes (Iran)" (https://hypeauditor.com/instagram/iran/).
- **Pricing:** API **from $200/month**; a report costs 1 credit and stays valid 12 months (https://hypeauditor.com/api-integration). Sandbox and trial credits come after a sales call.
- **Terms** (https://hypeauditor.com/terms/): §9.6 forbids "Assign, syndicate, resell or otherwise transfer or make available information obtained via the Service to third parties (unless you have specific written agreement…)". Showing the data to your end users therefore needs a written agreement. §9.22 forbids scraping HypeAuditor itself.
- **Sanctions:** none found in the terms page.
- Fit: strong for **creator (account) discovery**; weaker for **reel-level trending/outliers**.

### B3. insightIQ / Phyllo
- **Basis:** **both OAuth and PUB.**
  - "Authenticated APIs give you data that creators share with you directly… the creator logs in and grants consent" (https://docs.insightiq.ai/insightiq-authenticated-apis-onboarding-guide-7jhs2.md).
  - Public Data APIs: search up to 500 profiles plus async export (https://docs.insightiq.ai/public-data-qfeta).
  - Phyllo states plainly: *"If discovery, competitor research or breadth is the job, buy a public index"* (https://www.getphyllo.com/post/authenticated-vs-public-social-data).
- **Pricing:** SaaS Starter $199/mo, Performance $299/mo (https://www.insightiq.ai/pricing). API pricing is by quote. Authenticated access is billed per connected account (onboarding guide).
- **Sandbox:** "Staging… limited to 10 API credits" (https://docs.insightiq.ai/getting-started-with-apis-960ho).
- **Terms** (https://www.insightiq.ai/terms-of-service): no Iran/sanctions clause found; it does prohibit using the service "to spider, crawl, or scrape".
- Fit: best **consented** layer, onboarding the user's own analytics. It does not cover discovery of non-connected creators beyond its public index.

### B4. Data365 (Ukraine per third-party review)
- **Basis:** **PUB.** It "extracts profiles, posts, comments, and hashtag results from public accounts"; "We provide any public info that doesn't require login" (https://data365.co/instagram). It is "not affiliated with… Meta."
- Async jobs with 1–5 min latency; up to 100 req/s. It claims historical data "for any period as long as it is publicly available".
- Search: Instagram hashtag, location, keyword post search and profile search (third-party summary, https://www.shortsintel.com/guides/best-social-media-scraper-api; not verified on the vendor's docs).
- **Pricing:** Basic **€300/mo** (1 network, 500k credits); Standard €850/mo; 1 post = 1 credit, search = 7, profile = 9 (https://data365.co/pricing).
- **14-day free trial** after an intro call.
- **Terms** (https://data365.co/terms): licence "solely for your internal business purposes"; may not "Sublicense, resell, or redistribute the APIs". **No sanctions clause found.**

### B5. EnsembleData (Singapore)
- **Basis:** **PUB**: "provides only publicly available social media data through its scraping APIs… No cookies or fake accounts are used to perform logins" (https://ensembledata.com/terms-and-conditions).
- Instagram endpoints: keyword search ("Search using emoji or non-Latin scripts the same way as any Latin keyword", optional region parameter; https://ensembledata.com/instagram-search-by-keyword-api), user posts, reels with **play counts**, comments, music.
- A third-party reviewer reports the IG hashtag endpoint was removed from the docs (https://whichsocialapi.com/best/instagram-scraping-apis); unverified.
- **Pricing:** **Free trial 50 units/day**; Wood $100/mo = 1,500 units/day; up to Platinum $1,400/mo = 50k units/day (https://ensembledata.com/pricing).
- **Terms:** forbids redistributing *website* content; **no sanctions clause** in the fetched page.

### B6. Apify (Czech Republic) — marketplace of scraper "Actors"
- **Basis:** **PUB** (logged-out scraping). `apify/instagram-scraper` reads "the logged-out version of Instagram" (third-party summary, https://use-apify.com/docs/how-to-use-apify/scrape-instagram).
- `apify/instagram-hashtag-scraper`: posts and reels by hashtag with likes, **plays**, shares, timestamps; **$1.90–2.60 per 1,000 results** depending on plan (https://apify.com/apify/instagram-hashtag-scraper). The general scraper costs $1.50–2.70 per 1k.
- Free plan: $5/month credit.
- Persian-specific actors exist from third parties, e.g. barchin.net "instagram-reels-search" (Persian keyword → public reels with playCount; reads the public "popular" page; ~90–100 reels per keyword; https://barchin.net/actors/instagram-reels-search).
- **Sanctions** (https://docs.apify.com/legal/general-terms-and-conditions, §6.4): *"You shall use the Services only in a manner that complies with any sanctions or embargoes imposed on countries by (i) the Czech Republic; (ii) the European Union; (iii) the United States of America; or (iv) the United Nations."* §11.1 makes the customer responsible if data is extracted "from unauthorized sources".
- **ToS risk: HIGH** (conflicts with Instagram Terms §4.2).

### B7. Bright Data (Israel)
- **Basis:** **PUB** (datasets + scraper APIs). Datasets from $250/100K records; scraper APIs from $0.75–1/1k (pricing shown on https://brightdata.com/license page header).
- **Meta v. Bright Data:** On 23 Jan 2024 Judge Chen (N.D. Cal., No. 23-cv-00077-EMC) granted Bright Data summary judgment on breach of contract: *"the Facebook and Instagram Terms do not bar logged-off scraping of public data; perforce it does not prohibit the sale of such public data"* (https://arstechnica.com/tech-policy/2024/01/facebook-suffers-big-loss-in-lawsuit-against-data-scraping-company; order: https://www.govinfo.gov/content/pkg/USCOURTS-cand-3_23-cv-00077/pdf/USCOURTS-cand-3_23-cv-00077-7.pdf). Meta dropped its remaining claim on 23 Feb 2024 and waived appeal (https://techcrunch.com/2024/02/26/meta-drops-lawsuit-against-web-scraping-firm-bright-data-that-sold-millions-of-instagram-records).
  - **Caveats:**
    - It is a single district-court ruling.
    - It turned on *logged-off* scraping by a party with no live account.
    - Instagram's ToS (effective 1 Jan 2025) now explicitly reaches automated collection "regardless of whether… logged-in", and Meta now asserts that terms apply to logged-out access (Meta AB 587 report, https://oag.ca.gov/sites/default/files/Meta%20California%20AB%20587%20Terms%20of%20Service%20Report%20-%20Q1_Q2%202025.pdf/Meta%20California%20AB%20587%20Terms%20of%20Service%20Report%20-%20Q1_Q2%202025.pdf).
    - **A product with Meta app credentials (our case) is bound by the Platform Terms**, unlike Bright Data.
- **Sanctions** (https://brightdata.com/license, "Export Controls and Sanctions"): customer represents it is not *"(b) located in, organized under the laws of, or ordinarily resident in any comprehensively sanctioned or embargoed country or region, Russia, Belarus, Syria or Lebanon"*. **⇒ Iran-based customers are excluded.**
- Also: "the Client shall not distribute… or sell any Data in order to offer a similar or competitive product", and Bright Data "may retain data… and may use it for its own purposes".

### B8. Social Blade
- Tracks public follower and media counts over time for IG and other platforms. Free with ads; Bronze $59.99/yr up to Platinum $1,439.99/yr (https://www.nolyn.ai/compare/social-blade-alternatives; third-party).
- Account-level growth only. **No content discovery and no reel metadata.** The terms page returned HTTP 403 to fetch, so it is unverified.

### B9. CrowdTangle — **discontinued 14 Aug 2024** (see A5).

### B10. Upfluence / Influencity
- Creator CRM and discovery suites. Their terms URLs returned 404, so data basis, Persian coverage and sanctions terms are **not verified**. They sell platform subscriptions and are not positioned as raw content APIs. Low priority.

### B11. Brandwatch / Talkwalker / Sprinklr / Sprout (listening suites)
- **Sprinklr:** "Instagram Listening… is restricted to Hashtags(#)… This is a channel limitation imposed by Meta"; 30 hashtags per account per 7 days; no backfill (https://www.sprinklr.com/help/articles/instagram/instagram-as-a-listening-source/63e38da1a9d5117903016666).
- **Brandwatch:**
  - 30 hashtags per connected IG channel; hashtags can't be removed for 7 days (https://social-media-management-help.brandwatch.com/en/articles/17449918-tracking-content-sources-in-listen-social-listening).
  - Public posts from a curated list of **720,000 non-owned accounts** in fixed industries, with data back to Feb 2025 (https://social-media-management-help.brandwatch.com/en/articles/17449910-sources-for-listen-social-listening-mentions).
- **Talkwalker** (now Hootsuite): Instagram coverage limited to collected hashtags, added accounts and a 150k-account catalogue (third-party, https://www.sociable.how/blog/sprinklr-alternatives).
- **Sprout:** 30 hashtags (https://support.sproutsocial.com/hc/en-us/articles/360019739712-Tracking-Instagram-as-a-source-in-Listening).
- ⇒ They add **no** Instagram discovery beyond Meta's own limits, plus they are enterprise-priced. Not a fit.

### B12. EnsembleData-like / RapidAPI listings
- RapidAPI (operated by Nokia of America, https://rapidapi.com/page/terms) hosts dozens of "Instagram Scraper/Looter" listings. These are **unofficial**: they read Instagram's private web/mobile interfaces (https://openhandle.dev/compare/instagram-scraper-apis-on-rapidapi).
- RapidAPI's ToS has a "Service geographic restrictions and banned countries" clause (indexed by https://conductatlas.com/provisions/export_sanctions/). The exact text was not fetched; **treat it as excluding embargoed countries**.
- **Flag: unauthorized / private-API.** Excluded by this brief.

### B13. Trendpop, Exolyt
- **Exolyt:** TikTok-only ("analytics for organic TikTok content"; plans meter tracked TikTok accounts and hashtags; Essentials $400/mo) (https://exolyt.com/pricing, https://exolyt.com/).
- **Trendpop:** a social-video trend platform; marketing copy is TikTok-centric (https://www.trendpop.com/). Instagram coverage is unconfirmed. Not a fit.

### B14. Iranian / Persian-market providers
All are Tehran-based social-listening companies. Their marketing describes their **own crawling** of Instagram. None documents a Meta licence, so the basis is PUB.

- **Dataak (دیتاک):** claims 2.42B Instagram posts, 3.1B comments and 68M stories collected; Persian sentiment; clients include Irancell and Snappfood (https://dataak.com/).
- **LifeWeb (لایف‌وب):** "collects more than 500k Instagram posts daily"; Persian NLP; historic data (https://lifewebco.com/instagram-monitoring/).
- **8tag / هشتگ (Homaplus):** 33B+ records, archive since 1388 (2009/10) (https://8tag.ir/).
- **Partodata (پرتو):** "full crawl of Instagram — posts, reels, story, highlights"; 4M+ Persian pages monitored; video-to-text (https://partodata.com/).
- Also **Zelkaa, NewsBox (has a web-service API), Mahta, Pars Social**.
- Developer APIs: **BoxAPI.ir** (Instagram data API, pay-as-you-go; https://boxapi.ir/instagram-api), **DataPI.ir** (public social data API, Persian UI; https://datapi.ir/), **endpnt.ir** (marketplace, priced in toman).
- **Pros:** the only sources with demonstrated Persian scale; payable in rial; no US-vendor sanctions issue for an Iran-based buyer.
- **Cons:** the scraping basis conflicts with Instagram ToS; no published API terms, rate limits or retention terms (not fetched or verified); vendor stability and legal exposure are unknown. Instagram itself is filtered inside Iran, so collection presumably runs from abroad or through proxies (inference).

---

## C. Provider comparison matrix

| Provider | Basis | Keyword / niche search | Hashtag search | Account search | Reel/post metadata | Views/plays | Pub. dates | History | Freshness | Persian evidence | Commercial use / redistribution | Iran / sanctions clause | Price (entry) | Trial for 10 queries |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Meta Hashtag Search | OFF | ✗ | ✓ 30/7d per IG acct | ✗ | caption, counts, permalink, timestamp; **no username** | **✗** | ✓ | 24 h (recent) | real-time; top_media ~hourly from Feb 2027 | unverified (emoji unsupported) | Only for documented purposes; no sale/pooling (Platform Terms §3, §5.b) | Commercial Terms: no commercial use from embargoed country | Free | Standard Access with own IG pro account (likely; unverified) |
| Meta Business Discovery | OFF | ✗ | ✗ | by exact username | ✓ | **✓ view_count (Reels)** | ✓ | account's media | live | any professional acct | same | same | Free | same |
| Meta Content Library | OFF (research) | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | deep | — | — | **Non-commercial only** | **Sanctioned jurisdictions excluded** | Free | Not eligible |
| Modash | DB/PUB | ✓ (AI text, bio, textTags) | Raw: top only | ✓ | ✓ (Raw) | ✓ | ✓ | index + live | indexed / live | unverified | Internal use; redistribution needs contract | Payment-sanctions only | $10k–16.2k/yr | Testing credits via sales |
| HypeAuditor | DB | ✓ keywords | ~ | ✓ | ✓ reports | avg views | ✓ | since 2018 | daily core | Iran rankings; 185 langs | Written agreement needed to resell | none found | from $200/mo | Sandbox + trial credits via sales |
| insightIQ / Phyllo | OAuth + PUB | ✓ (public search) | ? | ✓ (500/query) | ✓ (consented: full) | ✓ consented | ✓ | 90 days on connect | webhooks | unverified | per terms | none found | $199/mo SaaS; API quote | Staging 10 credits |
| Data365 | PUB | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | "any public" | 1–5 min async | unverified | internal only, no resale | none found | €300/mo | 14-day trial via call |
| EnsembleData | PUB | ✓ (non-Latin OK) | ? (reported removed) | ✓ | ✓ | ✓ plays | ✓ | feed history | live | non-Latin claimed | no resale of website content | none found | $100/mo | **Free 50 units/day** |
| Apify actors | PUB | ✓ (some actors) | ✓ | ✓ | ✓ | ✓ plays | ✓ | top/popular | live | Persian actor exists (barchin) | customer liable | **must follow US/EU/UN/CZ sanctions** | ~$1.5–2.7 / 1k results | $5 free credit |
| Bright Data | PUB | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | datasets | live | unverified | no competitive resale; vendor retains data | **Excludes embargoed-country customers** | $0.75–1/1k; datasets $250/100k | free tier |
| Brandwatch/Sprinklr/Talkwalker | OFF + curated lists | ✗ on IG | 30/7d | curated lists | ✓ | ✗/limited | ✓ | none / Feb 2025 | 5–60 min | — | enterprise licence | (not checked) | enterprise | demo |
| Social Blade | PUB | ✗ | ✗ | ✓ | ✗ | ✗ | — | 3+ yr counts | daily | — | — | unverified | free / $59.99/yr | free site |
| Exolyt / Trendpop | — | TikTok | — | — | — | — | — | — | — | — | — | — | €250–400/mo | n/a (not IG) |
| Iranian listening (Dataak, LifeWeb, 8tag, Partodata) | PUB (own crawl) | ✓ Persian | ✓ | ✓ | ✓ | likely | ✓ | multi-year | daily | **Strong (Persian-native)** | unknown | n/a (domestic) | quote | demo/"free start" (Dataak) |
| RapidAPI IG listings | private API | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | — | — | — | — | banned-countries clause (not fetched) | $5–100/mo | free tiers — **excluded (unauthorized)** |

**Outlier detection feasibility.** You need per-reel views plus the creator's baseline:
- **Meta:** yes, but only for known professional accounts via Business Discovery `view_count`. **No** through hashtag search, because it returns no views or username.
- **Modash Raw, EnsembleData, Apify, Data365:** yes, using plays and the creator's feed.
- **HypeAuditor/Modash Discovery:** account-level averages only.

**Media/transcript access:**
- **Meta:** `media_url` (often omitted for licensed audio or when downloads are disabled), `thumbnail_url`, `permalink`. There are no transcripts; you would have to run ASR yourself on media you are allowed to fetch, and Platform Terms §3 restricts this to permitted purposes.
- **Apify** sells transcript add-ons (third-party note). **Partodata** advertises video-to-text.

**Stability / vendor dependency:**
- **Meta:** contractual, but it changes often (e.g. the Feb 2027 `top_media` change) and features unused for 28 days may be suspended.
- **Scraping vendors:** break when Instagram changes. Modash itself already notes Instagram "no longer provides recent hashtag posts".

---

## D. Rough cost per active user
Assumptions: 1 active user runs ~10 discovery queries per day, each needing ~100 posts plus enrichment of ~20 creators. These are estimates, not quotes.

| Source | Cost model | Rough monthly cost per active user |
|---|---|---|
| Meta Graph API | free; quota is per connected IG account (30 hashtags/week) | **$0 cash**; capacity is capped at ~4 new hashtags/day per user |
| Modash Discovery | $16.2k/yr floor (~$1,350/mo) | **~$13/user at 100 users; ~$1.35 at 1,000** (plus credit limits) |
| HypeAuditor | from $200/mo + credits | ~$2/user at 100 users at the floor (credits extra) |
| EnsembleData | $100–1,400/mo by units | ~30k results/user/mo; Gold 25k units/day ≈ 25 heavy users → **~$30/user** (assumes about 1 unit per result; unit costs vary by endpoint) |
| Apify hashtag actor | $1.9–2.6 / 1k results | 30k results ≈ **$57–78/user** |
| Data365 | €300 / 500k credits | ~30k credits/user → ~16 users per Basic → **~€18/user** |

---

## E. Sanctions summary (US OFAC Iran)
- The ITSR is a comprehensive embargo. 31 CFR §560.540 (formerly GL D-2) authorizes US persons to provide Iran with **"services incident to the exchange of communications over the internet, such as… social networking… social media platforms…"** (https://www.ecfr.gov/current/title-31/section-560.540; OFAC FAQ 1110 https://ofac.treasury.gov/faqs/1110). It also carves out web hosting "for websites of commercial entities located in Iran" from the authorization (§560.540(b)(3), https://www.law.cornell.edu/cfr/text/31/560.540).
- **Whether a paid, commercial social-data analytics subscription counts as a "service incident to communications" is doubtful and untested.** Treat it as **not covered** without counsel's opinion. This is an inference, not a ruling.
- Vendor clauses found:
  - **Bright Data:** explicit exclusion of customers located in comprehensively sanctioned countries.
  - **Apify:** must comply with US/EU/UN/CZ sanctions.
  - **Meta Commercial Terms:** no commercial activities from a US-embargoed country unless authorized.
  - **Meta Content Library:** excludes sanctioned jurisdictions.
  - **Modash:** sanctions only for payments.
  - **HypeAuditor, Data365, EnsembleData, insightIQ:** no explicit clause found in the pages fetched. Their payment processors and KYC will still screen, so absence of a clause ≠ permission.
- Practical inference: Meta **Business Verification** (required for Advanced Access) needs a verifiable legal entity. An Iran-registered entity is very unlikely to pass, and Meta's Commercial Terms bar it anyway.

---

## F. Representative Persian queries (live status: **NOT RUN**)

| # | Persian query | English gloss | Candidate hashtags (Instagram uses `_` for spaces) |
|---|---|---|---|
| 1 | آشپزی خانگی | home cooking | #آشپزی_خانگی #آشپزی #غذای_ایرانی #دستور_پخت #آشپزی_ایرانی |
| 2 | دکوراسیون منزل | home decoration | #دکوراسیون_منزل #دکوراسیون_داخلی #طراحی_داخلی #دیزاین_داخلی |
| 3 | آموزش زبان انگلیسی | English-language teaching | #آموزش_زبان_انگلیسی #زبان_انگلیسی #آیلتس #مکالمه_انگلیسی |
| 4 | فروشگاه لباس زنانه | women's clothing shop | #لباس_زنانه #مانتو #فروشگاه_اینترنتی #پوشاک_زنانه #مزون |
| 5 | کافه تهران | Tehran cafés | #کافه_تهران #کافه_گردی #کافه #کافه_گردی_تهران |
| 6 | مشاوره کنکور | university-entrance-exam (Konkur) coaching | #مشاوره_کنکور #کنکور #کنکور۱۴۰۶ #برنامه_ریزی_کنکور |
| 7 | مراقبت از پوست و مو | skin & hair care | #پوست_و_مو #مراقبت_از_پوست #روتین_پوستی #مراقبت_مو |
| 8 | املاک و مسکن | real estate | #املاک #مشاور_املاک #خرید_آپارتمان #املاک_تهران |
| 9 | عکاسی | photography | #عکاسی #عکاسی_موبایل #عکاس #آموزش_عکاسی |
| 10 | آموزش برنامه نویسی | programming tutorials | #برنامه_نویسی #برنامه_نویس #آموزش_برنامه_نویسی #پایتون |
| 11 | ناخن و زیبایی | nail art & beauty | #کاشت_ناخن #ناخن #سالن_زیبایی #میکاپ |
| 12 | سفر و گردشگری ایران | Iran travel & tourism | #گردشگری #سفر #ایرانگردی #طبیعت_ایران |
| 13 | باشگاه و تناسب اندام | fitness / gym | #تناسب_اندام #بدنسازی #ورزش_در_خانه #رژیم_غذایی |
| 14 | کیک و شیرینی خانگی | home baking | #کیک_خانگی #شیرینی_خانگی #کیک_تولد #قنادی |

Notes:
- (a) Meta hashtag search rejects emojis and is silent on Persian script, so test that Persian hashtags resolve.
- (b) The Konkur year tag (`۱۴۰۶`) uses Persian digits. Also test the Latin-digit variant `کنکور1406`.
- (c) Normalize Arabic vs Persian characters (ي/ی, ك/ک) and ZWNJ (نیم‌فاصله) before querying, because Instagram tags typically use `_`. 14 queries would use **14 of the 30 weekly hashtag slots** on one account.

**Which of these 10+ queries could be run lawfully now?**
- *Meta, Standard Access* with an app developer's own IG professional account and the app in development mode. This is the cleanest route. Unverified: whether Public Content Access works in Standard Access for role users needs testing.
- *EnsembleData free tier* (50 units/day), *Data365 14-day trial*, *insightIQ staging* (10 credits), *Modash/HypeAuditor* sales-issued test credits. All require sign-up, which this brief forbids, and the scraping-based ones carry the ToS caveat.
- **Status for all: NOT RUN (no credentials).**

---

## G. Verdict

1. **Iran-based operator/customers:** No provider is a clean commercial discovery source.
   - Meta bars commercial use from embargoed countries.
   - The Content Library excludes sanctioned jurisdictions.
   - Bright Data and Apify exclude or require sanctions compliance.
   - The remaining Western vendors don't name Iran, but they invoke sanctions or KYC at payment, so relying on their silence is unsafe.
   - Iranian domestic listening firms have the best Persian coverage, but they are crawl-based (Instagram ToS §4.2 conflict) and their API terms are unpublished.
   - **Get sanctions counsel before any build.**
2. **Non-sanctioned operating entity (e.g., EU/UAE/Canada, serving Persian-speaking creators):**
   - **Eligible core (official):** Meta Graph API via **Unified or Facebook Login** (Instagram Login lacks hashtag search), with Advanced Access + Business Verification:
     - (i) Insights on the connected creator's own account;
     - (ii) **Business Discovery** for reel `view_count` on a curated seed list of Persian professional accounts. This is the **only official source of views for outlier scoring**;
     - (iii) **Hashtag Search**, run only on the requesting user's own quota and for that user (Tech Provider §5.b bars pooling). App Review must be pitched within the allowed uses, and generic trend discovery may be rejected.
   - **Eligible commercial enrichment:** **Modash Discovery API** (largest index, internal and white-label use by contract) or **HypeAuditor API** (cheaper entry, Iran category evidence; needs a written redistribution agreement). Both are good for *finding creators*, not for comprehensive reel trending. Confirm Persian language coverage with test credits.
   - **Not recommended:** Apify, Bright Data, RapidAPI listings, Data365 and EnsembleData as the *primary* source. All are logged-off scraping, which conflicts with Instagram ToS §4.2. The Meta v. Bright Data ruling protected a scraper *without* Meta accounts, and a product holding Meta app credentials is in a different position (Platform Terms §7.e lets Meta revoke the app).

## H. Fallback design (lawful-first)
1. **Creator-consented layer:** OAuth through the Meta Unified Login (or insightIQ Connect) for the user's own analytics.
2. **Seed graph of Persian creators:** build it from creators who opt in, from creator-submitted competitors and references, and from vendor discovery results (Modash/HypeAuditor). Store handles only.
3. **Business Discovery poller:** refresh recent media for seed accounts every 6–24 h within Platform rate limits. Compute views/likes/comments against each account's rolling median and flag outliers above 2–3× baseline.
4. **Per-user hashtag budget:** let each user pick ≤30 niche hashtags per week (the Persian list in §F as presets). Query `top_media` + `recent_media` for that user only. Normalize ي/ی, ك/ک and ZWNJ.
5. **Retention discipline:** keep derived scores and permalinks, not media. Purge per §3.d. Honour deletion requests. No cross-client pooling of hashtag results.
6. **Manual/editorial curation** for niches with few professional accounts. Optionally run a creator-submitted reel URL intake, analysed only with the submitter's consent.
7. **Vendor abstraction layer** so Modash/HypeAuditor (or, after counsel review, a Persian-native vendor) can be swapped in without touching the scoring logic.

## I. Open items / not verified
- Whether Persian-script hashtags resolve in `ig_hashtag_search`, and whether Public Content Access works under Standard Access for role users.
- The Persian/fa language filter values in Modash and HypeAuditor.
- Exact sanctions text in the RapidAPI, Social Blade (403), Upfluence and Influencity (404) terms.
- API terms, retention and legal basis of the Iranian vendors (Dataak, LifeWeb, 8tag, Partodata, BoxAPI, DataPI).
- Whether §560.540 covers any part of this product. This needs counsel.
