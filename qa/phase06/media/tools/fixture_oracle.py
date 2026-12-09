#!/usr/bin/env python3
"""PH06-G-QA02: independent check of the luma-coded video fixtures (frame oracle + GOP structure), using the reference
FFmpeg CLI only (never the engine under test).

    fixture_oracle.py FFMPEG_EXE FIXTURE_DIR OUT_JSON

Per fixture: frames decoded by the reference decoder, oracle_ok (frame k in presentation order carries luma index k and
pts k/25 s), key frames (presentation indices), reordering (pts not monotonic in decode order), and leading pictures:
packets that follow a non-first key frame in decode order but are presented before it (RASL/RADL of an open GOP / CRA).
This is what makes a fixture exercise R2; a fixture without non-first-key leading pictures cannot prove the open-GOP fix.
"""
import json, os, subprocess, sys

FF, DIR, OUT = sys.argv[1:4]
FP = os.path.join(os.path.dirname(FF), "ffprobe" + (".exe" if FF.lower().endswith(".exe") else ""))
names = sorted(n for n in os.listdir(DIR) if n.startswith("luma_") and n.endswith((".mp4", ".mkv")))
res = {}
for n in names:
    p = os.path.join(DIR, n)
    try:
        st = json.loads(subprocess.run([FP, "-v", "error", "-select_streams", "v:0", "-show_entries",
                                        "stream=codec_name,width,height,time_base", "-of", "json", p],
                                       capture_output=True, text=True, check=True).stdout)["streams"][0]
        pk = json.loads(subprocess.run([FP, "-v", "error", "-select_streams", "v:0", "-show_entries", "packet=pts,dts,flags",
                                        "-of", "json", p], capture_output=True, text=True, check=True).stdout)["packets"]
        w, h = int(st["width"]), int(st["height"])
        num, den = (int(x) for x in st["time_base"].split("/"))
        raw = subprocess.run([FF, "-v", "error", "-i", p, "-f", "rawvideo", "-pix_fmt", "yuv420p", "-fps_mode", "passthrough", "-"],
                             capture_output=True, check=True).stdout
        fs = w * h + 2 * ((w + 1) // 2) * ((h + 1) // 2)   # yuv420p frame; the Y plane comes first (no range conversion)
        idx = []
        for k in range(len(raw) // fs):
            fr = raw[k * fs:(k + 1) * fs]
            s = sum(fr[(h // 2 - 4 + y) * w + w // 2 - 4 + x] for y in range(8) for x in range(8)) / 64.0
            idx.append(int((s - 16.0) / 2.0 + 0.5))
        pts = sorted(int(q["pts"]) for q in pk if q.get("pts") not in (None, "N/A"))
        times_ok = all(abs(pts[k] * num / den - k / 25.0) < 0.0005 for k in range(len(pts))) if pts else False
        order = {v: i for i, v in enumerate(pts)}
        keys, leading, reorder, cur_key, prev = [], {}, False, None, None
        for q in pk:
            pt = int(q["pts"])
            if prev is not None and pt < prev:
                reorder = True
            prev = pt
            if "K" in q.get("flags", ""):
                cur_key = pt
                keys.append(order.get(pt))
                leading[order.get(pt)] = 0
            elif cur_key is not None and pt < cur_key:
                leading[order.get(cur_key)] += 1
        lead_non_first = {k: v for k, v in leading.items() if k and v}
        res[n] = {"codec": st["codec_name"], "size": f"{w}x{h}", "frames": len(idx),
                  "oracle_ok": idx == list(range(len(idx))) and len(idx) == 100 and times_ok,
                  "first_bad": next((k for k, v in enumerate(idx) if v != k), None),
                  "key_frames": keys, "reordered": reorder, "leading_pictures_after_non_first_key": lead_non_first}
    except Exception as e:   # recorded, never hidden
        res[n] = {"error": str(e)[-300:]}
    print(n, res[n])
json.dump(res, open(OUT, "w", encoding="utf-8"), indent=1)
