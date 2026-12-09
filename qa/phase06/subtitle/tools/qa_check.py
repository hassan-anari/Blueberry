"""PH06-I-QA01 (QA-owned): independent output checker for the subtitle@1 acceptance run.

Evaluates what qa_sub_host (MSVC, Windows) produced for every case written by qa_cases.py. Shares no code with
engines/subtitle/tests; the only shared code is the frozen contract validator (tools/contracts/contractlib.py, the
contract owner's hash-pinned toolchain), used read-only for JSON Schema + semantic rules.

usage: qa_check.py CASES OUT [--rev OUT_REV] [--pm PM_DIR] [--report report.json] [--text report.txt]
  CASES   directory written by qa_cases.py (cases.json, requests/, inputs/)
  OUT     qa_sub_host output directory of the plan run (results.tsv, results/<id>.json, output files, native.txt)
  OUT_REV qa_sub_host output directory of the reverse-order seek run (second process, plan_rev.tsv)
  PM_DIR  package-manager probe output (pm_probe.txt), optional

Verdict per check: PASS / FAIL / INFO (observation, not a gate) / NOT_RUN. Exit code 1 when any FAIL.
"""
import argparse
import hashlib
import json
import os
import re
import sys
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from qa_jcs import jcs_sha256  # noqa: E402
from qa_png import read_png  # noqa: E402

ROOT = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
MAX = 9007199254740991
STATUS = {}   # int -> BBF_* name, read from the frozen header

try:
    sys.path.insert(0, os.path.join(ROOT, "tools", "contracts"))
    import contractlib  # noqa: E402
    _CONTRACT = contractlib.Contract()
    _RESULT_V = _CONTRACT.ref_validator("native/engine.v1.json#/$defs/EngineResult")
except Exception as exc:   # checker still runs; schema checks become NOT_RUN
    contractlib = None
    _RESULT_V = None
    _CONTRACT_ERR = repr(exc)


def load_status_names():
    txt = open(os.path.join(ROOT, "include", "bbf", "bbf_core.h"), encoding="utf-8").read()
    for name, val in re.findall(r"\b(BBF_(?:OK|CANCELLED|E_[A-Z_]+))\s*=\s*(-?\d+)", txt):
        STATUS[int(val)] = name


# ------------------------------------------------------------------ report
class Report:
    def __init__(self):
        self.rows = []

    def add(self, verdict, cid, check, detail=""):
        self.rows.append({"verdict": verdict, "case": cid, "check": check, "detail": str(detail)[:600]})

    def count(self):
        c = {}
        for r in self.rows:
            c[r["verdict"]] = c.get(r["verdict"], 0) + 1
        return c


R = Report()


def ok(cond, cid, check, detail=""):
    R.add("PASS" if cond else "FAIL", cid, check, detail)
    return cond


# ------------------------------------------------------------------ inputs
def read_tsv(path):
    rows = {}
    if not os.path.exists(path):
        return rows
    for line in open(path, encoding="utf-8", errors="replace"):
        line = line.rstrip("\r\n")
        if not line:
            continue
        f = line.split("\t")
        if len(f) < 11:
            f += ["-"] * (11 - len(f))
        rows[f[0]] = {"rc": int(f[1]) if re.match(r"^-?\d+$", f[1]) else None, "status": f[2], "ms": float(f[3] or 0),
                      "aw_held": int(f[4]), "aw_after": int(f[5]), "file_exists": int(f[6]), "parts": int(f[7]),
                      "stages": f[8], "cancel_lat": float(f[9] or 0), "note": "\t".join(f[10:])}
    return rows


def path_of(out, cases_dir, token):
    if token == "<NULL>":
        return None
    p = token.replace("{OUT}", out).replace("{IN}", os.path.join(cases_dir, "inputs")).replace("{OUTW}", out)
    return p.replace("\\", "/") if not token.startswith("\\\\") else None


def load_json(p):
    try:
        with open(p, "rb") as f:
            return json.loads(f.read().decode("utf-8"))
    except Exception:
        return None


def sha(b):
    return hashlib.sha256(b).hexdigest()


# ------------------------------------------------------------------ text helpers
def display_len(s):
    """visible characters: code points without combining marks / format controls (ZWNJ, ZWJ, bidi marks)"""
    return sum(1 for ch in s if unicodedata.category(ch) not in ("Mn", "Me", "Cf"))


def greedy_lines(words, maxc):
    lines, cur = 0, -1
    for w in words:
        n = display_len(w)
        if cur < 0:
            cur, lines = n, 1
        elif cur + 1 + n <= maxc:
            cur += 1 + n
        else:
            cur, lines = n, lines + 1
    return lines


SENT_END = tuple(". ! ? ؟ … ۔".split(" "))


# ------------------------------------------------------------------ PNG helpers
def png_stats(path):
    data = open(path, "rb").read()
    w, h, ch, px, info = read_png(data)
    ink = 0
    x0, y0, x1, y1 = w, h, -1, -1
    rows_with_ink = []
    for y in range(h):
        if ch != 4:
            break
        alpha = bytes(px[y * w * 4 + 3:(y + 1) * w * 4:4])
        z = alpha.count(0)
        if z == w:
            continue
        ink += w - z
        a0 = w - len(alpha.lstrip(b"\x00"))
        a1 = len(alpha.rstrip(b"\x00")) - 1
        x0, x1 = min(x0, a0), max(x1, a1)
        rows_with_ink.append(y)
        y0 = min(y0, y)
        y1 = max(y1, y)
    bands = 0
    prev = -10
    for y in rows_with_ink:
        if y > prev + 1:
            bands += 1
        prev = y
    return {"w": w, "h": h, "ch": ch, "ink": ink, "bbox": (x0, y0, x1, y1) if ink else None, "bands": bands, "ink_rows": rows_with_ink,
            "chunks": info["chunks"], "px": px, "bytes": len(data), "sha": sha(data)}


