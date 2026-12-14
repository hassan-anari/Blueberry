#!/usr/bin/env python3
"""Canonical test fixtures for the subtitle@1 engine (I-SUBTITLE, PH06-I01).

    python engines/subtitle/tests/make_fixtures.py engines/subtitle/tests/fixtures

Writes blueberry.transcript.v1 transcripts and SRT import cases. All text is original (written for this project; the
four "synthetic_*" samples are the PR #8 fixture sentences, spikes/subtitle_intelligence/fixtures/make_sample_asr.py).
TIMING IS SYNTHETIC (~70 ms per character, 60 ms gaps, 420 ms after sentence punctuation): it exercises composition and
rendering, it is not a speech measurement and no ASR produced it. Word ids/segments follow transcript.v1. The transcripts
are validated against contracts/v1/schemas/native/transcript.v1.json and contractlib semantic rules, and their
SHA-256(JCS) is recorded in index.json (the engine recomputes it; the harness compares)."""
import json, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tools", "contracts"))
import contractlib  # noqa: E402

ASSET = "7a8b9c0d-1e2f-4a7b-8c8d-9e0f1a2b3c4d"
ASSET_SHA = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"
CONTENT = "9c8b7a6d-5e4f-4d3c-8b2a-1f0e9d8c7b6a"

SAMPLES = {
    "synthetic_creator_fa": "سلام دوستان! امروز درباره‌ی گوشی جدید Galaxy حرف می‌زنیم. قیمتش چقدر است؟ فقط ۱۸ میلیون تومان، و تا جمعه ۲۰ درصد تخفیف دارد. همین حالا لینک بیو را ببینید.",
    "synthetic_edu_fa": "فتوسنتز فرایندی است که گیاهان با آن نور خورشید را به انرژی تبدیل می‌کنند. برای این کار به آب، نور و دی‌اکسید کربن نیاز دارند.",
    "synthetic_long_fa": "اگر می‌خواهید کسب‌وکار کوچکتان را در اینستاگرام رشد بدهید، باید هر هفته برنامه‌ی محتوایی داشته باشید، با مخاطب‌هایتان واقعاً حرف بزنید و از عددها برای تصمیم‌گیری استفاده کنید؛ این سه کار ساده، در شش ماه تفاوت بزرگی می‌سازد.",
    "synthetic_mixed_fa": "در Excel با تابع VLOOKUP و نسخه‌ی iOS 18 کار می‌کنیم؛ فایل را با فرمت MP4 و کیفیت 1080p خروجی بگیرید 🙂",
    # diacritics (kasra, fatha, shadda, tanwin), ZWNJ, Persian + Latin digits, Persian/Latin punctuation
    "typography_fa": "کِتابِ خوبی خواندم، واقعاً عالی بود! می‌خواهم ۳ نسخه‌ی دیگر بخرم: هر کدام 250,000 تومان (حدوداً ۲۵۰ هزار). آیا «ارسال رایگان» دارد؟",
    "english_en": "This sentence is plain English text with numbers like 42 and 3.14 for the left-to-right path.",
}


def synth_words(text, t0=0.4):
    words, t = [], t0
    for w in text.split():
        d = max(0.18, 0.07 * len(w))
        words.append((w, round(t, 3), round(t + d, 3)))
        t += d + 0.06
        if w[-1] in ".!؟?":
            t += 0.42
        elif w[-1] in "،,؛":
            t += 0.2
    return words


def transcript(tid, words_with_seg, lang="fa", direction="rtl", conf=None):
    """words_with_seg: list of (text, start_s, end_s, seg_index)"""
    segs, words = [], []
    for i, (w, s, e, g) in enumerate(words_with_seg):
        sid = "s%06d" % (g + 1)
        words.append({"id": "w%06d" % (i + 1), "text": w, "start_us": int(round(s * 1e6)), "end_us": int(round(e * 1e6)),
                      "confidence": None if conf is None else conf[i], "segment_id": sid})
    for g in sorted({x[3] for x in words_with_seg}):
        ws = [x for x in words_with_seg if x[3] == g]
        segs.append({"id": "s%06d" % (g + 1), "start_us": int(round(ws[0][1] * 1e6)), "end_us": int(round(max(x[2] for x in ws) * 1e6)),
                     "text": " ".join(x[0] for x in ws), "confidence": None})
    return {"schema": "blueberry.transcript.v1", "transcript_id": tid, "content_id": CONTENT,
            "source": {"asset_id": ASSET, "asset_sha256": ASSET_SHA, "audio_stream": 1, "range_us": None},
            "language": lang, "direction": direction,
            "engine": {"id": "fixture-synthetic", "version": "1", "package_id": "fixture.synthetic-timing", "package_version": "1",
                       "word_timing": "native"},
            "low_confidence_threshold": 0.5, "segments": segs, "words": words, "created_at": "2026-12-09T12:00:00Z"}


