# PH05-DS-INT02: bb.director 0.8.2 issuance sequencing deviation (record)

Status: **RECORDED DEVIATION.** The issuance happened before the conditions the owner set for it were met. It is
recorded here and is not erased by any later reuse-mode verification. The bytes stay the single 0.8.2 identity. They
are never produced again and never replaced under the same version.

## What happened

The single designated bb.director 0.8.2 engineering producing run was dispatched and produced its package **before**
the final coordinated conditions existed:

- QA verdict FINAL-COORDINATED-ADMISSION-DELTA-VERDICT (PR #115 comment 7618406446, QA02-C1): posted after dispatch.
- Owner final transcript admission (#79 comment 7618496309, "issuance may proceed after this reconciliation"): posted
  after the package was produced.
- QA02-C1 (Agent + Native QA pin union) and forward integration of the promoted baseline `d64b27b4` (promoted before
  dispatch): not reconciled at dispatch. ATOMIC_ADMISSION_SEQUENCE step 2 (baseline re-check before dispatch) was missed.

The authorization the run relied on was #79 comment 7616874958 item 2 (13:34 +0330). It was conditional on "the
final coordinated candidate and its independent contract pins" being reconciled.

## Exact source, workflow and timestamps (UTC)

| Event | Time (UTC) | Identity |
|---|---|---|
| Owner authorization, #79 item 2 | 2026-12-11 10:04 | comment 7616874958 |
| Baseline `phase03/integration` promoted | 2026-12-11 10:50:51 | `d64b27b4919062ade047cfb8a4f85ea6c2b34fd3` (PH04-AB-INT03 Agent) |
| Producer-source commit | 2026-12-11 11:04:03 | `66431dfd444af7cd5d934b656990172f635d20de` (only change: ISSUANCE_AUTHORIZATION) |
| Producing run dispatched / started | 2026-12-11 11:04:29 | run `48769611455`, workflow_dispatch, `.github/workflows/phase05-director-studio.yml`, `inputs.ref = 66431dfd`, branch `phase05/director-admission-candidate`, actor hassan-anari |
| QA final verdict posted | 2026-12-11 11:05:16 | PR #115 comment 7618406446 |
| Package step (Windows engine job) | 2026-12-11 11:07:20 to 11:07:21 | "Package the combined engine (schema-1, TEST signatures) + accepted packs 1.0.1" |
| Package artifact created | 2026-12-11 11:07:28 | `director-combined-packages-0.8.2`, id 16514246940, digest `sha256:e807e0a0c3956385167a7ed5f7d5d2d25fe7684d7ac562500e1b7c4880660766` |
| Owner final transcript admission | 2026-12-11 11:09:02 | #79 comment 7618496309 |
| Run completed (all 5 jobs success) | 2026-12-11 11:23:19 | |
| CANON_* designation (records, reuse only) | 2026-12-11 11:23 | `bb2ac7dc8d801771eb846d1c0c66c4725f556984` [skip ci] |

Producer source: `66431dfd` = accepted Director I04 `dc6ec514c2644dd23ec7da515b21e207e7875a2f` engine files plus
`director_0_8_2_engine.patch` sha256 `8f23caf45219be50eee6a22e443907e255c88856adba4e711c79e17dcb46d5db`. Result:
`dir_view.h` `32801a3c…`, `dir_engine.c` `67a5bd21…`, `dir_view.c` `fb5c46e1…`, independently matched by QA02.
Neither the baseline difference nor the QA pin union touches any file under `engines/director/`. The producer
inputs were therefore the authorized ones; the sequencing was not.

## Package identities (immutable)

| File | SHA-256 |
|---|---|
| bb.director-0.8.2.zip | `e2aec9903598e11a9b5a60f22cd11fb32e9c0b4bf63c73b4d54184d4fc4a9485` |
| bb.director-0.8.2.manifest.json | `53c2c2ddf5b15fec7ce1221537f952c61fe244904bcc84fd301e4af4ca9c30db` |
| bb.director-0.8.2.manifest.json.sig | `60ae59979b3285fda9e2a3de25bf93865344402c0fc0307e3fab36d5763fe670` |

The manifest records `source_sha 66431dfd…`, capabilities `["director@1","director_view@1"]` and task PH05-DS-INT01.
The signatures are TEST signatures (engineering), not production. Packs 1.0.1 are reused byte for byte. 0.8.1
(`0554be4d…`) and GPU runtime 0.7.0 (`12d4c0a4…`) are unchanged.

## Consequences and handling

- 0.8.2 is never produced again. Every later run is reuse mode (CANON_RUN_ID `48769611455`) and verifies these bytes.
- If the final combined candidate had required different engine bytes, 0.8.2 would have been burned and a new version
  issued under fresh owner authorization. That was not the case: the engine inputs are byte-identical to the authorized ones.
- Reuse-mode verification on the reconciled combined candidate proves the bytes. It does not cure the order of events.
  The owner decides whether to accept this issuance as the designated 0.8.2.
