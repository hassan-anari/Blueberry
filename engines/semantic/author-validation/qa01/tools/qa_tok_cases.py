#!/usr/bin/env python3
"""PH06-J-QA01 (QA-owned): independent tokenizer / alignment / multi-window cases for the semantic component.
Authored by QA, disjoint from engines/semantic/eval (PR #8 115 + J4 36). Deterministic (no randomness).
Output: JSONL {"id", "cat", "text"}; words are text.split(" ") exactly as bbsem eval/tokenize and the PR #8 tools.
Usage: qa_tok_cases.py OUT.jsonl"""
import json, sys

ZWNJ, ZWJ, NNBSP, THIN, LRM, RLM, ALM = "\u200c", "\u200d", "\u202f", "\u2009", "\u200e", "\u200f", "\u061c"
C = []
def add(cat, text):
    C.append({"id": f"qa-{cat}-{sum(1 for c in C if c['cat'] == cat) + 1:03d}", "cat": cat, "text": text})

# --- N: Persian/Arabic normalisation (letters, hamza forms, diacritics, tatweel, Arabic signs)
for t in ["كتاب خوبي است", "کتاب خوبی است", "يك روز آفتابي", "آمدم و أحمد را ديدم", "إسلام و مؤمن و سائل",
          "خانۀ ما", "خانهٔ ما", "مَدرِسه دُرُست شُد", "کتابً حتماً لطفاً", "اللّه اکبر", "علیٰ و موسیٰ",
          "صلى الله عليه وسلم ﷺ", "بِسْمِ ٱللَّٰهِ", "خيلـــــي خوب", "مـــن", "ئ ؤ أ إ آ ء", "رحمۃ", "ىک عدد",
          "قرآنِ کریم", "مسئله و مسأله", "ۀ ۂ ۓ", "سؤال و رئیس"]:
    add("norm", t)
# Arabic signs U+0610..U+061A and extended Arabic marks (Mn) after letters
add("norm", "سلام\u0610 علیک\u0615م")
add("norm", "کتاب\u08f0 جدید")
add("norm", "متن\u06e1 قرآنی")
# --- Z: ZWNJ / ZWJ / spaces / bidi controls
for t in [f"می{ZWNJ}خواهم بروم", f"کتاب{ZWNJ}ها را آوردم", f"خانه{ZWNJ}ای بزرگ", f"نمی{ZWNJ}دانم", f"می{ZWNJ}{ZWNJ}روم",
          f"{ZWNJ}شروع", f"پایان{ZWNJ}", f"کتاب {ZWNJ} دفتر", f"{ZWNJ} {ZWNJ}", f"می{ZWJ}روم", f"سلام{LRM} دنیا",
          f"{RLM}سلام دنیا{RLM}", f"عدد{ALM}۱۲", f"می{NNBSP}خواهم بروم", f"کتاب{THIN}ها", f"نیم\u2060فاصله",
          f"متن\u2061ریاضی", f"آیه\u06dd۱۲", "متن\u00adنرم", "\ufeffسلام", f"\u202bراست\u202c به چپ", f"\u2067جدا\u2069شده"]:
    add("zw", t)
# --- M: mixed Persian/Latin words, case, accents, Latin extended, other scripts
for t in ["گوشی iPhone جدید", "این Samsung Galaxy است", "ارسال email فوری", "برند Škoda در ایران", "آقای Erdoğan گفت",
          "شهر İstanbul زیباست", "غذای café و crème", "شرکت Nestlé", "Łódź و Gdańsk", "Ørsted و Æsir", "Straße آلمانی",
          "نسخه v2.0 منتشر شد", "COVID-19 و کرونا", "مدل GPT-4o جدید", "MacBook‌Pro", "تلفنSamsung", "نام ÀÉÎÕÜ",
          "Привет دوست", "ΑΘΗΝΑ یونان", "東京 و 北京", "ソニー ژاپنی", "한국 کره", "ǅemal و ǈuba", "ﬁnal ﬂow",
          "ＡＢＣ تمام‌عرض", "ℌello ℵ", "Ⅻ رومی", "µ و Ω و Å"]:
    add("mix", t)
