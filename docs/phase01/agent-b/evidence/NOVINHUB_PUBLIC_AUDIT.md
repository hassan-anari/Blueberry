# NovinHub (نوین‌هاب) — public-source competitor audit

- Subject: https://novinhub.com/ — Iranian social media management SaaS (operator: شرکت دانش‌بنیان نوآفرینان مدیا گستر / Noavarinan Media Gostar, knowledge-based company)
- Retrieval date: 2026-12-04 (all pages fetched that day with web_fetch / web_search; Persian translated by the researcher)
- Method: public marketing pages, public developer docs, public blog. **No sign-up, no login, no purchase, nothing private accessed.** Every status below is therefore "documented (public)" — nothing is verified against a live account.
- Unreachable pages: none. All requested pages loaded on the first attempt. The pricing page is `/prices` (linked from the site nav). Help-centre pages (`novinhub.com/help/...`) turned up in search, but no Instagram help page was opened beyond the search excerpts.
- Developer docs show "آخرین بروزرسانی: ۱۶ آبان ۱۴۰۵" (≈ 7 Nov 2026).

---

## 1. Plans and pricing (as shown on https://novinhub.com/prices)

Prices are listed in **thousand Toman (هزار تومان)**. The monthly/annual toggle states "۱۷٪ کمتر پرداخت کنید" (pay 17% less on annual).

| Plan | Monthly | Annual | Connectable pages/channels | Accounts with smart reply (automation) | Smart-reply volume / month | Users | Storage |
|---|---|---|---|---|---|---|---|
| پایه (Basic) | 999 thousand Toman | 9,999 thousand Toman | 5 | 1 | 10,000 replies | 1 main user | 2 GB |
| حرفه‌ای (Professional, "most popular") | 2,499 thousand Toman | 24,990 thousand Toman | 10 | 1 | Unlimited | 1 main + 1 teammate | 4 GB |
| پیشرفته (Advanced) | 6,999 thousand Toman | 69,990 thousand Toman | 25 | 3 | Unlimited | 1 main + 3 teammates "with defined access level" | 10 GB |
| Custom | By ticket ("درخواست پلن را بفرستید") | — | more | more | more | more | — |

All three plans, per the comparison table:
- No limit on follower count.
- Unlimited automation commands ("تعداد دستورات … نامحدود").
- Persian-calendar scheduling.
- Shared message/comment inbox.
- Instagram smart DM and comment.
- Form builder, quick menu and follow condition.
- Auto-delete of published posts.
- Lead/phone export.
- Hashtag suggestions.
- AI assistant.

Plan-specific rows:
- **"Publish post, story, reels and video":** Basic = "اصلی" (main/core), Pro and Advanced = "کامل" (full). The page does not say what "main" leaves out.
- **"API و منابع توسعه‌دهندگان":** a mark appears in all three columns, and Advanced adds "۲۰ هزار درخواست ماهانه" (20,000 requests/month). The icons render as glyphs in the fetched text, so whether Basic and Pro include the API is **ambiguous**.

Other pricing notes:
- Smart DM is activated after buying Basic, Pro or Advanced ("بعد از خرید یکی از اشتراک‌های پایه، حرفه‌ای یا پیشرفته، دایرکت هوشمند فعال می‌شود", /automation FAQ).
- The site has a "شروع رایگان" (start free) CTA, but no free-plan or trial terms were found.
- A smart-reply "active account" means an Instagram, Telegram or Facebook account with automation switched on (/prices FAQ).
- Teammates count against the plan's account quota and don't add slots.
- Scheduled posts stop publishing when the subscription lapses (/faq).

---

## 2. Instagram connection model (official API / Business account / Facebook Page / password)

