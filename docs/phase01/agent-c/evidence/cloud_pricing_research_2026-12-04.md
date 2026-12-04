# Hosting, storage, payments & ops pricing for a Persian/Iranian-user SaaS backend

**Retrieved:** 2026-12-04 (Asia/Tehran) unless a row says otherwise. Official vendor pages / official price APIs only, except where marked *(secondary)*.
**Workload assumed:** FastAPI modular monolith + workers, PostgreSQL, optional Redis/Valkey queue, S3-compatible object storage.
**Prices exclude VAT/tax.** AWS monthly = hourly × 730. Toman (T) → USD conversions use the free-market rate below and are indicative only.

## 0. Exchange rate used

| Rate | Value | Source (date) |
|---|---|---|
| USD free market (Tehran, TGJU-based report) | **294,050 T / USD** (2,940,500 IRR) | https://safheeghtesad.ir/%D8%A8%D8%AE%D8%B4-%D8%B7%D9%84%D8%A7-%D8%A7%D8%B1%D8%B2-12/361035-%D9%82%DB%8C%D9%85%D8%AA-%D8%AF%D8%B1%D9%87%D9%85-%D8%AF%D9%84%D8%A7%D8%B1-%DB%8C%D9%88%D8%B1%D9%88-%D8%B3%D8%A7%DB%8C%D8%B1-%D8%A7%D8%B1%D8%B2%D9%87%D8%A7-%D8%A7%D9%85%D8%B1%D9%88%D8%B2-%D8%A2%D8%B0%D8%B1-%D8%AF%D8%B1-%D8%A8%D8%A7%D8%B2%D8%A7%D8%B1 (2026-12-04); same figure in Ettelaat free-market table https://www.ettelaat.com/news/181831 (2026-12-04) |
| EUR free market | 328,040 T / EUR | same safheeghtesad report (2026-12-04) |
| USD official exchange-center (مرکز مبادله) sell | 197,146 T / USD (1,971,463 IRR) | Ettelaat table, https://www.ettelaat.com/news/181831 (2026-12-04) |
| Cross-check | Bonbast 295,200 T (2026-12-01), AlanChand 299,700 T (2026-12-03) | https://www.bon-bast.com/ ; https://alanchand.com/en/currencies-price/usd |

Note: the rial is volatile (AlanChand reports +69.9% over 6 months); Iranian providers re-price often (ArvanCloud raised prices 1 Aban 1405; Derak 26 Ordibehesht 1405).

---

## 1. International clouds

### 1.1 Hetzner Cloud (EUR, excl. VAT; "from" = cheapest location)
Sources: https://www.hetzner.com/cloud/regular-performance/ , https://www.hetzner.com/cloud/cost-optimized/ , https://www.hetzner.com/storage/object-storage/ , https://www.hetzner.com/cloud/block-storage/ , https://www.hetzner.com/storage/storage-box/

**Regular Performance (shared AMD, CPX gen-2)** — billed hourly, monthly cap

| Plan | vCPU | RAM | NVMe | €/mo (from) | €/h |
|---|---|---|---|---|---|
| CPX02 (new) | 1 | 1 GB | 20 GB | 5.49 | 0.0088 |
| CPX12 | 1 | 2 GB | 40 GB | 9.99 | 0.0160 |
| CPX22 | 2 | 4 GB | 80 GB | 16.99 | 0.0272 |
| CPX32 | 4 | 8 GB | 160 GB | 30.49 | 0.0489 |
| CPX42 | 8 | 16 GB | 320 GB | 59.49 | 0.0953 |
| (legacy) CPX11 / CPX21 / CPX31 | 2/3/4 | 2/4/8 GB | 40/80/160 | 17.99 / 32.49 / 62.99 | — |

Per-location prices differ (e.g. CPX02 shown at €6.49 in FSN1/NBG1 vs €5.49 in HEL1).

**Cost-Optimized (CX Intel/AMD, CAX Ampere ARM)** — *page showed "not available" for ordering on 2026-12-04*

