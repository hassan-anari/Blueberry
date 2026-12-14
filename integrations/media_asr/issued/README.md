# Issued Media/ASR package identities: text records only (PH06-GH-INT01)

These are the signed manifests of the issued engineering packages. They are copied byte for byte from the issuing artifacts and verified against `integrations/media_asr/tests/pins.json` → `issued`. They keep identity verification possible after artifact retention ends.

They are **text only**: no DLL, no archive, no FFmpeg binary and no model weights. Engineering **test trust** only: not production-signed, not a release, not an activation.

| File | SHA-256 | Source (issuing artifact) |
|---|---|---|
| runtime.ffmpeg-min-8.1.4-bb.4.manifest.json | `9d9eb3eef6bc64d22f837c86892b0b533f24563734ba0908f5badf251eac816f` | 16423014801 (run 48585386164) |
| runtime.ffmpeg-min-8.1.4-bb.4.manifest.json.sig | `522bc7ed0d7c77d9ee03214bc9a155cd5d3274ddfd86ab715aa0ab8576799839` | 16423014801 |
| module.media-1.1.1.manifest.json | `589837560a54d20443ad09f4d2d4350a8ed37907cafd35949ea2bb628e0ccd18` | 16423014801 |
| module.media-1.1.1.manifest.json.sig | `62d72ce3e2ceb62ad12048a89d562c81decb7136abe471d3d71b1070b613d603` | 16423014801 |
| module.asr-1.1.0.manifest.json | `6459b72e6aa3d62d704e4f63a85821885382115bc96b131fd6f9931559a7020e` | 16425675775 (run 48585386164) |
| module.asr-1.1.0.manifest.json.sig | `92e9cc244e16c39988c702596887aa421ef9de55cdeb76581e185c5a988f6c7d` | 16425675775 |

The same bytes were re-delivered by run 48604879717 (artifacts 16431669912 and 16433029875).

**Model manifests (DUR-4, PH06-DUR-I01).** Rebuilt by adoption run 48645130378 from pinned upstream revisions and checked by `capture_model_manifests.py` against `pins.json`. Captured as text only (artifact 16455999064, `sha256:cdddec41…c298`); archives and weights are never captured. Every later adoption run requires the rebuilt bytes to equal these committed copies.

| File | SHA-256 |
|---|---|
| bb.asr.fa.shenava-rizeh-v1.5-1.5.0.manifest.json | `17bfef4a3307f8ee82a93100f76d5fb6fb9e471b4db7b4aa95ffd48d6fbcc1b9` |
| bb.asr.fa.shenava-rizeh-v1.5-1.5.0.manifest.json.sig | `094d35b88cf757d35906aab93d7e35fbc7d841770f69690af4cc465be74bbf62` |
| bb.asr.fa.shenava-rizeh-v1.6-1.6.0.manifest.json | `7d9cd9fe10b359d555b1420b1b8e289f1367d4bba2b9395b9d73a3471848205c` |
| bb.asr.fa.shenava-rizeh-v1.6-1.6.0.manifest.json.sig | `624d9a126479b07c83445d74f68be36e8eba5252796edd7ee326454bba59a2d3` |
| bb.asr.fa.tinyasr-en-fa-2026.12.5.manifest.json | `760bd60d1dc5732d9631040f9c147e31819758670a503d3952b8710702a9e10c` |
| bb.asr.fa.tinyasr-en-fa-2026.12.5.manifest.json.sig | `7a7fc9cf597e4552aba62b6d6122527d4a46246c347ed7837e7b5b5718fd0c4e` |

Recovery of the underlying packages: `integrations/media_asr/recovery/bundle.json` (DUR-5). Interim Actions retention is not permanent durability (DUR-3 #98).