| Claim | Source | Evidence (translated) |
|---|---|---|
| Official API, no password | https://novinhub.com/ | "اتصال امن … بدون نیاز به دریافت پسورد … اتصال از طریق API رسمی" — accounts connect by official methods, without collecting passwords. |
| Official API, no password (Instagram) | https://novinhub.com/automation | "افزودن اکانت از طریق API رسمی و مورد تایید اینستاگرام انجام می‌شود و نیازی به دریافت پسورد نیست"; FAQ: "نوین‌هاب ربات نیست … از طریق API رسمی و مورد تایید فیس‌بوک فعالیت می‌کند"; "آیا نیاز به یوزرنیم و پسورد اینستاگرام است؟ خیر". |
| Business account + Facebook Page required | https://novinhub.com/blog/review-account (2023-10-21) | "برای اتصال اکانت اینستاگرام … لازم است که پیج شما بیزنسی بوده و به صفحه فیسبوک متصل باشد" — the page must be a business account linked to a Facebook Page. Creator accounts are not mentioned. |
| Official = through Facebook; no password needed for publishing | https://novinhub.com/blog/آپدیت‌های-جدید-نوین-هاب-منتشر-شد/ (2021-02-20) | Claims to be the first Iranian SMM tool on the official Instagram API; "only connecting the Facebook account is enough"; no password needed to publish. |
| **Historical dual (official + unofficial) model** | https://novinhub.com/blog/what-is-an-api/ (2022-03-27) | "اتصال به اکانت‌ها تنها در شبکه اجتماعی اینستاگرام به دو شیوه رسمی و غیر رسمی صورت می‌گیرد". The official connection (via Facebook) gave single image, 1-minute video, analytics, comments and DM. For the rest, "از یک شبیه ساز استفاده کرده است که در قالب API غیر رسمی" (an emulator / unofficial API) provided story, album and IGTV, and "در این نوع اتصال شما باید یوزر نیم و پسورد اکانت خود را وارد کنید". The article adds that the emulator posts "from the same IP you logged in with". Its closing update says gallery moved to official publishing and "تنها برای انتشار استوری می‌بایست از اتصال غیر رسمی استفاده" — only stories still needed the unofficial connection. |
| Stories now via Meta API (implied) | https://novinhub.com/blog/زمان-بندی-استوری-اینستاگرام/ (Feb 2026) | Says reliable story scheduling uses tools "connected to the official Meta API" and lists NovinHub among them. It does not explicitly say NovinHub's own story publishing is official. |
| Unified official wording (2026) | https://novinhub.com/blog/best-instagram-smart-direct-novinhub-features/ (2026-11-20) | "نوین‌هاب اتصال اینستاگرام را از مسیر API رسمی انجام می‌دهد و … لازم نیست رمز اینستاگرام را در اختیار نوین‌هاب قرار دهید". |
| Connect flow redirects to Instagram login | https://novinhub.com/developers/ (Account connect) | `POST /account-connect` returns an `authorization_url` where the user "logs in to the social network and approves permissions"; Instagram only. Error code `webhook_subscription_failed` is consistent with Meta webhook subscription. |
| VPN needed to add accounts | https://novinhub.com/faq | "فقط در اضافه کردن اکانت‌ها نیاز به روشن بودن فیلترشکن است" — a VPN is needed only when adding accounts. |
| Re-login after a password change | https://novinhub.com/faq | "بعد از تغییر یوزرنیم و پسورد در شبکه‌های اجتماعی، نیاز به تغییر آنها در نوین‌هاب است؟ بله … مجددا با اطلاعات جدید وارد شوید" — re-enter the new credentials in NovinHub after changing them on the network, or scheduled content won't send. The answer is generic, not Instagram-specific. |
| API account object has re-login fields | https://novinhub.com/developers/ (Reference → Account) | Fields `login_required` ("needs re-login") and `relogin_reason`. |

---

## 3. Capability table

Platform keys: IG = Instagram, TG = Telegram, FB = Facebook, LI = LinkedIn, X = Twitter/X, YT = YouTube, TT = TikTok, PIN = Pinterest, TUM = Tumblr, APA = Aparat, BALE, EITAA, GAP, RUB = Rubika, SOR = Soroush.

"⚠ IG unclear" means the source does not state whether the capability applies to Instagram.

All rows are **documented (public)**; none is verified.

