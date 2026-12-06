# Fixture media provenance (Phase 01R-D)

All files are small, rights-cleared test fixtures committed for deterministic CI. SHA-256 / bytes / file:

```
818af112d670d7bb43e08fe734a3f29dad12b5cf913f6554b7938ee4e623fb16 462354 fx_landscape24.mp4
fa51a8c3af6eb7309a31f861b298324c7ea51f825d1980fedc5d35488df8b76c 900 fx_main.asr.json
e7e682cbf364250b318e664c7c2ed34af1f2b907190339c8254c8f12d243c77b 300878 fx_main.wav
199a7090cd6726752099cfa5107ae8ef7feb962fea8a95db84549ee9d5086028 1179910 fx_main_portrait30.mp4
9be2bcea48f53bf2a2494f67541fe4e1117f36dd338060e2f86a58861264ca8a 438395 fx_portrait60.mp4
91537b7f1892049c66dd7db9b4a75c7aeded293870ecb483e4b369c3f5225b0d 462354 fx_rotated90.mp4
6a89c47091b0be32c57ede4d3a5776b7beb612300deaf6347ba9f288909a010a 490601 fx_vfr.mp4
```

| File | Source | Licence | Notes |
|---|---|---|---|
| fx_main_portrait30.mp4 | Video: Wikimedia Commons "File:Joyce_Ilg.webm" (talking-head clip), centre-cropped to 540x960 @30 fps, 9.4 s, H.264 re-encode by run 1 (Lavf61.7.103). Audio replaced with fx_main.wav. | Video CC0 (as recorded by run 1; original webm SHA-1 prefix 74a6bb8d). Audio CC-BY-4.0 (FLEURS). | Real person in frame, used for segmentation and portrait caption tests. |
| fx_main.wav | One Google FLEURS fa_ir utterance (HF dataset google/fleurs rev 70bb2e84b976b7e960aa89f1c648e09c59f894dd), 16 kHz mono, 9.4 s. | CC-BY-4.0, attribution: Google FLEURS (Conneau et al. 2022). | Exact FLEURS utterance id was not recorded by run 1 (gap). |
| fx_main.asr.json | Real tinyasr output (package asr.fa.shenava-rizeh-v1.5-tzf, native word timestamps) on fx_main.wav, schema blueberry.asr.result/1 (PR #7). | derived | Contains a genuine ASR error (جعب‌گرایی for جبرگرایی) — useful for correction tests. |
| fx_landscape24.mp4 | Synthetic (generated test pattern), 960x540 24 fps 6 s. | synthetic, no rights | landscape test |
| fx_portrait60.mp4 | Synthetic, 540x960 60 fps 4 s. | synthetic | high frame rate |
| fx_vfr.mp4 | Synthetic, 540x960, variable frame rate (avg 21.83 fps, 131 frames / 6 s). | synthetic | VFR test |
| fx_rotated90.mp4 | Same stream as fx_landscape24 with a 90° display-matrix rotation tag (ffprobe side_data rotation=90). | synthetic | rotation metadata test; libbbsi reports 270 (sign convention, unresolved) |
