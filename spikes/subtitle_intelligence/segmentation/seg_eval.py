#!/usr/bin/env python3
"""Bounded subject-segmentation feasibility (Phase 01R-D section 14). Development/CI harness, not runtime.

  seg_eval.py MODELS_DIR FIXTURE.mp4 OUT_DIR [--tract PATH_TO_bb_seg_tract_probe]

Candidates (pinned in segmentation/MODELS.json): MediaPipe Selfie Segmentation (256x256, Apache-2.0) fp32/int8 and
MODNet portrait matting (512x896 for 9:16 input, published contract shortest_edge 512 / divisible by 32, Apache-2.0) fp32/int8, all as published ONNX on Hugging Face.
Measures with onnxruntime (CPU, dev-time reference) and, if --tract is given, the native tract probe on the same frames:
init, per-frame latency, effective FPS, peak RSS, temporal stability, edge softness, cross-model agreement, movement
(synthetic camera pan of the same clip), partial occlusion (synthetic moving occluder), per-frame vs every-3rd-frame +
linear interpolation. No human-annotated masks exist for the fixture: quality metrics are proxies and labelled as such.
Writes OUT/segmentation_results.json and OUT/masks_<model>/fNNNNNN.pgm (540x960) for the subject-aware demo export.
"""
import json, os, resource, subprocess, sys, time
import numpy as np

mdir, fixture, out = sys.argv[1], sys.argv[2], sys.argv[3]
tract = sys.argv[sys.argv.index("--tract") + 1] if "--tract" in sys.argv else None
os.makedirs(out, exist_ok=True)
import onnxruntime as ort
MAXF = int(os.environ.get("SEG_MAX_FRAMES", "90"))

def frames(path, w, h, vf_extra=""):
    vf = (vf_extra + "," if vf_extra else "") + f"scale={w}:{h}:flags=bilinear,format=rgb24"
    p = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-vf", vf, "-f", "rawvideo", "-"], capture_output=True, check=True)
    a = np.frombuffer(p.stdout, np.uint8).reshape(-1, h, w, 3)
    return a[:MAXF].copy()   # bounded: SEG_MAX_FRAMES (default 90 = 3 s @30 fps) keeps memory within a CI runner

CANDS = {
    "mediapipe_selfie_fp32": ("mp_fp32.onnx", 256, 256, "mp"), "mediapipe_selfie_int8": ("mp_int8.onnx", 256, 256, "mp"),
    "modnet_fp32": ("modnet_fp32.onnx", 512, 896, "modnet"), "modnet_int8": ("modnet_int8.onnx", 512, 896, "modnet"),
}
def prep(fr, mode):
    x = fr.astype(np.float32) / 255.0
    if mode == "modnet": x = (x - 0.5) / 0.5
    return np.ascontiguousarray(x.transpose(0, 3, 1, 2))

def run_ort(model, fr, mode, threads=2):
    so = ort.SessionOptions(); so.intra_op_num_threads = threads
    t0 = time.perf_counter(); s = ort.InferenceSession(model, so, providers=["CPUExecutionProvider"]); init = (time.perf_counter() - t0) * 1000
    name = s.get_inputs()[0].name; out = []; lat = []
    for i in range(len(fr)):
        X = prep(fr[i:i + 1], mode)   # per frame: avoids a full float32 copy of the clip
        t = time.perf_counter(); m = s.run(None, {name: X})[0][0, 0]; lat.append((time.perf_counter() - t) * 1000); out.append(np.clip(m, 0, 1))
    return np.stack(out), init, lat

def iou(a, b, th=0.5):
    A, B = a > th, b > th; u = np.logical_or(A, B).sum(); return float(np.logical_and(A, B).sum() / u) if u else 1.0
def stability(m): return float(np.mean(np.abs(np.diff(m, axis=0)))) if len(m) > 1 else 0.0
def softness(m): return float(np.mean((m > 0.1) & (m < 0.9)))
def resize_mask(m, w, h):
    from PIL import Image
    return np.array(Image.fromarray((m * 255).astype(np.uint8)).resize((w, h), Image.BILINEAR))