| # | Capability | Platforms | Plan restrictions / limits | Source URL | Evidence (short, translated) | Status |
|---|---|---|---|---|---|---|
| 1 | Supported networks overall | Network icons: TG, RUB, FB, X, LI, TUM, PIN, IG, YT, TT, APA, BALE, GAP, EITAA. The API also lists SOR. | Connectable pages: 5 / 10 / 25 by plan | https://novinhub.com/ ; https://novinhub.com/faq ; https://novinhub.com/developers/ | FAQ lists IG, TG, FB, LI, YT, PIN, TT, APA, TUM, BALE, EITAA, GAP (no Rubika or X). Homepage and /features add Rubika and X. The API `POST /account` has parameters for Bale, Eitaa, Gap, Soroush and Telegram. | documented (public) |
| 2 | Scheduled publishing (date/time) | Multi-network incl. IG, TG, LI, RUB, BALE, EITAA | All plans; Basic publishing marked "main" vs "full" | https://novinhub.com/publish | "محتوا را برای تاریخ و ساعت مشخص تنظیم کنید تا به صورت خودکار منتشر شود" | documented (public) |
| 3 | Content types: post/image, video, album (carousel), story, reels, file/document, text, poll | IG (post, album, story, reels); TG/RUB/EITAA/BALE (text, file, poll); others per network | As above | https://novinhub.com/publish ; https://novinhub.com/developers/ (POST /post `type`: text, image, album, video, document, story, poll) | "پست، ویدیو، آلبوم، استوری، ریلز و فایل را متناسب با ظرفیت هر شبکه منتشر کنید" | documented (public) |
| 4 | Instagram Story publishing & scheduling | IG | Not stated | https://novinhub.com/developers/ (changelog "انتشار استوری اینستاگرام"); https://novinhub.com/blog/story-tricks/ (2021) | "می‌توانید استوری اینستاگرام را از طریق وب‌سرویس نوین‌هاب منتشر و زمان‌بندی کنید". See §5 on the 2022 unofficial-connection note. | documented (public) |
| 5 | Instagram Reels: cover image, audio name, user tags, share-to-feed, thumbnail second | IG (API param group "InstagramOfficial") | Not stated | https://novinhub.com/developers/ (POST /post → InstagramOfficial params `reels`, `audio_name`, `video_cover`, `reels_tags`, `reels_sharetofeed`, `thumbnail_second`) | Changelog: "اضافه کردن کاور ویدیو های ریلز اینستاگرام" | documented (public) |
| 6 | Carousel / album | IG (album); other networks | Not stated | https://novinhub.com/developers/ (`type=album`); https://novinhub.com/blog/what-is-an-api/ | 2022 blog: "اضافه شدن گالری به انتشار رسمی" — gallery moved to the official connection | documented (public) |
| 7 | First comment on post | IG (InstagramOfficial param `first_comment`) | Not stated | https://novinhub.com/developers/ ; https://novinhub.com/blog/وبسرویس-و-مستندات-توسعه-دهندگان-به/ (2023-08-21) | "کامنت اول پست‌های اینستاگرام: در زمان ثبت پست … کامنت اول پست را تعریف و منتشر کنید". Only "posts" are mentioned; first comment on **stories** is not documented. | documented (public) |
| 8 | Scheduled / auto deletion after publish | Rubika page explicit; ⚠ IG unclear (generic) | All plans ("حذف خودکار پست منتشر شده: فعال") | https://novinhub.com/publish ; https://novinhub.com/rubika ; https://novinhub.com/prices ; https://novinhub.com/developers/ (`auto_delete`: hour max 47 + account_ids) | "حذف خودکار را همزمان با انتشار برنامه‌ریزی کنید"; API: "پست پس از انتشار، بعد از ساعت مشخص شده … حذف می‌شود (حداکثر 47)" — deleted after N hours, max 47. No page says which networks support it. | documented (public) |
| 9 | Recurring / repeating posts | Generic; Rubika explicit; ⚠ IG unclear | Not stated | https://novinhub.com/ ; https://novinhub.com/publish ; https://novinhub.com/rubika | "محتواهای دوره‌ای در بازه‌های مشخص دوباره منتشر می‌شوند". No recurrence parameter appears in the public API `POST /post`. | documented (public) |
| 10 | Persian (Jalali) content calendar with national/international occasions | All | All plans | https://novinhub.com/ ; https://novinhub.com/prices | "مناسبت‌های ملی و بین‌المللی کنار پست‌های زمان‌بندی‌شده نمایش داده می‌شوند" | documented (public) |
| 11 | Drafts, team publish queue, retry/cancel | All | Not stated | https://novinhub.com/publish ; https://novinhub.com/developers/ (`GET /post/draft`, `PUT /post/:id/retry`, `/cancel`) | "صف انتشار تیمی" (team publishing queue) | documented (public) |
| 12 | Edit after publish | TG and IG (API) | Not stated | https://novinhub.com/developers/ (`POST /post/:postGroupId/edit`) | "در حال حاضر ویرایش برای شبکه‌های Telegram و Instagram پشتیبانی می‌شود". Which IG fields can be edited is not stated. | documented (public) |
| 13 | Location tag, photo user-tags, hashtags on publish | IG implied (location/people search use account_ids) | Not stated | https://novinhub.com/developers/ (`location`, `photo_tags` with `id = pk` from people search, `hashtag`; `POST /search/location`, `/search/people`, `/search/hashtag`) | `photo_tags`: "مقدار id برابر با pk از بخش جستجوی کاربر" | documented (public) |
| 14 | Hashtag suggestions | All | All plans | https://novinhub.com/publish ; https://novinhub.com/prices | "پیشنهاد هشتگ" | documented (public) |
| 15 | Per-network custom captions | Multi | Not stated | https://novinhub.com/developers/ (`custom_captions`) | Custom caption per network | documented (public) |
| 16 | Network-specific publish options | TG (glass buttons, pin, signature), EITAA (pin, signature), BALE/GAP (signature), X (threads), TT (privacy, duet/stitch/comment off), YT (title/category/privacy), APA (title/category/cover), LI (video title), PIN (title/URL) | Not stated | https://novinhub.com/developers/ ; https://novinhub.com/eitaa ; https://novinhub.com/bale | Telegram `telegram_buttons` "title:link"; `eitaa_pin_message` | documented (public) |
| 17 | Fetch live list of an account's posts | IG only | Not stated | https://novinhub.com/developers/ (`GET /account/:id/fetch-posts`) | "در حال حاضر این قابلیت برای اکانت های اینستاگرام وجود دارد" | documented (public) |
| 18 | Smart DM: keyword auto-reply to DMs | IG (also TG, FB per /automations) | Basic: 1 automation account, 10k replies/mo; Pro: 1 account, unlimited; Adv: 3 accounts, unlimited | https://novinhub.com/automation ; https://novinhub.com/prices ; https://novinhub.com/developers/ (`condition` join OR/AND/ANY, type EQUAL/INCLUDE) | "هر زمان که کلمه یا عبارت مشخص شده دریافت شد فورا یک پاسخ آماده … ارسال می‌شود" | documented (public) |
| 19 | Comment-to-DM (private reply), including **Live** comments | IG | Same automation quotas | https://novinhub.com/automation ; https://novinhub.com/blog/best-instagram-smart-direct-novinhub-features/ ; API `POST /conversation/comment/:commentId/reply` | "به کامنت‌های کاربران زیر پست‌ها یا در لایو اینستاگرام در دایرکت پاسخ می‌دهد" | documented (public) |
| 20 | Public reply to comment after DM ("comment in comment") | IG | Same | https://novinhub.com/automation (marked "جدید") ; API `comments` array on response | "بعد از ارسال پیام پاسخ در دایرکت، به کامنت مخاطب هم در بخش کامنت‌ها جواب داده می‌شود" | documented (public) |
| 21 | Per-post command / next post only | IG ("post or reels") | Same | https://novinhub.com/automation ; API `next_post` | "کلمه یا عبارت فقط در کامنت‌های همان پست یا پست آینده (پست بعدی) فعال باشد" | documented (public) |
| 22 | Follow condition (follow-gate) | IG; Telegram equivalent = forced channel membership | All plans | https://novinhub.com/automation ; https://novinhub.com/faq ; API `user_should_follow_business_text/_button`; `GET /social-user/:id` → `is_user_follow_business` | "محتوای شما … زمانی ارسال می‌شود که مخاطب پیج شما را حتما فالو کرده باشد". The 2026 blog says the follow condition must be on to put several replies in one command. | documented (public) |
| 23 | Reminder / follow-up message | IG, TG, FB | All plans | https://novinhub.com/automation ; API `reminder_message_ids`, `reminder_after` (hours) | "ارسال پیام‌های جدیدی در ساعت مشخص شده برای کاربر" | documented (public) |
| 24 | Rich replies: image, long voice, product, buttons | IG; TG (photo, voice, product card, file, button) | — | https://novinhub.com/automation ; API message `type` text/button/media/products | Voice length conflicts: "ویس طولانی (تا ۲۰ دقیقه)" in one section, "وویس تا ۱۵ دقیقه" in another (see §6) | documented (public) |
| 25 | Quick replies & buttons (URL / postback) | IG (DM), TG | — | https://novinhub.com/developers/ (`quick_replies`, `buttons`; conversation reply `buttons` url/postback; postback payload delivered via webhook) | "امکان ارسال اسلایدر و دکمه های اینستاگرام در مکالمه" | documented (public) |
| 26 | Product showcase / generic-template carousel in DM | IG; TG "different display" | — | https://novinhub.com/automation ; API `/automation/:id/product`, conversation `generics` | "به صورت ویترین (اسلایدر) مشابه یک فروشگاه اینترنتی در دایرکت" | documented (public) |
| 27 | FAQ buttons (ice-breakers style) | IG | Max 4 questions (API) | https://novinhub.com/automation ; API `/automation/:id/question` | "حداکثر چهار سوال پر تکرار"; shown "to new users" | documented (public) |
| 28 | Persistent ("quick"/"fixed") menu | IG | All plans | https://novinhub.com/automation ; API `/automation/:id/menu` (item types message/link/form) | "یک منو به بالای گوشه سمت راست بخش گفتگوی دایرکت اضافه می‌شود" | documented (public) |
| 29 | Form builder in DM (survey, order, quiz) with Excel export | IG, TG | All plans | https://novinhub.com/automation ; https://novinhub.com/telegram-automation ; API `/automation/:id/form` (start/cancel commands, ordered questions) | "فرم‌های مختلفی برای جمع‌آوری اطلاعات، نظرسنجی، ثبت سفارش، آزمون" | documented (public) |
| 30 | Phone OTP verification in forms via SMS gateways (Kavenegar, MeliPayamak, FarazSMS, SMS.ir) | IG/TG automation forms | SMS costs may be separate | https://novinhub.com/integrations ; 2026 blog | "تایید شماره موبایل را در فرم‌های پاسخ هوشمند با ارسال کد پیامکی" | documented (public) |
| 31 | CRM push (Didar, Asanito) | Automation forms | — | https://novinhub.com/integrations | "لیدهای فرم‌ها و پاسخ هوشمند را به CRM دیدار بفرستید" | documented (public) |
| 32 | Lead / phone-number export | IG DM | All plans | https://novinhub.com/automation ; API `GET /accounts/:id/leeds`; webhook `leed_created` | "همه شماره‌هایی که در دایرکت اینستاگرام دریافت می‌کنید … اکسل" | documented (public) |
| 33 | Auto-like incoming DMs | IG | — | API `react_to_direct`; `PUT /conversation/message/:id/reaction` (only `like`) | Changelog: "لایک پیام های دایرکت" | documented (public) |
| 34 | Unified DM inbox | FB, IG, X | All plans | https://novinhub.com/inbox | "پیام‌ها و دایرکت‌های فیس‌بوک، اینستاگرام و ایکس / توییتر را در یک صندوق مشترک" | documented (public) |
| 35 | Unified comment inbox (reply, seen/unseen, filter, Excel export, giveaway draw via export) | IG, FB, LI | All plans | https://novinhub.com/comments ; https://novinhub.com/faq | "کامنت‌های اینستاگرام، فیس‌بوک و لینکدین را در یک صندوق مشترک" | documented (public) |
| 36 | Comment actions via API: list, replies, reply, like, tag, delete | Per network; ⚠ like/delete IG-applicability unclear | — | https://novinhub.com/developers/ | `PUT /comment/:id/like`, `DELETE /comment/:id` | documented (public) |
| 37 | Labels/tags for comments, conversations, post groups | All | — | https://novinhub.com/ ; API `/comment-tag`, `/conversation-tag`, `/post-group-tag` | "محتوا، کامنت و دایرکت با برچسب‌های مشخص دسته‌بندی می‌شوند" | documented (public) |
| 38 | Contact profile enrichment (phone, email, company, job, location on a social user) | IG (social-user read is IG-only) | — | API `GET/POST /social-user/:id` | "تنها شبکه اجتماعی که قابلیت دریافت اطلاعات کاربر را دارد فقط اینستاگرام" | documented (public) |
| 39 | Team members, roles, per-account access restrictions | All | Basic 0, Pro 1, Adv 3 teammates | https://novinhub.com/teammate ; https://novinhub.com/prices ; https://novinhub.com/faq | "مدیر تیم می‌تواند دسترسی اکانت‌ها و بخش‌های مختلف را برای هم‌تیمی‌ها محدود کند" | documented (public) |
| 40 | Reports / analytics (engagement, follower growth, content views, period comparison, export) | Generic; ⚠ per-network coverage not listed | Not stated | https://novinhub.com/analyze ; https://novinhub.com/blog/instagram-analytics (2020: follower growth charts) | "لایک، کامنت، بازدید و نرخ تعامل … روند رشد دنبال‌کننده‌ها" | documented (public) |
| 41 | AI assistant (captions, rewrite, hashtags, reply suggestions, multilingual) + ChatGPT integration | All | All plans | https://novinhub.com/ai-assistant ; https://novinhub.com/integrations | "نوشتن کپشن … پیشنهاد پاسخ … متن چندزبانه" | documented (public) |
| 42 | File/media integrations (Google Drive, Dropbox, OneDrive, image editor, Bit.ly; GIPHY "coming soon") | All | Storage 2/4/10 GB | https://novinhub.com/integrations | — | documented (public) |
| 43 | Telegram smart reply (keyword, forced channel membership, forms, reminders, product display) | TG | Counts toward automation quota | https://novinhub.com/telegram-automation | "عضویت اجباری در کانال" (forced channel membership) | documented (public) |
| 44 | Facebook smart reply | FB | Same | https://novinhub.com/automations | "پاسخ خودکار، پیام یادآوری و مسیر معرفی محصول" | documented (public) |
| 45 | Rubika channel management (schedule, signature, recurring, auto-delete, poll scheduling, drafts) | RUB | Not stated | https://novinhub.com/rubika | No automation or inbox claimed for Rubika | documented (public) |
| 46 | Bale channel management (schedule, signature, files, team) | BALE | — | https://novinhub.com/bale ; API Bale params (channel username, optional custom bot username/API key) | Publishing only; no automation claimed | documented (public) |
| 47 | Eitaa channel management (schedule, pin, signature) | EITAA | — | https://novinhub.com/eitaa ; API Eitaa params (channel username + token) | Publishing only | documented (public) |
| 48 | Upload limit | All | 500 MB per file | https://novinhub.com/faq | "حداکثر حجم آپلود فایل … ۵۰۰ مگابایت"; IG video min. 600 px recommended | documented (public) |
| 49 | Public REST API + OAuth2 + webhooks | All | Advanced: 20,000 requests/month; others ambiguous | https://novinhub.com/developers/ ; https://novinhub.com/prices | See §4 | documented (public) |
| 50 | Mobile apps | — | — | https://novinhub.com/apps (linked in nav; **not fetched**) | — | not checked |

