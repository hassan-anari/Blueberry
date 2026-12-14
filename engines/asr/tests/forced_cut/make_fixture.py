#!/usr/bin/env python3
"""PH06-H02 R3 (F6): deterministic pause-free continuous-speech fixture for the forced-cut fallback.

    python make_fixture.py --fixtures FX --out DIR [--max-seconds 595]

The engine cuts its 120 s windows in the middle of the longest pause (VAD) of the last 20 s and falls back to the
quietest 32 ms chunk ("forced cut") only when that span holds no pause of >= 0.2 s. Natural read speech always offers
such a pause (author and independent QA runs recorded 0 forced cuts), so this fixture removes them: rights-cleared
FLEURS fa_ir test recordings (CC BY 4.0; the pinned, checksum-verified fleurs_core set prepared by bench/prepare.py) are
taken in set order, their leading/trailing silence trimmed and every interior 10 ms frame more than 10 dB below the
clip's 95th-percentile frame energy removed (pauses, breaths, closures and the weakest consonant frames), the remaining
frames joined with 5 ms linear crossfades, and the clips butt-joined the same way. The result is real Persian speech
with its quiet parts removed (no time-stretching, no pitch change, no synthetic signal), dense enough that the VAD
finds no pause of >= 0.2 s in most 20 s spans. A milder -30 dB / 40 ms-pause variant still left VAD pauses at both
120 s cuts (local trial), so the stronger removal is used; it makes the audio harder to recognise, which affects the
product-window and the single-window reference decodes alike (the comparison is on identical audio).

Deterministic: integer arithmetic only on the 16-bit samples (Python stdlib, no numpy), so every platform writes the
same bytes; the SHA-256 is recorded in DIR/fc_fixture.json together with the source clip ids and their placement.
Analysis frame 10 ms; a frame is "low energy" below -10 dB of the clip's 95th-percentile frame energy.
"""
import argparse, array, hashlib, json, os, sys, wave

SR, FR = 16000, 160          # 10 ms frames
KEEP = 0                      # low-energy frames kept at each side of a removed run (0: remove every one)
XF = 80                       # 5 ms crossfade


def read16(path):
    with wave.open(path, "rb") as w:
        assert w.getnchannels() == 1 and w.getsampwidth() == 2 and w.getframerate() == SR, path
        a = array.array("h", w.readframes(w.getnframes()))
    if sys.byteorder != "little":
        a.byteswap()
    return a


def xfade(a, b):
    """a + b joined with an XF-sample linear crossfade (integer)."""
    if len(a) < XF or len(b) < XF:
        return a + b
    out = a[:-XF]
    tail, head = a[-XF:], b[:XF]
    out.extend((tail[k] * (XF - k) + head[k] * k) // XF for k in range(XF))
    out.extend(b[XF:])
    return out


def compress(x):
    n = len(x) // FR
    e = [sum(v * v for v in x[i * FR:(i + 1) * FR]) for i in range(n)]
    ref = sorted(e)[int(n * 0.95)] if n else 0
    thr = max(ref // 10, 1)  # -10 dB
    speech = [v >= thr for v in e]
    if not any(speech):
        return array.array("h"), 0
    a, b = speech.index(True), n - speech[::-1].index(True)
    pieces, i, removed = [], a, 0
    start = a
    while i < b:
        if not speech[i]:
            j = i
            while j < b and not speech[j]:
                j += 1
            if j - i > 2 * KEEP:  # low-energy run: remove it (keeping KEEP frames at each side)
                pieces.append((start * FR, (i + KEEP) * FR))
                start = j - KEEP
                removed += j - i - 2 * KEEP
            i = j
        else:
            i += 1
    pieces.append((start * FR, b * FR))
    y = array.array("h")
    for p, q in pieces:
        y = xfade(y, x[p:q]) if len(y) else x[p:q]
    return y, removed


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--fixtures", required=True)
    ap.add_argument("--out", required=True)
    # as many whole clips (set order) as fit in one 600 s window: the single-window reference (BB_ASR_WINDOW_S=600,
    # the knob's maximum) must decode the whole fixture without a cut
    ap.add_argument("--max-seconds", type=float, default=595.0)
    a = ap.parse_args()
    rows = [json.loads(l) for l in open(os.path.join(a.fixtures, "fleurs_core.ref.jsonl"), encoding="utf-8")]
    out, used = array.array("h"), []
    for r in rows:
        x = read16(os.path.join(a.fixtures, r["wav"]))
        y, removed = compress(x)
        if not len(y):
            continue
        if len(out) + len(y) - XF > a.max_seconds * SR:
            break
        at = len(out) - (XF if len(out) else 0)
        out = xfade(out, y) if len(out) else y
        used.append({"id": r["id"], "wav": r["wav"], "src_frames": len(x), "kept_frames": len(y),
                     "removed_pause_ms": removed * 10, "at_frame": max(at, 0)})
    os.makedirs(a.out, exist_ok=True)
    path = os.path.join(a.out, "fc_continuous.wav")
    data = array.array("h", out)
    if sys.byteorder != "little":
        data.byteswap()
    with wave.open(path, "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR); w.writeframes(data.tobytes())
    sha = hashlib.sha256(open(path, "rb").read()).hexdigest()
    meta = {"fixture": "fc_continuous.wav", "sha256": sha, "frames": len(out), "seconds": len(out) / SR,
            "source": "FLEURS fa_ir test (CC BY 4.0), bench/prepare.py fleurs_core order", "clips": used,
            "method": "trim + every interior 10 ms frame below -10 dB of the clip p95 frame energy removed, 5 ms crossfades, clips butt-joined"}
    json.dump(meta, open(os.path.join(a.out, "fc_fixture.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    print(f"fc_continuous.wav: {len(out) / SR:.1f} s from {len(used)} FLEURS clips, sha256 {sha}")


if __name__ == "__main__":
    main()
