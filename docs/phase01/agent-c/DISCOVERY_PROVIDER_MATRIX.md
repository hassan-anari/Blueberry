# Discovery Data Source Feasibility Matrix (Gate G01)
Phase 01C | 2026-12-04 | Agent C | Gate status: **BLOCKED (commercial/legal) — fallback designed**

> Public documentation, pricing and terms pages only (retrieved 2026-12-04). **No sign-ups, purchases, scraping, private APIs or live queries were performed.** Every live Persian query is **NOT RUN** because no lawful, eligible credential exists. Not legal advice; sanctions questions require counsel. Full research with every URL: [`evidence/discovery_providers_research_2026-12-04.md`](evidence/discovery_providers_research_2026-12-04.md).

## 1. Verdict
| Operator scenario | Eligible commercial Discovery source? | Consequence |
|---|---|---|
| Operator entity and/or end users located in Iran | **No.** Meta Commercial Terms bar commercial activity from a US-embargoed country unless authorized; Meta Content Library excludes sanctioned jurisdictions; Bright Data and Apify exclude or require sanctions compliance; remaining Western vendors are silent but screen at payment/KYC. Iranian domestic listening vendors (Dataak, LifeWeb, 8tag, Partodata) have the best Persian coverage but collect by crawling (Instagram ToS §4.2 conflict) and publish no API terms. | **G01 BLOCKED.** Ship only the fallback (§7). BB-DISC-002/003/004 stay disabled. |
| Non-sanctioned operating entity (e.g. EU/UAE/Canada) serving Persian-speaking creators who are themselves outside sanctioned territory | **Partially.** Official core: Meta Graph API via Unified/Facebook Login with Advanced Access + Business Verification → own-account Insights, **Business Discovery** (only official source of reel `view_count`, by exact username), **Hashtag Search** (30 unique hashtags / IG account / rolling 7 days, `recent_media` = last 24 h, no views, no username; served only to the requesting client). Optional licensed enrichment for *finding creators*: Modash Discovery API or HypeAuditor API under a redistribution contract. | Watchlist-based outlier detection is feasible; **platform-wide keyword/trend search of reels is not** lawfully available. App Review risk: "trend discovery" is not among the listed allowed uses of Instagram Public Content Access. |
| Any scenario using scraping vendors (Apify, Bright Data, Data365, EnsembleData, RapidAPI listings) as primary source | Not recommended / excluded | Conflicts with Instagram ToS §4.2 (automated collection "regardless of whether… logged-in", effective 2025-01-01). A product holding Meta app credentials is not in the position of the logged-off scraper in *Meta v. Bright Data* (2024). |

## 2. Capability coverage vs evaluation criteria (summary)
| Criterion | Meta Hashtag Search | Meta Business Discovery | Modash | HypeAuditor | insightIQ | Scraping vendors | Iranian listening |
|---|---|---|---|---|---|---|---|
| Keyword / niche search | ✗ | ✗ | ✓ (creators) | ✓ (creators) | ✓ public search | ✓ | ✓ |
| Persian coverage evidence | undocumented | any pro account | unverified | Iran rankings | unverified | partial | strong |
| Hashtag search | ✓ 30/7d | ✗ | top only | ~ | ? | ✓ | ✓ |
| Account search | ✗ | exact username | ✓ | ✓ | ✓ | ✓ | ✓ |
| Reel/post metadata | ✓ (no username) | ✓ | ✓ raw | reports | ✓ | ✓ | ✓ |
| Views | ✗ | ✓ `view_count` | ✓ | avg | consented | ✓ | likely |
| Publication dates | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| History | 24 h recent | account media | index | since 2018 | 90 d on connect | varies | multi-year |
| Outlier feasibility | ✗ | ✓ on watchlist | ✓ | account-level | consented only | ✓ | likely |
| Transcripts | ✗ | ✗ | ✗ | ✗ | ✗ | add-ons | some |
| Commercial redistribution | restricted; no pooling | restricted; no pooling | contract | written agreement | per terms | mostly prohibited | unknown |
| Iran eligibility | ✗ | ✗ | unclear | unclear | unclear | ✗ (BD, Apify) | domestic |
| Entry price | free | free | $10k–16.2k/yr | from $200/mo | $199/mo+ | $100–€300/mo | quote |

## 3. Provider matrix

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

## 4. Rough cost per active user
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

## 5. Sanctions summary (US OFAC Iran)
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

## 6. Representative Persian queries (live status: **NOT RUN**)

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

