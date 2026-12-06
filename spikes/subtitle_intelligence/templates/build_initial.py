#!/usr/bin/env python3
"""Writes the initial Phase 01R-D template collection (templates/initial/<slug>/template.json) and copies the font files
each package declares from FONT_SRC.

  build_initial.py FONT_SRC_DIR [OUT_DIR]

Authoring note (provenance): every template below was written by hand as declarative data by the Phase 01R-D
implementation agent (itself an AI coding agent). They were NOT produced by the Template Factory generation prompt,
so they carry provenance.method = "manual". The three post-build templates (templates/post_build/) are the ones made
with the generation prompt and are labelled "ai-generated" with their inputs retained.
Design patterns are generic short-video caption conventions; no competitor asset or template was copied.
"""
import json, os, shutil, sys

SRC = sys.argv[1]
OUT = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "initial")
PROV = {"author": "Blueberry Phase 01R-D implementation agent (hand-written JSON)", "method": "manual", "license": "CC0-1.0 (template JSON); fonts OFL-1.1", "created": "2026-12-06"}
BASE_REQ = ["text.shaping.arabic", "text.bidi", "text.digits", "text.font_fallback", "layout.safe_area", "style.fill"]
FONT_FILES = {  # file -> (family, path inside FONT_SRC)
    "Vazirmatn-Black.ttf": "Vazirmatn", "Vazirmatn-ExtraBold.ttf": "Vazirmatn", "Vazirmatn-Light.ttf": "Vazirmatn", "Vazirmatn-Thin.ttf": "Vazirmatn",
    "Vazirmatn-RD-Bold.ttf": "Vazirmatn Round-Dots", "Lalezar-Regular.ttf": "Lalezar", "MarkaziText[wght].ttf": "Markazi Text",
    "NotoNaskhArabic[wght].ttf": "Noto Naskh Arabic"}
BUNDLED = {"Vazirmatn-Regular.ttf", "Vazirmatn-Medium.ttf", "Vazirmatn-SemiBold.ttf", "Vazirmatn-Bold.ttf", "Inter-Regular.ttf", "Inter-Bold.ttf"}

def P(id_, typ, default, fa, en, binds, mn=None, mx=None, choices=None):
    p = {"id": id_, "type": typ, "default": default, "label": {"fa": fa, "en": en}, "bind": binds}
    if mn is not None: p["min"] = mn; p["max"] = mx
    if choices: p["choices"] = choices
    return p
def accent(default, *paths): return P("accent", "color", default, "رنگ تأکید", "Accent colour", [{"path": x} for x in paths])
def size(): return P("size", "number", 1, "اندازه", "Size", [{"path": "typography.size", "op": "mul"}], 0.6, 1.6)
def ypos(d): return P("y", "number", d, "جای عمودی", "Vertical position", [{"path": "layout.y"}], 0.12, 0.88)

T = []
def tpl(slug, id_, name_fa, name_en, cat, desc_fa, desc_en, req, fonts, body, params, inspired, experimental=False):
    t = {"schema": "blueberry.template/1", "id": id_, "version": "1.0.0", "name": {"fa": name_fa, "en": name_en}, "category": cat,
         "description": {"fa": desc_fa, "en": desc_en + (" EXPERIMENTAL: needs an optional subject mask." if experimental else "")},
         "languages": ["fa", "en"], "directions": ["rtl", "ltr"], "renderer": {"min": "0.1.0", "max": "0.999.0"},
         "requires": BASE_REQ + req, "provenance": dict(PROV, inspired_by=inspired),
         "fonts": [{"file": f, "family": FONT_FILES.get(f, "Vazirmatn" if f.startswith("Vazir") else "Inter"), "license": "OFL-1.1", "source": "bundled" if f in BUNDLED else "package"} for f in fonts]}
    t.update(body); t["params"] = params; t["previews"] = {"image": "preview.png", "video": "preview.mp4"}
    T.append((slug, t, experimental))

tpl("viral-bold", "bb.viral-bold", "درشت وایرال", "Bold Viral", "viral",
    "واژه‌های درشت سفید با دورخط سیاه ضخیم؛ واژه‌ی فعال زرد و کمی بزرگ‌تر می‌شود.", "Heavy white words with a thick black outline; the spoken word turns yellow and grows slightly.",
    ["layout.phrase", "style.stroke", "style.shadow", "anim.pop", "anim.scale", "semantic.highlight"], ["Vazirmatn-Black.ttf"],
    {"typography": {"size": 0.058, "line_height": 1.22, "word_gap": 0.26, "digits": "persian"},
     "layout": {"mode": "phrase", "align": "center", "x": 0.5, "y": 0.66, "max_width": 0.86, "max_lines": 2, "max_chars": 18, "lead_in_ms": 80, "hold_ms": 200},
     "style": {"fill": "#FFFFFF", "stroke": "#000000", "stroke_width": 0.11, "shadow": "#00000099", "shadow_dx": 0.0, "shadow_dy": 0.06, "shadow_blur": 0.05},
     "states": {"active": {"fill": "#FFE14D", "scale": 1.08}, "highlight": {"fill": "#FFE14D"}},
     "semantic": {"highlight_threshold": 0.7, "max_highlight_ratio": 0.25, "suppress_fillers": True},
     "animation": [{"target": "phrase", "trigger": "in", "primitive": "pop", "from": 0.7, "duration_ms": 220, "easing": "out_back"},
                   {"target": "active", "trigger": "active", "primitive": "scale", "from": 1.1, "duration_ms": 90, "easing": "out_quad", "release_ms": 120}]},
    [accent("#FFE14D", "states.active.fill", "states.highlight.fill"), size(), ypos(0.66)], "generic high-contrast outlined short-video caption")

