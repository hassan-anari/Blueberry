# PH09-PKG-I01 — A. Immutable package inventory (verified 2026-12-12)

Machine-readable source of truth: [`packaging/distribution/package-inventory.v1.json`](../../../../packaging/distribution/package-inventory.v1.json).
Verifier: [`tools/release/verify_package_inventory.py`](../../../../tools/release/verify_package_inventory.py) (read-only).
Evidence: [`evidence/VERIFY_OFFLINE_2026-12-12.txt`](evidence/VERIFY_OFFLINE_2026-12-12.txt) (all 19 entries, every artifact downloaded through the GitHub API by id and re-hashed), [`evidence/VERIFY_ONLINE_DIRECTOR_2026-12-12.txt`](evidence/VERIFY_ONLINE_DIRECTOR_2026-12-12.txt) (`--download` mode).

Baseline `phase03/integration` @ `3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb` (verified equal to the remote branch on 2026-12-12).
All times are +03:30. "Expires" is the GitHub `expires_at` of the artifact read through the REST API on 2026-12-12; every artifact listed below reported `expired: false`.

**Trust status of every entry: engineering, TEST signatures only. Production trust roots are empty (#80 R-1). Nothing below is production-signed, released, or authorized for redistribution.**

## A.1 Verified recoverable (bytes retrieved from GitHub and every digest recomputed)

| Group | Package @ version | Archive SHA-256 | Manifest SHA-256 | Producing source / run | Locations verified (artifact id → expires) | Reproducible? |
|---|---|---|---|---|---|---|
| Director | `bb.director` 0.8.2 | `e2aec9903598e11a9b5a60f22cd11fb32e9c0b4bf63c73b4d54184d4fc4a9485` (350 887 B) | `53c2c2ddf5b15fec7ce1221537f952c61fe244904bcc84fd301e4af4ca9c30db`; sig `60ae5997…e670` | `66431dfd` / run 48769611455 (designated, Issue #79 c.7621563447) | 16514246940 → 2027-03-11 14:34; copies 16535019432 → 2027-03-11 18:25, kits 16514311812 / 16532929424 | No (produced once) |
| Director packs | `bb.materials.core` 1.0.1 | `8f97d808b2f63b9c68c9900f95ec55cd9fa855cc238b8889badfa7a9a5543e4f` | `796add12…a0fa`; sig `fb9d6d55…0ca7` | `0f17e0b3` / 48769611455 | same four + 16429669848 → 2027-01-09 | Yes (byte-for-byte, checked every run) |
| Director packs | `bb.assets.interior` 1.0.1 | `37ef1d9c0dfdf04ff25a0de96f523f3b9dba14e864dc00550f2cc40a7473f12c` | `10c10a91…640a`; sig `ba0cf722…9693` | `0f17e0b3` / 48769611455 | same five | Yes |
| GPU runtime | `bb.director.gpu.r3d` 0.7.0 | `12d4c0a49ff901261af81dd147184a7d7acba899aedb1c57682bf24b51a6e10b` (1 821 125 B) | `f6de234c45c902b5e53f589a6cb65fdbafe2d39c38b3c6069f10503671af82db`; sig `7902e4b8…44f8` | `47d910e8` / run 48598081727 (run conclusion `failure` overall; package job accepted by QA01) | **primary 16429669848 → 2027-01-09 20:25**; copies only inside kits 16514311812 / 16532929424 → 2027-03-11 | No |
| Director (historical) | `bb.director` 0.8.1 | `0554be4d5e70803d5c246f1a5ecf12be47fd984870c9161649a89c7772ce2d28` | `e96dc1e2…67ba` | `1aedea2c` / 48646656304 | 16456518930 → 2027-03-11 00:31 | No — refusal control only, never installable under 1.6.0 |
| FFmpeg runtime | `runtime.ffmpeg-min` 8.1.4-bb.4 | `6921126d7b7661fc7f3e318ce9a6fd3ff2e453e59c6bd03303cd5e8316893b50` (7 916 959 B) | `9d9eb3eef6bc64d22f837c86892b0b533f24563734ba0908f5badf251eac816f`; sig `522bc7ed…9839` | manifest source `cc34052a` / issued run 48573437112 (DLL bytes from run 48328783730) | bundle 16438076294 → 2027-03-10 21:46 (inner 16423014801 **and** 16431669912); originals 16417892839, 16423014801 → 2027-01-09 | Yes (`reissue_media.py`, guarded) |
| Media | `module.media` 1.1.1 | `3da78ea4d0b25781c249e17da4a8cb03fd9a2bca0fe835fb807753dfff3c5ff4` | `589837560a54d20443ad09f4d2d4350a8ed37907cafd35949ea2bb628e0ccd18`; sig `62d72ce3…d603`; `bb_media.dll` `70ae9d21…b4e3` | `3ed2ee57` / 48585386164 | bundle 16438076294 (two inner copies); original 16423014801 → 2027-01-09 | Yes |
| FFmpeg (byte source) | `runtime.ffmpeg-min` 8.1.4-bb.3 | `0dd81119bffc828a67d2ce695e1b5c9bb8ba08bd7347b5dbdf8c1b5477bc8eb1` | `50bfd312…c910` | `63c67513` / 48328783730 | bundle 16438076294 (pinned inner 16297403212); original → 2027-01-08 | Superseded; byte source of bb.4 only |
| ASR | `module.asr` 1.1.0 | `a06bbf07dedc8f18f552d22edfd145a6b94d4f546e88efbee9d236129f5e21af` (849 195 B) | `6459b72e6aa3d62d704e4f63a85821885382115bc96b131fd6f9931559a7020e`; sig `92e9cc24…6c7d`; `bb_asr.dll` `cf5a7698…7d8b` | `3ed2ee57` / 48585386164 | bundle 16438076294 → 2027-03-10 21:46 (pinned inner 16425675775 + inner 16433029875); original → 2027-01-09 | **No** (timestamp + PDB GUID) — preserve, never rebuild |
| Subtitle (+ private Rules `bbsem-rules-1.0.0`) | `bb.subtitle` 1.1.0 | `ac5dd6362a06e67d1817166875076365976fe56e05cfaaf6e01e03bb2fe710c9` (1 212 844 B) | `d30b47065721ad31a2bf21c74aa9eb5aea2961966918a2f2ecd566229440317b`; sig `709c0cc8…2f00`; `bb_subtitle.dll` `05a79857…c3afc3` | `5a83c716` / 48585974197 | preservation 16431312166 → 2027-03-10 20:33; original 16424446582 → 2027-01-09 | No (source SHA embedded, RS-2) |
| Subtitle data | `font.base` 1.0.0 | `6a8db242ca1a9163263ace6a044e36a44bef5c949b41e825391012696b2faa61` | `0993ecd5…9ff3` | `9e4c1d3f` / 48585974197 | same two | not claimed |
| Subtitle data | `bb.tpl.core` 1.0.0 | `e34e7d08c07fb177e8ade83a1ed1ca55b8c1879d64eb1016a4407e39c3995fc4` | `e3a06a25…fcc3` | `9e4c1d3f` / 48585974197 | same two | not claimed |

Rules: there is no separate Rules package. The accepted Rules provider (`bbsem-rules-1.0.0`, Rules-only `bbs_semantic_rules` with `bbsem_model_none.c`) is compiled into `bb_subtitle.dll` `05a79857…`; its identity is the `bb.subtitle` 1.1.0 identity above.

Every producing source SHA above was confirmed to exist on GitHub (`GET /commits/{sha}`). The durable identity tags `evidence/bb.subtitle-1.1.0-accepted-identity` (→ `f7f29b0f`) and `evidence/ph06-gh-int01-ci-harness` (→ `9d18682f`) exist.

## A.2 Identity only — bytes not preserved, distribution not authorized

| Package @ version | Recorded identity | What exists | Status |
|---|---|---|---|
| `bb.asr.fa.shenava-rizeh-v1.5` 1.5.0 | archive `19321665…624e`, manifest `17bfef4a…c1b9` | signed manifest + sig as text in `integrations/media_asr/issued/` (DUR-4); upstream HF @ `1ffa079a` reachable (HTTP 200, 2026-12-12) | Weights never uploaded (by policy). Reproducible in CI from the upstream pin (rebuilt manifest must equal the committed copy). **Redistribution not authorized.** |
| `bb.asr.fa.shenava-rizeh-v1.6` 1.6.0 | archive `410e7942…d641`, manifest `7d9cd9fe…205c` | same; upstream @ `ba40e475` reachable | same |
| `bb.asr.fa.tinyasr-en-fa` 2026.12.5 | archive `7100e398…8343`, manifest `760bd60d…e10c` | same; upstream tinyasr @ `70dc7786` reachable | same |

Reproduction from upstream is identity-preserving only because the archive digest is pinned in the signed manifest; it is not a substitute route for any other entry.

## A.3 Unavailable — accepted identities whose bytes no longer exist anywhere on GitHub (Semantic FP32, conditional, #105)

| Identity | Digest | Evidence of unavailability |
|---|---|---|
| `bb_onnxruntime_mt.dll` (static-CRT ORT 1.32.0) | `5ce3f3fa46c48c85e15158d8282ebe3af1e0281a66e0f3f643cac62c925f3794` (24 409 600 B) | Only copy was the Actions cache `ort-static-1.32.0-mt-v1` (workflow `phase06-semantic-model-fp32.yml`, `fail-on-cache-miss: true`). The repository cache list on 2026-12-12 (71 entries, 8 distinct keys) does not contain it: **evicted**. Never uploaded as an artifact. The I2 rebuild `ffdff52f…` is NOT FOR USE. |
| `bbss_ort.dll` (run 48616018911) | `e9cb84dfb9b87b8e5b4b65e82f381f7c85a5450914c2e466de014ee0e5f2b3ca` (32 302 B) | The run's two artifacts (16437793813 `semantic-model-fp32` 27 965 B, 16445069266 `semantic-model-ortrebuild` 4 132 B) are text/JSON only. Never uploaded. `d65cd509…` is not interchangeable. |
| `runtime.semantic-ort` 1.32.0 payload | `84a0486d2b239e28111394813871455241d190b8a821221cbf28c951b1e53d03` (8 554 616 B) | Depends on the two DLLs above; never uploaded; no manifest identity was ever issued (#105 D3). |
| `runtime.semantic-ort` **1.32.0-bb.1** (new identity, PR #131) | archive `0e40d40bb3bbae7ee06e906ba515cbee41b3b2c8d2d57985c3683efe1fe111f7` (8 587 311 B), manifest `da8b607938b32e507bf552e9ba5989c630043a5d1afdea0d294123d2440e267e` (TEST trust); members `67beeb1e…1b11e` / `2b90e559…1b00` | VERIFIED-RECOVERABLE from draft 479430840 (immutable, unchanged). **SUPERSEDED by 1.32.0-bb.2 — not installable through the package manager** (inner `runtime_id` ≠ package id, PH06-SEM-INT06 F-1). Never activated. |
| `runtime.semantic-ort` **1.32.0-bb.2** (corrected identity, PH06-SEM-INT07, owner O-1) | archive `9efc7578fdd4d26838fda2fe84531b51fecca209e360a16e63b7047af3715a73` (8 587 578 B), manifest `83129ba3db8b24d248f6c3e23fd237bcd72dd2e66608c139624b891e1fec630d`, sig `77d508a2…7e107b` (TEST trust); members `67beeb1e…1b11e` / `2b90e559…1b00` byte-identical to bb.1 (not rebuilt) | VERIFIED-RECOVERABLE from draft **479658993**. **D4 PINNED services-route identity (engineering only)**; real package-manager import PASS (run 49001668349); not activated; product builds refuse it; production-signed successor not issued. |
| `bb.semantic.shenavasanj-fp32` 1.0.0 (test-trust distribution format) | manifest `876162169730d9766651dde0eee9f6916a1fe42b2f0f37455b7709dc09807414`, archive `b33d6ccd0b9c65018fe85839b014d294a9e03965d22a153714e00b47f109af12` | Contains weights; never uploaded (G11). The content pin `189cd1a5…f3e6c2` (FP32 ONNX) is re-derivable from upstream `Reza2kn/ShenavaSanj-v1.0` @ `c1f2c771` (reachable 2026-12-12), but the test-trust package itself is not production-eligible: #105 D4 requires a new production identity regardless. |

Consequence: none of the accepted Semantic FP32 binary identities can be recovered. They are **not** replaced here by any rebuild. #105 D1/D2 now need an owner decision between (a) an authorized deterministic `/Brepro` rebuild issued under **new** identities with fresh acceptance evidence, or (b) withdrawing FP32 activation. Rules remains the default and is unaffected.

## A.4 Out of this inventory
- Core application (PR #124 deliverable `Blueberry-0.2.0-windows-x64-eng-setup.zip`): owned by PH09-REL; not a package identity here; kept independent.
- `bb.director` 0.6.0/0.7.x/0.8.0, `module.asr` 1.0.1, `module.media` 1.0.2/1.1.0: superseded; preserved only incidentally (bundle) as negative-control or byte-source evidence.
- Engineering kits, test kits, evidence artifacts: evidence, not package identities.