---

## 4. Developer API endpoints (https://novinhub.com/developers/)

**Base URLs**
- Personal token: `https://api.novinhub.com/token/v2`, with header `Authorization: Bearer {token}`. The token comes from app.novinhub.com/user/security.
- OAuth2: `https://api.novinhub.com/v2`, with `access_token` as a query parameter. OAuth clients are requested through app.novinhub.com/clients and arranged with NovinHub.

**Request and response conventions**
- REST; inputs as multipart or JSON.
- `with=` field expansion, including nested `parent(child)`.
- Page pagination and cursor (after/before) pagination.
- Errors: 400, 401, 403, 404, 429 (rate limit), 500, with a `trace_id`.

**Token lifetimes**
- Access token: 1 month.
- Refresh token: 1 year.
- Auth code: 30 s.

**OAuth endpoints**
| Method | Path | Purpose |
|---|---|---|
| GET | `/oauth/authorize` (at `https://api.novinhub.com/web/v2/oauth/authorize`) | Redirect user; `response_type` code or token; client_id, scope, state, redirect_uri |
| POST | `/oauth/token` | Exchange auth code (`grant_type=authorization_code`) |
| POST | `/oauth/token` | Refresh (`grant_type=refresh_token`) |

**Webhooks**
- JSON `{type, user_id, payload}` is POSTed to the `webhook_url` registered with the client_id.
- The receiver must return 200 within 3 s. Failed deliveries are retried; repeated failures suspend the app.
- Event types:
  - `message_created` — new DM.
  - `comment_created` — new comment.
  - `autoform_completed` — DM form completed.
  - `leed_created` — phone number detected in a message.
  - `revalidate` — webhook re-authentication after deactivation.