tpl("word-pop", "bb.word-pop", "پاپ تک‌واژه", "Word-by-Word Pop", "word-pop",
    "هر بار فقط یک واژه، بزرگ در وسط تصویر، با جهش کوتاه هنگام ادا شدن.", "One large word at a time in the centre of the frame, popping in as it is spoken.",
    ["layout.word", "style.stroke", "style.shadow", "anim.pop", "anim.fade", "semantic.highlight"], ["Vazirmatn-Black.ttf"],
    {"typography": {"size": 0.09, "line_height": 1.1, "word_gap": 0.2, "digits": "persian"},
     "layout": {"mode": "word", "align": "center", "x": 0.5, "y": 0.5, "max_width": 0.9, "max_lines": 1, "max_chars": 30, "lead_in_ms": 0, "hold_ms": 120},
     "style": {"fill": "#FFFFFF", "stroke": "#111111", "stroke_width": 0.07, "shadow": "#000000B0", "shadow_dy": 0.05, "shadow_blur": 0.08},
     "states": {"highlight": {"fill": "#7CF5FF", "scale": 1.12}},
     "semantic": {"highlight_threshold": 0.66, "max_highlight_ratio": 1.0},
     "animation": [{"target": "word", "trigger": "in", "primitive": "pop", "from": 0.35, "duration_ms": 200, "easing": "out_back"},
                   {"target": "word", "trigger": "in", "primitive": "fade", "duration_ms": 90, "easing": "linear"}]},
    [accent("#7CF5FF", "states.highlight.fill"), size(), ypos(0.5)], "single-word centre caption common in fast talking-head reels")

tpl("semantic-keyword", "bb.semantic-keyword", "تأکید معنایی", "Semantic Keyword Emphasis", "semantic",
    "متن آرام و خوانا؛ فقط واژه‌های مهم (به انتخاب تحلیل معنایی) رنگی، درشت و درخشان می‌شوند.", "Calm readable text; only the semantically important words light up, grow and glow.",
    ["layout.phrase", "style.shadow", "style.glow", "anim.fade", "anim.scale", "anim.color", "anim.glow", "semantic.highlight"], ["Vazirmatn-Bold.ttf"],
    {"typography": {"size": 0.048, "line_height": 1.3, "word_gap": 0.38, "digits": "persian"},
     "layout": {"mode": "phrase", "align": "center", "x": 0.5, "y": 0.7, "max_width": 0.84, "max_lines": 2, "max_chars": 24},
     "style": {"fill": "#F2F2F2", "shadow": "#000000A0", "shadow_dy": 0.04, "shadow_blur": 0.1, "glow": "#FFB34700", "glow_radius": 0.18},
     "states": {"upcoming": {"opacity": 0.85}, "highlight": {"fill": "#FFB347"}},
     "semantic": {"highlight_threshold": 0.55, "max_highlight_ratio": 0.3, "suppress_fillers": True},
     "animation": [{"target": "phrase", "trigger": "in", "primitive": "fade", "duration_ms": 160},
                   {"target": "phrase", "trigger": "out", "primitive": "fade", "duration_ms": 140},
                   {"target": "highlight", "trigger": "highlight", "primitive": "scale", "from": 1.12, "duration_ms": 160, "easing": "out_back", "persist": True},
                   {"target": "highlight", "trigger": "highlight", "primitive": "glow", "amplitude": 0.9, "duration_ms": 200, "persist": True}]},
    [accent("#FFB347", "states.highlight.fill"), size(), ypos(0.7), P("threshold", "number", 0.55, "آستانه‌ی تأکید", "Emphasis threshold", [{"path": "semantic.highlight_threshold"}], 0.3, 0.95)],
    "keyword-highlight captions driven by importance rather than timing")

