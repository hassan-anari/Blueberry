#!/usr/bin/env python3
"""Samples of the Subtitle Studio engineering kit (PH06-SS-I01).

    python tests/subtitle_studio/make_kit_samples.py <out-dir>

Writes the accepted subtitle fixtures (engines/subtitle/tests/make_fixtures.py: blueberry.transcript.v1 documents
validated against the contract, SYNTHETIC timing) and two Studio refusal / L1 inputs:
  not_a_transcript.json  valid JSON that is not a transcript (import must be refused, nothing stored)
  markup_l1.srt          an SRT with <b>/<i> styling tags (SRT import drops markup: the L1 limitation the Studio discloses)
No media, no owner content, no model output."""
import os, subprocess, sys

out = os.path.abspath(sys.argv[1])
here = os.path.dirname(os.path.abspath(__file__))
repo = os.path.abspath(os.path.join(here, "..", ".."))
os.makedirs(out, exist_ok=True)
subprocess.check_call([sys.executable, os.path.join(repo, "engines", "subtitle", "tests", "make_fixtures.py"), out])
with open(os.path.join(out, "not_a_transcript.json"), "w", encoding="utf-8", newline="\n") as f:
    f.write('{"schema": "blueberry.notes.v1", "text": "not a transcript"}\n')
srt = ("1\r\n00:00:00,500 --> 00:00:02,000\r\n<b>\u0633\u0641\u0631</b> \u0628\u0647 <i>\u06a9\u0648\u0647\u0633\u062a\u0627\u0646</i>\r\n\r\n"
       "2\r\n00:00:02,200 --> 00:00:04,000\r\n\u0627\u0632 \u0647\u0645\u06cc\u0646 \u062c\u0627 \u0634\u0631\u0648\u0639 \u0645\u06cc\u200c\u0634\u0648\u062f\r\n\r\n")
with open(os.path.join(out, "markup_l1.srt"), "wb") as f:
    f.write(srt.encode("utf-8"))
print("kit samples written to", out)