- Postback button payloads also arrive by webhook, in the message `attachment` field.

**Accounts**
| Method | Path | Purpose |
|---|---|---|
| GET | `/account` | List accounts (`with=meta`) |
| POST | `/account` | Add account (`type`; params for Bale, Eitaa, Gap, Soroush, Telegram; may return RedirectResponse for OAuth networks) |
| POST | `/account-connect` | OAuth apps: start an Instagram connect. Returns `authorization_url` (10-min validity). Limits: 30 req/min, max 20 pending per user/app. **Instagram only.** |
| GET | `/account-connect/:connectionId` | Connect status (pending/processing/connected/cancelled/failed/expired; errors incl. `webhook_subscription_failed`, `account_limit_reached`) |
| GET | `/account/:accountId` | Account details |
| PUT | `/account/:accountId` | Update / re-auth account |
| DELETE | `/account/:accountId` | Remove account |

**Account groups** — `GET /account-group`, `POST /account-group`, `GET /account-group/:id`, `PUT /account-group/:id`, `DELETE /account-group/:id`. Used to group accounts for quick selection when publishing.

**Captions (saved captions)** — `GET /caption`, `POST /caption`, `GET /caption/:id`, `PUT /caption/:id`, `DELETE /caption/:id`.

**Comments**
| Method | Path | Purpose |
|---|---|---|
| GET | `/comment` (`after`/`before` filters) | List comments |
| GET | `/comment/:commentId` | Comment detail |
| GET | `/comment/:commentId/replies` | Replies |
| POST | `/comment/:commentId/reply` | Reply publicly |
| PUT | `/comment/:commentId/like` | Like comment |
| POST | `/comment/:commentId/tag` | Set comment tags |
| DELETE | `/comment/:commentId` | Delete comment |