res = {"fixture": os.path.basename(fixture), "label": "proxy quality metrics (no ground-truth masks); timings = CI machine CPU", "models": {}}
base = {}
for name, (f, w, h, mode) in CANDS.items():
    path = os.path.join(mdir, f)
    if not os.path.exists(path): res["models"][name] = {"status": "NOT RUN (model file missing)"}; continue
    fr = frames(fixture, w, h)
    rss0 = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    try:
        m, init, lat = run_ort(path, fr, mode)
    except Exception as e:
        res["models"][name] = {"status": f"ORT FAILED: {e!r}"}; continue
    rss1 = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    base[name] = m
    # lower-frequency inference: every 3rd frame, linear interpolation in between
    idx = list(range(0, len(m), 3)); interp = np.empty_like(m)
    for i in range(len(m)):
        a = (i // 3) * 3; b = min(a + 3, idx[-1]); t = 0 if b == a else (i - a) / (b - a)
        interp[i] = m[a] * (1 - t) + m[b] * t
    r = {"status": "OK", "bytes": os.path.getsize(path), "input": f"{w}x{h}", "frames": len(fr), "ort_init_ms": round(init, 1),
         "ort_first_ms": round(lat[0], 2), "ort_warm_median_ms": round(float(np.median(lat[1:])), 2), "ort_fps": round(1000 / float(np.median(lat[1:])), 1),
         "process_peak_rss_mb_after": round(rss1 / 1024, 1), "rss_growth_mb": round((rss1 - rss0) / 1024, 1),
         "temporal_instability_mean_abs_diff": round(stability(m), 4), "edge_soft_fraction": round(softness(m), 4),
         "subject_area_fraction": round(float(np.mean(m > 0.5)), 3),
         "every3_interp_vs_perframe_mean_abs": round(float(np.mean(np.abs(interp - m))), 4), "every3_interp_vs_perframe_iou": round(float(np.mean([iou(interp[i], m[i]) for i in range(len(m))])), 4)}
    # movement: synthetic camera pan (crop window moves) and partial occlusion (moving grey bar)
    try:
        frp = frames(fixture, w, h, "crop=iw*0.8:ih*0.8:'(iw*0.2)*t/9.4':ih*0.1,scale=540:960")
        mp_, _, _ = run_ort(path, frp, mode); r["pan_temporal_instability"] = round(stability(mp_), 4); r["pan_subject_area_fraction"] = round(float(np.mean(mp_ > 0.5)), 3)
        fro = fr.copy(); n = len(fro)
        for i in range(n):
            x0 = int((w * 0.1) + (w * 0.6) * i / max(1, n - 1)); fro[i, int(h * 0.35):int(h * 0.55), x0:x0 + w // 6] = 128
        mo, _, _ = run_ort(path, fro, mode)
        keep = np.ones((h, w), bool); r["occlusion_iou_vs_unoccluded"] = round(float(np.mean([iou(mo[i], m[i]) for i in range(n)])), 4)
    except Exception as e:
        r["movement_occlusion"] = f"NOT RUN: {e!r}"
    # native tract on the same frames
    if tract:
        # tract cannot unify the published symbolic batch dim recorded in value_info with the concrete input fact:
        # dev-time fix = static copy (batch 1, intermediate value_info dropped). Weights are untouched.
        import onnx
        sm = onnx.load(path); del sm.graph.value_info[:]
        for io in list(sm.graph.input) + list(sm.graph.output):
            d0 = io.type.tensor_type.shape.dim[0]; d0.ClearField("dim_param"); d0.dim_value = 1
        static = os.path.join(out, f"_{name}_static.onnx"); onnx.save(sm, static)
        raw = os.path.join(out, f"_{name}.rgb"); fr.tofile(raw); mo_raw = os.path.join(out, f"_{name}.masks")
        try:
            p = subprocess.run([tract, static, raw, str(w), str(h), str(len(fr)), mode, mo_raw, "2"], capture_output=True, text=True, timeout=900)
            if p.returncode == 0:
                tj = json.loads(p.stdout.strip().splitlines()[-1]); tm = np.fromfile(mo_raw, np.uint8).reshape(len(fr), h, w) / 255.0
                r["tract"] = {"status": "OK", **{k: tj[k] for k in ("load_ms", "first_ms", "warm_median_ms", "fps")},
                              "max_abs_vs_ort": round(float(np.max(np.abs(tm - m))), 4), "iou_vs_ort": round(float(np.mean([iou(tm[i], m[i]) for i in range(len(fr))])), 4)}
            else:
                r["tract"] = {"status": "FAILED", "stderr": p.stderr.strip()[-600:]}
        except Exception as e:
            r["tract"] = {"status": f"FAILED {e!r}"}
        for x in (raw, mo_raw, static):
            if os.path.exists(x): os.remove(x)
    res["models"][name] = r
    # export masks at caption resolution (540x960) for the subject-aware demo
    md = os.path.join(out, f"masks_{name}"); os.makedirs(md, exist_ok=True)
    for i in range(len(m)):
        mm = resize_mask(m[i], 540, 960)
        with open(os.path.join(md, f"f{i:06d}.pgm"), "wb") as fh: fh.write(b"P5 540 960 255\n" + mm.tobytes())
    print(name, json.dumps(r))
if "mediapipe_selfie_fp32" in base and "modnet_fp32" in base:
    a, b = base["mediapipe_selfie_fp32"], base["modnet_fp32"]
    from PIL import Image
    bb = np.stack([np.array(Image.fromarray((x * 255).astype(np.uint8)).resize((a.shape[2], a.shape[1]), Image.BILINEAR)) / 255.0 for x in b])
    res["cross_model_iou_mediapipe_vs_modnet"] = round(float(np.mean([iou(a[i], bb[i]) for i in range(min(len(a), len(bb)))])), 4)
json.dump(res, open(os.path.join(out, "segmentation_results.json"), "w"), indent=1)
print(json.dumps(res, indent=1))
