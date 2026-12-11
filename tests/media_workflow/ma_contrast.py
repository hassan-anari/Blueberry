#!/usr/bin/env python3
"""PH06-MA-I02 MA-08: text contrast MEASURED on the captured product pixels.

For every self-test capture <label>_<loc>-<theme>_<w>x<h>.png that has the accessibility tree of the same frame
(ma_a11y_<png stem>.tsv, written by the product at the capture of that frame; pairing verified), each named node whose role carries
text (text, heading, button, link, checkbox, radio, tab, list item, status) is measured inside its rectangle:
background = the most frequent colour, foreground = the pixel with the largest WCAG contrast against it among pixels
that differ from the background by more than a small threshold (anti-aliasing excluded by taking the 95th percentile
of contrast). WCAG 2.x relative luminance. Disabled controls (state bit 2) are reported but exempt (WCAG 1.4.3).
Nodes whose rectangle shows an image/video frame (MEDIA-02 preview, poster tiles) are not text and are skipped by role.
Large text (>= 24 px tall rectangle at scale 1 ~ 18 pt) uses 3.0, everything else 4.5.
Outputs ma_contrast.json + a summary line; exit 1 when an enabled text node fails, 2 on a pairing error."""
import glob, json, os, re, sys
from PIL import Image

TEXT_ROLES = {3: "text", 4: "heading", 5: "button", 6: "link", 7: "checkbox", 9: "radio", 10: "tab", 12: "combobox", 16: "list_item", 17: "menu_item", 20: "status"}   # cui_a11y_role

def lum(c):
    def ch(v):
        v /= 255.0
        return v / 12.92 if v <= 0.03928 else ((v + 0.055) / 1.055) ** 2.4
    r, g, b = c[:3]
    return 0.2126 * ch(r) + 0.7152 * ch(g) + 0.0722 * ch(b)

def ratio(a, b):
    la, lb = lum(a), lum(b)
    hi, lo = max(la, lb), min(la, lb)
    return (hi + 0.05) / (lo + 0.05)

def measure(img, x, y, w, h, scale):
    x0, y0 = int(x * scale), int(y * scale)
    x1, y1 = int((x + w) * scale), int((y + h) * scale)
    x0, y0 = max(0, x0), max(0, y0)
    x1, y1 = min(img.width, x1), min(img.height, y1)
    if x1 - x0 < 3 or y1 - y0 < 3:
        return None
    crop = img.crop((x0, y0, x1, y1)).convert("RGB")
    cols = crop.getcolors(maxcolors=1 << 20)
    if not cols:
        return None
    cols.sort(reverse=True)
    bg = cols[0][1]
    rs = sorted((ratio(c, bg), n) for n, c in cols[1:] if ratio(c, bg) > 1.15)
    if not rs:
        return None
    total = sum(n for _, n in rs)
    acc, p95 = 0, rs[-1][0]
    for r, n in rs:
        acc += n
        if acc >= 0.95 * total:
            p95 = r
            break
    return {"bg": "#%02x%02x%02x" % bg, "ratio": round(p95, 2), "max": round(rs[-1][0], 2)}

NAME = re.compile(r"^(MA-[A-Z0-9]+)_(en|fa)-(light|dark)_(\d+)x(\d+)(_OV-03)?\.png$")

def header(line):
    f = line.lstrip("# ").split("\t")
    return {f[i]: f[i + 1] for i in range(0, len(f) - 1, 2)}