tpl("karaoke", "bb.karaoke", "کارائوکه", "Karaoke Highlight", "karaoke",
    "واژه‌ها هنگام ادا، از راست به چپ با رنگ تأکید پر می‌شوند؛ واژه‌های گفته‌شده رنگی می‌مانند.", "Each word fills with the accent colour in reading direction as it is spoken; spoken words stay coloured.",
    ["layout.phrase", "style.stroke", "anim.karaoke", "anim.fade"], ["Vazirmatn-Bold.ttf"],
    {"typography": {"size": 0.05, "line_height": 1.28, "word_gap": 0.28, "digits": "persian"},
     "layout": {"mode": "phrase", "align": "center", "x": 0.5, "y": 0.74, "max_width": 0.88, "max_lines": 2, "max_chars": 26},
     "style": {"fill": "#FFFFFF", "stroke": "#000000C0", "stroke_width": 0.06},
     "states": {"past": {"fill": "#00E0A4"}},
     "semantic": {"highlight_threshold": 1.01},
     "animation": [{"target": "phrase", "trigger": "in", "primitive": "fade", "duration_ms": 120},
                   {"target": "active", "trigger": "active", "primitive": "karaoke", "color_to": "#00E0A4"}]},
    [P("accent", "color", "#00E0A4", "رنگ پرشدن", "Fill colour", [{"path": "states.past.fill"}]), size(), ypos(0.74)], "classic karaoke sweep adapted to RTL reading direction")

tpl("clean-education", "bb.clean-education", "آموزشی تمیز", "Clean Educational", "education",
    "متن متوسط روی نوار نیمه‌شفاف تیره برای هر خط؛ بی‌حرکت و بسیار خوانا برای آموزش.", "Medium-weight text on a translucent dark band per line; calm and highly legible for tutorials.",
    ["layout.phrase", "bg.line_box", "anim.fade"], ["Vazirmatn-Medium.ttf"],
    {"typography": {"size": 0.042, "line_height": 1.45, "word_gap": 0.3, "digits": "persian"},
     "layout": {"mode": "phrase", "align": "center", "x": 0.5, "y": 0.8, "max_width": 0.86, "max_lines": 2, "max_chars": 32, "lead_in_ms": 150, "hold_ms": 400},
     "style": {"fill": "#FFFFFF"},
     "background": {"type": "line_box", "color": "#101418C8", "pad_x": 0.35, "pad_y": 0.12, "radius": 0.18},
     "semantic": {"highlight_threshold": 1.01},
     "animation": [{"target": "phrase", "trigger": "in", "primitive": "fade", "duration_ms": 180}, {"target": "phrase", "trigger": "out", "primitive": "fade", "duration_ms": 160}]},
    [P("band", "color", "#101418C8", "رنگ نوار", "Band colour", [{"path": "background.color"}]), size(), ypos(0.8)], "broadcast/education lower subtitles with line boxes")

tpl("minimal-cinematic", "bb.minimal-cinematic", "سینمایی مینیمال", "Minimal Cinematic", "cinematic",
    "حروف نسخ ظریف و کوچک با سایه‌ی نرم و ظهور آهسته؛ بدون تأکید.", "Small refined Naskh letterforms, soft shadow and a slow fade; no emphasis at all.",
    ["layout.phrase", "style.shadow", "anim.fade", "anim.slide"], ["MarkaziText[wght].ttf"],
    {"typography": {"size": 0.043, "line_height": 1.35, "word_gap": 0.24, "digits": "persian"},
     "layout": {"mode": "phrase", "align": "center", "x": 0.5, "y": 0.86, "max_width": 0.8, "max_lines": 2, "max_chars": 34, "lead_in_ms": 250, "hold_ms": 500, "safe_area": {"bottom": 0.08}},
     "style": {"fill": "#F4EFE6", "shadow": "#000000C8", "shadow_dy": 0.02, "shadow_blur": 0.16},
     "semantic": {"highlight_threshold": 1.01},
     "animation": [{"target": "phrase", "trigger": "in", "primitive": "fade", "duration_ms": 450, "easing": "inout_quad"},
                   {"target": "phrase", "trigger": "in", "primitive": "slide", "direction": "up", "amplitude": 0.15, "duration_ms": 450, "easing": "out_cubic"},
                   {"target": "phrase", "trigger": "out", "primitive": "fade", "duration_ms": 350}]},
    [P("color", "color", "#F4EFE6", "رنگ متن", "Text colour", [{"path": "style.fill"}]), size(), ypos(0.86)], "film subtitle restraint (small serif, soft fades)")