**Comment tags** — `GET /comment-tag`, `POST /comment-tag`, `GET /comment-tag/:id`, `POST /comment-tag/:id` (update; the docs use POST, not PUT), `DELETE /comment-tag/:id`.

**Conversations (inbox)**
| Method | Path | Purpose |
|---|---|---|
| GET | `/conversation` (`after`/`before`) | List conversations |
| GET | `/conversation/:conversationId` | Conversation detail |
| GET | `/conversation/:conversationId/messages` | Messages |
| GET | `/conversation/message/:messageId` | Single message (types: text, media, share, mention_story, reply_story, unsupported) |
| POST | `/conversation/:conversationId/reply` | Send DM (`content`, `attachment`, `generics` slider, `buttons` url/postback) |
| PUT | `/conversation/message/:messageId/reaction` | React (only `like`) |
| PUT | `/conversation/:conversationId/tag` | Set conversation tags |
| POST | `/conversation/comment/:commentId/reply` | Private reply to an Instagram comment, in DM (with buttons/attachment) |

**Conversation tags** — `GET /conversation-tag`, `POST /conversation-tag`, `GET /conversation-tag/:id`, `POST /conversation-tag/:id` (update), `DELETE /conversation-tag/:id`.

**Files** — `GET /file`, `POST /file` (multipart upload), `GET /file/:id`, `DELETE /file/:id`.

