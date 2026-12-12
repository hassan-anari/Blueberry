#!/usr/bin/env python3
"""Blueberry B-UI build-time generator (owner: B-UI).

Reads the frozen, owner-approved design contract and B-owned resources and writes ONE C translation unit plus its
header. Screens and modules never carry colours, sizes, routes or strings of their own: they read these tables
through the theme resolver, router and catalog APIs.

Inputs (all read-only):
  docs/design/DESIGN_TOKENS.json                (frozen design tokens, revision 0.3.1-dec021-icons)
  docs/design/navigation/NAVIGATION_ROUTING.json (frozen route contract: 46 screens, 11 overlays, sidebar)
  assets/i18n/en.json, assets/i18n/fa.json       (B-owned UI catalogs; key parity enforced)
  assets/ui/identity.json                       (owner/build-controlled product display identity)

usage: bb_ui_gen.py <repo_root> <out_dir>
Deterministic: the same inputs produce byte-identical outputs (tests/ui checks the recorded input hashes).
Fails the build on any contract violation instead of emitting a partial table.
"""
import hashlib
import json
import os
import re
import sys

ROOT, OUT = sys.argv[1], sys.argv[2]
INPUTS = {
    "tokens": "docs/design/DESIGN_TOKENS.json",
    "routing": "docs/design/navigation/NAVIGATION_ROUTING.json",
    "i18n_en": "assets/i18n/en.json",
    "i18n_fa": "assets/i18n/fa.json",
    "identity": "assets/ui/identity.json",
}
EXPECTED_TOKEN_REVISION = "0.3.1-dec021-icons"
THEME_ROLES = ["background", "surface", "elevated", "border", "accent", "text", "textSecondary", "onAccent", "focus",
               "success", "warning", "error", "info", "textMuted", "accentSoft", "accentHover"]
EDITABLE = ["background", "surface", "elevated", "border", "accent", "text", "textSecondary"]
DERIVED = ["onAccent", "accentHover", "accentSoft", "focus", "textMuted"]
SIDEBAR_KEYS = {  # NAVIGATION_ROUTING.json "active_sidebar" label -> stable nav key (prototype NAV ids)
    "Overview": "home", "AI Agent": "agent", "Brand": "brand", "Discovery": "discovery",
    "Content Board": "board", "Calendar": "calendar", "Director Studio": "director", "Media Library": "media",
    "Subtitle Studio": "subtitles", "Publishing": "publish", "Automation": "automation", "Inbox": "inbox",
    "Analytics": "analytics", "Templates": "templates", "Packages": "packages", "Settings": "settings",
}
NAV_ICONS = {  # semantic icon ids (the prototype's Lucide names) -> Hugeicons glyphs via assets/ui/icons/hugeicons-map.tsv
    # UI-POLISH-08 (Phase 03 audit): discovery compass -> discovery (DiscoverCircle), board columns-2 -> board (Kanban),
    # inbox mail -> inbox (Inbox), templates layers -> templates (LayoutTemplate); see ICON_AUDIT.md
    "home": "house", "agent": "sparkles", "brand": "tag", "discovery": "discovery", "board": "board",
    "calendar": "calendar", "director": "clapperboard", "media": "image", "subtitles": "captions", "editor": "film",
    "publish": "send", "automation": "workflow", "inbox": "inbox", "analytics": "chart-column", "templates": "templates",
    "packages": "package", "settings": "settings",
}
HEX = re.compile(r"^#[0-9A-Fa-f]{6}$")


def die(msg):
    sys.stderr.write("bb_ui_gen: ERROR: " + msg + "\n")
    sys.exit(1)


def load(name):
    path = os.path.join(ROOT, INPUTS[name])
    with open(path, "rb") as f:
        raw = f.read()
    return json.loads(raw.decode("utf-8")), hashlib.sha256(raw).hexdigest()


def cstr(s):
    out = []
    for b in s.encode("utf-8"):
        c = chr(b)
        if c == "\\":
            out.append("\\\\")
        elif c == '"':
            out.append('\\"')
        elif 32 <= b < 127:
            out.append(c)
        else:
            out.append("\\%03o" % b)   # octal escapes keep the file ASCII and the bytes exact UTF-8
    return '"' + "".join(out) + '"'