tpl("luxury-editorial", "bb.luxury-editorial", "ادیتوریال لوکس", "Luxury Editorial", "editorial",
    "نسخ درشت با پرشدگی گرادیان طلایی؛ واژه‌ها یکی‌یکی و آرام از پایین بالا می‌آیند.", "Large Naskh with a gold gradient fill; words rise gently one after another.",
    ["layout.phrase", "style.gradient", "style.shadow", "anim.slide", "anim.fade", "anim.blur"], ["NotoNaskhArabic[wght].ttf"],
    {"typography": {"size": 0.06, "line_height": 1.5, "word_gap": 0.26, "digits": "persian"},
     "layout": {"mode": "phrase", "align": "center", "x": 0.5, "y": 0.62, "max_width": 0.8, "max_lines": 2, "max_chars": 20, "lead_in_ms": 300, "hold_ms": 500},
     "style": {"fill": "#F7E3A1", "gradient_to": "#B8862B", "shadow": "#00000080", "shadow_dy": 0.03, "shadow_blur": 0.12},
     "semantic": {"highlight_threshold": 1.01},
     "animation": [{"target": "word", "trigger": "in", "primitive": "slide", "direction": "up", "amplitude": 0.4, "stagger_ms": 110, "duration_ms": 520, "easing": "out_cubic"},
                   {"target": "word", "trigger": "in", "primitive": "fade", "stagger_ms": 110, "duration_ms": 420},
                   {"target": "word", "trigger": "in", "primitive": "blur", "amplitude": 0.25, "stagger_ms": 110, "duration_ms": 380},
                   {"target": "phrase", "trigger": "out", "primitive": "fade", "duration_ms": 300}]},
    [P("gold", "color", "#F7E3A1", "رنگ روشن گرادیان", "Gradient light", [{"path": "style.fill"}]), P("gold2", "color", "#B8862B", "رنگ تیره گرادیان", "Gradient dark", [{"path": "style.gradient_to"}]), size(), ypos(0.62)],
    "magazine/luxury title typography with staggered reveals")

tpl("podcast", "bb.podcast", "پادکست", "Podcast Captions", "podcast",
    "کادر تیره‌ی پایین با متن هم‌تراز آغاز سطر؛ واژه‌ی در حال ادا روشن‌تر است.", "Dark lower box with start-aligned text; the word being spoken is brighter.",
    ["layout.phrase", "bg.box", "anim.fade", "anim.color"], ["Vazirmatn-Medium.ttf", "Inter-Regular.ttf"],
    {"typography": {"size": 0.04, "line_height": 1.4, "word_gap": 0.28, "digits": "keep"},
     "layout": {"mode": "phrase", "align": "start", "x": 0.5, "y": 0.82, "max_width": 0.84, "max_lines": 2, "max_chars": 34, "lead_in_ms": 100, "hold_ms": 300},
     "style": {"fill": "#C9CED6"},
     "states": {"active": {"fill": "#FFFFFF"}, "past": {"fill": "#E6E9EE"}},
     "background": {"type": "box", "color": "#0B0D12D8", "pad_x": 0.6, "pad_y": 0.35, "radius": 0.25},
     "semantic": {"highlight_threshold": 1.01},
     "animation": [{"target": "phrase", "trigger": "in", "primitive": "fade", "duration_ms": 150},
                   {"target": "active", "trigger": "active", "primitive": "color", "color_to": "#FFD166", "duration_ms": 80, "release_ms": 250}]},
    [P("box", "color", "#0B0D12D8", "رنگ کادر", "Box colour", [{"path": "background.color"}]), accent("#FFD166", "states.active.fill", "animation.1.color_to"), size(), ypos(0.82)],
    "long-form podcast clip captions (box, start alignment)")

tpl("product-price", "bb.product-price", "تأکید قیمت محصول", "Product Price Emphasis", "product",
    "قیمت‌ها و عددها خودکار درشت، سبز و با جهش نمایش داده می‌شوند؛ مناسب تبلیغ محصول.", "Prices and numbers are automatically enlarged, coloured and bounced; built for product ads.",
    ["layout.phrase", "style.stroke", "style.shadow", "anim.pop", "anim.bounce", "semantic.price", "semantic.highlight"], ["Lalezar-Regular.ttf"],
    {"typography": {"size": 0.06, "line_height": 1.25, "word_gap": 0.24, "digits": "persian"},
     "layout": {"mode": "phrase", "align": "center", "x": 0.5, "y": 0.64, "max_width": 0.86, "max_lines": 2, "max_chars": 20, "highlight_size": 1.25},
     "style": {"fill": "#FFFFFF", "stroke": "#1A1A1A", "stroke_width": 0.08, "shadow": "#00000090", "shadow_dy": 0.05, "shadow_blur": 0.06},
     "states": {"price": {"fill": "#3DFF8A", "stroke": "#003B1C"}, "highlight": {"fill": "#FFE45C"}},
     "semantic": {"highlight_threshold": 0.8, "max_highlight_ratio": 0.4, "force_highlight": ["number", "price"], "price_style": True},
     "animation": [{"target": "phrase", "trigger": "in", "primitive": "pop", "from": 0.8, "duration_ms": 200, "easing": "out_back"},
                   {"target": "highlight", "trigger": "highlight", "primitive": "bounce", "amplitude": 0.25, "duration_ms": 360}]},
    [P("price", "color", "#3DFF8A", "رنگ قیمت", "Price colour", [{"path": "states.price.fill"}]), size(), ypos(0.64)], "e-commerce ad captions with price callouts")

