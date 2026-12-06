# Subject segmentation — bounded feasibility

Platform: **Linux aarch64 dev sandbox** (not Windows; Windows segmentation NOT RUN). Harness `segmentation/seg_eval.py`,
native probe `segmentation/seg_tract/` (tract 0.21, Rust), models pinned in `segmentation/MODELS.json` (fetched + SHA-256 verified by `fetch_models.sh`).
Clip: `fixtures/media/fx_main_portrait30.mp4` (540x960, 30 fps, first 90 frames, SEG_MAX_FRAMES=90 after an OOM at full length). Results: `results/segmentation/segmentation_results.json`, visual `results/segmentation/masks_frames_10_45_80.png` (columns: frame, MediaPipe FP32, MediaPipe INT8, MODNet FP32, MODNet INT8).

## Models

| Model | Source (pinned revision) | Bytes | Input |
|---|---|---|---|
| MediaPipe Selfie Segmentation FP32 | onnx-community (rev be49485c…) | 462,352 | 256x256 RGB, NHWC→NCHW as published, [0,1] |
| MediaPipe Selfie INT8 | same | 223,977 | same |
| MODNet FP32 | Xenova/modnet (rev fa2fa546…) | 25,888,640 | 512x896 (stride-32 multiple), [-1,1] |
| MODNet INT8 | same | 6,632,188 | same |

Layout check: preprocessing matched each published input contract (MediaPipe and MODNet agree on the subject: cross-model IoU 0.886).
Tract needed a dev-time fix: the published graphs carry a symbolic batch dimension in `value_info` that tract cannot unify with batch 1;
the harness saves a static-batch copy (weights untouched) before tract inference.

## Measurements (proxy metrics — no human ground-truth masks exist)

| Model | ORT warm ms | tract load ms | tract warm ms (2 thr) | tract fps | tract vs ORT IoU | temporal instability | every-3rd-frame interp IoU | occlusion IoU |
|---|---|---|---|---|---|---|---|---|
| MediaPipe FP32 | 4.27 | 63.0 | 6.79 | 147 | 1.000 | 0.0059 | 0.996 | 0.995 |
| MediaPipe INT8 | 7.48 | 258.8 | 33.28 | 30 | 0.9997 | 0.0063 | 0.995 | 0.995 |
| MODNet FP32 | 597 | 155.3 | 885 | 1.1 | 1.000 | 0.0374 | 0.969 | 0.814 |
| MODNet INT8 | 921 | 583.9 | 3039 | 0.3 | 0.980 | 0.0376 | **0.657** | **0.271** |

Definitions: temporal instability = mean |mask_t − mask_t−1|; interp IoU = every-third-frame inference with linear interpolation vs per-frame;
occlusion IoU = mask with a synthetic occluder vs unoccluded (lower = less robust). Edge soft fraction 0.014–0.054. Peak RSS of the Python
harness is not a runtime figure and is not reported as one; the tract probe binary is 23 MB stripped (static).

Observations: INT8 is **slower** than FP32 on both runtimes here (dynamic-quantised convolution kernels are not faster on this CPU) and MODNet INT8
quality collapses (subject area 5.7 % vs 72.7 % FP32 at frame 45; see image). MediaPipe FP32 is fast but its 256x256 mask is coarse at hair edges.

## Moving-mask demonstration

The exporter consumes a per-output-frame mask sequence (`--mask-dir`, index = output frame number, resized to output geometry), so masks follow
the same timestamps as caption frames. The `subject-depth` template with MediaPipe FP32 masks on the moving clip was **NOT RUN as a committed
artifact** in this continuation (time budget); the static-mask path is tested by unit tests only.

## Verdict

**Experimental / future optional module.** MediaPipe Selfie FP32 on tract is technically viable (≈7 ms/frame, 0.46 MB model, stable masks),
but edge quality is too coarse for convincing text-behind-subject without refinement, and the quality model (MODNet) runs at ~1 fps.
Keep `subject-depth` labelled experimental; do not ship segmentation in the base app; revisit as a separate optional pack (artifact E not produced).
