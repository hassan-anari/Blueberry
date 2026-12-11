# PH06-DUR-I01 — Media/ASR artifact recovery (DUR-5, DUR-4, DUR-2 procedure)

Date: 2026-12-11. Base: `phase03/integration` @ `64f033ffc5d1b9cb181279a6e7cde7d6d20ac441`.
Scope: CI recovery source and text records only. No engine source, packaging or model change. No new package identity.
Test trust only.

## 1. DUR-5 — single pinned recovery source (closes #96 on promotion)

- Pin file: `integrations/media_asr/recovery/bundle.json`. It holds the bundle id **16438076294**, its SHA-256
  `52f2240c8e0e91ef73217879727f37a490ca9aebff75f28bf22d8acbf09eb46e`, its expiry (2027-03-10T18:16Z), and the three
  inner artifacts the gate needs, each with its zip SHA-256:

  | Inner artifact | Name | Zip SHA-256 | Origin (expiring) |
  |---|---|---|---|
  | 16297403212 | G-MEDIA-packages-win64 | `95a705bc…9900` | run 48328783730, expires 2027-01-08 |
  | 16311140382 | phase06-asr-win64-test-artifact | `220bf18c…06a1` | run 48352372352, expires 2027-01-08 |
  | 16425675775 | ph06-gh02-asr-package-win64 (ISSUED module.asr 1.1.0) | `2b04c45b…1cc9` | run 48585386164, expires 2027-01-09 |

- Tool: `integrations/media_asr/recovery/recover_from_bundle.py`.
  - Downloads the bundle by artifact id only, never by run-id.
  - Verifies the outer digest and every pinned inner digest, then extracts the requested inner artifact exactly as
    `actions/download-artifact` did.
  - Fails closed on an expired bundle, a missing inner artifact, a digest mismatch or an unsafe path.
- `phase06-media-asr-adoption.yml`:
  - All three `run-id:` downloads were replaced by recovery steps.
  - The new `DUR-5 guard` fails the gate if any `run-id:` download reappears.
  - The `DUR-5 recovery self-test` checks three cases: the verified bundle is accepted, a bundle with one byte flipped is refused, and a wrong inner pin is refused.
  - `check_issued.py`, `make_packages.py --module-package` (take_issued_module, never rebuilt), `reissue_media.py` guards
    and the B-3 asr-fixtures guard are unchanged and still run on the recovered bytes.
- Media workflow PR #101 (`phase06-ma-i01.yml`) still downloads by run-id 48585386164 (artifacts 16423014801 and
  16425675775). Its implementation branch is not modified here. Both artifacts are in bundle 16438076294, but only
  16425675775 is pinned in `bundle.json` today. #101 adopts the same tool, adding a pin for 16423014801
  (`EXPECTED.txt` digest), before 2027-01-09.

## 2. DUR-4 — issued model manifests as text (closes #99 on promotion)

- `integrations/media_asr/issued/` gains six text files: the `*.manifest.json` and `*.manifest.json.sig` of
  `bb.asr.fa.shenava-rizeh-v1.5` 1.5.0, `bb.asr.fa.shenava-rizeh-v1.6` 1.6.0 and `bb.asr.fa.tinyasr-en-fa` 2026.12.5.
- `integrations/media_asr/recovery/capture_model_manifests.py` runs in the ASR adoption job.
  - It requires each rebuilt manifest and signature to equal `pins.json` `issued`, and each committed copy to be byte-identical.
  - It uploads only those six text files (`ph06-dur4-asr-model-manifests`, retention 90 days). No archives and no weights; the weights guard covers `dur4/`.

## 3. DUR-2 — renewal and verification procedure (#97)

Interim GitHub Actions retention (90 days at most) is **not permanent durability**. DUR-3 (#98, owner's private
immutable store) is still outstanding. **Next renewal due by 2027-02-24**, at least 14 days before the 2027-03-10 expiry.

1. Dispatch the preserve job from tag `evidence/ph06-gh-int01-ci-harness` (workflow `ph06-gh-int01-preserve`). Set its
   source to the *current* bundle id (download by id), not the original run-id artifacts, which expire 2027-01-09.
2. Download the current bundle by id. Verify the outer SHA-256 against `bundle.json` and each inner zip against
   `EXPECTED.txt` (12 entries).
3. Re-upload the verified inner zips **unchanged** with `retention-days: 90`. Never rebuild: module.asr 1.1.0 cannot be
   reproduced. No weights and no `asr-fixtures`.
4. Run the recovery drill (`ph06-gh-int01-recover`, or `recover_from_bundle.py` with the new pin) against the new bundle.
5. In one change through the normal promotion gate, update `bundle_id`, `bundle_sha256` and `expires` in `bundle.json`.
   Inner digests never change. Dispatch the adoption gate on that change and require Media 29/29, ASR 20/20 and
   unchanged issued identities.
6. Record the new id, digest, expiry and run ids on #97. Delete nothing: the previous bundle simply expires.

## 4. Still open

- DUR-3 #98: permanent private store (owner decision).
- Legal (FFmpeg LGPL, GPL-3.0-or-later boundary, G11 weights, FLEURS attribution).
- Physical hardware.
- #80 production trust.
- Activation.
- N-1..N-4.
- MA-01..MA-08 #100.

## 5. Evidence

Checkpoint 1 is `d0abb3f8`. Adoption run **48645130378**, workflow_dispatch, all 6 jobs green on the first attempt:

- **Recovery:** every Windows job printed `RECOVERY OK (no run-id download)`. The outer bundle and the 3 inner digests verified, and the self-test refused a tampered bundle and a wrong inner pin.
- **Media:** 29/29 PASS. `ISSUED` runtime.ffmpeg-min 8.1.4-bb.4 `9d9eb3ee…` and module.media 1.1.1 `58983756…`.
- **ASR + Media→PCM→ASR:** 20/20 PASS. `ISSUED` module.asr 1.1.0 `6459b72e…` plus the three model manifests.
- **/Brepro:** 3 builds produced 1 hash, `a85747fe00226369aef971bced6b2a6e90fdc67dd427fc553d341d31d7fa0195`.
- **DUR-4:** CAPTURE OK, artifact 16455999064.

The final candidate evidence is recorded on the draft PR.