tpl("kinetic-energy", "bb.kinetic-energy", "تایپوگرافی پرانرژی", "High-Energy Kinetic", "kinetic",
    "واژه‌ها با چرخش و لغزش وارد می‌شوند، واژه‌ی فعال می‌جهد و واژه‌های مهم دنباله‌ی حرکت دارند.", "Words spin and slide in, the active word hops and important words leave motion trails.",
    ["layout.phrase", "style.stroke", "anim.rotate", "anim.slide", "anim.bounce", "anim.trail", "anim.scale", "semantic.highlight"], ["Lalezar-Regular.ttf"],
    {"typography": {"size": 0.066, "line_height": 1.18, "word_gap": 0.22, "digits": "persian"},
     "layout": {"mode": "phrase", "align": "center", "x": 0.5, "y": 0.55, "max_width": 0.9, "max_lines": 2, "max_chars": 16, "lead_in_ms": 60, "hold_ms": 120},
     "style": {"fill": "#FFFFFF", "stroke": "#FF2D55", "stroke_width": 0.09},
     "states": {"active": {"fill": "#FFF03B"}, "highlight": {"fill": "#FFF03B", "stroke": "#7A00FF"}},
     "semantic": {"highlight_threshold": 0.72, "max_highlight_ratio": 0.3},
     "animation": [{"target": "word", "trigger": "in", "primitive": "rotate", "from": -18, "duration_ms": 220, "easing": "out_back"},
                   {"target": "word", "trigger": "in", "primitive": "slide", "direction": "start", "amplitude": 0.8, "duration_ms": 220, "easing": "out_cubic"},
                   {"target": "active", "trigger": "active", "primitive": "bounce", "amplitude": 0.18, "duration_ms": 240},
                   {"target": "highlight", "trigger": "highlight", "primitive": "scale", "from": 1.22, "duration_ms": 150, "easing": "out_back"},
                   {"target": "highlight", "trigger": "in", "primitive": "trail", "count": 3, "step_ms": 45, "duration_ms": 260}]},
    [accent("#FFF03B", "states.active.fill", "states.highlight.fill"), P("edge", "color", "#FF2D55", "رنگ دورخط", "Outline colour", [{"path": "style.stroke"}]), size(), ypos(0.55)],
    "kinetic typography motion (rotation/slide/trails)")

tpl("soft-pastel", "bb.soft-pastel", "پاستلی نرم", "Soft Pastel", "pastel",
    "قلم گرد، رنگ‌های پاستلی و کادر قرصی نرم؛ ظهور آرام با بزرگ‌نمایی ملایم.", "Rounded typeface, pastel colours and a soft pill; gentle fade and scale.",
    ["layout.phrase", "bg.pill", "anim.fade", "anim.scale", "anim.bg"], ["Vazirmatn-RD-Bold.ttf"],
    {"typography": {"size": 0.046, "line_height": 1.3, "word_gap": 0.28, "digits": "persian"},
     "layout": {"mode": "phrase", "align": "center", "x": 0.5, "y": 0.75, "max_width": 0.8, "max_lines": 2, "max_chars": 24},
     "style": {"fill": "#5B4B8A"},
     "states": {"active": {"fill": "#E0559A"}, "highlight": {"fill": "#E0559A"}},
     "background": {"type": "pill", "color": "#FDE2EFF0", "pad_x": 0.7, "pad_y": 0.3},
     "semantic": {"highlight_threshold": 0.75, "max_highlight_ratio": 0.2},
     "animation": [{"target": "phrase", "trigger": "in", "primitive": "fade", "duration_ms": 240},
                   {"target": "phrase", "trigger": "in", "primitive": "scale", "from": 0.92, "duration_ms": 300, "easing": "out_cubic"},
                   {"target": "background", "trigger": "in", "primitive": "bg", "duration_ms": 280, "easing": "out_cubic"}]},
    [P("pill", "color", "#FDE2EFF0", "رنگ کادر", "Pill colour", [{"path": "background.color"}]), P("text", "color", "#5B4B8A", "رنگ متن", "Text colour", [{"path": "style.fill"}]), size(), ypos(0.75)],
    "soft lifestyle/beauty caption aesthetics")