def colour_hits(st, rgb, tol=40, min_alpha=200):
    px, n = st["px"], 0
    if st["ch"] != 4:
        return 0
    r0, g0, b0 = rgb
    for i in range(0, len(px), 4):
        if px[i + 3] >= min_alpha and abs(px[i] - r0) <= tol and abs(px[i + 1] - g0) <= tol and abs(px[i + 2] - b0) <= tol:
            n += 1
    return n


def hexrgba(s):
    s = s.lstrip("#")
    return tuple(int(s[i:i + 2], 16) for i in (0, 2, 4, 6))


# ------------------------------------------------------------------ SRT / VTT / ASS parsers (QA-written)
TS_SRT = re.compile(r"^(\d{2,}):(\d{2}):(\d{2}),(\d{3}) --> (\d{2,}):(\d{2}):(\d{2}),(\d{3})$")
TS_VTT = re.compile(r"^(?:(\d{2,}):)?(\d{2}):(\d{2})\.(\d{3}) --> (?:(\d{2,}):)?(\d{2}):(\d{2})\.(\d{3})(.*)$")


def us_hms(h, m, s, frac, scale):
    return ((int(h or 0) * 60 + int(m)) * 60 + int(s)) * 1000000 + int(frac) * scale


def parse_srt(text):
    blocks = [b for b in re.split(r"\r?\n\r?\n", text.strip("\r\n")) if b.strip()]
    cues = []
    for b in blocks:
        ls = re.split(r"\r?\n", b)
        m = TS_SRT.match(ls[1]) if len(ls) > 1 else None
        if not m:
            return None, "bad block: %r" % b[:80]
        g = m.groups()
        cues.append({"n": ls[0], "start": us_hms(g[0], g[1], g[2], g[3], 1000), "end": us_hms(g[4], g[5], g[6], g[7], 1000), "lines": ls[2:]})
    return cues, None


def parse_vtt(text):
    if not text.startswith("WEBVTT"):
        return None, "no WEBVTT header"
    cues, blocks = [], [b for b in re.split(r"\r?\n\r?\n", text) if b.strip()]
    for b in blocks[1:]:
        ls = re.split(r"\r?\n", b)
        if ls[0].startswith(("STYLE", "NOTE", "REGION")):
            continue
        i = 0 if "-->" in ls[0] else 1
        m = TS_VTT.match(ls[i]) if len(ls) > i else None
        if not m:
            return None, "bad block: %r" % b[:80]
        g = m.groups()
        cues.append({"start": us_hms(g[0], g[1], g[2], g[3], 1000), "end": us_hms(g[4], g[5], g[6], g[7], 1000), "settings": g[8].strip(), "lines": ls[i + 1:]})
    return cues, None


def parse_ass(text):
    sec, out = None, {"sections": [], "styles": [], "events": []}
    for line in re.split(r"\r?\n", text):
        if line.startswith("[") and line.rstrip().endswith("]"):
            sec = line.strip()
            out["sections"].append(sec)
        elif line.startswith("Style:"):
            out["styles"].append(line)
        elif line.startswith("Dialogue:"):
            f = line[9:].split(",", 9)
            out["events"].append({"raw": line, "start": f[1].strip(), "end": f[2].strip(), "text": f[9] if len(f) > 9 else ""})
    return out


def ass_cs(t):
    m = re.match(r"^(\d+):(\d{2}):(\d{2})\.(\d{2})$", t)
    return us_hms(m.group(1), m.group(2), m.group(3), m.group(4), 10000) if m else None


