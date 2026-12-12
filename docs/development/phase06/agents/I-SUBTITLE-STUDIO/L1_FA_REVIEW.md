# PH06-SS-I01 — SS-09 L1 disclosure: Persian text for owner language review

Status: **PENDING OWNER / PERSIAN-SPEAKER REVIEW** (SS-09 requires a reviewed FA text). The strings below are what the
engineering build shows; changing them is a catalog-only edit (`assets/i18n/fa.json`, keys `ss.l1.title`, `ss.l1.text`),
no code change and no re-test of behaviour beyond the screenshots.

Where it is shown: Editor (Studio page, under the transcript) and Export (SUB-04, beside the SRT row), in EN and FA
(suite U090, U092, U094; screenshots SS16_export_*, SS20_studio_*, SS21_export_*, Win32 `SS-WIN_*`).

| Key | EN (frozen text, SUBTITLE_STUDIO_TRACKING.md SS-09) | FA (as shipped in this build) | Literal back-translation of the FA |
|---|---|---|---|
| `ss.l1.title` | SRT keeps plain text only | SRT فقط متن ساده را نگه می‌دارد | SRT keeps only plain text |
| `ss.l1.text` | SRT keeps plain text only. Styling tags such as <b> are removed when an SRT file is imported, so formatting does not survive an SRT round trip. Use ASS to keep styling. | SRT فقط متن ساده را نگه می‌دارد. برچسب‌های قالب‌بندی مانند <b> هنگام وارد کردن فایل SRT حذف می‌شوند، بنابراین قالب‌بندی در رفت‌وبرگشت SRT حفظ نمی‌شود. برای حفظ قالب‌بندی از ASS استفاده کنید. | SRT keeps only plain text. Formatting tags such as <b> are removed when importing an SRT file, therefore formatting is not preserved in an SRT round trip. To preserve formatting use ASS. |

Review points for the owner (finite):
1. "برچسب‌های قالب‌بندی" (formatting tags) vs "تگ‌های قالب‌بندی" — which term the product uses for markup.
2. "رفت‌وبرگشت" for "round trip" (export then re-import) — acceptable, or "خروجی گرفتن و وارد کردن دوباره".
3. "قالب‌بندی" (formatting) is also close to "قالب" (template) used elsewhere in the Studio; confirm no confusion.
4. Mixed-direction rendering: "SRT", "ASS" and "<b>" are Latin runs inside RTL text (bidi isolation by the shared text
   stack; no Studio-specific bidi change was made, so nothing is pending with Agent PR #67).

Related FA terminology already in the catalog (Issue #68 D1): Semantic Emphasis = «تأکید معنایی», Active Word =
«واژه‌ی در حال ادا», template accent parameter label = «رنگ تأکید» (from `bb.tpl.core` — package text, not Studio text).
Note for review: the template's own parameter label «رنگ تأکید» (accent colour) uses «تأکید», the same word as
Semantic Emphasis, while it controls the Active Word colour; the Studio shows its own label «واژه‌ی در حال ادا» for
that control. Changing the package label needs a new immutable `bb.tpl.core` version (not done here).