def main(d):
    """I02-CONT: every capture is paired with the accessibility tree the product wrote AT THE CAPTURE of that frame, under
    the capture's own name (ma_a11y_<png stem>.tsv). The pairing is verified, never guessed: the tree's locale, theme,
    direction and frame size must equal the capture's name and pixel size, else the run fails as a harness error
    (until I02-CP4 a tree of the previous shot could be measured against the next shot's pixels)."""
    out, fails, shared_fails, n_meas, pairing = [], [], [], 0, []
    for png in sorted(glob.glob(os.path.join(d, "MA-*.png"))):
        m = NAME.match(os.path.basename(png))
        if not m:
            pairing.append("%s: unexpected capture name" % os.path.basename(png)); continue
        tsv = os.path.join(d, "ma_a11y_" + os.path.basename(png)[:-4] + ".tsv")
        if not os.path.exists(tsv):
            pairing.append("%s: no accessibility tree written at its capture" % os.path.basename(png)); continue
        img = Image.open(png)
        lines = open(tsv, encoding="utf-8", errors="replace").read().split("\n")
        hd = header(lines[0])
        loc, theme = m.group(2), m.group(3)
        want = {"locale": loc, "theme": theme, "rtl": "1" if loc == "fa" else "0", "frame_px": "%dx%d" % img.size, "png": os.path.basename(png)}
        bad = ["%s=%s (capture %s)" % (k, hd.get(k), v) for k, v in want.items() if hd.get(k) != v]
        if bad:
            pairing.append("%s: tree does not belong to this capture: %s" % (os.path.basename(png), ", ".join(bad))); continue
        scale = float(hd.get("scale", "1"))
        mf = int(hd.get("modal_from", "-1"))
        start = mf if mf >= 0 else 0   # a modal dialog: its own nodes only (page is under the scrim)
        pngs = [png]
        rows = [ln.split("\t") for ln in lines[2:] if len(ln.split("\t")) >= 7][start:]
        disabled = [tuple(map(float, r[2:6])) for r in rows if int(r[1]) & 4]
        def inside_disabled(x, y, w, h):   # text that belongs to an inactive control (WCAG 1.4.3 exception)
            cx, cy = x + w / 2, y + h / 2
            return any(dx <= cx <= dx + dw and dy <= cy <= dy + dh for dx, dy, dw, dh in disabled)
        shared = "_OV-03" in pngs[0]
        for f in rows:
            if f[0] in ("5", "16") and float(f[5]) > 60:
                continue   # composite cards (tiles, rows): their texts are measured as their own nodes

            if not f[6].strip():
                continue
            role, state = int(f[0]), int(f[1])
            if role not in TEXT_ROLES:
                continue
            x, y, w, h = map(float, f[2:6])
            r = measure(img, x, y, w, h, scale)
            if not r:
                continue
            n_meas += 1
            # a checkbox / radio whose node is only its box (<= 24 px, no label drawn: the name is the accessible name, not
            # rendered text) is a non-text UI component: WCAG 1.4.11 (3:1), not 1.4.3. Text keeps 4.5 (3.0 for large headings).
            glyph_only = role in (7, 9) and w <= 24 and h <= 24
            need = 3.0 if (h >= 24 and role == 4) or glyph_only else 4.5
            rec = {"shot": os.path.basename(pngs[0]), "role": TEXT_ROLES[role], "name": f[6][:80], "ratio": r["ratio"], "bg": r["bg"],
                   "need": need, "wcag": "1.4.11 non-text" if glyph_only else "1.4.3 text", "disabled": bool(state & 4) or inside_disabled(x, y, w, h), "shared_overlay": shared}
            out.append(rec)
            if r["ratio"] < need and not rec["disabled"]:
                (shared_fails if shared else fails).append(rec)
    json.dump({"measured": n_meas, "pairing_errors": pairing, "failures": fails, "shared_overlay_findings": shared_fails, "nodes": out}, open(os.path.join(d, "ma_contrast.json"), "w", encoding="utf-8"),
              ensure_ascii=False, indent=1)
    worst = min((r["ratio"] for r in out if not r["disabled"]), default=0)
    print("ma_contrast: %d text nodes measured on %d captures, %d below the WCAG minimum (enabled), lowest enabled ratio %.2f; %s"
          % (n_meas, len(set(r["shot"] for r in out)), len(fails), worst, "PASS" if not fails else "FAIL"))
    # OV-03 captures show the shared Job Center drawer over a scrimmed page: reported to the shared owner, not gated here
    print("ma_contrast: shared OV-03 overlay captures: %d findings (informational, shared component)" % len(shared_fails))
    for f in shared_fails[:10]:
        print("  SHARED %.2f < %.1f  %s  %s  %r" % (f["ratio"], f["need"], f["shot"], f["role"], f["name"]))
    for f in fails[:40]:
        print("  FAIL %.2f < %.1f  %s  %s  %r" % (f["ratio"], f["need"], f["shot"], f["role"], f["name"]))
    print("ma_contrast: pairing (capture <-> its own accessibility tree): %d captures, %d pairing errors" % (len(glob.glob(os.path.join(d, "MA-*.png"))), len(pairing)))
    for p in pairing[:20]:
        print("  PAIRING " + p)
    return 2 if pairing else 1 if fails else 0

if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