def rgb(h):
    if not HEX.match(h):
        die("bad colour " + h)
    return "0x" + h[1:].upper()


tokens, h_tok = load("tokens")
routing, h_rt = load("routing")
en, h_en = load("i18n_en")
fa, h_fa = load("i18n_fa")
ident, h_id = load("identity")

# ------------------------------------------------------------------ tokens
if tokens.get("revision") != EXPECTED_TOKEN_REVISION:
    die("DESIGN_TOKENS revision %r is not the approved %r" % (tokens.get("revision"), EXPECTED_TOKEN_REVISION))
for mode in ("dark", "light"):
    pal = tokens["themes"][mode]
    if sorted(pal) != sorted(THEME_ROLES):
        die("theme %s roles differ from the semantic role set: %s" % (mode, sorted(set(pal) ^ set(THEME_ROLES))))
cust = tokens["customization"]
if cust["editableRoles"] != EDITABLE or sorted(cust["derivedRoles"]) != sorted(DERIVED):
    die("customization roles changed; the resolver must be reviewed")
if tokens["themeModes"]["default"] != "system" or tokens["themeModes"]["fallback"] != "dark":
    die("theme mode default/fallback changed")
canvas = tokens["canvas"]["roles"]
typo = tokens["typography"]

# ------------------------------------------------------------------ routing
screens = routing["screens"]
overlays = routing["overlays"]
if len(screens) != 46:
    die("expected 46 desktop route archetypes, got %d" % len(screens))
ov_ids = sorted(overlays)
if ov_ids != ["OV-%02d" % i for i in range(1, 12)]:
    die("expected OV-01..OV-11, got %s" % ov_ids)
seen_ids, seen_routes = set(), set()
rows = []
for s in screens:
    sid, route = s["id"], s["route"]
    if sid in seen_ids or route in seen_routes:
        die("duplicate route " + sid + " " + route)
    seen_ids.add(sid); seen_routes.add(route)
    if len(sid) >= 24 or len(route) >= 96:
        die("id/route exceeds bbf_route_info field: " + sid)
    side = s["active_sidebar"]
    if side.startswith("—"):
        nav = ""
        shell = "BB_SHELL_FOCUS" if "focus" in side else "BB_SHELL_BARE"
    else:
        if side not in SIDEBAR_KEYS:
            die("unknown sidebar label %r for %s" % (side, sid))
        nav, shell = SIDEBAR_KEYS[side], "BB_SHELL_FULL"
    tab = s["secondary_tab"]
    detail = "detail" in tab
    tab = "" if tab == "—" else tab.split(" (")[0]
    mask = 0
    for o in s["overlays"]:
        if o not in overlays:
            die("%s references unknown overlay %s" % (sid, o))
        mask |= 1 << (int(o[3:]) - 1)
    rows.append((sid, route, s["module"], s["context"], nav, shell, tab, 1 if detail else 0, mask))
sidebar = []
for item in routing["sidebar"]:
    if "disabled" in item:
        sidebar.append(("editor", "", 1))
        continue
    label, target = item.split("\u2192")
    key = SIDEBAR_KEYS.get(label.strip())
    if not key:
        die("unknown sidebar entry " + item)
    target = target.split(" ")[0]
    if target == "director/:last/script":
        target = "director/:id/script"
    if target not in seen_routes:
        die("sidebar target %s is not a registered route" % target)
    sidebar.append((key, target, 0))
if len(sidebar) != 17:
    die("expected 17 sidebar entries")

# ------------------------------------------------------------------ i18n
def catalog(d, loc):
    if d.get("_locale") != loc or d.get("_schema") != 1:
        die("catalog %s header invalid" % loc)
    return {k: v for k, v in d.items() if not k.startswith("_")}

cen, cfa = catalog(en, "en"), catalog(fa, "fa")
if set(cen) != set(cfa):
    die("catalog key parity: missing in fa %s, missing in en %s" % (sorted(set(cen) - set(cfa))[:10], sorted(set(cfa) - set(cen))[:10]))
for sid, *_ in rows:
    if "screen." + sid not in cen:
        die("catalog lacks title for " + sid)
for o in ov_ids:
    if "screen." + o not in cen:
        die("catalog lacks title for " + o)
for r in rows:
    if r[6] and "tab." + r[6] not in cen:
        die("catalog lacks tab label " + r[6])
