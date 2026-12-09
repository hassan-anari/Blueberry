/* Persian text utilities for the Rules provider: UTF-8, analysis keys, lexical classes.
 * Recovered from PR #8 spikes/subtitle_intelligence/src/fa_text.c @ 62cd866b592a4f49ebb7b83bdc9583dce03d8d0a (word lists
 * and key normalisation unchanged; documented as small hand-written heuristics, not a lexicon), renamed for
 * engines/semantic, plus J2 additions: exclamation, ZWNJ, UTF-8 validation and seterr/strdup helpers.
 * The analysis key is used only for matching; the original word text is never modified. */
#include "bbsem_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void bbsem_seterr(bbsem_err *e, int code, const char *fmt, ...) {
    va_list ap;
    if (!e) return;
    e->code = code;
    va_start(ap, fmt); vsnprintf(e->msg, sizeof e->msg, fmt, ap); va_end(ap);
}
char *bbsem_strdup(const char *s) { size_t n; char *d; if (!s) s = ""; n = strlen(s); d = (char *)malloc(n + 1); if (d) memcpy(d, s, n + 1); return d; }

int bbsem_utf8_next(const char *s, uint32_t *cp) {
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
int bbsem_utf8_len(const char *s) { int n = 0; uint32_t c; int k; while ((k = bbsem_utf8_next(s, &c)) > 0) { n++; s += k; } return n; }

static int is_punct_cp(uint32_t c) {
    return c == '.' || c == ',' || c == '!' || c == '?' || c == ':' || c == ';' || c == '"' || c == '\'' || c == '(' || c == ')' ||
           c == '[' || c == ']' || c == 0x060C /* ، */ || c == 0x061B /* ؛ */ || c == 0x061F /* ؟ */ || c == 0x00AB || c == 0x00BB ||
           c == 0x2026 || c == 0x2013 || c == 0x2014 || c == 0x201C || c == 0x201D || c == 0x06D4;
}

void bbsem_fa_key(const char *w, char *out, size_t cap) {
    size_t n = 0; out[0] = 0;
    uint32_t cps[256]; int m = 0, k; uint32_t c;
    while ((k = bbsem_utf8_next(w, &c)) > 0 && m < 256) { cps[m++] = c; w += k; }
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

static uint32_t bbsem_fa_flags_raw(const char *w) {
    char k[512]; bbsem_fa_key(w, k, sizeof k);
    uint32_t t = 0;
    size_t L = strlen(w);
    /* trailing punctuation of the raw token */
    if (L) {
        const char *e = w + L;
        const char *p = e;
        while (p > w) {
            const char *q = p - 1; while (q > w && ((unsigned char)*q & 0xC0) == 0x80) q--;
            uint32_t c; bbsem_utf8_next(q, &c);
            if (!is_punct_cp(c)) break;
            if (c == '.' || c == '!' || c == 0x2026 || c == 0x06D4) t |= BBSEM_F_SENTENCE_END;
            if (c == '?' || c == 0x061F) t |= BBSEM_F_SENTENCE_END | BBSEM_F_QUESTION_END;
            if (c == ',' || c == 0x060C || c == 0x061B || c == ';' || c == ':') t |= BBSEM_F_COMMA;
            p = q;
        }
    }
    if (!k[0]) return t;
    int has_digit = 0, has_latin = 0, has_ar = 0, has_emoji = 0;
    { const char *s = k; uint32_t c; int n;
      while ((n = bbsem_utf8_next(s, &c)) > 0) {
          if (c >= '0' && c <= '9') has_digit = 1;
          else if ((c >= 'a' && c <= 'z')) has_latin = 1;
          else if (c >= 0x0600 && c <= 0x06FF) has_ar = 1;
          else if (c >= 0x1F300 || (c >= 0x2600 && c <= 0x27BF)) has_emoji = 1;
          s += n; } }
    if (has_digit) t |= BBSEM_F_NUMBER;
    if (has_latin) t |= BBSEM_F_LATIN;
    if (has_latin && has_ar) t |= BBSEM_F_MIXED_SCRIPT;
    if (has_emoji) t |= BBSEM_F_EMOJI;
    if (in_list(k, FILLERS)) t |= BBSEM_F_FILLER;
    if (in_list(k, STOP)) t |= BBSEM_F_FUNCTION;
    if (in_list(k, NUMW) || starts(k, "هزار") || starts(k, "میلیون")) t |= BBSEM_F_NUMBER;
    if (in_list(k, CURR)) t |= BBSEM_F_CURRENCY;
    if (in_list(k, PCT) || strchr(k, '%')) t |= BBSEM_F_PERCENT;
    if (in_list(k, TUNIT)) t |= BBSEM_F_UNIT;
    if (in_list(k, QW)) t |= BBSEM_F_QUESTION_WORD;
    if (in_list(k, NEG) || starts(k, "نمی") || starts(k, "نمی‌")) t |= BBSEM_F_NEGATION;
    if (in_list(k, CTA)) t |= BBSEM_F_CTA;
    if (in_list(k, INTENS)) t |= BBSEM_F_INTENSIFIER;
    if (in_list(k, NAMES)) t |= BBSEM_F_NAME;
    if (has_latin && w[0] >= 'A' && w[0] <= 'Z') t |= BBSEM_F_NAME;
    if (has_latin && has_digit) t &= ~BBSEM_F_NUMBER, t |= BBSEM_F_LATIN; /* BLUE20, 1080p, iOS18: code-like token */
    return t;
}


/* strict UTF-8 validation (no overlongs, no surrogates, <= U+10FFFF) */
int bbsem_utf8_valid(const char *s, size_t n) {
    const unsigned char *u = (const unsigned char *)s; size_t i = 0;
    while (i < n) {
        unsigned char c = u[i]; uint32_t cp; int k, j;
        if (c < 0x80) { if (!c) return 0; i++; continue; }
        if ((c & 0xE0) == 0xC0) { k = 1; cp = c & 0x1F; } else if ((c & 0xF0) == 0xE0) { k = 2; cp = c & 0x0F; }
        else if ((c & 0xF8) == 0xF0) { k = 3; cp = c & 0x07; } else return 0;
        for (j = 1; j <= k; j++) { if (i + (size_t)j >= n || (u[i + j] & 0xC0) != 0x80) return 0; cp = (cp << 6) | (u[i + j] & 0x3F); }
        if ((k == 1 && cp < 0x80) || (k == 2 && cp < 0x800) || (k == 3 && cp < 0x10000) || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 0;
        i += (size_t)k + 1;
    }
    return 1;
}

uint32_t bbsem_fa_flags(const char *w) {
    uint32_t t = bbsem_fa_flags_raw(w);
    const char *p = w; uint32_t c; int k;
    while ((k = bbsem_utf8_next(p, &c)) > 0) {
        if (c == '!') t |= BBSEM_F_EXCLAMATION;
        if (c == 0x200C) t |= BBSEM_F_ZWNJ;
        p += k;
    }
    return t;
}

const char *bbsem_flag_name(uint32_t b) {
    switch (b) {
    case BBSEM_F_FILLER: return "filler"; case BBSEM_F_FUNCTION: return "function"; case BBSEM_F_NUMBER: return "number";
    case BBSEM_F_CURRENCY: return "currency"; case BBSEM_F_PERCENT: return "percent"; case BBSEM_F_LATIN: return "latin";
    case BBSEM_F_NAME: return "name"; case BBSEM_F_QUESTION_WORD: return "question_word"; case BBSEM_F_NEGATION: return "negation";
    case BBSEM_F_CTA: return "cta"; case BBSEM_F_SENTENCE_END: return "sentence_end"; case BBSEM_F_COMMA: return "comma";
    case BBSEM_F_PRICE: return "price"; case BBSEM_F_UNIT: return "unit"; case BBSEM_F_EMOJI: return "emoji";
    case BBSEM_F_MIXED_SCRIPT: return "mixed_script"; case BBSEM_F_QUESTION_END: return "question_end";
    case BBSEM_F_INTENSIFIER: return "intensifier"; case BBSEM_F_REPEAT: return "repeat"; case BBSEM_F_EXCLAMATION: return "exclamation";
    case BBSEM_F_QUANTITY: return "quantity"; case BBSEM_F_TRUNCATED: return "model_truncated"; case BBSEM_F_ZWNJ: return "zwnj";
    default: return "?";
    }
}