| Plan | vCPU | RAM | NVMe | €/mo (from) |
|---|---|---|---|---|
| CX23 | 2 | 4 GB | 40 GB | 5.99 |
| CX33 | 4 | 8 GB | 80 GB | 8.99 |
| CX43 | 8 | 16 GB | 160 GB | 16.49 |
| CX53 | 16 | 32 GB | 320 GB | 29.99 |
| CAX11 (ARM) | 2 | 4 GB | 40 GB | 6.49 |
| CAX21 | 4 | 8 GB | 80 GB | 10.99 |
| CAX31 | 8 | 16 GB | 160 GB | 21.49 |
| CAX41 | 16 | 32 GB | 320 GB | 41.49 |

General Purpose (dedicated vCPU, CCX) from €36.99/mo (https://www.hetzner.com/cloud/).

**Traffic:** EU locations include ≥20 TB/server; extra €1.00/TB. Singapore (AP) includes only 0.5 TB, extra €7.40/TB. (regular-performance page)
**Volumes (block storage):** €0.0572 per GB/month, 10 GB–10 TB (hetzner.com/cloud/block-storage, price container in page HTML). *(Older third-party pages still quote €0.044 — pre-April-2026.)*
**Object Storage (S3-compatible):** base €6.49/mo incl. 1 TB storage + 1 TB egress; extra storage €0.0087/TB-hour (~€6.47/TB-month); extra egress €1.00/TB; billed whenever ≥1 bucket exists.
**Storage Box (backup target, SFTP/Borg/rsync):** BX11 1 TB €3.20/mo; BX21 5 TB €10.90; BX31 10 TB €20.80; BX41 20 TB €40.60.
No managed Postgres/Redis at Hetzner — self-host on a VM.

### 1.2 DigitalOcean (USD)
Sources: https://www.digitalocean.com/pricing/droplets , https://www.digitalocean.com/pricing/managed-databases , https://www.digitalocean.com/pricing/spaces-object-storage

| Basic Droplet (Regular) | RAM | vCPU | Transfer | SSD | $/mo |
|---|---|---|---|---|---|
| s-1vcpu-512mb | 512 MiB | 1 | 500 GiB | 10 GiB | 4.00 |
| s-1vcpu-1gb | 1 GiB | 1 | 1,000 GiB | 25 GiB | 6.00 |
| s-1vcpu-2gb | 2 GiB | 1 | 2,000 GiB | 50 GiB | 12.00 |
| s-2vcpu-2gb | 2 GiB | 2 | 3,000 GiB | 60 GiB | 18.00 |
| s-2vcpu-4gb | 4 GiB | 2 | 4,000 GiB | 80 GiB | 24.00 |
| s-4vcpu-8gb | 8 GiB | 4 | 5,000 GiB | 160 GiB | 48.00 |

Per-second billing from 2026-01-01. Backups: 20% (weekly) / 30% (daily) of Droplet price, or usage-based from $0.01/GiB-mo. Snapshots $0.06/GB-mo.

| Managed DB | Spec | $/mo |
|---|---|---|
| PostgreSQL Standard, 1 node | 1 GiB / 1 vCPU, 10–30 GiB disk | 15.15 |
| PostgreSQL | 2 GiB / 1 vCPU, 30–60 GiB | 30.45 |
| PostgreSQL | 4 GiB / 2 vCPU, 60–120 GiB | 60.90 |
| Extra DB storage | — | $0.215/GiB-mo |
| Managed Caching for **Valkey** (Redis-compatible) | 1 GiB / 1 vCPU | 15.00 |
| Valkey | 2 GiB / 1 vCPU | 30.00 |

**Spaces (S3-compatible + CDN):** $5/mo incl. 250 GiB storage + 1 TiB outbound; extra storage $0.02/GiB, extra transfer $0.01/GiB, cold storage $0.007/GiB.

### 1.3 AWS (USD; official Price List API, eu-central-1 Frankfurt unless noted)
Sources: EC2 metered JSON https://b0.p.awsstatic.com/pricing/2.0/meteredUnitMaps/ec2/USD/current/ec2-ondemand-without-sec-sel/EU%20(Frankfurt)/Linux/index.json (published 2026-12-03); RDS/S3/DataTransfer offer files https://pricing.us-east-1.amazonaws.com/offers/v1.0/aws/{AmazonRDS,AmazonS3,AWSDataTransfer}/current/eu-central-1/index.json (published 2026-12-02 / 2026-11-30 / 2026-11-19).

| Item | $/hour | ≈ $/month (730 h) |
|---|---|---|
| EC2 t4g.micro (2 vCPU, 1 GiB) Frankfurt | 0.0096 | 7.01 |
| EC2 t4g.small (2 GiB) Frankfurt | 0.0192 | 14.02 |
| EC2 t4g.medium (4 GiB) Frankfurt | 0.0384 | 28.03 |
| EC2 t4g.micro / small — us-east-1 | 0.0084 / 0.0168 | 6.13 / 12.26 |
| RDS PostgreSQL db.t4g.micro Single-AZ | 0.019 | 13.87 |
| RDS PostgreSQL db.t4g.small Single-AZ | 0.037 | 27.01 |
| RDS PostgreSQL db.t4g.medium Single-AZ | 0.074 | 54.02 |
| RDS db.t4g.micro / small Multi-AZ | 0.037 / 0.074 | 27.01 / 54.02 |
| RDS gp3 / gp2 storage (PostgreSQL) | — | $0.137 per GB-mo |
| RDS backup storage beyond free allocation | — | $0.103 per GB-mo |
| S3 Standard storage (first 50 TB) | — | $0.0245 per GB-mo (next 450 TB $0.0235) |
| Data transfer out to Internet (first 10 TB beyond global free tier) | — | $0.09/GB; next 40 TB $0.085; next 100 TB $0.07; >150 TB $0.05 |

Not fetched: EBS gp3 for EC2, ElastiCache — add if AWS stays in scope.

### 1.4 Fly.io (USD) — https://fly.io/docs/about/pricing/

| Item | Price |
|---|---|
| shared-cpu-1x 256 MB (always-on, iad/ewr) | $2.19/mo |
| shared-cpu-1x 512 MB / 1 GB | $3.69 / $6.70 per mo |
| shared-cpu-2x 2 GB | $13.39/mo |
| performance-1x 2 GB / performance-2x 4 GB | $33.00 / $66.00 per mo |
| Regional markup example | shared-cpu-1x 1 GB: $6.70 (iad) vs $7.73 (fra) |
| Volumes | 10 GB example = $1.50/mo (≈$0.15/GB) |
| Managed Postgres | $4/mo (Developer, storage incl.) … Basic $38/mo + $0.28/GB storage … up to $1,922/mo |
| Egress to Internet | NA/EU $0.02/GB; APAC/Oceania/SA $0.04/GB; Africa/India $0.12/GB |
| Dedicated IPv4 | $2/mo; static egress IP $0.005/h (~$3.60/mo) |

### 1.5 Render (USD) — https://render.com/pricing
Workspace: Hobby $0 + compute; Pro $25/mo + compute. Bandwidth: 5 GB (Hobby) / 25 GB (Pro) / 1 TB (Scale) included, then $0.15/GB.

| Service | Spec | $/mo |
|---|---|---|
| Web service / worker | 512 MB, 0.5 CPU | 7 |
| | 2 GB, 1 CPU | 25 |
| | 4 GB, 2 CPU | 85 |
| Postgres | 256 MB, 0.1 CPU | 6 |
| | 1 GB, 0.5 CPU | 19 |
| | 2 GB, 1 CPU | 40 |
| | 4 GB, 1 CPU / 4 GB, 2 CPU | 55 / 75 |
| Postgres storage | — | $0.30/GB |
| Key Value (Redis-compatible) | 256 MB / 1 GB | 10 / 20 |
| Persistent disk (SSD) | — | $0.25/GB-mo |

---

## 2. Iranian domestic providers (toman, monthly; USD at 294,050 T)

### 2.1 ArvanCloud (ابر آروان) — prices read from ArvanCloud's own pricing pages served on its mirror domain arvanlive.ir (arvancloud.ir returns a JS anti-bot shell to scripted fetches): https://arvanlive.ir/fa/pricing/cloud-server , https://arvanlive.ir/fa/pricing/databases , https://arvanlive.ir/fa/pricing/all . English EUR list: https://www.arvancloud.ir/en/pricing/cloud-storage

Cloud server preset flavors (Iran region):

| Flavor | vCPU | RAM | Disk | T/mo | ≈ USD |
|---|---|---|---|---|---|
| eco-small1 | 1 | 1 GB | 25 GB | 997,740 | 3.39 |
| eco-small2 | 1 | 2 GB | 25 GB | 1,135,080 | 3.86 |
| eco-small4 | 2 | 2 GB | 30 GB | 1,401,480 | 4.77 |
| g6-small2 (premium tab) | 1 | 2 GB | 25 GB | 1,521,720 | 5.18 |
| c6-medium1 | 2 | 4 GB | 25 GB | 2,359,440 | 8.02 |
| std-small2 | 2 | 4 GB | 75 GB | 3,983,760 | 13.55 |

PAYG unit prices (Iran / Europe): vCore Basic 252,000 / vCPU 294,000 T-mo; RAM Basic 196,200 / 228,900 T per GB-mo; block storage Warm 8,640 T/GB, Hot-SSD 18,000 T/GB; backup 17,280 T/GB; IPv4 first 234,000 T/mo, additional 468,000 T. **Traffic (Iran):** upload free; download free to 250 GB/account, then 1,800 T/GB (to 10 TB), 1,200 T (10–100 TB). Europe (Goethe AZ): 1 TB free per instance (reduced from 10 TB on 1 Azar 1405), then 390 T/GB (https://roadmap.arvancloud.ir/changelog/a29dbb34-0d71-4157-945f-92205103b923). Wallet must hold ≥7 days of cost to launch.

Managed DB (DBaaS, PostgreSQL among engines):

| Tier | Spec | T/mo | ≈ USD |
|---|---|---|---|
| Starter | 2 CPU / 2 GB / 20 GB | 1,520,820 | 5.17 |
| Basic | 1 CPU / 1 GB / 10 GB | 1,624,860 | 5.53 |
| Basic | 1 CPU / 2 GB / 10 GB | 2,076,120 | 7.06 |
| Basic | 2 CPU / 4 GB / 20 GB | 3,918,240 | 13.33 |
| Standard | 1 CPU / 2 GB / 10 GB | 2,688,300 | 9.14 |
| Standard | 2 CPU / 4 GB / 20 GB | 5,142,600 | 17.49 |

DB disk: HDD 17,280 / SSD 36,000 T per GB-mo; DB traffic free; daily full backups + PITR included per docs (https://docs.arvancloud.ir/en/databases/).

Object storage (S3-compatible): Basic free (5 GB + 20 GB traffic); Growth 1,800,000 T/mo (500 GB + 2 TB traffic; €9 on EN site); Professional 18,000,000 T (5 TB + 20 TB). PAYG: storage 3,600 T/GB-mo (5 GB–5 TB), Hi-IOPS 10,800 T; download 965 T/GB (20 GB–20 TB); read requests 630 T/10k; write 6,840 T/10k.

⚠ **Sanctions:** OFAC designated "Arvan Cloud" (Navyan Abr Arvan) and ArvanCloud Global Technologies LLC (Dubai) on 2023-06-02 under E.O. 13846 (https://home.treasury.gov/news/press-releases/jy1518). Fine for an Iran-based operator, but any non-Iranian entity/investor/payment partner in the structure should get sanctions advice before contracting with ArvanCloud.

### 2.2 Liara (لیارا) — https://liara.ir/pricing/ (all plans hosted in Iran; 10 Gbit shared)

| Product | Plan | Spec | T/mo | ≈ USD |
|---|---|---|---|---|
| PaaS (app/worker) | زمین | 0.5 vCPU / 512 MB / 5 GB | 750,000 | 2.55 |
| | مریخ | 1 / 1 GB / 10 GB | 1,300,000 | 4.42 |
| | مشتری | 1 / 2 GB / 20 GB | 2,300,000 | 7.82 |
| | زحل | 2 / 4 GB / 40 GB | 4,125,000 | 14.03 |
| DBaaS (Postgres, Redis, RabbitMQ…) | same tiers & prices as PaaS | 0.5/512MB … 2/4GB | 750,000 – 4,125,000 | 2.55 – 14.03 |
| IaaS cloud server | مشتری | 1 / 2 GB / 20 GB | 1,475,000 | 5.02 |
| | زحل | 2 / 4 GB / 40 GB | 2,650,000 | 9.01 |
| | اورانوس | 4 / 8 GB / 80 GB | 4,600,000 | 15.64 |
| Object storage | 20 GB SSD | S3-compatible | 475,000 | 1.62 |

IaaS extras: download traffic 2,500 T/GB (upload free); IPv4 300,000 T/mo. Liara lists ready-made PostgreSQL, Redis, RabbitMQ DBaaS and Python/Flask/Django/Docker PaaS — closest Iranian match to a Render/Fly workflow.

### 2.3 Pars Pack (پارس‌پک) — https://parspack.com/cloud-server
Default Iran cloud server (1 core, 2 GB RAM, 25 GB, Tehran DCs): **37,800 T/day** (≈1,134,000 T per 30 days ≈ $3.86). Locations also offered: Turkey, Germany, France, NL, Sweden, UK, Canada. Custom configs "not orderable at present" (page note).

### 2.4 IranServer (ایران‌سرور) — https://www.iranserver.com/cloud-services/
Iran cloud server "starting from 2,680,000 T/month" (≈ $9.11); 4 Iranian DCs (Damavand, Ferdowsi, Parse, Sabalan). GPU cloud from 62,000 T/hour. Detailed plan tables are JS-rendered — not captured.

### 2.5 Abr Derak (ابر دراک) — https://derak.cloud/pricing/cloud-server , https://derak.cloud/cloud-storage/
Cloud-server extra traffic: 950 T/GB (≤10 TB), 800 T (10–100 TB), 700 T (>100 TB); VPS traffic 550 T/GB; upload free. Object storage: Basic 545,000 T/mo (50 GB), Plus 2,725,000 T/mo (1 TB). Cloud-server plan prices were re-tiered 26 Ordibehesht 1405 and are panel-rendered — not captured.

### 2.6 Practical considerations (Iran)
- **2026 shutdowns:** nationwide shutdown from 8 Jan 2026; tightened again from 28 Feb (war); partial restoration from 26 May 2026; UN FFM calls it "nearly five months … the longest nationwide Internet shutdown on record" (https://www.ohchr.org/sites/default/files/documents/hrbodies/hrcouncil/sessions-regular/session63/a-hrc-63-61-aev.pdf). During it, only domestic (NIN) services stayed reachable; government introduced tiered "Internet Pro" access for approved businesses (Reuters 2026-04-28, https://www.reuters.com/sustainability/society-equity/iran-eases-internet-curbs-businesses-blackout-enters-third-month-2026-04-28/).
- **Allowlisting persists (June 2026 measurement):** only ~2.8% of global /24 networks could reach an Iranian host (vs >70% control); **Iranian data-center networks remained restricted** even after residential access was largely restored; SNI blocklist layered on top (RANDLab/UCSC, https://randlab.engineering.ucsc.edu/blogs/iran-allowlist, 2026-06-18). Implication: a backend hosted **inside Iran** may be unable to call foreign APIs (LLMs, Sentry SaaS, Stripe, etc.) and foreign monitoring may not reach it; a backend hosted **abroad** can become unreachable to Iranian users during shutdowns.
- Unverified media report (Oct 2026) of a standing order to cut international access immediately on renewed hostilities (https://insights.niacouncil.org/p/report-of-new-wartime-internet-shutdown).
- **Payment gateways force an in-Iran leg:** Zibal: "connecting to the gateway with undefined IPs or IPs outside Iran is not possible" (https://help.zibal.ir/article/how-get-and-set-up-online-payment-gateway). Zarinpal: per Shaparak, from 15 Shahrivar 1405 transactions are only accepted from registered server IPs (https://www.zarinpal.com/blog/%D8%AB%D8%A8%D8%AA-ip-%D8%AF%D8%B1-%D8%AF%D8%B1%DA%AF%D8%A7%D9%87-%D9%BE%D8%B1%D8%AF%D8%A7%D8%AE%D8%AA-%D8%B2%D8%B1%DB%8C%D9%86%D9%BE%D8%A7%D9%84/). → payment request/verify calls must originate from an Iranian server (or an Iranian egress proxy).
- **Data localization:** no specific statute verified in this pass; de-facto pressure comes from shutdowns, gateway IP rules and Enamad/tax-file KYC. Flag for legal review.
- **Recommended shape (inference):** run the primary user-facing stack (API, Postgres, object storage, payment module) on an Iranian provider so it survives NIN-only periods; keep anything needing global APIs in a separate worker/egress that degrades gracefully; keep off-site encrypted backups abroad *only if* the legal entity can lawfully hold such accounts (see §3).

---

## 3. Eligibility: sanctions clauses (customers/users in Iran)

| Provider | Clause (quoted) | Source |
|---|---|---|
| **DigitalOcean** (ToS §5.7) | "you represent and warrant that you are not, and will not permit anyone to access the Services who is: (a) located in any region that is subject to applicable comprehensive trade or economic sanctions …" — **explicitly bars end-user access from Iran too.** | https://www.digitalocean.com/legal/terms-of-service-agreement |
| **AWS** (Customer Agreement §11.6) | "each party will comply with all applicable … sanctions … laws … including … economic sanctions programs implemented by the Office of Foreign Assets Control. … you are solely responsible for compliance related to … the provision of Your Content to End Users …" | https://aws.amazon.com/agreement/ |
| **Cloudflare** (Self-Serve terms) | "You will not use the Service for any reason if you or any party that owns or controls you … are subject to sanctions or otherwise designated on any list of prohibited or restricted parties … You will not use the Service to export or re-export any information or technology to any country … to which such export or re-export is restricted or prohibited." | https://www.cloudflare.com/terms/ |
| **Render** | "you are not (and are not part of or a citizen or resident of or located in) (i) a person or entity … that is the target of sanctions administered by … OFAC … or (ii) Crimea, Donetsk, or Luhansk Regions of Ukraine, Cuba, **Iran**, North Korea or Syria or any other embargoed region." | https://render.com/terms |
| **Fly.io** | "Customer agrees to comply with all international and domestic laws … and not export, reexport, or transfer … any U.S. technical data acquired from Fly.io … in violation of the United States export laws" (generic; Fly is a US company so OFAC applies regardless). | https://fly.io/legal/terms-of-service/ |
| **Hetzner** (GTC §4.5) | "The Customer is obligated to comply with any applicable export and import control regulation, in particular the US regulations …"; US special terms §19: "you represent and warrant that you are not a national or resident of, located in, or under the control of, any restricted country". No public Iran ban; account approval is case-by-case KYC — Iranian sign-ups reported as practically failing *(secondary: https://zarinpardakht.com/blog/hetzner-sanctions-for-iranian-users)*; ~10% of German Hetzner IPs reported as blocked by big clouds due to Iran sanction-evasion traffic *(secondary: https://blog.cloud66.com/hetzner-connectivity-issues-due-to-sanction-busting-activities)*. | https://www.hetzner.com/legal/terms-and-conditions/ |

**Bottom line:** an Iran-resident company cannot lawfully be the account holder at DO/AWS/Render/Cloudflare/Fly; DO and Render additionally forbid serving users located in Iran. Hetzner (German) is not bound by US primary sanctions but applies export-control and KYC screening.

---

## 4. Payments

### 4.1 International (not available for Iran)
| Provider | Status for Iran | Source |
|---|---|---|
| Stripe | Iran not in supported-countries list; restricted-businesses page: "Persons located in, resident in, or a citizen of … jurisdictions … prohibited, including, Cuba, **Iran**, North Korea, and Syria" | https://stripe.com/global ; https://stripe.com/legal/restricted-businesses |
| Paddle | "Unsupported Countries … Iran …"; Paddle "will also block purchases … to buyers located within specific unsupported regions/countries" | https://www.paddle.com/help/start/intro-to-paddle/which-countries-are-supported-by-paddle |
| Lemon Squeezy | Iran in "Unsupported countries for purchases"; **winding down: no new sign-ups since 2026-11-16, stops processing 2027-03-31** (migration to Stripe Managed Payments) | https://docs.lemonsqueezy.com/help/getting-started/supported-countries ; https://docs.lemonsqueezy.com/migration |

### 4.2 Iranian gateways (Shaparak network)
| Gateway | Fee | Notes | Source |
|---|---|---|---|
| **Zarinpal** (پرداخت‌یار) | 0.5% per transaction, cap 16,000 T, + 500 T fixed; first month free (Shaparak fee only) | Enamad issuance service 600,000 T (no-star). Server-IP registration mandatory from 15 Shahrivar 1405. | https://www.zarinpal.com/pricing.html |
| **Zibal** | 1% per transaction, cap 20,000 T (fixed 2,000 T for ≤200k T); +10% VAT on fee; refund fee cap 50,000 T; no setup/monthly fee; daily auto-settlement | Requires tax tracking code, Enamad, valid business licence (mojavez.ir); foreign IPs rejected | https://zibal.ir/pricing ; https://help.zibal.ir/article/how-get-and-set-up-online-payment-gateway |
| IDPay | ~1% *(secondary, 2025)* | **Avoid:** multiple reports of months-long settlement delays/blocked funds *(secondary: webinew.com 2026, nazarkade reviews)*; official site unreachable from our fetcher | https://www.rade.ir/ipg/703614 *(secondary)* |
| Pay.ir | not verifiable | pay.ir / docs.pay.ir unreachable; Google Maps lists "temporarily closed" (2026-11) *(secondary)* | — |
| Direct PSP (Sep/Saman, Mellat/Behpardakht, Sadad…) | Shaparak-approved rate; *(secondary)* table quotes 0.02% with cap 8,000 T | Heavier paperwork; same Enamad + Iranian-IP rules | https://webinew.com/best-payment-gateway/ *(secondary)* |

**Requirements (all gateways):** Since 3 Azar 1400 Shaparak checks Enamad for every new merchant — "no official gateway is issued without Enamad", including intermediary gateways (https://zibal.ir/blog/payment-gateway-without-enamad). Individuals (حقیقی, national ID + tax file + Sheba in own name) **or** companies (حقوقی, national company ID, official gazette, company bank account) can apply — an Iranian legal entity is *not* strictly required, but an Iranian national ID/tax file, Iranian bank account and Iranian server IP are. "No-star" (grey) Enamad can be issued in ~20 min (Zibal help).

---

## 5. Managed auth & secrets (brief)

| Option | Free tier | Paid entry | Source |
|---|---|---|---|
| Auth0 | Free up to 25,000 MAU | Essentials $35/mo (500 MAU), Professional $240/mo | https://auth0.com/pricing |
| Clerk | Hobby: 50,000 MRU/app | Pro $20/mo (billed annually), +$0.02/MRU over 50k; Business $250/mo | https://clerk.com/pricing |
| Supabase (Auth) | Free: 50,000 MAU | Pro from $25/mo incl. 100k MAU, then $0.00325/MAU | https://supabase.com/pricing |
| Self-hosted (FastAPI + Argon2/JWT, or Keycloak / Ory / Authentik on own VM) | $0 licence; VM cost only | — | (no pricing fetched) |
| Doppler | Developer: free for 3 users, $8/mo per extra user | Team $21/user/mo | https://www.doppler.com/pricing |
| Infisical | Free up to 5 identities; self-host open-source core | Pro $20/identity/mo (annual; $23 monthly); self-host enterprise = contact sales | https://infisical.com/pricing |
| AWS KMS / Secrets Manager | — | $1/key/mo; $0.40/secret/mo | https://aws.amazon.com/kms/pricing/ ; https://aws.amazon.com/secrets-manager/pricing/ |

All of the above SaaS are US companies → same OFAC exposure as §3 (terms not individually checked) and unreachable from Iran-hosted servers during allowlisting. **For an Iran-hosted stack, self-hosted auth (FastAPI-native or Keycloak) + self-hosted Infisical/SOPS-age is the only option that survives shutdowns.**

## 6. Monitoring & backup

| Tool | Free | Paid | Source |
|---|---|---|---|
| Sentry | Developer $0 (1 user) | Team $26/mo, Business $80/mo (annual, default prepaid data); Team PAYG errors 50K–100K at $0.0003625/error | https://sentry.io/pricing/ |
| Grafana Cloud | 10k metric series, 50 GB logs, 50 GB traces, 14-day retention, 3 users | Pro $19/mo + usage ($6.50/1k series; logs $0.05/GB process + $0.40/GB write) | https://grafana.com/pricing/ (+ grafana.com/auth/sign-up free-tier summary) |
| Better Stack | 10 monitors & heartbeats, 1 status page, 100k exceptions/mo, 3 GB logs (3-day) | Responder $34/licence/mo ($29 annual); telemetry "Nano" bundle $30/mo ($25 annual, 40 GB each logs/metrics/traces) | https://betterstack.com/pricing |
| Self-hosted (GlitchTip/Sentry-compatible, Prometheus+Grafana+Loki, Uptime Kuma) | VM cost only | — | — |

**Backup storage cost per TB-month (USD unless stated):**
| Target | Price | Source |
|---|---|---|
| Hetzner Storage Box BX11 | €3.20 / 1 TB, unlimited traffic | hetzner.com/storage/storage-box |
| Hetzner Object Storage | €6.49 incl. 1 TB + 1 TB egress | hetzner.com/storage/object-storage |
| Backblaze B2 | $6.95/TB/30 days | https://www.backblaze.com/cloud-storage/pricing |
| Cloudflare R2 | $0.015/GB-mo (≈$15/TB), egress free; IA $0.01/GB | https://developers.cloudflare.com/r2/pricing/ |
| DigitalOcean Spaces | $5 incl. 250 GiB; +$0.02/GiB | DO pricing |
| AWS S3 Standard (FRA) | $0.0245/GB-mo (≈$24.5/TB) | AWS price list |
| ArvanCloud object storage | 3,600 T/GB-mo ≈ 3.6M T/TB ≈ $12.2/TB | arvanlive.ir/fa/pricing/all |
| Abr Derak object storage | Plus 2,725,000 T/mo for 1 TB ≈ $9.27 | derak.cloud/cloud-storage |

---

## 7. Indicative monthly cost — "small production" (1 app VM/2 GB+, Postgres 1–2 GB, Redis small, ~100 GB objects)

| Stack | Rough monthly | Notes |
|---|---|---|
| Hetzner self-managed: CPX22 (4 GB) app+workers + CPX12 Postgres/Redis + Object Storage + BX11 backups | ≈ €16.99 + 9.99 + 6.49 + 3.20 ≈ **€36.7** | Cheapest abroad; Iranian account holder likely rejected; foreign IP unusable for Iranian gateways |
| DigitalOcean managed: 2 GB droplet + PG 1 GiB + Valkey 1 GiB + Spaces | $12 + 15.15 + 15 + 5 ≈ **$47** | ToS bars Iranian users |
| AWS FRA: t4g.small + RDS t4g.micro (20 GB gp3) + S3 100 GB | $14.02 + 13.87 + 2.74 + 2.45 ≈ **$33 + egress** | OFAC; egress $0.09/GB |
| Liara (Iran): PaaS مشتری ×2 (API+worker) + DBaaS Postgres مشتری + Redis زمین + object storage 20 GB | 2.3M×2 + 2.3M + 0.75M + 0.475M ≈ **8.13M T ≈ $27.6** | Survives NIN-only periods; Iranian IP for gateways |
| ArvanCloud (Iran): c6-medium1 VM + DB Basic 1c/2GB + object storage PAYG 100 GB + IPv4 | 2.36M + 2.08M + 0.36M + 0.23M ≈ **5.03M T ≈ $17.1** + download traffic beyond 250 GB | Arvan is OFAC-designated (relevant only to non-Iranian parties) |

## 8. Gaps / not established
- ArvanCloud EUR (Europe region) per-flavor prices, IranServer & Abr Derak per-plan cloud-server tables (JS-rendered), Liara bandwidth/backup add-ons for PaaS/DBaaS.
- Hetzner per-location price matrix and IPv4 charge; AWS EBS/ElastiCache; Sentry Developer-plan event quota.
- Auth0/Clerk/Supabase/Sentry/Grafana/Better Stack/Doppler terms re Iran (assumed OFAC-bound as US entities — not quoted).
- Any Iranian statute mandating in-country storage of user data (not found in this pass; legal review advised).
- IDPay / Pay.ir official fee pages unreachable; their status relies on secondary sources.