for k, v in cen.items():
    if not isinstance(v, str) or not v or not isinstance(cfa[k], str) or not cfa[k]:
        die("empty catalog value " + k)
    if v.count("%s") != cfa[k].count("%s"):
        die("format argument mismatch in " + k)
keys = sorted(cen)   # byte order (Python str order == UTF-8 byte order for these keys)

# ------------------------------------------------------------------ identity
disp = ident["display"]
lim = ident["limits"]
for loc in ("en", "fa"):
    if not (0 < len(disp["name"][loc]) <= lim["nameMax"]) or not (0 < len(disp["shortName"][loc]) <= lim["shortNameMax"]) \
            or not (0 < len(disp["tagline"][loc]) <= lim["taglineMax"]):
        die("identity length limits violated for " + loc)

# ------------------------------------------------------------------ emit
os.makedirs(OUT, exist_ok=True)
H = []
H.append("/* GENERATED by src/ui/tools/bb_ui_gen.py - do not edit. Owner: B-UI. */")
H.append("#ifndef BB_UI_GEN_H\n#define BB_UI_GEN_H\n#include <stdint.h>")
H.append("enum { BB_ROLE_COUNT = %d, BB_EDITABLE_COUNT = %d, BB_SCREEN_COUNT = %d, BB_OVERLAY_COUNT = %d, BB_SIDEBAR_COUNT = %d, BB_I18N_COUNT = %d, BB_CANVAS_COUNT = %d };"
         % (len(THEME_ROLES), len(EDITABLE), len(rows), len(ov_ids), len(sidebar), len(keys), len(canvas)))
H.append("typedef enum bb_role {")
for i, r in enumerate(THEME_ROLES):
    H.append("    BB_ROLE_%s = %d," % (re.sub(r"([A-Z])", r"_\1", r).upper(), i))
H.append("} bb_role;")
H.append("typedef enum bb_shell_kind { BB_SHELL_FULL = 0, BB_SHELL_BARE = 1, BB_SHELL_FOCUS = 2 } bb_shell_kind;")
H.append("""typedef struct bb_gen_screen {
    const char *id, *route, *module, *context, *nav, *tab;
    int shell, tab_is_detail;
    uint32_t overlays;   /* bit n-1 = OV-n */
} bb_gen_screen;
typedef struct bb_gen_nav { const char *key, *target, *icon; int disabled; } bb_gen_nav;
typedef struct bb_gen_str { const char *key, *en, *fa; } bb_gen_str;
typedef struct bb_gen_named_color { const char *name; uint32_t rgb; } bb_gen_named_color;
typedef struct bb_gen_tokens {
    const char *revision;
    uint32_t dark[BB_ROLE_COUNT], light[BB_ROLE_COUNT];
    const char *role_names[BB_ROLE_COUNT];
    int editable[BB_EDITABLE_COUNT];          /* bb_role values, design order */
    float body[2], secondary[2], page_title[2];
    int weights[4];
    int icon_sizes[2], spacing[6], control_height[2], radius_controls[2], radius_cards[2];
    float contrast_normal, contrast_large;
    const char *font_latin, *font_persian;
} bb_gen_tokens;
typedef struct bb_gen_identity {
    const char *name_en, *name_fa, *short_en, *short_fa, *tagline_en, *tagline_fa;
    const char *publisher_en, *publisher_fa, *about_en, *about_fa, *logo, *website, *support;
} bb_gen_identity;
extern const bb_gen_tokens bb_gen_tok;
extern const bb_gen_named_color bb_gen_canvas[BB_CANVAS_COUNT];
extern const bb_gen_screen bb_gen_screens[BB_SCREEN_COUNT];
extern const char *const bb_gen_overlays[BB_OVERLAY_COUNT];
extern const bb_gen_nav bb_gen_sidebar[BB_SIDEBAR_COUNT];
extern const bb_gen_str bb_gen_i18n[BB_I18N_COUNT];   /* sorted by key (strcmp) */
extern const bb_gen_identity bb_gen_id;
extern const char *const bb_gen_input_sha256[5][2];  /* {input path, sha256} provenance */
#endif""")