**Smart DM automation**
| Method | Path | Purpose |
|---|---|---|
| GET / POST | `/automation/:accountId/message` | List / create reusable reply messages (type text/button/media/products; quick_replies, buttons, file_id, product_ids) |
| PUT / DELETE | `/automation/:accountId/message/:messageId` | Update / delete message |
| GET / POST | `/automation/:accountId/menu` | Get / set persistent menu (items: message, link, form) |
| GET / POST | `/automation/:accountId/question` | Get / set FAQ (max 4) |
| GET / POST | `/automation/:accountId/product` | List / create product cards (title, subtitle, image, buttons) |
| GET / PUT / DELETE | `/automation/:accountId/product/:productId` | Product detail / update / delete |
| GET / POST | `/automation/:accountId/response` | List / create auto-response rules (`direct`, `comment`, `condition`, `message_ids`, follow-gate text/button, `react_to_direct`, `reminder_message_ids`, `reminder_after` hours, `next_post`, `comments` public replies) |
| GET / PUT / DELETE | `/automation/:accountId/response/:responseId` | Rule detail / update / delete |
| POST | `/automation/:accountId/response/:responseId/export` | Email an export of a rule's results |
| GET / POST | `/automation/:accountId/form` | List / create DM forms (start/cancel command, cancel/end message, ordered questions) |
| GET | `/automation/:accountId/form/:formId?with=autoFormMessages(buttons)` | Form detail |
| GET | `/automation/:accountId/form/:formId/response?with=socialUser,messages(socialUser)` | Form submissions |
| PUT | `/automation/:accountId/form/:formId/status` | Enable/disable form |
| PUT / DELETE | `/automation/:accountId/form/:formId` | Update / delete form |
| GET | `/accounts/:accountId/leeds` (`type=number`, date_from/to, search) | Phone-number leads (note plural `accounts`, and the spelling "leeds") |

**Posts / publishing**
| Method | Path | Purpose |
|---|---|---|
| GET | `/post` (account_ids, order, publish_from/to) | List post groups |
| POST | `/post` | Create/schedule post (see params in §3 rows 3–16; `auto_delete` ≤47 h; InstagramOfficial: reels, audio_name, video_cover, first_comment, reels_tags, reels_sharetofeed, thumbnail_second) |
| GET | `/post/group/:postGroupId` | Post group detail |
| GET | `/post/:postId` | Single post |
| POST | `/post/:postGroupId` | Update scheduled post |
| POST | `/post/:postGroupId/edit` | Edit after publish (Telegram, Instagram) |
| PUT | `/post/:postGroupId/retry` | Retry failed |
| PUT | `/post/:postGroupId/cancel` | Cancel |
| DELETE | `/post/:postGroupId` | Delete post group |
| GET | `/post/draft` | Drafts |
| GET | `/account/:accountId/fetch-posts?after=` | Live list of the network's posts (Instagram only) |

**Post-group tags** — `GET /post-group-tag`, `POST /post-group-tag`, `GET /post-group-tag/:id`, `POST /post-group-tag/:id` (update), `DELETE /post-group-tag/:id`.

**Social user / assets / search**
| Method | Path | Purpose |
|---|---|---|
| GET | `/social-user/:socialUserId?account_id=` | IG user profile: name, username, profile_pic, `is_user_follow_business` (Instagram only) |
| POST | `/social-user/:socialUserId` | Store CRM fields on the contact (number, email, company, job, location) |
| GET | `/social-asset?i={encoded URL}` | Proxy/fetch a social media asset by URL |
| POST | `/search/location` | Location search (query, account_ids) |
| POST | `/search/people` | People search (returns `pk` used in photo_tags) |
| POST | `/search/hashtag` | Similar-hashtag search |

**Other**
- The Reference section lists further objects not tied to an endpoint shown above: `GenerateImage`, `Department`, `StorageInfo`, `User`.
- No public endpoints were found for analytics/reports, team members, recurring posts or the AI assistant.

---

## 5. Features that may rely on non-official Instagram access (factual notes, no accusation)

These are observations from NovinHub's own public pages, set against general knowledge of Meta's Instagram Platform. Meta behaviour is from the researcher's knowledge and was **not** re-checked against current Meta docs in this run. Confirm before the feasibility report relies on it.