tpl("animated-pill", "bb.animated-pill", "قرص متحرک", "Animated Pill", "pill",
    "کادر قرصی رنگی پشت واژه‌ی در حال ادا قرار می‌گیرد و با هر واژه به جای بعدی می‌لغزد.", "A coloured pill sits behind the spoken word and glides to the next word.",
    ["layout.phrase", "bg.word_pill", "anim.fade", "anim.scale"], ["Vazirmatn-ExtraBold.ttf"],
    {"typography": {"size": 0.05, "line_height": 1.45, "word_gap": 0.42, "digits": "persian"},
     "layout": {"mode": "phrase", "align": "center", "x": 0.5, "y": 0.7, "max_width": 0.86, "max_lines": 2, "max_chars": 22},
     "style": {"fill": "#FFFFFF", "shadow": "#00000070", "shadow_dy": 0.03, "shadow_blur": 0.06},
     "states": {"active": {"fill": "#111111"}},
     "background": {"type": "word_pill", "color": "#8B5CF6", "active_color": "#F59E0B", "pad_x": 0.22, "pad_y": 0.06, "radius": 0.5, "follow_active": True},
     "semantic": {"highlight_threshold": 0.7, "max_highlight_ratio": 0.25},
     "animation": [{"target": "phrase", "trigger": "in", "primitive": "fade", "duration_ms": 140},
                   {"target": "active", "trigger": "active", "primitive": "scale", "from": 1.06, "duration_ms": 120, "easing": "out_quad"}]},
    [P("pill", "color", "#8B5CF6", "رنگ قرص", "Pill colour", [{"path": "background.color"}]), P("pill_hl", "color", "#F59E0B", "رنگ قرص واژه‌ی مهم", "Pill colour (important word)", [{"path": "background.active_color"}]), size(), ypos(0.7)],
    "moving highlight pill behind the current word")

tpl("outline", "bb.outline", "تایپوگرافی دورخط", "Outline Typography", "outline",
    "فقط دورخط سفید واژه‌ها دیده می‌شود؛ واژه‌ی فعال توپر و رنگی می‌شود.", "Only the white outline of each word is drawn; the active word fills in with colour.",
    ["layout.phrase", "style.stroke", "anim.fade", "anim.color", "anim.stroke"], ["Vazirmatn-Black.ttf"],
    {"typography": {"size": 0.062, "line_height": 1.2, "word_gap": 0.24, "digits": "persian"},
     "layout": {"mode": "phrase", "align": "center", "x": 0.5, "y": 0.6, "max_width": 0.88, "max_lines": 2, "max_chars": 18},
     "style": {"fill": "#FFFFFF00", "stroke": "#FFFFFF", "stroke_width": 0.035},
     "states": {"active": {"fill": "#FF4D6D", "stroke": "#FF4D6D"}, "past": {"fill": "#FFFFFFFF"}},
     "semantic": {"highlight_threshold": 1.01},
     "animation": [{"target": "phrase", "trigger": "in", "primitive": "fade", "duration_ms": 150},
                   {"target": "active", "trigger": "active", "primitive": "stroke", "from": 1.8, "duration_ms": 120, "release_ms": 200}]},
    [accent("#FF4D6D", "states.active.fill", "states.active.stroke"), size(), ypos(0.6)], "outline/hollow display type")

tpl("mixed-size-editorial", "bb.mixed-size-editorial", "ادیتوریال چنداندازه", "Mixed-Size Editorial", "editorial",
    "اندازه‌ی هر واژه از اهمیت معنایی‌اش می‌آید؛ واژه‌های کلیدی درشت‌تر و پررنگ‌تر.", "Each word's size follows its semantic importance; key words are larger and bolder in colour.",
    ["layout.phrase", "layout.mixed_size", "style.shadow", "anim.fade", "anim.slide", "semantic.highlight"], ["Vazirmatn-ExtraBold.ttf"],
    {"typography": {"size": 0.042, "line_height": 1.15, "word_gap": 0.22, "digits": "persian"},
     "layout": {"mode": "phrase", "align": "center", "x": 0.5, "y": 0.62, "max_width": 0.86, "max_lines": 3, "max_chars": 20, "size_by_emphasis": 0.85, "highlight_size": 1.25},
     "style": {"fill": "#EDEDED", "shadow": "#00000099", "shadow_dy": 0.04, "shadow_blur": 0.08},
     "states": {"highlight": {"fill": "#FF7A59"}},
     "semantic": {"highlight_threshold": 0.7, "max_highlight_ratio": 0.3},
     "animation": [{"target": "word", "trigger": "in", "primitive": "fade", "stagger_ms": 60, "duration_ms": 200},
                   {"target": "word", "trigger": "in", "primitive": "slide", "direction": "down", "amplitude": 0.25, "stagger_ms": 60, "duration_ms": 260}]},
    [accent("#FF7A59", "states.highlight.fill"), P("contrast", "number", 0.85, "تفاوت اندازه", "Size contrast", [{"path": "layout.size_by_emphasis"}], 0.0, 1.5), size(), ypos(0.62)],
    "editorial layouts where type size carries hierarchy")