# ------------------------------------------------------------------ check implementations
def check_case(c, cases_dir, out, res, byid, outputs):
    cid = c["id"]
    r = res.get(cid)
    if r is None:
        R.add("NOT_RUN", cid, "executed", "no row in results.tsv")
        return
    j = load_json(os.path.join(out, "results", cid + ".json"))
    raw = open(os.path.join(cases_dir, c["request"]), "rb").read()
    try:
        req = json.loads(raw.decode("utf-8"))
    except Exception:
        req = None
    rc_name = STATUS.get(r["rc"], "rc=%s" % r["rc"])
    if r["rc"] in (-96, -97, -98):
        ok(False, cid, "host", "%s %s" % (r["status"], r["note"]))
        return
    # status vs expectation, and rc <-> result status coherence
    ok(rc_name in c["expect"], cid, "status", "rc=%s (%s) expected %s; result status %s; %s" % (r["rc"], rc_name, "|".join(c["expect"]), r["status"], (j or {}).get("message", "")[:160]))
    if j is not None:
        ok(j.get("status") == rc_name, cid, "rc_matches_result", "rc %s vs result.status %s" % (rc_name, j.get("status")))
    ok(r["aw_after"] == 0, cid, "active_work_released", "aw held=%d after free_mem=%d" % (r["aw_held"], r["aw_after"]))
    outputs[cid] = j
    checks = c["checks"]
    files = [path_of(out, cases_dir, p) for p in c["paths"]]
    f0 = files[0] if files else None
    if "schema" in checks or "no_result_ok" in checks:
        if j is None:
            if "no_result_ok" in checks or rc_name != "BBF_OK":
                R.add("INFO", cid, "schema", "no result JSON returned for %s" % rc_name)
            else:
                ok(False, cid, "schema", "BBF_OK without a result")
        elif _RESULT_V is None:
            R.add("NOT_RUN", cid, "schema", "contract toolchain unavailable")
        else:
            errs = sorted(_RESULT_V.iter_errors(j), key=lambda e: list(e.absolute_path))
            ok(not errs, cid, "schema", errs[0].message[:300] + " at " + "/".join(map(str, errs[0].absolute_path)) if errs else "EngineResult v1 valid")
            if req is not None and isinstance(req, dict):
                ok(j.get("request_id") == req.get("request_id") or rc_name in ("BBF_E_FORMAT",) or "request_id" not in req,
                   cid, "envelope_echo", "request_id/capability/operation %s/%s/%s" % (j.get("request_id"), j.get("capability"), j.get("operation")))
            if j.get("status") == "BBF_OK" and c["op"] == "compose" and contractlib:
                se = contractlib.semantic_errors("SubtitleDocument", j["output"])
                ok(not se, cid, "semantic", "; ".join(se[:3]) or "SubtitleDocument semantic rules hold")
    if "error_envelope" in checks and rc_name != "BBF_OK":
        if j is None:
            R.add("INFO", cid, "error_envelope", "no result JSON for %s" % rc_name)
        else:
            ok(j.get("output") is None and isinstance(j.get("message"), str) and 0 < len(j["message"]) <= 512 and j.get("status") != "BBF_OK",
               cid, "error_envelope", "output=%r message=%r" % (j.get("output"), (j.get("message") or "")[:120]))
    if "no_file" in checks and rc_name != "BBF_OK" and f0:
        ok(not os.path.exists(f0), cid, "no_file", f0)
    if "no_stray" in checks:
        ok(r["parts"] <= 0, cid, "no_stray", "temp files in the destination: %d" % r["parts"])
    if rc_name != "BBF_OK" or j is None or j.get("status") != "BBF_OK":
        if "pin_observation" in checks:
            R.add("INFO", cid, "pin_observation", "%s: %s" % (rc_name, (j or {}).get("message", "")[:200]))
        if "bounded" in checks:
            R.add("PASS", cid, "bounded", "refused %s within %.0f ms; %s" % (rc_name, r["ms"], r["note"]))
        return
    o = j["output"]
    if "bounded" in checks:
        ok(r["ms"] < 60000, cid, "bounded", "%.0f ms; %s" % (r["ms"], r["note"]))
    if "result_file" in checks or "png" in checks or any(x.startswith("export_") for x in checks):
        if f0 and os.path.exists(f0):
            b = open(f0, "rb").read()
            of = o.get("output") or {}
            ok(of.get("sha256") == sha(b) and of.get("size") == len(b), cid, "result_file", "result sha/size %s/%s vs file %s/%d" % (of.get("sha256", "")[:12], of.get("size"), sha(b)[:12], len(b)))
            ok(of.get("handle") == (req["input"].get("output") or {}).get("handle"), cid, "handle_echo", of.get("handle"))
        else:
            ok(False, cid, "result_file", "output file missing: %s" % f0)
            return
    if c["mode"] == "twice":
        m = re.search(r"result_identical=(\d+),file_identical=(-?\d+)", r["note"])
        ok(m and m.group(1) == "1" and m.group(2) in ("1", "-1"), cid, "determinism_twice", r["note"])
    if "png" in checks:
        try:
            st = png_stats(f0)
        except Exception as exc:
            ok(False, cid, "png", "decode failed: %s" % exc)
            return
        W, H = req["input"]["width"], req["input"]["height"]
        ok(st["w"] == W and st["h"] == H and st["ch"] == 4 and o.get("width") == W and o.get("height") == H and (o.get("output") or {}).get("media_type") == "image/png",
           cid, "png", "%dx%d ch=%d chunks=%s ink=%d bbox=%s" % (st["w"], st["h"], st["ch"], ",".join(sorted(set(st["chunks"]))), st["ink"], st["bbox"]))
        outputs[cid + "#png"] = st
        if "empty_png" in checks:
            ok(st["ink"] == 0, cid, "empty_png", "ink pixels %d" % st["ink"])
        if "ink" in checks or "typo_ref" in checks:
            ok(st["ink"] > 0, cid, "ink", "ink pixels %d bbox %s" % (st["ink"], st["bbox"]))
        if "safe_area" in checks and st["bbox"]:
            sa = c["safe"]
            x0, y0, x1, y1 = st["bbox"]
            L, T, Rr, B = sa["left"] * W, sa["top"] * H, W - sa["right"] * W, H - sa["bottom"] * H
            ok(x0 >= L - 1 and y0 >= T - 1 and x1 <= Rr + 1 and y1 <= B + 1, cid, "safe_area", "ink bbox %s inside safe rect (%.0f,%.0f,%.0f,%.0f)" % (st["bbox"], L, T, Rr, B))
            # text lines = ink row bands after merging gaps smaller than 0.3 em (detached dots / diacritics)
            gap = 0.3 * c.get("font_px", 64) * min(W / float(req["input"]["document"]["media"]["width"]), H / float(req["input"]["document"]["media"]["height"]))
            lines, prev = 0, None
            for y in st["ink_rows"]:
                if prev is None or y - prev > gap:
                    lines += 1
                prev = y
            ok(lines <= c["max_lines"], cid, "line_count", "%d text lines (ink bands merged over gaps < %.0f px) <= max_lines %d" % (lines, gap, c["max_lines"]))
            third = (y0 + y1) / 2.0 / H
            want = {"bottom_center": (0.5, 1.0), "center": (0.25, 0.75), "top_center": (0.0, 0.5)}[c["anchor"]]
            ok(want[0] <= third <= want[1], cid, "anchor", "vertical centre %.3f of H in %s for %s" % (third, want, c["anchor"]))
        if "custom_pos" in checks and st["bbox"]:
            x0, y0, x1, y1 = st["bbox"]
            cx, cy = (x0 + x1) / 2.0 / st["w"], (y0 + y1) / 2.0 / st["h"]
            R.add("PASS" if abs(cx - 0.25) < 0.12 and abs(cy - 0.3) < 0.12 else "INFO", cid, "custom_pos", "ink centre (%.3f, %.3f) vs position (0.25, 0.30)" % (cx, cy))
        if "alpha" in checks:
            fr, fg, fb, fa = hexrgba(c["fill"])
            px = st["px"]
            amax = max(px[3::4]) if st["ink"] else 0
            sel = [i for i in range(0, len(px), 4) if px[i + 3] >= amax - 1 and px[i + 3] > 0]
            dev = max((max(abs(px[i] - fr), abs(px[i + 1] - fg), abs(px[i + 2] - fb)) for i in sel), default=999)
            ok(abs(amax - fa) <= 2 and dev <= 3, cid, "alpha_straight", "max alpha %d (fill %d); colour deviation at max alpha %d over %d px (premultiplied output would darken)" % (amax, fa, dev, len(sel)))
        if "style_members" in checks:
            green, magenta, yellow = colour_hits(st, (0, 255, 0)), colour_hits(st, (255, 0, 255)), colour_hits(st, (255, 255, 0))
            mode = c["style_mode"]
            if mode == "value":
                ok(green > 0 and magenta > 0, cid, "style_value_wins", "outline green px %d, background magenta px %d, highlight yellow px %d" % (green, magenta, yellow))
            elif mode == "null":
                ok(green == 0 and magenta == 0, cid, "style_null_disables", "green %d magenta %d yellow %d" % (green, magenta, yellow))
            else:
                R.add("INFO", cid, "style_absent", "template/default decides: ink %d green %d magenta %d" % (st["ink"], green, magenta))
    if c["op"] == "compose":
        check_compose(c, req, o, checks, outputs)
    if c["op"] == "import_srt":
        check_import(c, o, checks, outputs)
    if c["group"] == "D":
        check_delta(c, f0, o, req, byid, outputs)
    for x in checks:
        if x.startswith("export_"):
            check_export(c, x[7:], f0, o, req, outputs)
        if x.startswith("roundtrip:"):
            check_roundtrip(c, o, byid[x.split(":", 1)[1]], f0)
        if x.startswith("same_output:"):
            other = outputs.get(x.split(":", 1)[1])
            ok(other is not None and other.get("output") == o, cid, "same_output", "output equals %s" % x.split(":", 1)[1])