def by_sentence(words):
    out, g = [], 0
    for (w, s, e) in words:
        out.append((w, s, e, g))
        if w[-1] in ".!؟?":
            g += 1
    return out


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "fixtures")
    os.makedirs(out, exist_ok=True)
    fx = {}
    n = 0
    for name, text in SAMPLES.items():
        n += 1
        lang, d = ("en", "ltr") if name.endswith("_en") else ("fa", "rtl")
        fx[name] = transcript("5a6b7c8d-9e0f-4a5b-9c6d-%012x" % n, by_sentence(synth_words(text)), lang, d)
    # empty transcript
    fx["empty"] = transcript("5a6b7c8d-9e0f-4a5b-9c6d-0000000000a1", [])
    # irregular intervals: long pauses, overlapping words, gaps of 1 us, out-of-segment pause
    irr = [("یک", 0.0, 0.5, 0), ("دو", 0.45, 0.9, 0), ("سه", 0.9, 0.9, 0), ("چهار", 0.900001, 1.4, 0), ("پنج", 5.0, 5.2, 0),
           ("شش", 5.2, 9.8, 0), ("هفت", 9.0, 9.5, 1), ("هشت", 12.0, 12.000001, 1)]
    fx["irregular"] = transcript("5a6b7c8d-9e0f-4a5b-9c6d-0000000000a2", irr)
    # zero-duration words, including several at the same instant
    zd = [("الف", 1.0, 1.0, 0), ("ب", 1.0, 1.0, 0), ("پ", 1.0, 1.2, 0), ("ت", 2.0, 2.0, 0), ("ث", 3.5, 3.5, 1)]
    fx["zero_duration"] = transcript("5a6b7c8d-9e0f-4a5b-9c6d-0000000000a3", zd)
    # repeated text with distinct identities
    rep = [("خیلی", 0.2 + 0.4 * i, 0.5 + 0.4 * i, 0) for i in range(12)] + [("خوب.", 5.2, 5.6, 0)]
    fx["repeated"] = transcript("5a6b7c8d-9e0f-4a5b-9c6d-0000000000a4", rep)
    # long transcript: 6 000 words in 300 segments (synthetic, deterministic)
    base = SAMPLES["synthetic_long_fa"].split()
    lw, t = [], 0.3
    for i in range(6000):
        w = base[i % len(base)]
        d = max(0.12, 0.05 * len(w))
        lw.append((w, round(t, 3), round(t + d, 3), i // 20))
        t += d + (0.9 if i % 20 == 19 else 0.05)
    fx["long"] = transcript("5a6b7c8d-9e0f-4a5b-9c6d-0000000000a5", lw, conf=[None if i % 7 == 0 else round(0.5 + (i % 50) / 100, 2) for i in range(6000)])
    index = {}
    for name, doc in fx.items():
        errs = contractlib.semantic_errors("Transcript", doc)
        assert not errs, (name, errs)
        p = os.path.join(out, "transcript_%s.json" % name)
        with open(p, "w", encoding="utf-8", newline="\n") as f:
            json.dump(doc, f, ensure_ascii=False, indent=1)
            f.write("\n")
        index[name] = {"file": os.path.basename(p), "sha256_jcs": contractlib.sha256_of(doc), "words": len(doc["words"]),
                       "segments": len(doc["segments"])}
    # SRT import cases (bytes)
    srt = {
        "valid_fa.srt": "\ufeff1\r\n00:00:00,400 --> 00:00:01,900\r\nسلام دوستان!\r\n\r\n2\r\n00:00:02,100 --> 00:00:04,000\r\nامروز درباره‌ی گوشی <i>Galaxy</i>\r\nحرف می‌زنیم.\r\n\r\n".encode("utf-8"),
        "malformed.srt": ("1\n00:00:01,000 --> 00:00:02,000\nخوب\n\n2\n00:00:0x,000 --> 00:00:03,000\nبد\n\n3\n00:00:05,000 --> 00:00:04,000\nبرعکس\n\n"
                          "4\n00:00:06,000 --> 00:00:07,000\n\n5\n00:00:08,000 --> 00:00:10,000\nیک\nدو\nسه\nچهار\n\n"
                          "6\n00:00:09,500 --> 00:00:11,000\nهم‌پوشانی\n\n7\n00:00:12,000 --> 00:00:13,000\n{\\an8}بالا\n").encode("utf-8"),
        "invalid_utf8.srt": b"1\n00:00:01,000 --> 00:00:02,000\nok \xff\xfe bytes\n\n2\n00:00:03,000 --> 00:00:04,000\nfine\n",
        "cp1256.srt": "1\r\n00:00:01,000 --> 00:00:02,500\r\nسلام بر شما\r\n".encode("cp1256"),
        "utf16le.srt": "1\r\n00:00:01,000 --> 00:00:02,000\r\nسلام UTF-16\r\n".encode("utf-16"),
        "unordered.srt": "2\n00:00:05,000 --> 00:00:06,000\nدوم\n\n1\n00:00:01,000 --> 00:00:02,000\nاول\n".encode("utf-8"),
    }
    for k, v in srt.items():
        with open(os.path.join(out, k), "wb") as f:
            f.write(v)
    index["_srt"] = sorted(srt)
    index["_note"] = "Generated by make_fixtures.py. Synthetic timing (not speech). Regenerate instead of editing."
    with open(os.path.join(out, "index.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(index, f, ensure_ascii=False, indent=1)
        f.write("\n")
    print("fixtures:", out, len(fx), "transcripts,", len(srt), "srt")


if __name__ == "__main__":
    main()
