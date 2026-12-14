"""PH06-I-QA01 (QA-owned): independent fixtures and request plan for the subtitle@1 acceptance run.

Every transcript, document, SRT file and expectation here is written by QA from the frozen contract
(contracts/v1/schemas/native/{subtitle,transcript,operations,engine}.v1.json) and the I-SUBTITLE documents; none is
copied from engines/subtitle/tests. Output (CASES dir):
  requests/<id>.json   request bytes exactly as passed to bbf_engine_v1.run()
  inputs/*             SRT inputs (QA-written, several encodings)
  cases.json           [{id, group, op, request, paths, mode, expect, ...}]  (qa_check.py evaluates these)
  plan.tsv             id <TAB> mode <TAB> request <TAB> npaths <TAB> paths('|')   (qa_sub_host consumes this)
  plan_rev.tsv         the seek/determinism subset in reverse order (second process)
Path tokens: {OUT} = host output dir, {IN} = CASES/inputs, <NULL> = NULL pointer.

usage: qa_cases.py CASES TPL_PACK_DIR
"""
import hashlib
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from qa_jcs import jcs_sha256  # noqa: E402

MAX = 9007199254740991
ASSET = "5f0c2b1e-7d3a-4e61-9b2c-8a1d0e4f6a71"
ASSET_SHA = hashlib.sha256(b"PH06-I-QA01 synthetic media asset").hexdigest()
CONTENT = "0b7e1c52-94d8-4f3e-a6b1-2c9d8e7f6a50"
DOC = "c3a1f0d2-6b5e-4a49-8c7d-1e2f3a4b5c6d"
TID = "9e8d7c6b-5a49-4382-a1b0-c9d8e7f6a5b4"
OUTH = "1f2e3d4c-5b6a-4789-8a9b-0c1d2e3f4a5b"
INH = "2a3b4c5d-6e7f-4a8b-9c0d-1e2f3a4b5c6e"

cases = []
req_dir = in_dir = None
_rid = [0]


def rid():
    _rid[0] += 1
    return "7d000000-0000-4000-8000-%012x" % _rid[0]


def env(op, inp, deadline=None, cap="subtitle@1"):
    return {"schema": "blueberry.engine_request.v1", "request_id": rid(), "capability": cap, "operation": op,
            "input": inp, "deadline_ms": deadline}