# ------------------------------------------------------------------ PH06-I-QA02 targeted delta checks (group D)
TPLS = {}


def colour_count(st, rgb, tol=40, amin=200):
    px, n = st["px"], 0
    r0, g0, b0 = rgb
    for i in range(0, len(px), 4):
        if px[i + 3] >= amin and abs(px[i] - r0) <= tol and abs(px[i + 1] - g0) <= tol and abs(px[i + 2] - b0) <= tol:
            n += 1
    return n


def css_unescape(v):
    out, i = [], 0
    while i < len(v):
        ch = v[i]
        if ch == "\\" and i + 1 < len(v):
            m = re.match(r"[0-9a-fA-F]{1,6}", v[i + 1:])
            if m:
                out.append(chr(int(m.group(0), 16))); i += 1 + len(m.group(0))
                if i < len(v) and v[i] == " ":
                    i += 1
                continue
            out.append(v[i + 1]); i += 2
            continue
        out.append(ch); i += 1
    return "".join(out)


def check_delta(c, f0, o, req, byid, outputs):
    cid, checks = c["id"], c["checks"]
    text = None
    if f0 and os.path.exists(f0) and not f0.endswith(".png"):
        t = open(f0, "rb").read().decode("utf-8")
        text = t[1:] if t.startswith("\ufeff") else t
    fam = c.get("family")
    if "family_literal" in checks and text is not None:
        if f0.endswith(".ass"):
            a = parse_ass(text)
            fields = a["styles"][0][6:].split(",") if a["styles"] else []
            ok(len(a["styles"]) == 1 and fields and fields[1] == fam, cid, "family_literal", "ASS Style Fontname %r == family %r" % (fields[1] if len(fields) > 1 else None, fam))
        else:
            m = re.search(r'font-family:\s*"((?:[^"\\]|\\.)*)"', text)
            ok(bool(m) and css_unescape(m.group(1)) == fam, cid, "family_literal",
               "VTT CSS string unescapes to the family: %r" % (css_unescape(m.group(1)) if m else None))
            blocks = [b for b in re.split(r"\r?\n\r?\n", text) if b.strip()]
            ok(sum(1 for b in blocks if b.startswith("STYLE")) == 1 and all("-->" not in b for b in blocks if b.startswith("STYLE")), cid, "vtt_style_block",
               "one STYLE block, no cue timing inside it")
    if "srt_text_exact" in checks and text is not None:
        cues, err = parse_srt(text)
        want = [" ".join(w["text"] for w in q["words"]) for q in c["doc"]["cues"]]
        got = [" ".join(q["lines"]).replace("\u200f", "").replace("\u200e", "") for q in (cues or [])]
        ok(got == want, cid, "srt_text_exact", "SRT cue text equals the words literally (bidi marks ignored): %r vs %r" % (got, want))
    if "srt_timing_shaped" in checks and text is not None:
        cues, err = parse_srt(text)
        ts_lines = [ln for q in (cues or []) for ln in q["lines"] if TS_SRT.match(ln.strip())]
        ok(cues is not None and len(cues) == len(c["doc"]["cues"]) and not ts_lines and "INJECTED" not in "".join(q["n"] for q in cues), cid, "srt_timing_shaped",
           "%s cues for %d; text lines parseable as a timing line: %d" % (len(cues) if cues else None, len(c["doc"]["cues"]), len(ts_lines)))
        R.add("INFO", cid, "srt_timing_shaped_text", repr([q["lines"] for q in (cues or [])])[:300])
    for x in checks:
        if x.startswith("roundtrip_exact:"):
            src = byid[x.split(":", 1)[1]]
            want = [" ".join(w["text"] for w in q["words"]) for q in src["doc"]["cues"]]
            got = [" ".join(q["lines"]).replace("\u200f", "").replace("\u200e", "") for q in o["cues"]]
            (ok if "literal" in x else (lambda b, *a: R.add("INFO", *a)))(got == want, cid, "roundtrip_exact",
                "export_srt -> import_srt text equal to the document: %r vs %r" % (got, want))
        if x.startswith("last_end:"):
            v = int(x.split(":", 1)[1])
            ok(o["cues"] and o["cues"][-1]["end_us"] == v, cid, "last_end", "last cue end %s == %d" % (o["cues"][-1]["end_us"] if o["cues"] else None, v))
    if "colours" in checks:
        st = outputs.get(cid + "#png")
        if not st:
            return
        t = TPLS.get(c["template"], {})
        sts = t.get("states") or {}
        def hx(v):   # template colours are #RRGGBB or #RRGGBBAA, either case
            return tuple(int(v[i:i + 2], 16) for i in (1, 3, 5)) if isinstance(v, str) and re.match(r"^#[0-9A-Fa-f]{6}([0-9A-Fa-f]{2})?$", v) else None
        act = hx((sts.get("active") or {}).get("fill"))
        hl = hx((sts.get("highlight") or {}).get("fill"))
        past = hx((sts.get("past") or {}).get("fill"))
        green = colour_count(st, (0, 255, 0))
        white = colour_count(st, (255, 255, 255), tol=20)
        n_act = colour_count(st, act) if act else None
        n_hl = colour_count(st, hl) if hl else None
        n_past = colour_count(st, past) if past else None
        info = "template %s act=%s hl=%s past=%s | px: styleHL(#00ff00) %d, white %d, active %s, highlight %s, past %s, ink %d" % (
            c["template"], (sts.get("active") or {}).get("fill"), (sts.get("highlight") or {}).get("fill"), (sts.get("past") or {}).get("fill"),
            green, white, n_act, n_hl, n_past, st["ink"])
        R.add("INFO", cid, "colour_census", info)
        outputs[cid + "#col"] = {"green": green, "white": white, "act": n_act, "hl": n_hl, "past": n_past, "ink": st["ink"]}
        mode, scene = c["style_mode"], c["scene"]
        distinct_hl = hl and hl != (255, 255, 255) and hl != act
        hidden = scene == "hl" and hl and (outputs.get("D8_%s_hl_absent#col" % c["template"]) or {}).get("hl") == 0
        if hidden:
            R.add("INFO", cid, "f8_hl_word_not_displayed", "the highlighted word is upcoming at t and this template does not display upcoming words; see the hlp scene (%s)" % info)
        elif scene in ("hl", "hlp"):
            if mode == "null":
                ok(green == 0 and (not distinct_hl or n_hl <= 30), cid, "f8_hl_null", "highlight: null -> no Style colour and no template highlight colour on the CueWord.highlight word (%s)" % info)
            elif mode == "value":
                if hl:
                    ok(green > 200 and (not distinct_hl or n_hl <= 30), cid, "f8_hl_value", "highlight value -> Style colour replaces the template highlight colour (%s)" % info)
                else:
                    R.add("PASS" if green > 200 else "INFO", cid, "f8_hl_value_no_state", "template has no states.highlight; Style highlight px %d" % green)
            else:
                if distinct_hl:
                    ok(n_hl > 200 and green == 0, cid, "f8_hl_absent", "highlight absent -> template highlight colour (%s)" % info)
        else:
            ok(green == 0, cid, "f8_active_not_style_hl", "no word has CueWord.highlight: the Style highlight colour is not used for the active word (%s)" % info)
            if act and act != (255, 255, 255):
                R.add("PASS" if n_act > 200 else "INFO", cid, "f8_active_state", "active-word colour %s px %d with highlight %s" % ((sts.get("active") or {}).get("fill"), n_act, mode))


