/* Transferred unchanged from PR #8 tested source 9cceb5de spikes/subtitle_intelligence/src/fa_text.c (only the include
 * changed). subtitle@1 uses it for UTF-8 iteration and the template digit-shaping rule; the lexical classes never create
 * highlights or emphasis (those come only from the canonical document).
 * Persian text utilities: analysis keys, lexical classes, digit transforms, ZWNJ suggestions.
 * Word lists are small hand-written heuristics (documented in PERSIAN_SEMANTIC_EVALUATION.md), not a lexicon. */
#include "bbsc_legacy.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

void bbsi_seterr(bbsi_err *e, int code, const char *fmt, ...) {
    if (!e) return;
    e->code = code;
    va_list ap; va_start(ap, fmt); vsnprintf(e->msg, sizeof e->msg, fmt, ap); va_end(ap);
}

int bbsi_utf8_next(const char *s, uint32_t *cp) {
    const unsigned char *u = (const unsigned char *)s;
    if (u[0] < 0x80) { *cp = u[0]; return u[0] ? 1 : 0; }
    if ((u[0] & 0xE0) == 0xC0 && (u[1] & 0xC0) == 0x80) { *cp = ((uint32_t)(u[0] & 0x1F) << 6) | (u[1] & 0x3F); return 2; }
    if ((u[0] & 0xF0) == 0xE0 && (u[1] & 0xC0) == 0x80 && (u[2] & 0xC0) == 0x80) {
        *cp = ((uint32_t)(u[0] & 0x0F) << 12) | ((uint32_t)(u[1] & 0x3F) << 6) | (u[2] & 0x3F); return 3; }
    if ((u[0] & 0xF8) == 0xF0 && (u[1] & 0xC0) == 0x80 && (u[2] & 0xC0) == 0x80 && (u[3] & 0xC0) == 0x80) {
        *cp = ((uint32_t)(u[0] & 0x07) << 18) | ((uint32_t)(u[1] & 0x3F) << 12) | ((uint32_t)(u[2] & 0x3F) << 6) | (u[3] & 0x3F); return 4; }
    *cp = 0xFFFD; return 1;
}
static int put_cp(char *o, size_t cap, size_t *n, uint32_t c) {
    char b[4]; int k;
    if (c < 0x80) { b[0] = (char)c; k = 1; }
    else if (c < 0x800) { b[0] = (char)(0xC0 | (c >> 6)); b[1] = (char)(0x80 | (c & 0x3F)); k = 2; }
    else if (c < 0x10000) { b[0] = (char)(0xE0 | (c >> 12)); b[1] = (char)(0x80 | ((c >> 6) & 0x3F)); b[2] = (char)(0x80 | (c & 0x3F)); k = 3; }
    else { b[0] = (char)(0xF0 | (c >> 18)); b[1] = (char)(0x80 | ((c >> 12) & 0x3F)); b[2] = (char)(0x80 | ((c >> 6) & 0x3F)); b[3] = (char)(0x80 | (c & 0x3F)); k = 4; }
    if (*n + (size_t)k + 1 > cap) return -1;
    memcpy(o + *n, b, (size_t)k); *n += (size_t)k; o[*n] = 0; return 0;
}
int bbsi_utf8_len(const char *s) { int n = 0; uint32_t c; int k; while ((k = bbsi_utf8_next(s, &c)) > 0) { n++; s += k; } return n; }
int bbsi_is_rtl_cp(uint32_t c) { return (c >= 0x0590 && c <= 0x08FF) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFF); }

static int is_punct_cp(uint32_t c) {
    return c == '.' || c == ',' || c == '!' || c == '?' || c == ':' || c == ';' || c == '"' || c == '\'' || c == '(' || c == ')' ||
           c == '[' || c == ']' || c == 0x060C /* ، */ || c == 0x061B /* ؛ */ || c == 0x061F /* ؟ */ || c == 0x00AB || c == 0x00BB ||
           c == 0x2026 || c == 0x2013 || c == 0x2014 || c == 0x201C || c == 0x201D || c == 0x06D4;
}