C = ["/* GENERATED by src/ui/tools/bb_ui_gen.py - do not edit. Owner: B-UI. Inputs and SHA-256 at the end. */",
     '#include "bb_ui_gen.h"']
d, l = tokens["themes"]["dark"], tokens["themes"]["light"]
C.append("const bb_gen_tokens bb_gen_tok = {")
C.append("    %s," % cstr(tokens["revision"]))
C.append("    { %s }," % ", ".join(rgb(d[r]) for r in THEME_ROLES))
C.append("    { %s }," % ", ".join(rgb(l[r]) for r in THEME_ROLES))
C.append("    { %s }," % ", ".join(cstr(r) for r in THEME_ROLES))
C.append("    { %s }," % ", ".join(str(THEME_ROLES.index(r)) for r in EDITABLE))
C.append("    { %.1ff, %.1ff }, { %.1ff, %.1ff }, { %.1ff, %.1ff }," % tuple(typo["body"] + typo["secondary"] + typo["pageTitle"]))
C.append("    { %s }," % ", ".join(str(w) for w in typo["weights"]))
C.append("    { %s }, { %s }, { %s }, { %s }, { %s }," % (
    ", ".join(map(str, tokens["icons"]["sizes"])), ", ".join(map(str, tokens["spacing"])),
    ", ".join(map(str, tokens["controlHeight"])), ", ".join(map(str, tokens["radius"]["controls"])),
    ", ".join(map(str, tokens["radius"]["cards"]))))
C.append("    %.1ff, %.1ff," % (tokens["contrast"]["normalText"], tokens["contrast"]["largeText"]))
C.append("    %s, %s" % (cstr(typo["latin"]), cstr(typo["persian"])))
C.append("};")
C.append("const bb_gen_named_color bb_gen_canvas[BB_CANVAS_COUNT] = {")
for k, v in canvas.items():
    C.append("    { %s, %s }," % (cstr(k), rgb(v)))
C.append("};")
C.append("const bb_gen_screen bb_gen_screens[BB_SCREEN_COUNT] = {")
for (sid, route, module, ctx, nav, shell, tab, det, mask) in rows:
    C.append("    { %s, %s, %s, %s, %s, %s, %s, %d, 0x%03Xu }," % (cstr(sid), cstr(route), cstr(module), cstr(ctx), cstr(nav),
                                                                cstr(tab), shell, det, mask))
C.append("};")
C.append("const char *const bb_gen_overlays[BB_OVERLAY_COUNT] = { %s };" % ", ".join(cstr(o) for o in ov_ids))
C.append("const bb_gen_nav bb_gen_sidebar[BB_SIDEBAR_COUNT] = {")
for (k, t, dis) in sidebar:
    C.append("    { %s, %s, %s, %d }," % (cstr(k), cstr(t), cstr(NAV_ICONS[k]), dis))
C.append("};")
C.append("const bb_gen_str bb_gen_i18n[BB_I18N_COUNT] = {")
for k in keys:
    C.append("    { %s, %s, %s }," % (cstr(k), cstr(cen[k]), cstr(cfa[k])))
C.append("};")
C.append("const bb_gen_identity bb_gen_id = {")
C.append("    " + ", ".join(cstr(x) for x in [disp["name"]["en"], disp["name"]["fa"], disp["shortName"]["en"], disp["shortName"]["fa"],
                                             disp["tagline"]["en"], disp["tagline"]["fa"], disp["publisher"]["en"], disp["publisher"]["fa"],
                                             disp["about"]["en"], disp["about"]["fa"], disp["logo"], disp["website"], disp["support"]]))
C.append("};")
hs = {"tokens": h_tok, "routing": h_rt, "i18n_en": h_en, "i18n_fa": h_fa, "identity": h_id}
C.append("const char *const bb_gen_input_sha256[5][2] = {")
for k in ["tokens", "routing", "i18n_en", "i18n_fa", "identity"]:
    C.append("    { %s, %s }," % (cstr(INPUTS[k]), cstr(hs[k])))
C.append("};")


def write(name, lines):
    data = ("\n".join(lines) + "\n").encode("ascii")
    path = os.path.join(OUT, name)
    if os.path.exists(path) and open(path, "rb").read() == data:
        return
    with open(path, "wb") as f:
        f.write(data)

write("bb_ui_gen.h", H)
write("bb_ui_gen.c", C)