tpl("phrase-stacking", "bb.phrase-stacking", "چیدمان پله‌ای", "Dynamic Phrase Stacking", "stacking",
    "سطرها یک در میان از راست و چپ چیده می‌شوند و واژه‌های مهم سطر خودشان را می‌گیرند.", "Lines stack alternately from right and left; important words get a line of their own.",
    ["layout.stack", "layout.mixed_size", "style.stroke", "anim.slide", "anim.fade", "semantic.highlight"], ["Vazirmatn-Black.ttf"],
    {"typography": {"size": 0.05, "line_height": 1.05, "word_gap": 0.22, "digits": "persian"},
     "layout": {"mode": "stack", "align": "alternate", "x": 0.5, "y": 0.55, "max_width": 0.78, "max_lines": 5, "max_chars": 12, "highlight_size": 1.6},
     "style": {"fill": "#FFFFFF", "stroke": "#000000", "stroke_width": 0.06},
     "states": {"highlight": {"fill": "#00F5D4"}, "upcoming": {"opacity": 0.0}},
     "semantic": {"highlight_threshold": 0.72, "max_highlight_ratio": 0.25},
     "animation": [{"target": "word", "trigger": "in", "primitive": "slide", "direction": "end", "amplitude": 0.6, "duration_ms": 220, "easing": "out_cubic"},
                   {"target": "word", "trigger": "in", "primitive": "fade", "duration_ms": 150}]},
    [accent("#00F5D4", "states.highlight.fill"), size(), ypos(0.55)], "stacked kinetic lyric layouts")

tpl("question-answer", "bb.question-answer", "پرسش و پاسخ", "Question & Answer", "qa",
    "جمله‌های پرسشی بالای تصویر در کادر آبی و پاسخ‌ها پایین با متن سفید نمایش داده می‌شوند.", "Questions appear near the top in a blue box; answers appear lower in plain white.",
    ["layout.phrase", "bg.box", "semantic.question", "anim.slide", "anim.fade", "style.shadow"], ["Vazirmatn-Bold.ttf"],
    {"typography": {"size": 0.046, "line_height": 1.3, "word_gap": 0.28, "digits": "persian"},
     "layout": {"mode": "phrase", "align": "center", "x": 0.5, "y": 0.74, "question_y": 0.3, "max_width": 0.84, "max_lines": 2, "max_chars": 24},
     "style": {"fill": "#FFFFFF", "shadow": "#000000B0", "shadow_dy": 0.04, "shadow_blur": 0.08},
     "states": {"question": {"fill": "#FFFFFF"}, "highlight": {"fill": "#FFD60A"}},
     "semantic": {"highlight_threshold": 0.8, "max_highlight_ratio": 0.2, "question_background": {"type": "box", "color": "#1D4ED8E6", "pad_x": 0.5, "pad_y": 0.3, "radius": 0.3}},
     "animation": [{"target": "phrase", "trigger": "in", "primitive": "slide", "direction": "down", "amplitude": 0.3, "duration_ms": 240, "easing": "out_cubic"},
                   {"target": "phrase", "trigger": "in", "primitive": "fade", "duration_ms": 180}]},
    [P("qbox", "color", "#1D4ED8E6", "رنگ کادر پرسش", "Question box colour", [{"path": "semantic.question_background.color"}]), size(), P("qy", "number", 0.3, "جای پرسش", "Question position", [{"path": "layout.question_y"}], 0.12, 0.6)],
    "interview / FAQ formats with distinct question styling")

tpl("layered", "bb.layered", "تایپوگرافی لایه‌ای", "Layered Typography", "layered",
    "سه لایه‌ی رنگی جابه‌جا پشت هر واژه، حس عمق و برجستگی می‌سازند.", "Three offset colour layers behind each word create depth and an extruded look.",
    ["layout.phrase", "style.layers", "style.stroke", "anim.pop", "anim.keyframes"], ["Lalezar-Regular.ttf"],
    {"typography": {"size": 0.064, "line_height": 1.22, "word_gap": 0.26, "digits": "persian"},
     "layout": {"mode": "phrase", "align": "center", "x": 0.5, "y": 0.6, "max_width": 0.86, "max_lines": 2, "max_chars": 16},
     "style": {"fill": "#FFF7E8", "stroke": "#2B1B3D", "stroke_width": 0.04},
     "layers": [{"dx": 0.05, "dy": 0.05, "color": "#FF6B6B"}, {"dx": 0.1, "dy": 0.1, "color": "#4D96FF"}, {"dx": 0.15, "dy": 0.15, "color": "#2B1B3D"}],
     "semantic": {"highlight_threshold": 1.01},
     "animation": [{"target": "phrase", "trigger": "in", "primitive": "pop", "from": 0.6, "duration_ms": 240, "easing": "out_back"},
                   {"target": "active", "trigger": "active", "primitive": "keyframes", "property": "dy", "duration_ms": 260,
                    "keys": [{"t": 0, "v": 0}, {"t": 0.4, "v": -0.12, "easing": "out_quad"}, {"t": 1, "v": 0, "easing": "out_bounce"}]}]},
    [P("text", "color", "#FFF7E8", "رنگ متن", "Text colour", [{"path": "style.fill"}]), size(), ypos(0.6)],
    "retro extruded / layered poster type")