void bbsi_fa_key(const char *w, char *out, size_t cap) {
    size_t n = 0; out[0] = 0;
    uint32_t cps[256]; int m = 0, k; uint32_t c;
    while ((k = bbsi_utf8_next(w, &c)) > 0 && m < 256) { cps[m++] = c; w += k; }
    int a = 0, b = m;
    while (a < b && is_punct_cp(cps[a])) a++;
    while (b > a && is_punct_cp(cps[b - 1])) b--;
    while (a < b && cps[a] == 0x200C) a++;
    while (b > a && cps[b - 1] == 0x200C) b--;
    for (int i = a; i < b; i++) {
        c = cps[i];
        if (c == 0x064A || c == 0x0649) c = 0x06CC;           /* Arabic yeh / alef maksura -> Persian yeh */
        else if (c == 0x0643) c = 0x06A9;                     /* Arabic kaf -> keheh */
        else if (c >= 0x06F0 && c <= 0x06F9) c = '0' + (c - 0x06F0);
        else if (c >= 0x0660 && c <= 0x0669) c = '0' + (c - 0x0660);
        else if (c == 0x066C) c = ',';
        else if (c == 0x066B) c = '.';
        else if (c == 0x0640 || (c >= 0x064B && c <= 0x0652) || c == 0x0670) continue; /* tatweel, harakat */
        else if (c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
        if (c == 0x200C && n > 0 && i > a && cps[i - 1] == 0x200C) continue;
        if (put_cp(out, cap, &n, c)) break;
    }
}

static int in_list(const char *k, const char *const *l) { for (; *l; l++) if (!strcmp(k, *l)) return 1; return 0; }
static int starts(const char *s, const char *p) { return !strncmp(s, p, strlen(p)); }

static const char *const FILLERS[] = {"خب", "ام", "اوم", "امم", "اممم", "اه", "آه", "اوه", "ایش", "یعنی", "دیگه", "حالا", "مثلا", "ببین",
    "ببینید", "راستش", "بابا", "آره", "خلاصه", "اینکه", "چیز", "همون", "یه‌جورایی", "uh", "um", 0};
static const char *const STOP[] = {"و", "در", "به", "از", "که", "این", "آن", "اون", "را", "رو", "با", "برای", "تا", "یا", "هم", "می", "اما",
    "ولی", "اگر", "اگه", "چون", "پس", "بر", "هر", "خود", "خودش", "ما", "من", "تو", "شما", "او", "آنها", "اونا", "است", "هست", "بود",
    "شد", "شده", "کرد", "کند", "کنید", "کنیم", "می‌کند", "می‌کنیم", "می‌شود", "می‌شه", "ها", "های", "نیز", "روی", "بین", "ای", "دارد",
    "دارند", "باید", "شود", "بودم", "هستم", "هستند", "است.", "یک", "یه", "همه‌ی", "همه", "وقتی", "اینکه", "چه", "آیا", "the", "a", "an",
    "of", "to", "and", "is", "in", "on", "for", "با", "بی", "تر", "شان", "مان", "تان", "ش", 0};
static const char *const NUMW[] = {"صفر", "یک", "یه", "دو", "سه", "چهار", "پنج", "شش", "شیش", "هفت", "هشت", "نه", "ده", "یازده", "دوازده",
    "سیزده", "چهارده", "پانزده", "پونزده", "شانزده", "هفده", "هجده", "هیجده", "نوزده", "بیست", "سی", "چهل", "پنجاه", "شصت", "هفتاد",
    "هشتاد", "نود", "صد", "یکصد", "دویست", "سیصد", "چهارصد", "پانصد", "ششصد", "هفتصد", "هشتصد", "نهصد", "هزار", "میلیون", "میلیارد",
    "نیم", "ربع", "اول", "دوم", "سوم", "چهارم", "پنجم", "سومی", "دومی", "اولین", "دومین", "سومین", "یک‌سوم", 0};
static const char *const CURR[] = {"تومان", "تومن", "ریال", "دلار", "یورو", "درهم", "پوند", "$", "€", "﷼", "usd", "eur", "قیمت", 0};
static const char *const PCT[] = {"درصد", "%", "٪", 0};
static const char *const TUNIT[] = {"ساعت", "دقیقه", "ثانیه", "روز", "هفته", "ماه", "سال", "ماهه", "ساله", "روزه", "ثانیه‌ی", "جلسه",
    "کیلو", "کیلومتر", "گرم", "لیتر", "لیتری", "اینچی", "اینچ", "گیگ", "ترابایت", "درجه", "درجه‌ی", "کاراکتر", "بار", "عدد", 0};
static const char *const QW[] = {"چرا", "چطور", "چطوری", "کجا", "کی", "چه", "چی", "چند", "چقدر", "آیا", "کدام", "کدوم", "چگونه", "سؤال",
    "سوال", "why", "how", "what", "where", 0};
static const char *const NEG[] = {"نه", "نیست", "نیستم", "نیستند", "نخیر", "هیچ", "بدون", "ندارد", "نداره", "نشد", "نکنید", "نکن", "no", "not", 0};
static const char *const CTA[] = {"کلیک", "دنبال", "فالو", "کامنت", "کامنت‌ها", "بفرستید", "ذخیره", "ذخیره‌اش", "ثبت‌نام", "بخرید", "خرید",
    "لایک", "سفارش", "دایرکت", "لینک", "بیو", "اشتراک", "تماس", "بنویسید", "ببینید", "بگیرید", "ببرید", "وارد", "روشن", 0};
static const char *const INTENS[] = {"خیلی", "بسیار", "واقعا", "اصلا", "کاملا", "فقط", "حتما", "دقیقا", "همین", "حالا", "هرگز", "همیشه", 0};
/* tiny gazetteer of very common Persian given names / surnames (heuristic only) */
static const char *const NAMES[] = {"علی", "محمد", "حسین", "رضا", "مریم", "زهرا", "فاطمه", "سارا", "نگار", "کامران", "پرویز", "فرزانه",
    "شهرام", "مهدی", "امیر", "نیما", "سعید", "مینا", "لیلا", "حافظ", "سعدی", "فردوسی", "مولوی", "رستم", "سهراب", "میرزاخانی", "احمدی",
    "رضایی", "صالحی", "قاسمی", "ناظری", "شیرازی", "تهران", "اصفهان", "شیراز", "یزد", "گیلان", "لاهیجان", "تبریز", "مشهد", "ولیعصر",
    "اینستاگرام", "آریزونا", "دانشگاه", 0};

uint32_t bbsi_fa_tags(const char *w) {
    char k[512]; bbsi_fa_key(w, k, sizeof k);
    uint32_t t = 0;
    size_t L = strlen(w);
    /* trailing punctuation of the raw token */
    if (L) {
        const char *e = w + L;
        const char *p = e;
        while (p > w) {
            const char *q = p - 1; while (q > w && ((unsigned char)*q & 0xC0) == 0x80) q--;
            uint32_t c; bbsi_utf8_next(q, &c);
            if (!is_punct_cp(c)) break;
            if (c == '.' || c == '!' || c == 0x2026 || c == 0x06D4) t |= BBSI_TAG_PUNCT_END;
            if (c == '?' || c == 0x061F) t |= BBSI_TAG_PUNCT_END | BBSI_TAG_ENDS_QUESTION;
            if (c == ',' || c == 0x060C || c == 0x061B || c == ';' || c == ':') t |= BBSI_TAG_PUNCT_COMMA;
            p = q;
        }
    }
    if (!k[0]) return t;
    int has_digit = 0, has_latin = 0, has_ar = 0, has_emoji = 0;
    { const char *s = k; uint32_t c; int n;
      while ((n = bbsi_utf8_next(s, &c)) > 0) {
          if (c >= '0' && c <= '9') has_digit = 1;
          else if ((c >= 'a' && c <= 'z')) has_latin = 1;
          else if (c >= 0x0600 && c <= 0x06FF) has_ar = 1;
          else if (c >= 0x1F300 || (c >= 0x2600 && c <= 0x27BF)) has_emoji = 1;
          s += n; } }
    if (has_digit) t |= BBSI_TAG_NUMBER;
    if (has_latin) t |= BBSI_TAG_LATIN;
    if (has_latin && has_ar) t |= BBSI_TAG_MIXED;
    if (has_emoji) t |= BBSI_TAG_EMOJI;
    if (in_list(k, FILLERS)) t |= BBSI_TAG_FILLER;
    if (in_list(k, STOP)) t |= BBSI_TAG_STOP;
    if (in_list(k, NUMW) || starts(k, "هزار") || starts(k, "میلیون")) t |= BBSI_TAG_NUMBER;
    if (in_list(k, CURR)) t |= BBSI_TAG_CURRENCY;
    if (in_list(k, PCT) || strchr(k, '%')) t |= BBSI_TAG_PERCENT;
    if (in_list(k, TUNIT)) t |= BBSI_TAG_TIME_UNIT;
    if (in_list(k, QW)) t |= BBSI_TAG_QUESTION;
    if (in_list(k, NEG) || starts(k, "نمی") || starts(k, "نمی‌")) t |= BBSI_TAG_NEGATION;
    if (in_list(k, CTA)) t |= BBSI_TAG_CTA;
    if (in_list(k, INTENS)) t |= BBSI_TAG_INTENSIFIER;
    if (in_list(k, NAMES)) t |= BBSI_TAG_NAME;
    if (has_latin && w[0] >= 'A' && w[0] <= 'Z') t |= BBSI_TAG_NAME;
    if (has_latin && has_digit) t &= ~BBSI_TAG_NUMBER, t |= BBSI_TAG_LATIN; /* BLUE20, 1080p, iOS18: code-like token */
    return t;
}

const char *bbsi_fa_tag_name(uint32_t b) {
    switch (b) {
    case BBSI_TAG_FILLER: return "filler"; case BBSI_TAG_STOP: return "function"; case BBSI_TAG_NUMBER: return "number";
    case BBSI_TAG_CURRENCY: return "currency"; case BBSI_TAG_PERCENT: return "percent"; case BBSI_TAG_LATIN: return "latin";
    case BBSI_TAG_NAME: return "name"; case BBSI_TAG_QUESTION: return "question_word"; case BBSI_TAG_NEGATION: return "negation";
    case BBSI_TAG_CTA: return "cta"; case BBSI_TAG_PUNCT_END: return "sentence_end"; case BBSI_TAG_PUNCT_COMMA: return "comma";
    case BBSI_TAG_PRICE: return "price"; case BBSI_TAG_TIME_UNIT: return "unit"; case BBSI_TAG_EMOJI: return "emoji";
    case BBSI_TAG_MIXED: return "mixed_script"; case BBSI_TAG_ENDS_QUESTION: return "question_end"; case BBSI_TAG_INTENSIFIER: return "intensifier";
    default: return "?";
    }
}

void bbsi_fa_digits(const char *in, char *out, size_t cap, int mode) {
    size_t n = 0; out[0] = 0; uint32_t c; int k;
    while ((k = bbsi_utf8_next(in, &c)) > 0) {
        if (mode == 1 && c >= '0' && c <= '9') c = 0x06F0 + (c - '0');
        else if (mode == 1 && (c >= 0x0660 && c <= 0x0669)) c = 0x06F0 + (c - 0x0660);
        else if (mode == 2 && c >= 0x06F0 && c <= 0x06F9) c = '0' + (c - 0x06F0);
        else if (mode == 2 && c >= 0x0660 && c <= 0x0669) c = '0' + (c - 0x0660);
        if (put_cp(out, cap, &n, c)) break;
        in += k;
    }
}

int bbsi_fa_zwnj_suggest(const char *w, const char *next, char *out, size_t cap) {
    char a[256], b[256]; bbsi_fa_key(w, a, sizeof a); bbsi_fa_key(next ? next : "", b, sizeof b);
    static const char *const suffix[] = {"ها", "های", "هایی", "هایم", "هایش", "تر", "ترین", "ام", "ای", "اید", "اند", 0};
    if (!b[0]) return 0;
    if (!strcmp(a, "می") || !strcmp(a, "نمی") || in_list(b, suffix)) {
        snprintf(out, cap, "%s\xE2\x80\x8C%s", w, next);
        return 1;
    }
    return 0;
}

/* digit display policy shared by the compositor and the ASS export (01R-D continuation):
 * mode 1 (Persian) converts digits except inside tokens containing Latin letters (MP4, 1080p) and in numeric tokens
 * adjacent to a Latin word in the same phrase/line ("iOS 18", "iPhone 15"). */
static int has_ascii_letter(const char *w) { for (; w && *w; w++) if ((*w >= 'A' && *w <= 'Z') || (*w >= 'a' && *w <= 'z')) return 1; return 0; }
void bbsi_fa_digits_ctx(const char *w, const char *prev, const char *next, char *out, size_t cap, int mode) {
    if (mode == 1) {
        int keep = has_ascii_letter(w);
        if (!keep && (bbsi_fa_tags(w) & BBSI_TAG_NUMBER) && ((prev && (bbsi_fa_tags(prev) & BBSI_TAG_LATIN)) || (next && (bbsi_fa_tags(next) & BBSI_TAG_LATIN)))) keep = 1;
        if (keep) mode = 0;
    }
    bbsi_fa_digits(w, out, cap, mode);
}