def check_compose(c, req, doc, checks, outputs):
    cid = c["id"]
    inp = req["input"]
    tr = inp["transcript"]
    words = {w["id"]: w for w in tr["words"]}
    seen = []
    bad = []
    for cue in doc["cues"]:
        for w in cue["words"]:
            t = words.get(w["word_id"])
            if t is None or t["text"] != w["text"] or t["start_us"] != w["start_us"] or t["end_us"] != w["end_us"]:
                bad.append(w["word_id"])
            if w.get("origin") != "asr" or w.get("emphasis") != 0 or w.get("highlight") is not False:
                bad.append(w["word_id"] + ":annot")
            seen.append(w["word_id"])
    ok(not bad, cid, "words_verbatim", "every cue word is a transcript word (id, text, times), origin asr, emphasis 0, highlight false; bad=%s" % bad[:5])
    ok(seen == [w["id"] for w in tr["words"]], cid, "words_complete_ordered", "%d of %d transcript words, in order, each once" % (len(seen), len(tr["words"])))
    ident = doc.get("transcript") == {"transcript_id": tr["transcript_id"], "sha256": jcs_sha256(tr)}
    copied = all(doc.get(k) == inp[k] for k in ("document_id", "content_id", "media", "language", "style_ref", "style", "rules"))
    ok(ident and copied, cid, "identity", "transcript {id, JCS sha256} and document_id/content_id/media/language/style_ref/style/rules copied verbatim")
    if "compose_rules" not in checks:
        return
    rules = inp["rules"]
    seg_of = {w["id"]: w["segment_id"] for w in tr["words"]}
    viol = []
    cues = doc["cues"]
    for i, cue in enumerate(cues):
        ws = cue["words"]
        segs = {seg_of[w["word_id"]] for w in ws}
        if len(segs) != 1:
            viol.append("%s spans segments" % cue["id"])
        if len(ws) > 64:
            viol.append("%s >64 words" % cue["id"])
        nl = greedy_lines([w["text"] for w in ws], rules["max_chars_per_line"])
        if nl > rules["max_lines"] and len(ws) > 1:
            viol.append("%s needs %d lines > %d" % (cue["id"], nl, rules["max_lines"]))
        if cue["lines"] != min(nl, 3) and len(ws) > 0:
            viol.append("%s lines=%d greedy=%d" % (cue["id"], cue["lines"], nl))
        for k, w in enumerate(ws[:-1]):
            if w["text"].endswith(SENT_END):
                viol.append("%s continues after sentence end %r" % (cue["id"], w["text"]))
            if ws[k + 1]["start_us"] - w["end_us"] >= 700000:
                viol.append("%s spans a pause >= 700 ms" % cue["id"])
        if cue["start_us"] != ws[0]["start_us"]:
            viol.append("%s start != first word start" % cue["id"])
        last_end = max(w["end_us"] for w in ws)
        if cue["end_us"] < last_end:
            viol.append("%s ends before its last word" % cue["id"])
        nxt = cues[i + 1]["start_us"] if i + 1 < len(cues) else None
        chars = sum(display_len(w["text"]) for w in ws) + len(ws) - 1
        want = max(last_end, cue["start_us"] + rules["min_cue_us"], cue["start_us"] + (chars * 1000000 + rules["max_cps"] - 1) // rules["max_cps"])
        if nxt is not None and want > nxt:
            want = max(nxt, last_end)
        if abs(cue["end_us"] - want) > 1000000 // rules["max_cps"] + 1:
            viol.append("%s end %d vs QA model %d" % (cue["id"], cue["end_us"], want))
        if cue["end_us"] <= cue["start_us"]:
            viol.append("%s no duration" % cue["id"])
        if nxt is not None and cue["end_us"] > nxt:
            viol.append("%s overlaps next" % cue["id"])
    hard = [v for v in viol if "QA model" not in v and "greedy=" not in v]
    soft = [v for v in viol if v not in hard]
    ok(not hard, cid, "compose_rules", "%d cues; violations: %s" % (len(cues), hard[:6]))
    if soft:
        R.add("INFO", cid, "compose_model", "%d differences from the QA model of end time / line count: %s" % (len(soft), soft[:4]))


def check_import(c, o, checks, outputs):
    cid = c["id"]
    if "import_expect" not in checks:
        return
    got = [(q["start_us"], q["end_us"], q["lines"]) for q in o["cues"]]
    if c.get("exp_cues") is not None:
        exp = [(a, b, list(l)) for a, b, l in c["exp_cues"]]
        ok(got == exp, cid, "import_cues", "got %s" % str(got)[:300] if got != exp else "%d cues exact" % len(got))
    else:
        R.add("INFO", cid, "import_cues", "%d cues: %s" % (len(got), str(got)[:300]))
    codes = sorted({w["code"] for w in o["warnings"]})
    if c.get("exp_warn") is not None:
        ok(all(x in codes for x in c["exp_warn"]) and (c["exp_warn"] or not codes or True), cid, "import_warnings", "warnings %s, expected to include %s" % (codes, c["exp_warn"]))
    else:
        R.add("INFO", cid, "import_warnings", "warnings %s" % codes)
    prev = -1
    okk = True
    for q in o["cues"]:
        if q["start_us"] < prev or q["end_us"] <= q["start_us"]:
            okk = False
        prev = q["end_us"]
    ok(okk, cid, "import_ordered_nonoverlap", "cues sorted, positive duration, non-overlapping")


def cue_text_words(cue):
    return [w["text"] for w in cue["words"]]


def times_ok(got, doc_cues, unit):
    """exported times vs the documented rule: truncated to the format unit, kept positive and non-overlapping.
    A cue shorter than the unit may be shifted by whole units; returns (hard violations, shifted cues)."""
    hard, shifted, prev_end = [], [], -1
    for k, ((st, en), dc) in enumerate(zip(got, doc_cues)):
        ts, te = dc["start_us"] // unit * unit, dc["end_us"] // unit * unit
        if (st, en) != (ts, te):
            if abs(st - ts) > 2 * unit or abs(en - te) > 2 * unit:
                hard.append("%d %d-%d vs truncated %d-%d" % (k, st, en, ts, te))
            else:
                shifted.append("%d %d-%d (truncated %d-%d)" % (k, st, en, ts, te))
        if en <= st or st < prev_end:
            hard.append("%d not positive / overlaps" % k)
        prev_end = en
    return hard, shifted


def check_export(c, kind, f, o, req, outputs):
    cid = c["id"]
    doc = req["input"]["document"]
    text = open(f, "rb").read()
    try:
        s = text.decode("utf-8")
    except UnicodeDecodeError:
        ok(False, cid, "export_utf8", "not UTF-8")
        return
    s_nobom = s[1:] if s.startswith("\ufeff") else s
    n = len(doc["cues"])
    ok(o.get("cue_count") == n, cid, "export_cue_count", "cue_count %s vs %d" % (o.get("cue_count"), n))
    mt = {"srt": "application/x-subrip", "ass": "text/x-ass", "vtt": "text/vtt"}[kind]
    ok((o.get("output") or {}).get("media_type") == mt, cid, "export_media_type", (o.get("output") or {}).get("media_type"))
    if kind == "srt":
        cues, err = parse_srt(s_nobom)
        if not ok(cues is not None and len(cues) == n, cid, "srt_parse", err or "%d blocks" % len(cues)):
            return
        bad, shifted = times_ok([(q["start"], q["end"]) for q in cues], doc["cues"], 1000)
        if shifted:
            R.add("INFO", cid, "srt_sub_ms_shift", "; ".join(shifted[:4]))
        for k, (q, dc) in enumerate(zip(cues, doc["cues"])):
            joined = " ".join(q["lines"])
            for w in cue_text_words(dc):
                if w.replace("\n", " ") not in joined and "\n" not in w and "<" not in w and "{" not in w:
                    bad.append("%d missing word %r" % (k, w))
        ok(not bad, cid, "srt_content", bad[:5] or "times (ms, truncated), words and order")
    elif kind == "vtt":
        cues, err = parse_vtt(s_nobom)
        if not ok(cues is not None and len(cues) == n, cid, "vtt_parse", err or "%d cues" % len(cues)):
            return
        bad, shifted = times_ok([(q["start"], q["end"]) for q in cues], doc["cues"], 1000)
        if shifted:
            R.add("INFO", cid, "vtt_sub_ms_shift", "; ".join(shifted[:4]))
        for k, (q, dc) in enumerate(zip(cues, doc["cues"])):
            payload = "\n".join(q["lines"])
            if "-->" in payload:
                bad.append("%d raw '-->' in payload" % k)
            if re.search(r"<(?!/?(c|v|b|i|u|ruby|rt|lang)\b|\d)", payload):
                bad.append("%d unescaped '<'" % k)
            if re.search(r"&(?!amp;|lt;|gt;|nbsp;|lrm;|rlm;)", payload):
                bad.append("%d unescaped '&'" % k)
            if len(dc["words"]) > 1 and not re.search(r"<\d{2,}:\d{2}:\d{2}\.\d{3}>|<\d{2}:\d{2}\.\d{3}>", payload):
                bad.append("%d no word timestamps" % k)
        ok(not bad, cid, "vtt_content", bad[:6] or "times, escaping, word timestamps")
        R.add("INFO", cid, "vtt_style", "STYLE block present=%s" % ("\nSTYLE" in s_nobom or s_nobom.startswith("WEBVTT\n\nSTYLE") or "STYLE\n" in s_nobom))
    else:
        a = parse_ass(s_nobom)
        need = ["[Script Info]", "[V4+ Styles]", "[Events]"]
        ok(all(x in a["sections"] for x in need) and len(a["sections"]) == 3, cid, "ass_sections", a["sections"])
        if not ok(len(a["events"]) == n, cid, "ass_events", "%d Dialogue lines for %d cues" % (len(a["events"]), n)):
            return
        tl = [(ass_cs(e["start"]), ass_cs(e["end"])) for e in a["events"]]
        if any(x is None or y is None for x, y in tl):
            bad, shifted = ["unparseable ASS time"], []
        else:
            bad, shifted = times_ok(tl, doc["cues"], 10000)
        if shifted:
            R.add("INFO", cid, "ass_sub_cs_shift", "; ".join(shifted[:4]))
        for k, (e, dc) in enumerate(zip(a["events"], doc["cues"])):
            body = re.sub(r"\{\\[^}]*\}", "", e["text"])
            if re.search(r"(?<!\\)\{\\an8\}", e["text"]) and "{\\an8}" in " ".join(cue_text_words(dc)):
                bad.append("%d literal '{\\an8}' became an override tag" % k)
            nbreaks = e["text"].count("\\N")
            if nbreaks > dc["lines"] - 1 + sum(1 for w in cue_text_words(dc) if "\\N" in w):
                pass
            if "\\N" in " ".join(cue_text_words(dc)) and nbreaks > dc["lines"] - 1:
                bad.append("%d literal '\\N' became a line break" % k)
            if not body:
                bad.append("%d empty text" % k)
        ok(not bad, cid, "ass_content", bad[:6] or "times (cs, truncated), text, no override/line-break injection")
        ok(len(a["styles"]) >= 1, cid, "ass_style", a["styles"][:1])
    if "injection" in c["checks"]:
        if kind == "srt":
            cues, _ = parse_srt(s_nobom)
            ok(cues is not None and len(cues) == n, cid, "injection", "SRT blocks %s for %d cues" % (len(cues) if cues else None, n))
        elif kind == "vtt":
            cues, _ = parse_vtt(s_nobom)
            ok(cues is not None and len(cues) == n and "INJECTED" not in "".join("".join(q["lines"]) for q in cues), cid, "injection",
               "font family cannot add cues or break out of the STYLE block (cues %s)" % (len(cues) if cues else None))
        else:
            a = parse_ass(s_nobom)
            ok(len(a["events"]) == n and len(a["sections"]) == 3 and "INJECTED" not in "".join(e["text"] for e in a["events"]), cid, "injection",
               "font family cannot add sections or Dialogue lines (%d events, sections %s)" % (len(a["events"]), a["sections"]))


def check_roundtrip(c, o, src, srt_path):
    cid = c["id"]
    doc = src["doc"]
    got = o["cues"]
    t = open(srt_path, "rb").read().decode("utf-8")
    cues, _ = parse_srt(t[1:] if t.startswith("\ufeff") else t)
    exp = [(q["start"], q["end"]) for q in (cues or [])]
    ok([(q["start_us"], q["end_us"]) for q in got] == exp, cid, "roundtrip_times", "imported %d cues; times equal the times written in the exported SRT" % len(got))
    ok(len(got) == len(doc["cues"]) and all(all(w.replace("\n", " ").split(" ")[0] in " ".join(q["lines"]) for w in cue_text_words(dc) if "<" not in w and "{" not in w)
                                            for q, dc in zip(got, doc["cues"])), cid, "roundtrip_text", "words present after export->import")


# ------------------------------------------------------------------ seek / playback determinism (two processes, opposite orders)
def check_seek(cases, out, rev):
    k = [c for c in cases if c["group"] == "K"]
    if not rev or not os.path.isdir(os.path.join(rev, "k2")):
        R.add("NOT_RUN", "K", "seek_reverse", "no reverse-order run")
        return
    same, missing, diff = 0, [], []
    by_tpl = {}
    for c in k:
        a = os.path.join(out, "k", c["id"] + ".png")
        b = os.path.join(rev, "k2", c["id"] + ".png")
        if not (os.path.exists(a) and os.path.exists(b)):
            missing.append(c["id"])
            continue
        ha, hb = sha(open(a, "rb").read()), sha(open(b, "rb").read())
        if ha == hb:
            same += 1
        else:
            diff.append(c["id"])
        by_tpl.setdefault(c["template"], []).append(ha)
    ok(not missing and not diff, "K", "seek_forward_vs_reverse", "%d/%d frames byte-identical (forward in process 1, reverse in process 2); missing %d; differ %s" % (same, len(k), len(missing), diff[:5]))
    for t, hs in sorted(by_tpl.items()):
        changes = sum(1 for i in range(1, len(hs)) if hs[i] != hs[i - 1])
        ok(len(set(hs)) > 1, "K", "animation_" + t, "%d distinct frames over %d (5 s at 30 fps), %d frame-to-frame changes, media clock only" % (len(set(hs)), len(hs), changes))


# ------------------------------------------------------------------ native suite / bench / package manager
def check_native(out):
    p = os.path.join(out, "native.txt")
    if not os.path.exists(p):
        R.add("NOT_RUN", "N", "native_suite", "native.txt missing")
        return
    for line in open(p, encoding="utf-8", errors="replace"):
        m = re.match(r"^(PASS|FAIL|INFO) (\S+)\s+(.*?) — (.*)$", line.rstrip())
        if m:
            R.add(m.group(1), m.group(2), "native:" + m.group(3)[:80], m.group(4))


def check_perf(cases, res):
    """performance budgets (QA): <= 2x the author's reported Windows numbers (TEST_EVIDENCE.md section 2)"""
    def ms(cid):
        r = res.get(cid)
        return r["ms"] if r else None
    t = ms("C34_30000_words")
    if t is not None:
        ok(t < 5 * 105.1 * 2, "PERF", "compose_30000_words", "%.1f ms (author: 6 000 words in 105 ms; budget 2x linear = %.0f ms)" % (t, 5 * 105.1 * 2))
    t = ms("R01_base")
    if t is not None:
        ok(t < 2 * 63.1, "PERF", "preview_1080x1920_single", "%.1f ms (budget 2 x author cold 63.1 ms)" % t)


def check_bench_lines(out):
    p = os.path.join(out, "native.txt")
    if not os.path.exists(p):
        return
    for line in open(p, encoding="utf-8", errors="replace"):
        m = re.match(r"^INFO L01\s+R01_base — .*p50 ([\d.]+) p95 ([\d.]+)", line)
        if m:
            p50, p95 = float(m.group(1)), float(m.group(2))
            ok(p50 < 2 * 51.1 and p95 < 2 * 86.5, "PERF", "preview_1080x1920_warm", "p50 %.1f ms p95 %.1f ms (budget 2 x author p50 51.1 / p95 86.5)" % (p50, p95))
        m = re.match(r"^INFO L01\s+T_wrap_1920x1080_bottom_center — .*p50 ([\d.]+)", line)
        if m:
            ok(float(m.group(1)) < 2 * 49.5, "PERF", "preview_1920x1080_warm", "p50 %s ms (budget 2 x author mean 49.5)" % m.group(1))


def check_pm(pm):
    if not pm:
        return
    p = os.path.join(pm, "pm_probe.txt")
    if not os.path.exists(p):
        R.add("NOT_RUN", "PM", "pm_probe", "pm_probe.txt missing")
        return
    n = 0
    for line in open(p, encoding="utf-8", errors="replace"):
        m = re.match(r"^(PASS|FAIL|INFO) (\S+)\s+(.*?)(?: :: (.*))?$", line.rstrip())
        if m:
            R.add(m.group(1), m.group(2), "pm:" + m.group(3)[:90], m.group(4) or "")
            n += 1
    if n == 0:   # PH06-I-QA02: an empty probe log means the package-manager scenarios did not run; say so
        R.add("NOT_RUN", "PM", "pm_probe", "pm_probe.txt has no result lines (package-manager scenarios did not run)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cases")
    ap.add_argument("out")
    ap.add_argument("--rev")
    ap.add_argument("--pm")
    ap.add_argument("--report")
    ap.add_argument("--text")
    a = ap.parse_args()
    load_status_names()
    meta = json.load(open(os.path.join(a.cases, "cases.json"), encoding="utf-8"))
    cases = meta["cases"]
    byid = {c["id"]: c for c in cases}
    TPLS.update(meta.get("templates") or {})
    res = read_tsv(os.path.join(a.out, "results.tsv"))
    outputs = {}
    if _RESULT_V is None:
        R.add("INFO", "-", "contract_toolchain", "unavailable: %s" % globals().get("_CONTRACT_ERR"))
    for c in cases:
        if c["group"] == "K":
            r = res.get(c["id"])
            if r is None:
                R.add("NOT_RUN", c["id"], "executed", "")
            elif r["rc"] != 0:
                ok(False, c["id"], "status", "rc %s" % r["rc"])
            continue
        try:
            check_case(c, a.cases, a.out, res, byid, outputs)
        except Exception as exc:   # a checker crash is a QA defect, reported as FAIL of that case, never skipped
            R.add("FAIL", c["id"], "checker_exception", repr(exc)[:300])
    check_seek(cases, a.out, a.rev)
    check_native(a.out)
    check_bench_lines(a.out)
    check_perf(cases, res)
    check_pm(a.pm)
    cnt = R.count()
    summary = {"counts": cnt, "cases": len(cases), "executed": len(res)}
    if a.report:
        with open(a.report, "w", encoding="utf-8") as f:
            json.dump({"summary": summary, "rows": R.rows}, f, ensure_ascii=False, indent=1)
    lines = ["%-7s %-34s %-28s %s" % (r["verdict"], r["case"], r["check"], r["detail"]) for r in R.rows]
    lines.append("SUMMARY %s" % json.dumps(summary, ensure_ascii=False))
    txt = "\n".join(lines) + "\n"
    if a.text:
        open(a.text, "w", encoding="utf-8").write(txt)
    for l in lines:
        if not l.startswith("PASS"):
            print(l)
    print("SUMMARY", json.dumps(summary))
    return 1 if cnt.get("FAIL") else 0


if __name__ == "__main__":
    sys.exit(main())