def add(cid, group, op, req, paths=(), mode="run", expect="BBF_OK", checks=(), raw=None, npaths=None, **meta):
    """req: dict (serialised compactly, UTF-8) or None when raw bytes are given"""
    fn = "requests/%s.json" % cid
    data = raw if raw is not None else json.dumps(req, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    with open(os.path.join(req_dir, cid + ".json"), "wb") as f:
        f.write(data)
    cases.append({"id": cid, "group": group, "op": op, "request": fn, "paths": list(paths), "mode": mode,
                  "npaths": len(paths) if npaths is None else npaths,
                  "expect": expect if isinstance(expect, list) else [expect], "checks": list(checks), **meta})


# ------------------------------------------------------------------ transcripts
def transcript(words, segs=None, direction="rtl", lang="fa", content=CONTENT, conf=None):
    """words: list of (text, start_us, end_us[, seg_index])"""
    ws, nseg = [], 0
    for i, w in enumerate(words):
        si = w[3] if len(w) > 3 else 0
        nseg = max(nseg, si + 1)
        c = None if conf is None else conf[i % len(conf)]
        ws.append({"id": "w%06d" % (i + 1), "text": w[0], "start_us": w[1], "end_us": w[2], "confidence": c,
                   "segment_id": "s%06d" % (si + 1)})
    if segs is None:
        segs = []
        for s in range(max(nseg, 1)):
            mine = [x for x in ws if x["segment_id"] == "s%06d" % (s + 1)]
            segs.append({"id": "s%06d" % (s + 1), "start_us": mine[0]["start_us"] if mine else 0,
                         "end_us": max((x["end_us"] for x in mine), default=0), "text": " ".join(x["text"] for x in mine),
                         "confidence": None})
    return {"schema": "blueberry.transcript.v1", "transcript_id": TID, "content_id": content,
            "source": {"asset_id": ASSET, "asset_sha256": ASSET_SHA, "audio_stream": 0, "range_us": None},
            "language": lang, "direction": direction,
            "engine": {"id": "bb.asr", "version": "1.0.1", "package_id": "module.asr", "package_version": "1.0.1",
                       "word_timing": "native"},
            "low_confidence_threshold": 0.6, "segments": segs, "words": ws, "created_at": "2026-12-09T18:00:00.125Z"}


def timed(text, t0=500000, per=320000, gap=40000, seg=0):
    out, t = [], t0
    for tok in text.split(" "):
        out.append((tok, t, t + per, seg))
        t += per + gap
    return out


NEWS = ("سلام به همه، امروز می‌خواهیم دربارهٔ هوش مصنوعی صحبت کنیم. آیا آماده‌اید؟ قیمت این دوره ۱۲۰ هزار تومان است! "
        "ما با نسخه‌ی Windows 11 و macOS 15 کار می‌کنیم؛ لطفاً «ثبت‌نام» را فراموش نکنید.")
EDU = "فتوسنتز فرایندی است که گیاهان با آن انرژی نور را ذخیره می‌کنند. این فرایند در کلروپلاست‌ها انجام می‌شود."

STYLE = {"font_family": "Vazirmatn", "font_size_px": 64, "weight": 400, "fill": "#ffffffff", "anchor": "bottom_center",
         "safe_area": {"top": 0.06, "bottom": 0.1, "left": 0.06, "right": 0.06}}
RULES = {"max_chars_per_line": 30, "max_lines": 2, "min_cue_us": 800000, "max_cps": 18}
MEDIA_V = {"asset_id": ASSET, "asset_sha256": ASSET_SHA, "width": 1080, "height": 1920, "frame_rate": {"num": 30, "den": 1}}
NOTPL = {"template_id": "qa.not-installed", "template_version": "1.0.0", "template_sha256": "ab" * 32, "params": {}}
TARGET = json.load(open(os.environ["QA_TARGET"], encoding="utf-8")) if os.environ.get("QA_TARGET") else None
if TARGET and TARGET.get("builtin_style_ref"):
    # PH06-I-QA02: after F3, a pin that is not installed must fail (QA's own P03/P04/P06), so QA's I01 default style_ref
    # (which depended on the I01 fallback) becomes the documented explicit default style (SUBTITLE_ENGINE section 4).
    NOTPL = dict(TARGET["builtin_style_ref"])


def _sha(tr):
    try:
        return jcs_sha256(tr)
    except (ValueError, TypeError):   # not canonicalisable (out-of-range input): validation must refuse it first
        return "00" * 32


def compose_input(tr, style=STYLE, rules=RULES, media=MEDIA_V, sref=NOTPL, sha=None, lang="fa"):
    return {"schema": "blueberry.subtitle_compose_request.v1", "document_id": DOC, "content_id": CONTENT, "transcript": tr,
            "transcript_sha256": sha if sha is not None else _sha(tr), "media": media, "language": lang,
            "style_ref": sref, "style": style, "rules": rules}


# ------------------------------------------------------------------ documents (QA-authored SubtitleDocuments)
def cue(i, s, e, words, direction="rtl", lines=1, so=None, start_id=1):
    ws = []
    for k, w in enumerate(words):
        txt, ws_, we_ = w[0], w[1], w[2]
        hl = w[3] if len(w) > 3 else False
        em = w[4] if len(w) > 4 else 0
        ws.append({"word_id": "w%06d" % (start_id + k), "text": txt, "start_us": ws_, "end_us": we_, "emphasis": em,
                   "highlight": hl, "origin": "asr"})
    c = {"id": "c%06d" % i, "start_us": s, "end_us": e, "lines": lines, "direction": direction, "words": ws}
    if so is not False:
        c["style_override"] = so
    return c


def document(cues, style=STYLE, sref=NOTPL, media=MEDIA_V, rules=RULES):
    return {"schema": "blueberry.subtitle.v1", "document_id": DOC, "content_id": CONTENT,
            "transcript": {"transcript_id": TID, "sha256": "cd" * 32}, "media": media, "language": "fa",
            "style_ref": sref, "style": style, "rules": rules, "cues": cues}


def phrase_cue(i, text, s, e, direction="rtl", hl_index=None, lines=1, start_id=1):
    toks = text.split(" ")
    n = len(toks)
    step = (e - s) // max(n, 1)
    words = []
    for k, t in enumerate(toks):
        words.append((t, s + k * step, s + (k + 1) * step, hl_index == k))
    return cue(i, s, e, words, direction, lines, start_id=start_id)


def preview(doc, at, w=1080, h=1920, name="x.png"):
    return {"schema": "blueberry.subtitle_preview_request.v1", "document": doc, "at_us": at, "width": w, "height": h,
            "output": {"kind": "local_file", "display_name": name, "handle": OUTH}}


def export(op, doc, name):
    sc = {"export_srt": "blueberry.subtitle_export_srt_request.v1", "export_ass": "blueberry.subtitle_export_ass_request.v1",
          "export_vtt": "blueberry.subtitle_export_vtt_request.v1"}[op]
    return {"schema": sc, "document": doc, "output": {"kind": "local_file", "display_name": name, "handle": OUTH}}


def importreq(enc="auto", name="in.srt", lang="fa"):
    return {"schema": "blueberry.subtitle_import_request.v1", "source": {"handle": INH, "display_name": name},
            "encoding": enc, "language": lang}


def req_only(cid, req):
    """request file used by the native suite only (not in the plan)"""
    with open(os.path.join(req_dir, cid + ".json"), "wb") as f:
        f.write(json.dumps(req, ensure_ascii=False, separators=(",", ":")).encode("utf-8"))


def wfile(name, data):
    with open(os.path.join(in_dir, name), "wb") as f:
        f.write(data)
    return "{IN}/" + name


# ------------------------------------------------------------------ groups
def g_abi():
    # envelope / dispatch (A)
    doc = document([phrase_cue(1, "سلام دنیا", 0, 2000000)])
    add("A01_describe_like_compose", "A", "compose", env("compose", compose_input(transcript(timed("سلام دنیا")))), checks=["schema", "compose_preserve"])
    add("A02_bad_json", "A", "-", None, raw=b'{"schema":"blueberry.engine_request.v1",', expect="BBF_E_FORMAT", checks=["no_result_ok"])
    add("A03_trailing_garbage", "A", "-", None, raw=json.dumps(env("compose", {})).encode() + b" {}", expect="BBF_E_FORMAT", checks=["no_result_ok"])
    add("A04_bad_utf8", "A", "-", None, raw=b'{"schema":"blueberry.engine_request.v1","x":"\xff\xfe"}', expect="BBF_E_FORMAT", checks=["no_result_ok"])
    r = env("compose", {}); r["request_id"] = "not-a-uuid"
    add("A05_bad_request_id", "A", "compose", r, expect="BBF_E_ARG", checks=["no_result_ok"])
    add("A06_capability_asr", "A", "transcribe", env("transcribe", {}, cap="asr@1"), expect="BBF_E_UNSUPPORTED", checks=["schema", "error_envelope"])
    add("A07_unknown_operation", "A", "render", env("render", {}), expect="BBF_E_UNSUPPORTED", checks=["schema", "error_envelope"])
    r = env("compose", {}); r["extra"] = 1
    add("A08_unknown_envelope_key", "A", "compose", r, expect="BBF_E_ARG", checks=["schema", "error_envelope"])
    r = env("compose", {}); del r["deadline_ms"]
    add("A09_missing_deadline_key", "A", "compose", r, expect="BBF_E_ARG", checks=["schema", "error_envelope"])
    add("A10_deadline_zero", "A", "compose", env("compose", {}, deadline=0), expect="BBF_E_ARG", checks=["schema", "error_envelope"])
    add("A11_input_not_object", "A", "compose", dict(env("compose", {}), input=[]), expect="BBF_E_ARG", checks=["schema", "error_envelope"])
    add("A12_compose_with_path", "A", "compose", env("compose", compose_input(transcript(timed("سلام")))), paths=["{OUT}/a12.png"], expect="BBF_E_ARG", checks=["schema", "error_envelope"])
    add("A13_preview_no_path", "A", "render_preview", env("render_preview", preview(doc, 500000)), expect="BBF_E_ARG", checks=["schema", "error_envelope"])
    add("A14_preview_null_path", "A", "render_preview", env("render_preview", preview(doc, 500000)), paths=["<NULL>"], expect="BBF_E_ARG", checks=["schema", "error_envelope"])
    add("A15_wrong_input_schema", "A", "compose", env("compose", dict(compose_input(transcript(timed("سلام"))), schema="blueberry.subtitle_preview_request.v1")), expect="BBF_E_ARG", checks=["schema", "error_envelope"])
    add("A16_dup_envelope_key", "A", "-", None, raw=('{"schema":"blueberry.engine_request.v1","request_id":"%s","capability":"subtitle@1","operation":"compose","operation":"compose","input":{},"deadline_ms":null}' % rid()).encode(),
        expect="BBF_E_ARG", checks=["error_envelope"])


def g_compose():
    tr = transcript(timed(NEWS, seg=0)[:14] + timed(" ".join(NEWS.split(" ")[14:]), t0=6500000, seg=1), conf=[0.1, 0.987654321, 1, 0, None, 0.5])
    add("C01_news", "C", "compose", env("compose", compose_input(tr)), checks=["schema", "compose_preserve", "compose_rules"], transcript=tr)
    # same transcript, different serialisation (key order, spacing, number spellings) with the same JCS hash
    inp = compose_input(tr)
    raw = json.dumps(env("compose", inp), ensure_ascii=True, indent=3, sort_keys=True)
    raw = raw.replace('"confidence": 1,', '"confidence": 1.000,').replace('"confidence": 0.5,', '"confidence": 5E-1,').replace('"low_confidence_threshold": 0.6', '"low_confidence_threshold": 0.60')
    add("C02_reserialised_same_jcs", "C", "compose", None, raw=raw.encode(), checks=["schema", "compose_preserve", "same_output:C01_news"], transcript=tr)
    i2 = compose_input(tr); i2["transcript_sha256"] = i2["transcript_sha256"][:-1] + ("0" if i2["transcript_sha256"][-1] != "0" else "1")
    add("C03_sha_mismatch", "C", "compose", env("compose", i2), expect="BBF_E_VERIFY", checks=["schema", "error_envelope"])
    i3 = compose_input(tr, sha=hashlib.sha256(json.dumps(tr, ensure_ascii=False, indent=1).encode()).hexdigest())
    add("C04_sha_of_noncanonical_bytes", "C", "compose", env("compose", i3), expect="BBF_E_VERIFY", checks=["schema", "error_envelope"])
    m = dict(MEDIA_V, asset_id="5f0c2b1e-7d3a-4e61-9b2c-8a1d0e4f6a72")
    add("C05_media_asset_id_mismatch", "C", "compose", env("compose", compose_input(tr, media=m)), expect="BBF_E_ARG", checks=["schema", "error_envelope"])
    m = dict(MEDIA_V, asset_sha256="ee" * 32)
    add("C06_media_sha_mismatch", "C", "compose", env("compose", compose_input(tr, media=m)), expect="BBF_E_ARG", checks=["schema", "error_envelope"])
    i7 = compose_input(tr); i7["content_id"] = "0b7e1c52-94d8-4f3e-a6b1-2c9d8e7f6a51"
    add("C07_content_id_mismatch", "C", "compose", env("compose", i7), expect="BBF_E_ARG", checks=["schema", "error_envelope"])
    t8 = transcript(timed("سلام دنیا"), content=None)
    add("C08_transcript_content_null", "C", "compose", env("compose", compose_input(t8)), checks=["schema", "compose_preserve"], transcript=t8)

    def bad(cid, mut, expect="BBF_E_ARG"):
        t = transcript(timed("یک دو سه چهار"))
        mut(t)
        add(cid, "C", "compose", env("compose", compose_input(t)), expect=expect, checks=["schema", "error_envelope"])
    bad("C09_word_end_before_start", lambda t: t["words"][1].update(end_us=t["words"][1]["start_us"] - 1))
    bad("C10_words_unordered", lambda t: t["words"].reverse())
    bad("C11_unknown_segment", lambda t: t["words"][2].update(segment_id="s000099"))
    bad("C12_duplicate_word_id", lambda t: t["words"][3].update(id="w000001"))
    bad("C13_unknown_transcript_key", lambda t: t.update(extra=True))
    bad("C14_word_text_201", lambda t: t["words"][0].update(text="ب" * 201))
    bad("C15_word_text_empty", lambda t: t["words"][0].update(text=""))
    bad("C16_confidence_1_5", lambda t: t["words"][0].update(confidence=1.5))
    bad("C17_time_beyond_max", lambda t: t["words"][3].update(start_us=MAX + 1, end_us=MAX + 2))
    bad("C18_negative_time", lambda t: t["words"][0].update(start_us=-1))
    bad("C19_float_time", lambda t: t["words"][0].update(start_us=500000.5))
    bad("C20_word_missing_confidence", lambda t: t["words"][0].pop("confidence"))
    # raw-level malformations
    t = transcript(timed("یک دو"))
    good = json.dumps(env("compose", compose_input(t)), ensure_ascii=False, separators=(",", ":"))
    add("C21_duplicate_key_in_word", "C", "-", None, raw=good.replace('"text":"یک"', '"text":"یک","text":"یک"', 1).encode(), expect=["BBF_E_ARG", "BBF_E_FORMAT"], checks=["error_envelope"])
    add("C22_lone_surrogate", "C", "-", None, raw=good.replace('"text":"یک"', '"text":"\\ud800"', 1).encode(), expect=["BBF_E_ARG", "BBF_E_FORMAT", "BBF_E_VERIFY"], checks=["error_envelope"])
    add("C23_nul_escape_in_text", "C", "-", None, raw=good.replace('"text":"یک"', '"text":"ی\\u0000ک"', 1).encode(), expect=["BBF_E_ARG", "BBF_E_FORMAT", "BBF_E_VERIFY"], checks=["error_envelope"])
    # structure / limits
    t = transcript([("همزمان%d" % k, 1000000, 1500000) for k in range(64)])
    add("C24_64_simultaneous_words", "C", "compose", env("compose", compose_input(t)), checks=["schema", "compose_preserve"], transcript=t)
    t = transcript([("همزمان%d" % k, 1000000, 1500000) for k in range(65)])
    add("C25_65_simultaneous_words", "C", "compose", env("compose", compose_input(t)), expect="BBF_E_UNSUPPORTED", checks=["schema", "error_envelope"])
    t = transcript([("جمله%d." % k, 1000 * k, 1000 * k + 500, k) for k in range(20001)])   # one segment per sentence (Segment.text maxLength)
    add("C26_20001_cues", "C", "compose", env("compose", compose_input(t, rules=dict(RULES, min_cue_us=0))), expect="BBF_E_UNSUPPORTED", checks=["schema", "error_envelope"])
    # timing edge cases (contract-valid): zero-duration words, overlaps, pauses at 699/700 ms, segment change
    w = [("الف", 1000000, 1000000), ("ب", 1000000, 1400000), ("پ", 1300000, 1600000), ("ت", 1600000, 1600000),
         ("ث", 2299000, 2500000), ("ج", 3200000, 3400000), ("چ", 3400000, 3600000, 1), ("ح", 3600000, 3700000, 1)]
    t = transcript(w)
    add("C27_timing_edges", "C", "compose", env("compose", compose_input(t, rules=dict(RULES, min_cue_us=0, max_cps=60))), checks=["schema", "compose_preserve", "compose_rules"], transcript=t)
    # near the 2^53-1 limit: last word ends at the limit, min_cue_us would push the cue end past it
    t = transcript([("آخر", MAX - 2000000, MAX - 1500000), ("پایان", MAX - 1000000, MAX)])
    add("C28_near_time_limit", "C", "compose", env("compose", compose_input(t)), expect=["BBF_OK", "BBF_E_ARG", "BBF_E_UNSUPPORTED"], checks=["schema", "compose_preserve", "near_limit"], transcript=t)
    t = transcript(timed("یک دو سه"))
    add("C29_min_cue_max", "C", "compose", env("compose", compose_input(t, rules=dict(RULES, min_cue_us=MAX))), expect=["BBF_OK", "BBF_E_ARG", "BBF_E_UNSUPPORTED"], checks=["schema", "compose_preserve", "near_limit"], transcript=t)
    t = transcript([])
    add("C30_empty_transcript", "C", "compose", env("compose", compose_input(t)), checks=["schema", "compose_preserve"], transcript=t)
    t = transcript(timed("Hello world و سلام دنیا"), direction="auto")
    add("C31_direction_auto", "C", "compose", env("compose", compose_input(t)), checks=["schema", "compose_preserve", "compose_rules"], transcript=t)
    t = transcript(timed(NEWS), lang="fa")
    add("C32_language_differs", "C", "compose", env("compose", compose_input(t, lang="en")), expect=["BBF_OK", "BBF_E_ARG"], checks=["schema"], transcript=t)
    for L in (8, 80):
        for N in (1, 3):
            t = transcript(timed(EDU + " " + NEWS))
            add("C33_rules_L%d_N%d" % (L, N), "C", "compose", env("compose", compose_input(t, rules=dict(RULES, max_chars_per_line=L, max_lines=N))),
                checks=["schema", "compose_preserve", "compose_rules"], transcript=t)
    # 30 000 words in 150 segments of 200 words (Segment.text maxLength 10000)
    w30 = timed(" ".join(["کلمه%d" % k for k in range(30000)]), per=200000, gap=10000)
    t = transcript([(a, b, c, k // 200) for k, (a, b, c, _s) in enumerate(w30)])
    add("C34_30000_words", "C", "compose", env("compose", compose_input(t)), checks=["schema", "compose_preserve", "compose_rules"], transcript=t, perf=True)
    req_only("N_long_deadline5", env("compose", compose_input(t), deadline=5))
    # sub-clip transcript (range_us) is passed through unchanged
    t = transcript(timed("یک دو سه")); t["source"]["range_us"] = {"start_us": 400000, "end_us": 2000000}
    add("C35_range_us", "C", "compose", env("compose", compose_input(t)), checks=["schema", "compose_preserve"], transcript=t)
    # contradictory but schema-valid: segment times not covering its words
    t = transcript(timed("یک دو سه")); t["segments"][0]["start_us"] = 9000000; t["segments"][0]["end_us"] = 100
    add("C36_contradictory_segment", "C", "compose", env("compose", compose_input(t)), expect=["BBF_OK", "BBF_E_ARG"], checks=["schema"], transcript=t)


# typography strings (single word cues)
TYPO_WORDS = [
    ("zwnj1", "می‌خواهم"), ("zwnj2", "کتاب‌ها"), ("zwnj3", "نامه‌ای"), ("lamalef1", "لا"), ("lamalef2", "کلاس"),
    ("lamalef3", "سلام"), ("harakat1", "کِتابِ"), ("harakat2", "مُدَرِّس"), ("tanwin", "واقعاً"), ("hamza", "مسئله"),
    ("heh_yeh", "خانهٔ"), ("tatweel", "بـــه"), ("fadigits", "۱۴۰۵"), ("ardigits", "١٢٣"), ("latdigits", "2026"),
    ("question", "چطور؟"), ("comma", "بله،"), ("guillemets", "«سلام»"), ("parens", "(حدوداً)"), ("arabic_kaf_yeh", "كتابي"),
    ("persian_kaf_yeh", "کتابی"), ("latin", "VLOOKUP"), ("latin_combining", "cafe\u0301"), ("gaf_che_pe_zhe", "پژوهشگاه‌چی"),
]
BIDI_SENT = [
    ("excel", "در Excel با تابع VLOOKUP کار می‌کنیم", "rtl"),
    ("ios", "نسخه‌ی iOS 18 و Android 14 را دارم", "rtl"),
    ("price", "قیمت 250,000 تومان است", "rtl"),
    ("digits", "عدد ۳ و 3 و ٣ است", "rtl"),
    ("paren", "(سلام) گفت و رفت", "rtl"),
    ("ltrcue", "Hello دنیای world زیبا", "ltr"),
    ("quote", "«ارسال رایگان» دارد؟", "rtl"),
]


def g_typo():
    st = dict(STYLE, font_size_px=96)
    for name, w in TYPO_WORDS:
        d = document([cue(1, 0, 3000000, [(w, 0, 3000000)], direction="ltr" if name.startswith("lat") else "rtl")], style=st,
                     media=dict(MEDIA_V, width=1920, height=1080))
        add("T_word_" + name, "T", "render_preview", env("render_preview", preview(d, 1000000, 1920, 1080)), paths=["{OUT}/t_word_%s.png" % name],
            checks=["schema", "png", "typo_ref"], word=w, font_px=96)
    for name, text, direction in BIDI_SENT:
        n = len(text.split(" "))
        for k in range(n):
            d = document([phrase_cue(1, text, 0, 3000000, direction=direction, hl_index=k)],
                         style=dict(STYLE, font_size_px=56, highlight="#ff0000ff"), media=dict(MEDIA_V, width=1920, height=1080),
                         rules=dict(RULES, max_chars_per_line=80))
            add("T_bidi_%s_%d" % (name, k), "T", "render_preview", env("render_preview", preview(d, 3000000 - 1, 1920, 1080)),
                paths=["{OUT}/t_bidi_%s_%d.png" % (name, k)], checks=["schema", "png"], sentence=name, text=text, direction=direction, hl=k)
    # word longer than the renderer's word buffer (contract allows 200 code points)
    for n in (100, 127, 128, 200):
        d = document([cue(1, 0, 3000000, [("ب" * n, 0, 3000000)])], style=dict(STYLE, font_size_px=16), media=dict(MEDIA_V, width=8192, height=256),
                     rules=dict(RULES, max_chars_per_line=80))
        add("T_long_word_%d" % n, "T", "render_preview", env("render_preview", preview(d, 1000000, 8192, 256)), paths=["{OUT}/t_long_%d.png" % n],
            checks=["schema", "png"], nchars=n)
    # wrapping + safe area, both orientations, 3 lines
    long = "این یک جمله‌ی نسبتاً طولانی است که باید در سه خط شکسته شود و هیچ واژه‌ای نباید از ناحیهٔ امن بیرون بزند"
    for (W, H) in ((1080, 1920), (1920, 1080)):
        for anchor in ("bottom_center", "center", "top_center"):
            st2 = dict(STYLE, font_size_px=72, anchor=anchor, safe_area={"top": 0.1, "bottom": 0.12, "left": 0.08, "right": 0.08})
            # 42 display characters per line -> exactly 3 greedy lines (the cue respects its own rules)
            d = document([phrase_cue(1, long, 0, 6000000, lines=3)], style=st2, media=dict(MEDIA_V, width=W, height=H),
                         rules=dict(RULES, max_chars_per_line=42, max_lines=3))
            add("T_wrap_%dx%d_%s" % (W, H, anchor), "T", "render_preview", env("render_preview", preview(d, 1000000, W, H)),
                paths=["{OUT}/t_wrap_%dx%d_%s.png" % (W, H, anchor)], checks=["schema", "png", "safe_area"], anchor=anchor, W=W, H=H,
                safe=st2["safe_area"], max_lines=3, font_px=72)
    st3 = dict(STYLE, anchor="custom", position={"x": 0.25, "y": 0.3})
    d = document([phrase_cue(1, "سلام دنیا", 0, 3000000)], style=st3)
    add("T_custom_position", "T", "render_preview", env("render_preview", preview(d, 1000000)), paths=["{OUT}/t_custom.png"], checks=["schema", "png", "custom_pos"])
    st4 = dict(STYLE, anchor="custom")
    d = document([phrase_cue(1, "سلام دنیا", 0, 3000000)], style=st4)
    add("T_custom_without_position", "T", "render_preview", env("render_preview", preview(d, 1000000)), paths=["{OUT}/t_custom_nopos.png"],
        expect=["BBF_OK", "BBF_E_ARG"], checks=["schema"])
    # premultiplied -> straight alpha in the PNG: fills of known colour, no outline/shadow/background
    for name, fill in (("white", "#ffffffff"), ("orange", "#ff8000ff"), ("halfalpha", "#20c0ff80")):
        d = document([phrase_cue(1, "رنگ و آلفا", 0, 3000000)], style=dict(STYLE, fill=fill, font_size_px=80))
        add("T_alpha_" + name, "T", "render_preview", env("render_preview", preview(d, 1000000)), paths=["{OUT}/t_alpha_%s.png" % name],
            checks=["schema", "png", "alpha"], fill=fill)


def g_render(tpls):
    base = document([phrase_cue(1, "سلام به همه", 0, 2000000), phrase_cue(2, "امروز درباره‌ی Blueberry حرف می‌زنیم", 2000000, 5000000, start_id=4)])
    add("R01_base", "R", "render_preview", env("render_preview", preview(base, 3000000)), paths=["{OUT}/r01.png"], checks=["schema", "png", "result_file"], mode="twice")
    add("R02_no_cue_visible", "R", "render_preview", env("render_preview", preview(base, 9000000)), paths=["{OUT}/r02.png"], checks=["schema", "png", "empty_png"])
    add("R03_min_size", "R", "render_preview", env("render_preview", preview(base, 3000000, 16, 16)), paths=["{OUT}/r03.png"], checks=["schema", "png"])
    add("R04_size_8193", "R", "render_preview", env("render_preview", preview(base, 3000000, 8193, 16)), paths=["{OUT}/r04.png"], expect="BBF_E_ARG", checks=["schema", "error_envelope", "no_file"])
    add("R05_persian_output_name", "R", "render_preview", env("render_preview", preview(base, 3000000, name="پیش‌نمایش.png")), paths=["{OUT}/پیش‌نمایش ۱.png"], checks=["schema", "png", "result_file"])
    # output location policy
    pol = [("relative", "r06.png", "BBF_E_FORBIDDEN"), ("dotdot", "{OUT}/../r07.png", "BBF_E_FORBIDDEN"), ("unc", "\\\\localhost\\c$\\r08.png", "BBF_E_FORBIDDEN"),
           ("longprefix", "\\\\?\\{OUTW}\\r09.png", "BBF_E_FORBIDDEN"), ("ads", "{OUT}/r10.png:stream", "BBF_E_FORBIDDEN"), ("device", "{OUT}/CON.png", "BBF_E_FORBIDDEN"),
           ("ext", "{OUT}/r12.bmp", "BBF_E_FORBIDDEN"), ("missing_dir", "{OUT}/nodir/r13.png", "BBF_E_NOT_FOUND"), ("is_dir", "{OUT}/adir.png", ["BBF_E_ARG", "BBF_E_FORBIDDEN"]),
           ("trailing_dot", "{OUT}/r15.png.", "BBF_E_FORBIDDEN"), ("upper_ext", "{OUT}/R16.PNG", "BBF_OK")]
    for nm, p, ex in pol:
        add("R_path_" + nm, "R", "render_preview", env("render_preview", preview(base, 3000000)), paths=[p], expect=ex,
            checks=["schema"] + (["error_envelope", "no_stray"] if ex != "BBF_OK" else ["png"]))
    so = document([cue(1, 0, 2000000, [("سلام", 0, 2000000)], so={"fill": "#ff0000ff"})])
    add("R20_style_override", "R", "render_preview", env("render_preview", preview(so, 1000000)), paths=["{OUT}/r20.png"], expect="BBF_E_UNSUPPORTED", checks=["schema", "error_envelope", "no_file"])
    nf = document([phrase_cue(1, "سلام", 0, 2000000)], style=dict(STYLE, font_family="NoSuchFamily"))
    add("R21_font_not_installed", "R", "render_preview", env("render_preview", preview(nf, 1000000)), paths=["{OUT}/r21.png"], expect=["BBF_E_UNAVAILABLE", "BBF_E_NOT_FOUND"], checks=["schema", "error_envelope"])
    ov = document([phrase_cue(1, "یک", 0, 2000000), phrase_cue(2, "دو", 1000000, 3000000)])
    add("R22_overlapping_cues", "R", "render_preview", env("render_preview", preview(ov, 1500000)), paths=["{OUT}/r22.png"], expect="BBF_E_ARG", checks=["schema", "error_envelope"])
    ew = document([dict(cue(1, 0, 2000000, [("یک", 0, 2000000)]), words=[])])
    add("R23_cue_without_words", "R", "render_preview", env("render_preview", preview(ew, 1000000)), paths=["{OUT}/r23.png"], expect="BBF_E_ARG", checks=["schema", "error_envelope"])
    wo = document([cue(1, 0, 2000000, [("یک", 1000000, 1500000), ("دو", 0, 500000)])])
    add("R24_words_unordered_in_cue", "R", "render_preview", env("render_preview", preview(wo, 1000000)), paths=["{OUT}/r24.png"], expect=["BBF_OK", "BBF_E_ARG"], checks=["schema"])
    # template identity pins
    k = tpls["bb.karaoke"]
    def tdoc(tid, ver, sha, params=None, at=None):
        return document([phrase_cue(1, "قیمتش چقدر است؟", 0, 3000000), phrase_cue(2, "خیلی ارزان است", 3000000, 6000000, start_id=4)],
                        sref={"template_id": tid, "template_version": ver, "template_sha256": sha, "params": params or {}})
    add("P01_pin_exact", "P", "render_preview", env("render_preview", preview(tdoc("bb.karaoke", "1.0.0", k["sha"]), 1500000)), paths=["{OUT}/p01.png"], checks=["schema", "png"])
    add("P02_pin_wrong_sha", "P", "render_preview", env("render_preview", preview(tdoc("bb.karaoke", "1.0.0", "11" * 32), 1500000)), paths=["{OUT}/p02.png"], expect="BBF_E_VERIFY", checks=["schema", "error_envelope"])
    add("P03_pin_version_not_installed", "P", "render_preview", env("render_preview", preview(tdoc("bb.karaoke", "1.0.1", k["sha"]), 1500000)), paths=["{OUT}/p03.png"],
        expect=["BBF_E_NOT_FOUND", "BBF_E_UNAVAILABLE", "BBF_E_VERIFY"], checks=["schema", "pin_observation"])
    add("P04_pin_id_not_installed", "P", "render_preview", env("render_preview", preview(tdoc("qa.no-such-template", "1.0.0", k["sha"]), 1500000)), paths=["{OUT}/p04.png"],
        expect=["BBF_E_NOT_FOUND", "BBF_E_UNAVAILABLE"], checks=["schema", "pin_observation"])
    st = tpls["community.sticker-tilt"]
    add("P05_pin_sticker_1_0_1", "P", "render_preview", env("render_preview", preview(tdoc("community.sticker-tilt", "1.0.1", st["sha"]), 1500000)), paths=["{OUT}/p05.png"], checks=["schema", "png"])
    add("P06_pin_sticker_as_1_0_0", "P", "render_preview", env("render_preview", preview(tdoc("community.sticker-tilt", "1.0.0", st["sha"]), 1500000)), paths=["{OUT}/p06.png"],
        expect=["BBF_E_NOT_FOUND", "BBF_E_UNAVAILABLE", "BBF_E_VERIFY"], checks=["schema", "pin_observation"])
    params = [k2["id"] for k2 in k["params"]] if k.get("params") else []
    add("P07_param_valid", "P", "render_preview", env("render_preview", preview(tdoc("bb.karaoke", "1.0.0", k["sha"], k.get("valid_param", {})), 1500000)), paths=["{OUT}/p07.png"], checks=["schema", "png"], params=params)
    add("P08_param_unknown", "P", "render_preview", env("render_preview", preview(tdoc("bb.karaoke", "1.0.0", k["sha"], {"qa_unknown": 1}), 1500000)), paths=["{OUT}/p08.png"], expect="BBF_E_ARG", checks=["schema", "error_envelope"])
    if k.get("bad_param"):
        add("P09_param_out_of_range", "P", "render_preview", env("render_preview", preview(tdoc("bb.karaoke", "1.0.0", k["sha"], k["bad_param"]), 1500000)), paths=["{OUT}/p09.png"], expect="BBF_E_ARG", checks=["schema", "error_envelope"])
    add("P10_param_object", "P", "render_preview", env("render_preview", preview(tdoc("bb.karaoke", "1.0.0", k["sha"], {(params[0] if params else "accent"): {"x": 1}}), 1500000)), paths=["{OUT}/p10.png"], expect="BBF_E_ARG", checks=["schema", "error_envelope"])
    # all 13 templates
    for tid, t in sorted(tpls.items()):
        refused = tid in ("bb.product-price", "bb.subject-depth")
        for at in (200000, 1500000, 2900000):
            add("M_%s_%d" % (tid, at), "M", "render_preview", env("render_preview", preview(tdoc(tid, t["version"], t["sha"]), at)), paths=["{OUT}/m_%s_%d.png" % (tid, at)],
                expect="BBF_E_UNSUPPORTED" if refused else "BBF_OK", checks=["schema"] + (["error_envelope"] if refused else ["png", "ink"]), template=tid)
    # Style absent / null / value (IR-02) on a template that declares outline + background (bb.outline / bb.animated-pill)
    for tid in ("bb.outline", "bb.animated-pill", "bb.neon-glow"):
        t = tpls[tid]
        for mode in ("absent", "null", "value"):
            s2 = dict(STYLE, font_size_px=80)
            for m in ("outline", "shadow", "background", "highlight"):
                if mode == "null":
                    s2[m] = None
                elif mode == "value":
                    s2[m] = {"outline": {"color": "#00ff00ff", "width_px": 6}, "shadow": {"color": "#0000ffff", "dx": 6, "dy": 6, "blur": 0},
                             "background": "#ff00ffff", "highlight": "#ffff00ff"}[m]
            d = document([phrase_cue(1, "سلام دنیا", 0, 3000000, hl_index=1)], style=s2, sref={"template_id": tid, "template_version": "1.0.0", "template_sha256": t["sha"], "params": {}})
            add("S_%s_%s" % (tid, mode), "S", "render_preview", env("render_preview", preview(d, 1500000)), paths=["{OUT}/s_%s_%s.png" % (tid, mode)],
                checks=["schema", "png", "style_members"], template=tid, style_mode=mode)
    # resource-bound cases: run isolated in a child process with a timeout (a crash or hang is recorded, not fatal)
    def iso(cid, style_mut, W=1080, H=1920, text="سلام دنیا", note=""):
        s3 = dict(STYLE); style_mut(s3)
        d = document([phrase_cue(1, text, 0, 3000000)], style=s3, media=dict(MEDIA_V, width=W, height=H))
        add(cid, "B", "render_preview", env("render_preview", preview(d, 1000000, W, H)), paths=["{OUT}/%s.png" % cid.lower()], mode="isolate",
            expect=["BBF_OK", "BBF_E_ARG", "BBF_E_UNSUPPORTED"], checks=["schema", "bounded"], note=note)
    iso("B01_shadow_blur_64", lambda s: s.update(shadow={"color": "#000000ff", "dx": 4, "dy": 4, "blur": 64}), note="large but plausible")
    iso("B02_shadow_blur_2000", lambda s: s.update(shadow={"color": "#000000ff", "dx": 4, "dy": 4, "blur": 2000}), note="schema: blur >= 0, no maximum")
    iso("B03_shadow_blur_1e6", lambda s: s.update(shadow={"color": "#000000ff", "dx": 4, "dy": 4, "blur": 1000000}))
    iso("B04_shadow_blur_1e300", lambda s: s.update(shadow={"color": "#000000ff", "dx": 4, "dy": 4, "blur": 1e300}))
    iso("B05_shadow_dx_1e300", lambda s: s.update(shadow={"color": "#000000ff", "dx": 1e300, "dy": -1e300, "blur": 0}))
    iso("B06_safe_area_all_half", lambda s: s.update(safe_area={"top": 0.5, "bottom": 0.5, "left": 0.5, "right": 0.5}))
    iso("B07_8192_font512_outline64", lambda s: s.update(font_size_px=512, outline={"color": "#000000ff", "width_px": 64}), 8192, 8192, note="largest contract-valid frame")
    iso("B08_media_1x1_font512", lambda s: s.update(font_size_px=512), note="ref size 1x1 -> scale")
    big = document([cue(1, 0, 3000000, [("ب" * 200, 0, 3000000)] * 64, lines=3)])
    add("B09_64_words_of_200", "B", "render_preview", env("render_preview", preview(big, 1000000)), paths=["{OUT}/b09.png"], mode="isolate",
        expect=["BBF_OK", "BBF_E_ARG", "BBF_E_UNSUPPORTED"], checks=["schema", "bounded"])
    many = document([phrase_cue(i + 1, "کلمه%d و بعدی" % i, i * 300000, i * 300000 + 250000, start_id=3 * i + 1) for i in range(20000)])
    add("B10_20000_cue_document", "B", "render_preview", env("render_preview", preview(many, 19999 * 300000 + 100000)), paths=["{OUT}/b10.png"], mode="isolate",
        expect="BBF_OK", checks=["schema", "bounded", "png"])
    heavy = document([phrase_cue(1, "این یک پیش‌نمایش سنگین برای آزمون لغو است و چند خط دارد", 0, 6000000, lines=3)],
                     style=dict(STYLE, font_size_px=200, outline={"color": "#000000ff", "width_px": 24}, shadow={"color": "#000000c0", "dx": 10, "dy": 10, "blur": 40}),
                     rules=dict(RULES, max_chars_per_line=20, max_lines=3))
    req_only("N_heavy_preview", env("render_preview", preview(heavy, 3000000, 4096, 4096)))
    add("B11_preview_deadline_1ms", "B", "render_preview", env("render_preview", preview(heavy, 3000000, 4096, 4096), deadline=1), paths=["{OUT}/b11.png"],
        expect="BBF_E_TIMEOUT", checks=["schema", "error_envelope", "no_file", "no_stray"])
    return base


SPECIAL = ["<b>پررنگ</b>", "{\\an8}بالا", "a\\Nb", "-->", "&amp;", "C:\\path", "100%", "a,b", "خط\nدوم", "\"quote\"", "<c.hl>x</c>", "تب\tدار"]


def g_export(base):
    mixed = document([phrase_cue(1, "Blueberry یک نرم‌افزار است", 500000, 2500000),
                      phrase_cue(2, "سلام Hello world", 2500000, 4000000, direction="ltr", start_id=10),
                      cue(3, 4000000, 4000900, [("کوتاه", 4000000, 4000900)], start_id=20),
                      cue(4, 4000900, 4001500, [("کوتاه‌تر", 4000900, 4001500)], start_id=21),
                      cue(5, 4001500, 6000000, [(w, 4001500 + 100000 * i, 4001500 + 100000 * (i + 1), i == 2) for i, w in enumerate(SPECIAL)], lines=3, start_id=30),
                      phrase_cue(6, "زمان بزرگ", 359999 * 1000000, 360000 * 1000000 + 999999, start_id=60)],
                     style=dict(STYLE, highlight="#ffd54fff", outline={"color": "#000000cc", "width_px": 4}, shadow={"color": "#00000080", "dx": 3, "dy": 4, "blur": 2},
                                background="#10203080"))
    for op, ext in (("export_srt", "srt"), ("export_ass", "ass"), ("export_vtt", "vtt")):
        add("X_%s_mixed" % ext, "X", op, env(op, export(op, mixed, "mixed." + ext)), paths=["{OUT}/x_mixed.%s" % ext], checks=["schema", "result_file", "export_" + ext], doc=mixed)
        add("X_%s_base" % ext, "X", op, env(op, export(op, base, "base." + ext)), paths=["{OUT}/x_base.%s" % ext], checks=["schema", "result_file", "export_" + ext], doc=base, mode="twice")
        so = document([cue(1, 0, 2000000, [("سلام", 0, 2000000)], so={"fill": "#ff0000ff"})])
        add("X_%s_style_override" % ext, "X", op, env(op, export(op, so, "so." + ext)), paths=["{OUT}/x_so.%s" % ext], expect="BBF_E_UNSUPPORTED", checks=["schema", "error_envelope", "no_file"],
            doc_claim="SUBTITLE_ENGINE.md section 6 / IR-05: export refuses a non-null style_override")
        for nm, fam in (("comma_newline", "Vazir,mat\n[Events]\nDialogue: 0,0:00:00.00,0:00:09.00,Default,,0,0,0,,INJECTED"),
                        ("css_break", "Vazirmatn\"; color: red }\n\n00:00:00.000 --> 00:00:09.000\nINJECTED\n\nNOTE")):
            d = document([phrase_cue(1, "سلام دنیا", 0, 2000000)], style=dict(STYLE, font_family=fam))
            if TARGET and ext == "ass":   # PH06-I-QA02: the documented refusal (SUBTITLE_ENGINE section 6) is allowed; if written, the
                # original structure and injection checks still apply in full; if refused, nothing may be written
                add("X_%s_family_%s" % (ext, nm), "X", op, env(op, export(op, d, "fam." + ext)), paths=["{OUT}/x_fam_%s.%s" % (nm, ext)],
                    expect=["BBF_OK", "BBF_E_ARG", "BBF_E_UNSUPPORTED"], checks=["schema", "export_" + ext, "injection", "error_envelope", "no_file"], doc=d, family=fam)
                continue
            add("X_%s_family_%s" % (ext, nm), "X", op, env(op, export(op, d, "fam." + ext)), paths=["{OUT}/x_fam_%s.%s" % (nm, ext)],
                expect=["BBF_OK", "BBF_E_ARG"], checks=["schema", "export_" + ext, "injection"], doc=d, family=fam)
        add("X_%s_wrong_ext" % ext, "X", op, env(op, export(op, base, "w.txt")), paths=["{OUT}/x_wrong.txt"], expect="BBF_E_FORBIDDEN", checks=["schema", "error_envelope", "no_file"])
    # round trip SRT -> import_srt
    add("X_rt_import", "X", "import_srt", env("import_srt", importreq("utf-8", "rt.srt")), paths=["{OUT}/x_mixed.srt"], checks=["schema", "roundtrip:X_srt_mixed"])
    add("X_rt_import_base", "X", "import_srt", env("import_srt", importreq("auto", "rtb.srt")), paths=["{OUT}/x_base.srt"], checks=["schema", "roundtrip:X_srt_base"])


def g_import():
    fa = ["سلام به همه", "این یک آزمون است", "پ چ ژ گ ک ی و نیم‌فاصله"]
    def srt(cues, nl="\r\n"):
        out = []
        for i, (s, e, lines) in enumerate(cues):
            out.append("%d%s%s --> %s%s%s%s" % (i + 1, nl, s, e, nl, nl.join(lines), nl))
        return nl.join(out)
    basic = [("00:00:01,000", "00:00:02,500", [fa[0]]), ("00:00:03,000", "00:00:04,000", [fa[1], "Line two"]), ("00:00:05,000", "00:00:06,000", [fa[2]])]
    txt = srt(basic)
    expect_basic = [(1000000, 2500000, [fa[0]]), (3000000, 4000000, [fa[1], "Line two"]), (5000000, 6000000, [fa[2]])]
    I = [
        ("I01_utf8", txt.encode("utf-8"), "utf-8", "BBF_OK", expect_basic, []),
        ("I02_utf8_bom", b"\xef\xbb\xbf" + txt.encode("utf-8"), "auto", "BBF_OK", expect_basic, []),
        ("I03_utf16le_bom", b"\xff\xfe" + txt.encode("utf-16-le"), "auto", "BBF_OK", expect_basic, []),
        ("I04_utf16be_bom", b"\xfe\xff" + txt.encode("utf-16-be"), "auto", "BBF_OK", expect_basic, []),
        ("I05_utf16le_declared_utf8", b"\xff\xfe" + txt.encode("utf-16-le"), "utf-8", ["BBF_OK"], None, None),
        ("I06_cp1256_auto", txt.replace("\u06cc", "\u064a").encode("cp1256"), "auto", "BBF_OK",
         [(a, b, [x.replace("\u06cc", "\u064a") for x in c]) for a, b, c in expect_basic], []),
        ("I07_cp1256_declared_utf8", txt.replace("\u06cc", "\u064a").encode("cp1256"), "utf-8", "BBF_OK", None, ["encoding_replaced"]),
        ("I08_invalid_utf8_line", txt.encode("utf-8").replace("آزمون".encode(), b"\xc3\x28"), "utf-8", "BBF_OK", None, ["encoding_replaced"]),
        ("I09_lf_only", srt(basic, "\n").encode(), "utf-8", "BBF_OK", expect_basic, []),
        ("I10_cr_only", srt(basic, "\r").encode(), "utf-8", "BBF_OK", None, None),
        ("I11_bad_timestamps", srt([("00:00:01,000", "00:00:02,000", ["خوب"]), ("00:00:3,000", "00:00:04,000", ["بد ۱"]), ("00:61:00,000", "00:62:00,000", ["بد ۲"]),
                                    ("00:00:05,000", "00:00:05,000", ["صفر"]), ("00:00:07,000", "00:00:06,000", ["معکوس"]), ("00:00:08.5", "00:00:09.25", ["نقطه"]),
                                    ("100:00:00,000", "100:00:01,000", ["ساعت سه‌رقمی"]), ("00:00:10,0000", "00:00:11,000", ["چهار رقم"])]).encode(), "utf-8", "BBF_OK", None, ["bad_timestamp"]),
        ("I12_overlap", srt([("00:00:01,000", "00:00:05,000", ["اول"]), ("00:00:03,000", "00:00:04,000", ["دوم"]), ("00:00:03,000", "00:00:06,000", ["سوم"])]).encode(), "utf-8", "BBF_OK", None, ["overlap_trimmed"]),
        ("I13_out_of_order", srt([("00:00:05,000", "00:00:06,000", ["سوم"]), ("00:00:01,000", "00:00:02,000", ["اول"]), ("00:00:03,000", "00:00:04,000", ["دوم"])]).encode(), "utf-8", "BBF_OK",
         [(1000000, 2000000, ["اول"]), (3000000, 4000000, ["دوم"]), (5000000, 6000000, ["سوم"])], []),
        ("I14_missing_blank_line", "1\r\n00:00:01,000 --> 00:00:02,000\r\nاول\r\n2\r\n00:00:03,000 --> 00:00:04,000\r\nدوم\r\n".encode(), "utf-8", "BBF_OK", None, None),
        ("I15_too_many_lines", srt([("00:00:01,000", "00:00:02,000", ["۱", "۲", "۳", "۴", "۵"])]).encode(), "utf-8", "BBF_OK", None, ["too_many_lines"]),
        ("I16_empty_cue", srt([("00:00:01,000", "00:00:02,000", ["   "]), ("00:00:03,000", "00:00:04,000", ["متن"])]).encode(), "utf-8", "BBF_OK", None, ["empty_cue"]),
        ("I17_501_chars", srt([("00:00:01,000", "00:00:02,000", ["ب" * 501])]).encode(), "utf-8", "BBF_OK", None, None),
        ("I18_markup", srt([("00:00:01,000", "00:00:02,000", ["<i>کج</i> <b>پررنگ</b> {\\an8}<font color=\"#ff0000\">قرمز</font>"])]).encode(), "utf-8", "BBF_OK",
         [(1000000, 2000000, ["کج پررنگ قرمز"])], []),
        ("I19_empty_file", b"", "auto", "BBF_OK", [], []),
        ("I20_nul_bytes", txt.encode("utf-8").replace(b"Line two", b"Line\x00two"), "utf-8", "BBF_OK", None, ["encoding_replaced"]),
        ("I21_spaces_tabs", "1\r\n  00:00:01,000   -->   00:00:02,000  \r\nفاصله\r\n\r\n2\r\n\t00:00:03,000 --> 00:00:04,000\r\nتب\r\n".encode(), "utf-8", "BBF_OK", None, None),
        ("I22_utf16le_odd_length", b"\xff\xfe" + txt.encode("utf-16-le") + b"\x41", "auto", "BBF_OK", None, ["encoding_replaced"]),
    ]
    for cid, data, enc, ex, exp_cues, exp_warn in I:
        p = wfile(cid.lower() + ".srt", data)
        add(cid, "I", "import_srt", env("import_srt", importreq(enc, cid.lower() + ".srt")), paths=[p], expect=ex if isinstance(ex, list) else [ex],
            checks=["schema", "import_expect"], exp_cues=exp_cues, exp_warn=exp_warn)
    p = wfile("i30_20001.srt", srt([("%02d:%02d:%02d,000" % (k // 3600, (k // 60) % 60, k % 60), "%02d:%02d:%02d,500" % (k // 3600, (k // 60) % 60, k % 60), ["x%d" % k]) for k in range(20001)]).encode())
    add("I30_20001_cues", "I", "import_srt", env("import_srt", importreq("utf-8", "a.srt")), paths=[p], expect="BBF_E_UNSUPPORTED", checks=["schema", "error_envelope"])
    add("I31_missing_file", "I", "import_srt", env("import_srt", importreq("utf-8", "a.srt")), paths=["{IN}/does_not_exist.srt"], expect="BBF_E_NOT_FOUND", checks=["schema", "error_envelope"])
    add("I32_relative_path", "I", "import_srt", env("import_srt", importreq("utf-8", "a.srt")), paths=["i01_utf8.srt"], expect="BBF_E_FORBIDDEN", checks=["schema", "error_envelope"])
    add("I33_64MiB_plus", "I", "import_srt", env("import_srt", importreq("utf-8", "big.srt")), paths=["{IN}/big.srt"], expect="BBF_E_UNSUPPORTED", checks=["schema", "error_envelope"], make_big=64 * 1024 * 1024 + 1)
    add("I34_bad_encoding_name", "I", "import_srt", env("import_srt", importreq("cp1256", "a.srt")), paths=["{IN}/i01_utf8.srt"], expect="BBF_E_ARG", checks=["schema", "error_envelope"])
    add("I35_persian_path", "I", "import_srt", env("import_srt", importreq("utf-8", "زیرنویس.srt")), paths=[wfile("زیرنویس فارسی.srt", txt.encode("utf-8"))], checks=["schema", "import_expect"],
        exp_cues=expect_basic, exp_warn=[])


def g_seek(tpls):
    """deterministic seek + no-input playback: same frames in forward order (process 1) and reverse order (process 2)"""
    text1, text2 = "این یک آزمون حرکت است", "و بدون ورودی پخش می‌شود"
    seq = []
    for tid in ("bb.karaoke", "bb.word-pop", "bb.kinetic-energy", "bb.animated-pill"):
        t = tpls[tid]
        d = document([phrase_cue(1, text1, 0, 2500000), phrase_cue(2, text2, 2500000, 5000000, start_id=6)],
                     sref={"template_id": tid, "template_version": "1.0.0", "template_sha256": t["sha"], "params": {}})
        for i in range(0, 150):   # 5 s at 30 fps
            at = i * 1000000 // 30
            cid = "K_%s_%03d" % (tid, i)
            add(cid, "K", "render_preview", env("render_preview", preview(d, at, 540, 960)), paths=["{OUT}/k/%s.png" % cid], checks=["png"], template=tid, at=at, frame=i)
            seq.append(cid)
    return seq


def template_index(pack):
    out = {}
    root = os.path.join(pack, "templates")
    for tid in os.listdir(root):
        for ver in os.listdir(os.path.join(root, tid)):
            b = open(os.path.join(root, tid, ver, "template.json"), "rb").read()
            j = json.loads(b)
            ps = j.get("params") or []
            ent = {"version": ver, "sha": hashlib.sha256(b).hexdigest(), "bytes": len(b), "params": ps, "requires": j.get("requires", []),
                   "states": j.get("states") or {}, "base": j.get("style") or {}, "background": j.get("background")}
            for p in ps:
                if p.get("type") == "number" and "max" in p and "bad_param" not in ent:
                    ent["bad_param"] = {p["id"]: p["max"] + 1000}
                    ent.setdefault("valid_param", {})[p["id"]] = p["max"]
                if p.get("type") == "color" and "color_param" not in ent:
                    ent["color_param"] = p["id"]
                    ent.setdefault("valid_param", {})[p["id"]] = "#00E0A4"
            out[tid] = ent
    return out


# ------------------------------------------------------------------ PH06-I-QA02 targeted delta cases (group D; only with QA_TARGET)
def g_delta(tpls):
    U = ["BBF_E_UNSUPPORTED"]
    def iso(cid, style, W=1080, H=1920, text="سلام دنیا", expect=("BBF_OK",), media=None, sref=None, at=1000000, checks=("schema", "bounded"), **meta):
        d = document([phrase_cue(1, text, 0, 3000000)], style=style, media=media or dict(MEDIA_V), sref=sref or NOTPL)
        chk = list(checks) + (["png"] if expect == ("BBF_OK",) else ["error_envelope", "no_file", "no_stray"])
        add(cid, "D", "render_preview", env("render_preview", preview(d, at, W, H)), paths=["{OUT}/d/%s.png" % cid.lower()], mode="isolate",
            expect=list(expect), checks=chk, **meta)
    sh = lambda **k: dict(STYLE, shadow=dict({"color": "#000000ff", "dx": 4, "dy": 4, "blur": 0}, **k))
    # F1 limits (SUBTITLE_ENGINE 4.1), s = 1 at 1080x1920 for a 1080x1920 document
    iso("D1_blur_r256_limit", sh(blur=512), note="radius blur*s/2 = 256 (limit)")
    iso("D1_blur_r256_5_over", sh(blur=513), expect=U)
    iso("D1_blur_inf_like_1e308", sh(blur=1e308), expect=U)
    iso("D1_dx_16384_limit", sh(dx=16384), note="|dx|*s = 16384 (limit)")
    iso("D1_dx_16385_over", sh(dx=16385), expect=U)
    iso("D1_dy_neg_1e300", sh(dy=-1e300), expect=U)
    iso("D1_font_512_schema_max", dict(STYLE, font_size_px=512), note="schema maximum; 512 * s(1) <= 600")
    # scale s = min(8192/1080, 8192/1920) = 4.2667: 140 px -> 597.3 OK; 141 px -> 601.6 refused; outline 60 -> 256 OK, 61 -> 260 refused
    iso("D1_scaled_font_140_8192", dict(STYLE, font_size_px=140), 8192, 8192)
    iso("D1_scaled_font_141_8192", dict(STYLE, font_size_px=141), 8192, 8192, expect=U)
    iso("D1_scaled_outline_60_8192", dict(STYLE, font_size_px=100, outline={"color": "#000000ff", "width_px": 60}), 8192, 8192)
    iso("D1_scaled_outline_61_8192", dict(STYLE, font_size_px=100, outline={"color": "#000000ff", "width_px": 61}), 8192, 8192, expect=U)
    iso("D1_worst_accepted_8192", dict(STYLE, font_size_px=140, outline={"color": "#000000ff", "width_px": 60},
                                       shadow={"color": "#000000ff", "dx": 3840, "dy": 3840, "blur": 120}), 8192, 8192,
        text="این یک جمله‌ی بلند برای بدترین حالت پذیرفته است", note="largest accepted font/outline/blur at 8192x8192")
    # exact binary scale s = 2 (2160x3840 for a 1080x1920 document): blur 256 -> radius 256 (limit), dx 8192 -> 16384 (limit)
    iso("D1_s2_blur_256_limit", dict(STYLE, shadow={"color": "#000000ff", "dx": 8192, "dy": 4, "blur": 256}), 2160, 3840, note="exact limit at s = 2")
    iso("D1_s2_blur_257_over", dict(STYLE, shadow={"color": "#000000ff", "dx": 4, "dy": 4, "blur": 257}), 2160, 3840, expect=U)
    k = tpls["bb.karaoke"]
    iso("D1_template_scale_1_6_font_512", dict(STYLE, font_size_px=512), expect=("BBF_OK", "BBF_E_UNSUPPORTED", "BBF_E_ARG"),
        sref={"template_id": "bb.karaoke", "template_version": "1.0.0", "template_sha256": k["sha"], "params": {"size": 1.6}},
        note="template word scaling 512 x 1.6 = 819 px: refused or kept in range, bounded")
    # F2: ASS / VTT family handling, Persian family preserved
    for nm, fam, exps in (("persian", "وزیرمتن", {"ass": ["BBF_OK"], "vtt": ["BBF_OK"]}),
                          ("quote_brace", 'Vazir "x" {y} \\ z', {"ass": ["BBF_OK", "BBF_E_UNSUPPORTED"], "vtt": ["BBF_OK"]}),
                          ("newline_only", "Vazir\nmatn", {"ass": ["BBF_OK", "BBF_E_UNSUPPORTED"], "vtt": ["BBF_OK", "BBF_E_UNSUPPORTED"]}),
                          ("u2028", "Vazir\u2028[Events]", {"ass": ["BBF_OK", "BBF_E_UNSUPPORTED"], "vtt": ["BBF_OK", "BBF_E_UNSUPPORTED"]}),
                          ("at_lead", "@Vazirmatn", {"ass": ["BBF_E_UNSUPPORTED"], "vtt": ["BBF_OK"]})):
        fam = fam.encode().decode("unicode_escape") if "\\u" in fam or "\\n" in fam else fam
        d = document([phrase_cue(1, "سلامِ دنیای «فارسی» ۱۴۰۵", 0, 2000000)], style=dict(STYLE, font_family=fam))
        for op, ext in (("export_ass", "ass"), ("export_vtt", "vtt")):
            add("D2_%s_family_%s" % (ext, nm), "D", op, env(op, export(op, d, "f." + ext)), paths=["{OUT}/d/f_%s.%s" % (nm, ext)], expect=exps[ext],
                checks=["schema", "export_" + ext, "injection", "family_literal", "error_envelope", "no_file"], doc=d, family=fam)
    # F2 / F2-R1: SRT literal text and timing-shaped text
    lit = document([cue(1, 0, 2000000, [("الف", 0, 500000), ("-->", 500000, 1000000), ("ب", 1000000, 2000000)]),
                    cue(2, 2000000, 4000000, [("a-->b", 2000000, 3000000), ("<b>x</b>", 3000000, 4000000)], direction="ltr", start_id=4)])
    tsh = document([cue(1, 0, 2000000, [("00:00:05,000", 0, 500000), ("-->", 500000, 1000000), ("00:00:09,000", 1000000, 2000000)], direction="ltr"),
                    cue(2, 2000000, 4000000, [("خط\n\n2\n00:00:05,000 --> 00:00:09,000\nINJECTED", 2000000, 4000000)], start_id=4)])
    litn = document([cue(1, 0, 2000000, [("الف", 0, 500000), ("-->", 500000, 1000000), ("ب", 1000000, 2000000)]),
                     cue(2, 2000000, 4000000, [("a-->b", 2000000, 3000000), ("x-->", 3000000, 4000000)], direction="ltr", start_id=4)])
    for nm, d in (("literal", lit), ("literal_nomarkup", litn), ("timing_shaped", tsh)):
        add("D2R1_srt_%s" % nm, "D", "export_srt", env("export_srt", export("export_srt", d, nm + ".srt")), paths=["{OUT}/d/%s.srt" % nm],
            checks=["schema", "result_file", "srt_text_exact" if nm.startswith("literal") else "srt_timing_shaped", "injection"], doc=d)
        add("D2R1_rt_%s" % nm, "D", "import_srt", env("import_srt", importreq("utf-8", nm + "_rt.srt")), paths=["{OUT}/d/%s.srt" % nm],
            checks=["schema", "roundtrip_exact:D2R1_srt_%s" % nm])
    # F3: built-in pin variants
    bi = TARGET["builtin_style_ref"]
    for nm, ref, ex in (("builtin_exact", bi, ["BBF_OK"]), ("builtin_other_version", dict(bi, template_version="1.0.1"), ["BBF_E_NOT_FOUND"]),
                        ("builtin_other_sha", dict(bi, template_sha256="22" * 32), ["BBF_E_VERIFY"]), ("builtin_param", dict(bi, params={"size": 1}), ["BBF_E_ARG"]),
                        ("pinned_other_tpl_version", {"template_id": "bb.outline", "template_version": "2.0.0", "template_sha256": tpls["bb.outline"]["sha"], "params": {}}, ["BBF_E_NOT_FOUND"])):
        d = document([phrase_cue(1, "سلام دنیا", 0, 3000000)], sref=ref)
        add("D3_" + nm, "D", "render_preview", env("render_preview", preview(d, 1000000)), paths=["{OUT}/d/p_%s.png" % nm], expect=ex,
            checks=["schema"] + (["png", "ink"] if ex == ["BBF_OK"] else ["error_envelope", "no_file"]))
    # F4: the same invalid documents across every operation that takes a document
    ew = document([dict(cue(1, 0, 2000000, [("یک", 0, 2000000)]), words=[])])
    so = document([cue(1, 0, 2000000, [("سلام", 0, 2000000)], so={"fill": "#ff0000ff"})])
    for nm, d, ex in (("empty_words", ew, "BBF_E_ARG"), ("style_override", so, "BBF_E_UNSUPPORTED")):
        add("D4_%s_render" % nm, "D", "render_preview", env("render_preview", preview(d, 1000000)), paths=["{OUT}/d/v_%s.png" % nm], expect=ex, checks=["schema", "error_envelope", "no_file"])
        for op, ext in (("export_srt", "srt"), ("export_ass", "ass"), ("export_vtt", "vtt")):
            add("D4_%s_%s" % (nm, ext), "D", op, env(op, export(op, d, "v." + ext)), paths=["{OUT}/d/v_%s.%s" % (nm, ext)], expect=ex, checks=["schema", "error_envelope", "no_file"])
    # F5: temporal bound of the last cue (word 1.0-1.5 s)
    t = transcript([("سلام", 1000000, 1500000)])
    add("D5_end_exactly_max", "D", "compose", env("compose", compose_input(t, rules=dict(RULES, min_cue_us=MAX - 1000000))), checks=["schema", "compose_preserve", "last_end:%d" % MAX], transcript=t)
    add("D5_end_max_plus_1", "D", "compose", env("compose", compose_input(t, rules=dict(RULES, min_cue_us=MAX - 1000000 + 1))), expect="BBF_E_UNSUPPORTED", checks=["schema", "error_envelope"], transcript=t)
    # F7: top placement with marks above the ascent, outline and shadow, both orientations
    marks = "آغازِ مُدَرِّسِ واقعاً «اُمّ» إن"
    for W, H in ((1080, 1920), (1920, 1080)):
        for nm, st in (("plain", dict(STYLE, font_size_px=80)),
                       ("outline_shadow_up", dict(STYLE, font_size_px=80, outline={"color": "#000000ff", "width_px": 10}, shadow={"color": "#000000ff", "dx": 0, "dy": -12, "blur": 8})),
                       ("outline_10", dict(STYLE, font_size_px=80, outline={"color": "#000000ff", "width_px": 10})),
                       ("shadow_up_12", dict(STYLE, font_size_px=80, shadow={"color": "#000000ff", "dx": 0, "dy": -12, "blur": 0})),
                       ("shadow_blur_8", dict(STYLE, font_size_px=80, shadow={"color": "#000000ff", "dx": 0, "dy": 0, "blur": 8})),
                       ("shadow_down_12", dict(STYLE, font_size_px=80, shadow={"color": "#000000ff", "dx": 0, "dy": 12, "blur": 8})),
                       ("background", dict(STYLE, font_size_px=80, background="#202020ff"))):
            st = dict(st, anchor="top_center", safe_area={"top": 0.1, "bottom": 0.1, "left": 0.08, "right": 0.08})
            d = document([phrase_cue(1, marks, 0, 3000000, lines=1)], style=st, media=dict(MEDIA_V, width=W, height=H), rules=dict(RULES, max_chars_per_line=40, max_lines=1))
            add("D7_top_%s_%dx%d" % (nm, W, H), "D", "render_preview", env("render_preview", preview(d, 1500000, W, H)), paths=["{OUT}/d/t_%s_%dx%d.png" % (nm, W, H)],
                checks=["schema", "png", "safe_area"], safe=st["safe_area"], max_lines=1, font_px=80, anchor="top_center")
    # F8: colours of the semantic highlight state and the active-word state, separated in time:
    #   act : t = 0.25 s, word 1 active, no word with CueWord.highlight
    #   hl  : t = 0.75 s (gap: no word active), word 3 has CueWord.highlight = true
    STYLE_HL = "#00ff00ff"
    for tid in ("bb.outline", "bb.kinetic-energy", "bb.viral-bold", "bb.word-pop", "bb.animated-pill", "bb.karaoke", "bb.phrase-stacking", "bb.neon-glow"):
        t = tpls[tid]
        #   hlp : t = 0.75 s (gap), word 1 (already spoken, visible in every template) has CueWord.highlight = true
        for scene, at, hl in (("act", 250000, None), ("hl", 750000, 2), ("hlp", 750000, 0)):
            words = [(w[0], w[1], w[2], i == hl) for i, w in enumerate([("سلام", 0, 500000), ("به", 1000000, 1500000), ("دنیا", 2000000, 2500000)])]
            for mode in ("absent", "null", "value"):
                s2 = dict(STYLE, font_size_px=96)
                if mode == "null":
                    s2["highlight"] = None
                elif mode == "value":
                    s2["highlight"] = STYLE_HL
                d = document([cue(1, 0, 3000000, words)], style=s2, sref={"template_id": tid, "template_version": t["version"], "template_sha256": t["sha"], "params": {}})
                add("D8_%s_%s_%s" % (tid, scene, mode), "D", "render_preview", env("render_preview", preview(d, at)), paths=["{OUT}/d/c_%s_%s_%s.png" % (tid, scene, mode)],
                    checks=["schema", "png", "colours"], template=tid, scene=scene, style_mode=mode, style_hl=STYLE_HL, fill=STYLE["fill"])


def main():
    global req_dir, in_dir
    cases_dir, pack = sys.argv[1], sys.argv[2]
    req_dir = os.path.join(cases_dir, "requests"); in_dir = os.path.join(cases_dir, "inputs")
    os.makedirs(req_dir, exist_ok=True); os.makedirs(in_dir, exist_ok=True)
    tpls = template_index(pack)
    g_abi(); g_compose(); g_typo()
    base = g_render(tpls)
    g_export(base); g_import()
    seq = g_seek(tpls)
    if TARGET:
        g_delta(tpls)
    for c in cases:
        if c.get("make_big") and os.environ.get("QA_MAKE_BIG", "1") == "1":
            with open(os.path.join(in_dir, "big.srt"), "wb") as f:
                blk = "1\r\n00:00:01,000 --> 00:00:02,000\r\nپر\r\n\r\n".encode("utf-8")
                f.write(blk * (c["make_big"] // len(blk) + 1))
    with open(os.path.join(cases_dir, "cases.json"), "w", encoding="utf-8") as f:
        json.dump({"cases": cases, "templates": tpls}, f, ensure_ascii=False, indent=0)
    byid = {c["id"]: c for c in cases}

    def line(c):
        return "\t".join([c["id"], c["mode"], c["request"], str(c["npaths"]), "|".join(c["paths"])]) + "\n"
    with open(os.path.join(cases_dir, "plan.tsv"), "w", encoding="utf-8", newline="\n") as f:
        for c in cases:
            f.write(line(c))
    with open(os.path.join(cases_dir, "plan_rev.tsv"), "w", encoding="utf-8", newline="\n") as f:
        for cid in reversed(seq):
            f.write(line(dict(byid[cid], paths=[p.replace("{OUT}/k/", "{OUT}/k2/") for p in byid[cid]["paths"]])))
    groups = {}
    for c in cases:
        groups[c["group"]] = groups.get(c["group"], 0) + 1
    print("cases", len(cases), groups, "templates", len(tpls))


if __name__ == "__main__":
    main()