### 6.1 Persian query execution log
| # | Query | Provider | Status | Relevance (manual) | Sample response recorded |
|---|---|---|---|---|---|
| 1 | آشپزی خانگی | Meta Hashtag Search (dev mode) | NOT RUN — no Meta app/test account; legal eligibility unresolved | n/a | none (no fabricated samples) |
| 2 | دکوراسیون منزل | Meta Hashtag Search (dev mode) | NOT RUN — no Meta app/test account; legal eligibility unresolved | n/a | none (no fabricated samples) |
| 3 | آموزش زبان انگلیسی | Meta Hashtag Search (dev mode) | NOT RUN — no Meta app/test account; legal eligibility unresolved | n/a | none (no fabricated samples) |
| 4 | فروشگاه لباس زنانه | Meta Hashtag Search (dev mode) | NOT RUN — no Meta app/test account; legal eligibility unresolved | n/a | none (no fabricated samples) |
| 5 | کافه تهران | Meta Hashtag Search (dev mode) | NOT RUN — no Meta app/test account; legal eligibility unresolved | n/a | none (no fabricated samples) |
| 6 | مشاوره کنکور | Meta Hashtag Search (dev mode) | NOT RUN — no Meta app/test account; legal eligibility unresolved | n/a | none (no fabricated samples) |
| 7 | مراقبت از پوست و مو | Meta Hashtag Search (dev mode) | NOT RUN — no Meta app/test account; legal eligibility unresolved | n/a | none (no fabricated samples) |
| 8 | املاک و مسکن | Meta Hashtag Search (dev mode) | NOT RUN — no Meta app/test account; legal eligibility unresolved | n/a | none (no fabricated samples) |
| 9 | عکاسی | Meta Hashtag Search (dev mode) | NOT RUN — no Meta app/test account; legal eligibility unresolved | n/a | none (no fabricated samples) |
| 10 | آموزش برنامه نویسی | Meta Hashtag Search (dev mode) | NOT RUN — no Meta app/test account; legal eligibility unresolved | n/a | none (no fabricated samples) |
| 11 | ناخن و زیبایی | Meta Hashtag Search (dev mode) | NOT RUN — no Meta app/test account; legal eligibility unresolved | n/a | none (no fabricated samples) |
| 12 | سفر و گردشگری ایران | Meta Hashtag Search (dev mode) | NOT RUN — no Meta app/test account; legal eligibility unresolved | n/a | none (no fabricated samples) |
| 13 | باشگاه و تناسب اندام | Meta Hashtag Search (dev mode) | NOT RUN — no Meta app/test account; legal eligibility unresolved | n/a | none (no fabricated samples) |
| 14 | کیک و شیرینی خانگی | Meta Hashtag Search (dev mode) | NOT RUN — no Meta app/test account; legal eligibility unresolved | n/a | none (no fabricated samples) |

To run lawfully: owner (or a non-sanctioned operating entity) creates a Meta developer app with Unified/Facebook Login, connects their own Instagram professional test account in Standard Access/development mode, and runs the queries via the gated harness. The prototype's `HashtagBudget` enforces the 30-unique-per-7-days limit; `hashtag_variants()` produces normalized Persian forms (ي/ی, ك/ک, ZWNJ→`_`) so 14 queries consume 14 of 30 weekly slots.

## 7. Transparent fallback design (implemented as contracts in `spikes/intelligence/blueberry_intel/discovery.py`)
1. **User-provided references** (`ManualReferenceProvider`, basis `user_provided`): link + notes + user-entered metrics; unknown metrics listed in `unavailable_fields`; tenant-scoped; Persian normalization for search. Always available, offline-capable (BB-DISC-008/009).
2. **Connected own-account data** (basis `own_account_oauth`): Insights of the user's own professional account (Agent B / G02/G06 scope).
3. **Authorized web research with citations** (basis `web_citation`, BB-DISC-012/013): AI research summaries must cite URL+date; untrusted content passes the injection scanner (`context.scan_untrusted`).
4. **Watchlist outliers (only where lawful)** (basis `meta_business_discovery`): user-curated Persian professional accounts; documented formula `views / median(same author, same media type, other reels)`, `min_baseline=8`, unknown when views missing.
5. **Per-user hashtag budget (only where lawful)**: results served only to the requesting client; no cross-client pooling (Meta Platform Terms §5.b).
6. **Retention**: keep permalinks + derived scores, not media; purge when no longer needed (§3.d).
7. **Vendor abstraction**: `DiscoveryProvider` protocol + `LegalBasis` enum so a licensed vendor can be added after counsel and contract review.

## 8. Jupitrr-equivalent Discovery capabilities that CANNOT be delivered (under any currently eligible source)
| Capability | Why | Feature IDs |
|---|---|---|
| Platform-wide keyword/topic search of Instagram Reels ranked by views | No official API; vendors that offer it scrape | BB-DISC-001 (IG part), BB-DISC-002 |
| Outlier score on arbitrary/unknown accounts | Requires views + author baseline; hashtag results carry neither views nor username | BB-DISC-006 (limited to watchlist) |
| Trending feed for a niche without a query | No official source | BB-DISC-002, BB-DISC-004 |
| Transcript of third-party reels | No official API; Meta Platform Terms restrict processing | BB-DISC-010 (only user-supplied) |
| Pooled/shared discovery index across Blueberry users | Meta §5.b per-client separation; vendors restrict redistribution | BB-DISC-016 |
| Any Discovery for Iran-located operator/users | Sanctions/terms (see §5) | all gated DISC |

## 9. Owner actions to unblock
1. Decide operating entity and target user geography; obtain sanctions counsel opinion (OFAC ITSR incl. §560.540 scope; EU Reg. 267/2012).
2. If a non-sanctioned entity proceeds: create Meta developer app, Business Verification, request Advanced Access for Instagram Public Content Access with an allowed-use narrative; provide a professional test account.
3. Optionally request Modash and HypeAuditor test credits **through sales** (no purchase) to verify Persian language filters on the 14 queries.
4. Approve that BB-DISC-002/003/004 remain disabled in V1 unless step 1–2 succeed.
