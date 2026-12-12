#!/usr/bin/env python3
"""PH06-MA-I04: before / after sheets for the four presentation blockers.
before = the frozen I02-FINAL evidence (run 48684191228, artifact 16474807546, executable 44994093), after = this run.
Each sheet puts the same capture name side by side at the same scale; where I04 added a capture that did not exist
before (populated Job Center EN/FA at both widths, the list scrolled to its end), the closest frozen capture is used and
named. No pixel matching is claimed; the gated checks are ma_contrast.py / ma_keyboard.py / ma_present_test."""
import os, sys
from PIL import Image, ImageDraw

PAIRS = [
    ("B1-B2 Job Center 1280 EN light", "MA-RUN_en-light_1280x720_OV-03.png", "MA-RUN_en-light_1280x720_OV-03.png"),
    ("B1-B2 Job Center 1280 FA dark", "MA-RUN_en-light_1280x720_OV-03.png", "MA-RUN_fa-dark_1280x720_OV-03.png"),
    ("B1-B2 Job Center 1600 FA dark", "MA-RUN_fa-dark_1600x1000_OV-03.png", "MA-RUN_fa-dark_1600x1000_OV-03.png"),
    ("B1 Job Center list scrolled to its end 1280 EN dark", "MA-RUN_en-light_1280x720_OV-03.png", "MA-JCEND_en-dark_1280x720_OV-03.png"),
    ("B3 timeline playhead MEDIA-02 EN dark", "MA-DETA_en-dark_1600x1000.png", "MA-DETA_en-dark_1600x1000.png"),
    ("B3 timeline playhead MEDIA-02 FA light", "MA-DET_fa-light_1600x1000.png", "MA-DET_fa-light_1600x1000.png"),
    ("B4 header MEDIA-02 1280 EN light", "MA-DET_en-light_1280x720.png", "MA-DET_en-light_1280x720.png"),
    ("B4 header MEDIA-02 1280 FA dark", "MA-DET_fa-dark_1280x720.png", "MA-DET_fa-dark_1280x720.png"),
    ("B4 header MEDIA-01 1280 EN light", "MA-LIB_en-light_1280x720.png", "MA-LIB_en-light_1280x720.png"),
    ("B4 header MEDIA-01 1280 FA dark", "MA-LIB_fa-dark_1280x720.png", "MA-LIB_fa-dark_1280x720.png"),
]


def main(before, after, out):
    os.makedirs(out, exist_ok=True)
    made = 0
    for title, b, a in PAIRS:
        pb, pa = os.path.join(before, b), os.path.join(after, a)
        if not (os.path.exists(pb) and os.path.exists(pa)):
            print("ma_before_after: %s missing (before %s %s, after %s %s)" % (title, b, os.path.exists(pb), a, os.path.exists(pa)))
            continue
        B, A = Image.open(pb).convert("RGB"), Image.open(pa).convert("RGB")
        h = max(B.height, A.height)
        B = B.resize((int(B.width * h / B.height), h))
        A = A.resize((int(A.width * h / A.height), h))
        sheet = Image.new("RGB", (B.width + A.width + 30, h + 50), (24, 24, 24))
        sheet.paste(B, (0, 50)); sheet.paste(A, (B.width + 30, 50))
        d = ImageDraw.Draw(sheet)
        d.text((10, 15), "%s - BEFORE (44994093, run 48684191228): %s" % (title, b), fill=(230, 230, 230))
        d.text((B.width + 40, 15), "AFTER (this run): %s" % a, fill=(230, 230, 230))
        name = "before_after_" + "".join(c if c.isalnum() else "_" for c in title) + ".png"
        sheet.save(os.path.join(out, name))
        made += 1
        print("ma_before_after: %s -> %s" % (title, name))
    print("ma_before_after: %d of %d sheets" % (made, len(PAIRS)))
    return 0 if made == len(PAIRS) else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2], sys.argv[3]))
