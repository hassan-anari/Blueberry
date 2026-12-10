#!/usr/bin/env python3
"""PH06-MA-I02 U2: Windows reference <-> implementation comparison sheets.
Each sheet puts the owner-approved canonical layout (docs/design/layouts, design fixture data) beside the REAL product
capture of the same surface from this run (blueberry.exe, Win32 backend), same scale, with labels. No pixel matching
is claimed: the sheets are for the region/action review in DESIGN_CONFORMANCE.md."""
import glob, os, sys
from PIL import Image, ImageDraw

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
L = os.path.join(ROOT, "docs", "design", "layouts")
PAIRS = [("MEDIA-01", "MEDIA-01-Media-Library.png", "MA-LIB_en-dark_1600x1000.png"),
         ("MEDIA-02", "MEDIA-02-Asset-Detail-Preview.png", "MA-DET_en-dark_1600x1000.png"),
         ("OV-06", "shared/OV-06-Media-Import-Relink-Consent.png", "MA-IMP_en-dark_1600x1000.png"),
         ("OV-10", "shared/OV-10-Transcription-Setup-Model-Selection.png", "MA-TX_en-dark_1600x1000.png"),
         ("OV-03", "shared/OV-03-Job-Center-Notifications.png", "MA-RUN_fa-dark_1600x1000_OV-03.png")]

def main(shots, out):
    os.makedirs(out, exist_ok=True)
    made = 0
    for sid, ref, impl in PAIRS:
        a, b = os.path.join(L, ref), os.path.join(shots, impl)
        if not (os.path.exists(a) and os.path.exists(b)):
            print("ux_compare: %s missing (%s %s)" % (sid, os.path.exists(a), os.path.exists(b)))
            continue
        A, B = Image.open(a).convert("RGB"), Image.open(b).convert("RGB")
        h = 1000
        A = A.resize((int(A.width * h / A.height), h))
        B = B.resize((int(B.width * h / B.height), h))
        sheet = Image.new("RGB", (A.width + B.width + 30, h + 50), (24, 24, 24))
        sheet.paste(A, (0, 50)); sheet.paste(B, (A.width + 30, 50))
        d = ImageDraw.Draw(sheet)
        d.text((10, 15), "%s  reference (owner-approved design, fixture data)" % sid, fill=(230, 230, 230))
        d.text((A.width + 40, 15), "%s  implementation (this run, %s)" % (sid, impl), fill=(230, 230, 230))
        p = os.path.join(out, "compare_%s.png" % sid)
        sheet.save(p)
        made += 1
        print("ux_compare: %s -> %s" % (sid, p))
    print("ux_compare: %d of %d sheets" % (made, len(PAIRS)))
    return 0 if made == len(PAIRS) else 1

if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
