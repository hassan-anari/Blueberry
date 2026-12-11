#!/usr/bin/env python3
"""PH05-DS-I03: approved-vs-actual comparisons for DIR-03 (presentation evidence, not a test).

usage: ds_compare.py APPROVED_PNG OUT_DIR CAPTURE.png[=label] ...
Each output places the approved layout (left) and a real capture (right) at the same height, labelled with the capture's
file name, backend and size. Captures are used byte-exact as the evidence run wrote them (no retouching)."""
import os
import sys
from PIL import Image, ImageDraw, ImageFont

def font(sz):
    for f in ("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "C:/Windows/Fonts/segoeui.ttf"):
        if os.path.exists(f):
            return ImageFont.truetype(f, sz)
    return ImageFont.load_default()

def main():
    if len(sys.argv) < 4:
        print(__doc__)
        return 2
    appr = Image.open(sys.argv[1]).convert("RGB")
    out = sys.argv[2]
    os.makedirs(out, exist_ok=True)
    for arg in sys.argv[3:]:
        path, _, label = arg.partition("=")
        cap = Image.open(path).convert("RGB")
        h = 900
        a = appr.resize((int(appr.width * h / appr.height), h), Image.LANCZOS)
        c = cap.resize((int(cap.width * h / cap.height), h), Image.LANCZOS)
        W = a.width + c.width + 60
        im = Image.new("RGB", (W, h + 90), (24, 24, 26))
        im.paste(a, (20, 70))
        im.paste(c, (a.width + 40, 70))
        d = ImageDraw.Draw(im)
        f = font(24)
        d.text((20, 22), "Approved DIR-03 (docs/design/layouts)", fill=(230, 230, 230), font=f)
        d.text((a.width + 40, 22), "%s  (%dx%d)" % (label or os.path.basename(path), cap.width, cap.height), fill=(230, 230, 230), font=f)
        name = os.path.splitext(os.path.basename(path))[0]
        im.save(os.path.join(out, "DIR-03_vs_%s.jpg" % name), quality=86)
    return 0

if __name__ == "__main__":
    sys.exit(main())
