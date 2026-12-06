#!/usr/bin/env python3
"""Synthetic-timing ASR fixtures (blueberry.asr.result/1) for template previews and deterministic golden frames.
Text is original (written for this project). Timing is SYNTHETIC: ~70 ms per character, 60 ms word gaps, 420 ms after
sentence punctuation, 200 ms after commas. Not a measurement of speech."""
import json, sys
SAMPLES = {
 "creator_fa": "سلام دوستان! امروز درباره‌ی گوشی جدید Galaxy حرف می‌زنیم. قیمتش چقدر است؟ فقط ۱۸ میلیون تومان، و تا جمعه ۲۰ درصد تخفیف دارد. همین حالا لینک بیو را ببینید.",
 "edu_fa": "فتوسنتز فرایندی است که گیاهان با آن نور خورشید را به انرژی تبدیل می‌کنند. برای این کار به آب، نور و دی‌اکسید کربن نیاز دارند.",
 "long_fa": "اگر می‌خواهید کسب‌وکار کوچکتان را در اینستاگرام رشد بدهید، باید هر هفته برنامه‌ی محتوایی داشته باشید، با مخاطب‌هایتان واقعاً حرف بزنید و از عددها برای تصمیم‌گیری استفاده کنید؛ این سه کار ساده، در شش ماه تفاوت بزرگی می‌سازد.",
 "mixed_fa": "در Excel با تابع VLOOKUP و نسخه‌ی iOS 18 کار می‌کنیم؛ فایل را با فرمت MP4 و کیفیت 1080p خروجی بگیرید 🙂",
}
def build(text, t0=0.4):
    words = []; t = t0
    for w in text.split():
        d = max(0.18, 0.07 * len(w)); words.append({"w": w, "s": round(t, 3), "e": round(t + d, 3)}); t += d + 0.06
        if w[-1] in ".!؟?": t += 0.42
        elif w[-1] in "،,؛": t += 0.2
    segs = []; cur = []
    for x in words:
        cur.append(x)
        if x["w"][-1] in ".!؟?": segs.append(cur); cur = []
    if cur: segs.append(cur)
    return {"schema": "blueberry.asr.result/1", "engine": "synthetic", "package_id": "fixture.synthetic-timing", "package_version": "1",
            "word_timestamps": "synthetic", "audio_s": round(t + 0.6, 3),
            "segments": [{"start": s[0]["s"], "end": s[-1]["e"], "text": " ".join(x["w"] for x in s), "words": s} for s in segs]}
if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    for k, v in SAMPLES.items():
        json.dump(build(v), open(f"{out}/{k}.asr.json", "w", encoding="utf-8"), ensure_ascii=False, indent=1)