tpl("neon-glow", "bb.neon-glow", "نئون درخشان", "Neon Glow", "kinetic",
    "متن نازک با هاله‌ی نئونی که آرام نوسان می‌کند؛ واژه‌ی فعال پرنورتر می‌شود.", "Thin text with a neon halo that gently pulses; the active word burns brighter.",
    ["layout.phrase", "style.glow", "anim.glow", "anim.keyframes", "anim.fade"], ["Vazirmatn-Light.ttf"],
    {"typography": {"size": 0.054, "line_height": 1.3, "word_gap": 0.3, "digits": "persian"},
     "layout": {"mode": "phrase", "align": "center", "x": 0.5, "y": 0.5, "max_width": 0.84, "max_lines": 2, "max_chars": 22},
     "style": {"fill": "#E9FDFF", "glow": "#00E5FFB0", "glow_radius": 0.3},
     "states": {"active": {"fill": "#FFFFFF", "glow": "#FF2BD6E0"}},
     "semantic": {"highlight_threshold": 1.01},
     "animation": [{"target": "phrase", "trigger": "in", "primitive": "fade", "duration_ms": 200},
                   {"target": "phrase", "trigger": "loop", "primitive": "keyframes", "property": "opacity", "duration_ms": 1400,
                    "keys": [{"t": 0, "v": 1}, {"t": 0.5, "v": 0.82, "easing": "inout_quad"}, {"t": 1, "v": 1, "easing": "inout_quad"}]},
                   {"target": "active", "trigger": "active", "primitive": "glow", "amplitude": 1.0, "duration_ms": 120}]},
    [P("glow", "color", "#00E5FFB0", "رنگ نئون", "Neon colour", [{"path": "style.glow"}]), size(), ypos(0.5)], "neon sign aesthetics (glow, pulse)")

tpl("subject-depth", "bb.subject-depth", "عمق پشت سوژه", "Subject-Aware Depth", "depth",
    "واژه‌ی کلیدی بسیار درشت پشت سوژه قرار می‌گیرد (نیازمند ماسک سوژه)؛ بقیه‌ی متن جلوی تصویر.", "The key word is drawn huge behind the subject (needs a subject mask); the rest stays in front.",
    ["layout.stack", "layout.mixed_size", "style.shadow", "effect.behind_subject", "anim.fade", "anim.scale", "semantic.highlight"], ["Vazirmatn-Black.ttf"],
    {"typography": {"size": 0.05, "line_height": 1.3, "word_gap": 0.24, "digits": "persian"},
     "layout": {"mode": "stack", "align": "center", "x": 0.5, "y": 0.45, "max_width": 0.95, "max_lines": 5, "max_chars": 14, "highlight_size": 2.6},
     "style": {"fill": "#FFFFFF", "shadow": "#00000090", "shadow_dy": 0.03, "shadow_blur": 0.08},
     "states": {"highlight": {"fill": "#FFE600"}},
     "semantic": {"highlight_threshold": 0.7, "max_highlight_ratio": 0.2},
     "effects": {"behind_subject": True, "behind_highlight_only": True},
     "animation": [{"target": "phrase", "trigger": "in", "primitive": "fade", "duration_ms": 160},
                   {"target": "highlight", "trigger": "in", "primitive": "scale", "from": 1.25, "duration_ms": 300, "easing": "out_cubic"}]},
    [accent("#FFE600", "states.highlight.fill"), size(), ypos(0.45)], "text-behind-subject depth captions", experimental=True)

# 01R-D continuation revisions (immutable versions: a changed package gets a new version)
REV = {"podcast": ("1.0.1", "0.2.0")}   # accent now also binds the active colour track (renderer 0.2.0 adds animation.<i>.<field> bindings)
for slug, t, exp in T:
    if slug in REV: t["version"], t["renderer"]["min"] = REV[slug]
os.makedirs(OUT, exist_ok=True)
inv = []
for slug, t, exp in T:
    d = os.path.join(OUT, slug); os.makedirs(d, exist_ok=True)
    json.dump(t, open(os.path.join(d, "template.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=2)
    for f in t["fonts"]:
        if f["source"] == "package":
            src = os.path.join(SRC, f["file"])
            if os.path.exists(src): shutil.copyfile(src, os.path.join(d, f["file"]))
            else: print("MISSING FONT", src)
    inv.append({"slug": slug, "id": t["id"], "version": t["version"], "category": t["category"], "name_en": t["name"]["en"], "name_fa": t["name"]["fa"],
                "experimental": exp, "requires": t["requires"], "fonts": [f["file"] for f in t["fonts"]], "params": [p["id"] for p in t["params"]]})
json.dump(inv, open(os.path.join(OUT, "INVENTORY.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
print(len(T), "templates")