# --- D: digits and numerals
for t in ["قیمت ۱۲۰۰۰ تومان", "قیمت ١٢٠٠٠ تومان", "قیمت 12000 تومان", "۲۵٪ تخفیف", "25% تخفیف", "۳٫۵ میلیون", "۱۲٬۰۰۰ نفر",
          "سال ۱۴۰۳/۰۵/۱۲", "ساعت ۱۲:۳۰", "۱۲۳۴۵۶۷۸۹۰۱۲۳۴۵۶۷۸۹۰۱۲۳۴۵۶۷۸۹۰", "+۹۸ ۹۱۲ ۱۲۳ ۴۵۶۷", "٤ و ٥ و ٦ و ۴ و ۵ و ۶"]:
    add("num", t)
# --- P: punctuation (Persian, Latin, typographic), attached and detached
for t in ["سلام، چطوری؟", "سلام ، چطوری ؟", "اول؛ دوم", "«نقل قول»", "او گفت: «بیا!»", "واقعاً...", "واقعاً…", "خب—نه",
          "یک–دو", "(پرانتز) [کروشه] {آکولاد}", "a/b و c\\d", "@کاربر #هشتگ", "سلام!!!؟؟؟", "\"نقل\" 'قول'", "‹کوچک› «بزرگ»",
          "٭ ستاره", "تاریخ ٍ؍ جداکننده", "۵٪ و ٪۵", "؟", "!", "...", "-", "،،،", "۞ نشان", "§۲ بند", "¿Qué? ¡Hola!",
          "یک・دو", "【مهم】", "﴾آیه﴿", "~ ^ ` |"]:
    add("punct", t)
# --- U: unknown tokens, symbols, emoji, very long words
for t in ["😀 خندان", "❤️ قلب", "❤ قلب", "👍🏽 تایید", "👨‍👩‍👧 خانواده", "🇮🇷 پرچم", "🏴󠁧󠁢󠁥󠁮󠁧󠁿 انگلیس", "€ یورو و ﷼ ریال", "⭐⭐⭐ عالی",
          "√۲ و ∑ و ∞", "→ بعدی", "★☆", "©2026 ®", "™ برند", "\u2028خط", "ab\u0000cd",
          "x" * 101, "ب" * 101, "ب" * 100, "a" * 99 + "b", "سوپرکالیفرجیلیستیک‌اکسپیالیدوشس"]:
    add("unk", t)
# --- Zero-token words (words that normalise to nothing): must stay unscored, never borrow a neighbour's score
for t in [f"قبل {ZWNJ} بعد", "قبل \u064b بعد", f"قبل {ZWJ}{ZWNJ} بعد", "قبل \u0670 بعد", f"{LRM} اول", f"آخر {RLM}",
          "قبل \u06e1 بعد", "قبل \u0610 بعد", "قبل \ufe0f بعد", "قبل \u00ad بعد"]:
    add("zero", t)

# --- W: multi-window boundaries (62 sub-words per window, 16 sub-words of left context)
BASE = ("اگر می‌خواهید کسب‌وکار کوچکتان را در اینستاگرام رشد بدهید، باید هر هفته برنامه‌ی محتوایی داشته باشید "
        "و با مخاطب‌هایتان واقعاً حرف بزنید.").split(" ")
LONGW = "سوپرکالیفرجیلیستیک‌اکسپیالیدوشس‌فوق‌العاده‌طولانی‌آزمایشی"
for n in (30, 61, 62, 63, 64, 90, 125, 126, 127, 250):
    add("win", " ".join(BASE[i % len(BASE)] for i in range(n)))
for pos in (10, 45, 55, 60, 61, 62, 70):
    w = [BASE[i % len(BASE)] for i in range(140)]
    w[pos] = LONGW
    add("win", " ".join(w))
w = [BASE[i % len(BASE)] for i in range(120)]
for p in (58, 59, 60): w[p] = LONGW
add("win", " ".join(w))
add("win", " ".join([LONGW] * 12))
add("win", " ".join(["x" * 101] * 3 + BASE * 4))
add("win", " ".join(f"کلمه{ZWNJ}ای" if i % 7 == 0 else ("\u064b" if i % 11 == 0 else BASE[i % len(BASE)]) for i in range(200)))
add("win", " ".join(("COVID-19" if i % 5 == 0 else BASE[i % len(BASE)]) for i in range(150)))

if __name__ == "__main__":
    with open(sys.argv[1], "w", encoding="utf-8") as f:
        for c in C:
            f.write(json.dumps(c, ensure_ascii=False) + "\n")
    print(f"{len(C)} QA cases -> {sys.argv[1]}", file=sys.stderr)