1. **Historical emulator / password connection (NovinHub's own statement).**
   - The 2022 blog (https://novinhub.com/blog/what-is-an-api/) says Instagram had an official and an **unofficial** connection.
   - The unofficial one used "a simulator", required Instagram username+password, and posted "from the same IP you logged in with".
   - It provided story, album and IGTV. After gallery moved to official publishing, "only story publishing" still needed it.
   - Current 2026 marketing says official API only and no password. No public page says when, or whether, the unofficial path was retired.
2. **Stories.** In 2022 they needed the unofficial connection, per item 1. Current docs list `story` as a post type and a changelog entry for Instagram story publishing. The public docs do not show whether story publishing now runs on the official API.
3. **Scheduled deletion (`auto_delete`, ≤47 h).** To the researcher's knowledge, Meta's Instagram API has not offered a delete-media operation for published feed posts or reels. If true, auto-delete for Instagram would need another mechanism. NovinHub's pages never say auto-delete applies to Instagram (Rubika is the explicit example), so this may be non-Instagram only.
4. **Edit after publish (Instagram).** The docs say post-publish edit works for Instagram and take caption/media/type inputs. To the researcher's knowledge, the official API does not allow editing a published post's caption or media. Exactly which fields are editable on Instagram is not stated.
5. **People search returning `pk`, used for photo user-tags.** `pk` is the identifier used by Instagram's private/mobile API. The official user-tag field on media takes usernames. Location search and "similar hashtag" search likewise have no direct official Instagram Graph counterpart, to the researcher's knowledge.
6. **Comment like (`PUT /comment/:id/like`).** The official Instagram comment API, to the researcher's knowledge, offers reply/hide/delete but not "like". The endpoint may be meant for other networks (e.g. Facebook). Platform scope is not stated.
7. **Follow-check (`is_user_follow_business`).** This field name matches a field in Meta's official Instagram Messaging user-profile API, so the follow-gate is **consistent with official access**. It is listed here only because the brief asked about follow-status checks.
8. **First comment.** It is documented only for posts (`first_comment` under the "InstagramOfficial" params). Commenting on one's own media is an official capability. **No first comment on stories** is documented anywhere.
9. **Signals that some networks are still connected with credentials.**
   - FAQ: re-enter username/password in NovinHub after changing them on the network.
   - The Account object has `login_required` / `relogin_reason`.
   - The API param group is named "InstagramOfficial", which implies a non-official Instagram type existed at some point.
   - None of these is stated to apply to Instagram today.

---

## 6. Ambiguities and contradictions

1. **Password vs no password.** Current marketing says "no password, official API". The 2022 blog describes an unofficial username/password emulator. The FAQ says to re-enter username/password after changing them. It is unclear whether any credential-based Instagram path remains.
2. **Account type requirement.** The 2023 blog requires a *business* account linked to a *Facebook Page*. The 2021 blog says only connecting Facebook is needed. The 2026 marketing and the API's OAuth "Instagram login" flow mention no Page. Creator accounts are never mentioned. Meta now also offers Instagram Login without a Page; which flow NovinHub uses today is not stated.
3. **Voice-note length in DM replies.** The /automation page says up to 20 minutes in one section and up to 15 minutes in another.
4. **Network list.** The FAQ lists 12 networks (no Rubika, no X). The homepage and /features show 14 icons including Rubika and X. The 2022 blog says 13. The API also includes Soroush.
5. **Inbox scope.** /inbox names FB, IG and X. Comment inbox scope is IG, FB and LI. Smart reply covers IG, TG and FB. It is unclear whether Telegram DMs appear in the shared inbox.
6. **Plan differences.** Basic publishing is "اصلی" (main) vs "کامل" (full), undefined. API access per plan is ambiguous; only Advanced is shown with a quota of 20k requests/month. Analytics and reports do not appear in the pricing table.
7. **Auto-delete and recurring posts.** Both are promoted generically and in the pricing table, but no page says they apply to Instagram. Recurrence has no API parameter.
8. **Story publishing mechanism.** The 2022 blog says unofficial-only. The 2026 blog implies official Meta API. It is not stated which applies now.
9. **"Free start".** The signup CTA reads "شروع رایگان", but no free tier or trial terms are shown, and smart DM activates only after a paid plan.
10. **API path inconsistencies.** Leads use `/accounts/...` (plural) while everything else uses `/account/...`. Tag updates use POST rather than PUT. Locations/people/hashtags are all described as "similar hashtag search" (copy-paste errors in the docs).
11. **Pricing units.** The figures are in "هزار تومان" (thousand Toman), so Basic monthly = 999,000 Toman. The annual Pro/Advanced figures (24,990 / 69,990) use a different rounding from Basic (9,999).

---

## 7. Sources consulted (all retrieved 2026-12-04)

**Product pages**
- https://novinhub.com/
- https://novinhub.com/features
- https://novinhub.com/publish
- https://novinhub.com/automation
- https://novinhub.com/automations
- https://novinhub.com/telegram-automation
- https://novinhub.com/comments
- https://novinhub.com/inbox
- https://novinhub.com/teammate
- https://novinhub.com/ai-assistant
- https://novinhub.com/analyze
- https://novinhub.com/integrations
- https://novinhub.com/instagram
- https://novinhub.com/rubika
- https://novinhub.com/bale
- https://novinhub.com/eitaa
- https://novinhub.com/prices
- https://novinhub.com/faq
- https://novinhub.com/developers/

**Blog**
- https://novinhub.com/blog/what-is-an-api/ (2022-03-27)
- https://novinhub.com/blog/review-account (2023-10-21)
- https://novinhub.com/blog/best-instagram-smart-direct-novinhub-features/ (2026-11-20)
- https://novinhub.com/blog/زمان-بندی-استوری-اینستاگرام/ (Feb 2026)

**Search excerpts only (pages not opened)**
- 2021-02-20 official-API announcement
- 2023-08-21 API update (first comment and story)
- 2021 story-tricks blog
- 2020 analytics blog
- 2026-09-27 smart-direct guide

**Not fetched**
- /apps
- /linkedin, /telegram, /facebook network pages
- /privacy, /terms
- help-centre Instagram pages
